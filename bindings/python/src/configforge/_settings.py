"""The program's own dataclass, whose fields are the contract (D-46, D-256).

    @dataclass
    class Server:
        host: str = "0.0.0.0"
        port: Annotated[int, cf.Range(1, 65535)] = 8080

    @dataclass
    class Settings:
        db_url: Annotated[str, cf.Secret]           # no default: required
        server: Server = field(default_factory=Server)
        level: Literal["debug", "info"] = "info"

    settings = cf.load(Settings, app="myapp")       # settings.server.port

Each field's name is its key and its default the default, a nested
dataclass a section under its name: ``server.port``. The same list defines
the contract: a field the configuration leaves unset has its default, one
without a default is required, one that may be ``None`` is ``None``, and a
value the contract refuses is refused with its key and place before any of
it is read. ``setting()`` gives a field another key, and ``section()`` is a
nested dataclass whose fields keep the whole keys ``setting()`` gave them.
``list[Server]`` is a list of tables, ``[[server]]`` in TOML, whose every
table has the contract; ``Annotated[list[Server], Range(1, 8)]`` says how
many there may be. ``dict[str, Server]`` is a map whose names the user picks,
``[server.alpha]`` and ``[server.beta]``, and ``dict[str, int]`` one of values;
it is empty when there are none.
"""

from __future__ import annotations

import collections.abc
import dataclasses
import datetime
import enum
import inspect
import pathlib
import re
import sys
import types
import typing
from typing import Any, Callable, Iterator, Literal, TypeVar, Union

from . import _native as n
from ._config import UNKNOWN_REJECT, Builder, Config, Error, flag

T = TypeVar("T")

_META = "configforge"
_UNIONS = (Union, getattr(types, "UnionType", Union))
_ANNOTATED = getattr(typing, "Annotated", None)  # Python 3.9
# CF_E_CONVERT
_CONVERT = 3
_MS = datetime.timedelta(milliseconds=1)


@dataclasses.dataclass(frozen=True)
class Range:
    """``Annotated[int, Range(1, 65535)]``: the permitted values, both ends
    in; ``None`` leaves an end open."""

    min: Any = None
    max: Any = None


@dataclasses.dataclass(frozen=True)
class Doc:
    """``Annotated[int, Doc("The port to listen on.")]``: what the usage text
    and the schema say of the key, or of a section's keys together. A section without
    one has the docstring of its class."""

    text: str


@dataclasses.dataclass(frozen=True)
class Format:
    """``Annotated[str, Format("uri")]``: what a text, or each of a list of
    them, has to be: ``ipv4``, ``ipv6``, ``hostname``, ``uri``, ``uuid``,
    ``date`` or ``date-time``, as JSON Schema names them. It stays a text."""

    name: str


@dataclasses.dataclass(frozen=True)
class Step:
    """``Annotated[int, Step(512)]``: what an int, or each of a list of them,
    is a multiple of, from 1 on."""

    by: int


@dataclasses.dataclass(frozen=True)
class Alias:
    """``Annotated[int, Alias("p")]``: one more option, ``-p``, without its dashes."""

    name: str


class Argument:
    """``Annotated[str, Argument]``: the next argument without a dash gives it; a list
    takes all that are left."""


class Counted:
    """``Annotated[int, Counted]``: each time its option stands on the command line
    adds one, so ``-vvv`` is 3."""


class Command:
    """``Annotated[Literal["serve", "build"], Command]``: the program's command, the
    first argument without a dash; ``serve.port`` is ``--port`` behind ``serve``."""


class Hidden:
    """``Annotated[bool, Hidden]``: in no usage, sample or completion; read like any
    other key."""


class FileRelative:
    """``Annotated[str, FileRelative]``: a path. A relative one in a file is relative to
    that file, and is read with the file's directory in front."""


class Unique:
    """``Annotated[list[str], Unique]``: no value is in the list twice."""


@dataclasses.dataclass(frozen=True)
class Check:
    """``Annotated[int, Check(even)]``: the program's own rule for a value,
    asked after the contract's and refused as they refuse, with the key and
    the place. ``fn`` is given the value as the field has it, a list's
    elements one at a time, and raises ``ValueError`` with the reason, or
    returns ``False``, for one it does not take. It is asked for the default,
    for each source's value and again at each reload, so it is pure."""

    fn: Callable[[Any], Any]


class Secret:
    """``Annotated[str, Secret]``: a value that no message, report or
    ``repr()`` shows. It is read as a ``str`` whose ``repr`` is hidden, so a
    printed settings object does not have it."""


class _SecretText(str):
    __slots__ = ()

    def __repr__(self) -> str:
        return "<secret>"


@dataclasses.dataclass(frozen=True)
class _Spec:
    key: str
    range: tuple[float, float] | None
    flags: int
    doc: str | None


def setting(key: str, default: Any, *, range: tuple[float, float] | None = None,
            flags: int = 0, doc: str | None = None) -> Any:
    """A dataclass field read from ``key``, with its default and, for a
    number, its permitted ``range`` (inclusive). A ``flag.SENSITIVE``
    field is left out of the dataclass's repr, so printing or logging a
    settings object does not show the secret."""
    return dataclasses.field(default=default, repr=not (flags & flag.SENSITIVE),
                             metadata={_META: _Spec(key, range, flags, doc)})


def section(cls: type[Any]) -> Any:
    """A field that is itself a settings dataclass."""
    return dataclasses.field(default_factory=cls, metadata={_META: None})


@dataclasses.dataclass
class _Field:
    """One field as the contract and the reader need it."""

    name: str
    key: str
    kind: type | None = None  # bool, int, float or str; None for a section
    section: type[Any] | None = None
    is_list: bool = False
    is_map: bool = False
    optional: bool = False
    has_default: bool = False
    default: Any = None
    flags: int = 0
    min: Any = None
    max: Any = None
    allowed: list[str] | None = None
    format: str | None = None
    step: int | None = None
    aliases: list[str] = dataclasses.field(default_factory=list)
    argument: bool = False
    doc: str | None = None
    unit: bool = False
    to_python: Callable[[Any], Any] | None = None
    to_text: Callable[[Any], Any] | None = None
    checks: list[Callable[[Any], Any]] = dataclasses.field(default_factory=list)

    def refusal(self, value: Any) -> str | None:
        """Why one of the field's checks does not take ``value``. Nothing may
        be raised here: C is the caller."""
        try:
            if self.to_python:
                value = self.to_python(value)
            for fn in self.checks:
                if fn(value) is False:
                    return ""
        except (ValueError, OverflowError) as e:
            return str(e)
        except Exception as e:  # noqa: BLE001
            return f"its check failed with {type(e).__name__}"
        return None


def _iso(tp: Any) -> Callable[[str], Any]:
    """The reader of a date, a time or both, which is Python's own. Before 3.11 it knew
    no ``Z`` and no fraction but one of 3 or 6 digits; it holds no more than 6."""
    def read(s: str) -> Any:
        if tp is datetime.date:
            if len(s) != 10:
                raise ValueError(f"{s!r} is not a date, YYYY-MM-DD")
            return tp.fromisoformat(s)
        if s[-1:] in ("Z", "z"):
            s = s[:-1] + "+00:00"
        return tp.fromisoformat(re.sub(r"\.(\d+)", lambda m: "." + (m[1] + "00000")[:6], s))

    return read


def _element(where: str, tp: Any, f: _Field) -> None:
    """What the C contract holds for ``tp``, and the way back."""
    if typing.get_origin(tp) is Literal:
        choices = list(typing.get_args(tp))
        if not all(isinstance(c, str) for c in choices):
            raise TypeError(f"{where}: the values of a Literal must be texts")
        f.kind, f.allowed = str, choices
    elif isinstance(tp, type) and issubclass(tp, enum.Enum):
        # Its values when they are texts, else its members' names.
        texts = all(isinstance(m.value, str) for m in tp)
        by_text = {(m.value if texts else name): m for name, m in tp.__members__.items()}
        f.kind, f.allowed = str, list(by_text)
        f.to_python = by_text.__getitem__
        f.to_text = lambda m: m.value if texts else m.name
    elif tp is datetime.timedelta:
        if not n.HAVE_UNIT:
            raise RuntimeError(f"{where}: a timedelta needs libconfigforge 2.0 (cf_unit)")

        def whole(v: datetime.timedelta) -> int:
            if v % _MS:
                raise ValueError(f"{where}: {v!r} is not a whole number of milliseconds")
            return v // _MS

        f.kind, f.unit, f.to_text = int, True, whole
        f.to_python = lambda ms: ms * _MS
    elif tp in (datetime.datetime, datetime.date, datetime.time):
        f.kind, f.to_python, f.to_text = str, _iso(tp), lambda v: v.isoformat()
    elif isinstance(tp, type) and issubclass(tp, pathlib.PurePath):
        f.kind, f.to_python, f.to_text = str, tp, str
    elif tp in (bool, int, float, str):
        f.kind = tp
    else:
        raise TypeError(
            f"{where}: a setting is bool, int, float, str, a Literal of texts, an Enum, "
            f"a Path, a timedelta, a datetime, a date, a time, a list of one of them or a dataclass, not {tp!r}")


def _hints(cls: type[Any]) -> dict[str, Any]:
    if _ANNOTATED is None:
        return typing.get_type_hints(cls)
    return typing.get_type_hints(cls, include_extras=True)


def _name(extra: Any) -> str:
    return (extra if isinstance(extra, type) else type(extra)).__name__


def _field(cls: type[Any], f: dataclasses.Field[Any], tp: Any, prefix: str) -> _Field:
    where = f"{cls.__name__}.{f.name}"
    spec = f.metadata.get(_META)
    if spec and (".*." in prefix or "<" in prefix):
        raise TypeError(f"{where}: setting() names a whole key, and a table in a list "
                        "or a map has none")
    out = _Field(f.name, spec.key if spec else prefix + f.name)
    extras: list[Any] = []

    while True:  # Annotated and "or None", in either order
        if _ANNOTATED is not None and typing.get_origin(tp) is _ANNOTATED:
            tp, *more = typing.get_args(tp)
            extras += more
        elif typing.get_origin(tp) in _UNIONS:
            rest = [a for a in typing.get_args(tp) if a is not type(None)]
            if len(rest) != 1:
                raise TypeError(f"{where}: a setting has one type, or None beside it, not {tp!r}")
            tp, out.optional = rest[0], True
        else:
            break

    if dataclasses.is_dataclass(tp):
        if out.optional:
            raise TypeError(f"{where}: a section is there or its fields are optional, "
                            "it cannot be None itself")
        out.section = typing.cast("type[Any]", tp)
        out.doc = spec.doc if spec else None
        for e in extras:
            if isinstance(e, Doc):
                out.doc = e.text
            if e in (Secret, Unique, FileRelative, Hidden, Counted, Command, Argument) or isinstance(
                    e, (Secret, Unique, FileRelative, Hidden, Counted, Command, Argument, Alias,
                        Check, Range, Format, Step)):
                raise TypeError(f"{where}: a section has no {_name(e)}; its fields have")
        if spec and (spec.flags or spec.range is not None):
            raise TypeError(f"{where}: a section has no flags and no range; its fields have")
        return out

    if typing.get_origin(tp) in (dict, collections.abc.Mapping) or tp is dict:
        out.is_map = True
        args = typing.get_args(tp)
        if len(args) != 2 or args[0] is not str:
            raise TypeError(f"{where}: a map is from str and names the type of its values, "
                            "dict[str, int]")
        tp = args[1]
        if (f.default_factory() if f.default_factory is not dataclasses.MISSING
                else f.default is not dataclasses.MISSING and f.default):
            raise TypeError(f"{where}: the default of a map is empty")
        if dataclasses.is_dataclass(tp):
            if extras or (spec and (spec.flags or spec.range is not None or spec.doc)):
                raise TypeError(f"{where}: a map of a dataclass has nothing beside it; "
                                "the dataclass's fields have")
            out.section = typing.cast("type[Any]", tp)
            return out
        if _ANNOTATED is not None and typing.get_origin(tp) is _ANNOTATED:
            tp, *more = typing.get_args(tp)
            extras += more
    elif typing.get_origin(tp) in (list, collections.abc.Sequence) or tp is list:
        out.is_list = True
        args = typing.get_args(tp)
        if len(args) != 1:
            raise TypeError(f"{where}: a list names the type of its elements, list[str]")
        tp = args[0]
        if dataclasses.is_dataclass(tp):  # a list of tables (D-270)
            if not n.HAVE_CHECK:  # of the same version
                raise RuntimeError(f"{where}: a list of a dataclass needs libconfigforge 2.6")
            out.section = typing.cast("type[Any]", tp)
            if f.default_factory is not dataclasses.MISSING:
                if f.default_factory():
                    raise TypeError(f"{where}: the default of a list of a dataclass is empty")
            elif not out.optional:
                out.flags |= flag.REQUIRED
            if spec:
                out.flags |= spec.flags
                out.doc = spec.doc
                if spec.range is not None:
                    out.min, out.max = spec.range
            for e in extras:
                if isinstance(e, Doc):
                    out.doc = e.text
                elif isinstance(e, Range):
                    out.min, out.max = e.min, e.max
                elif e in (Secret, Unique, FileRelative, Hidden, Counted, Command, Argument) or isinstance(
                        e, (Secret, Unique, FileRelative, Hidden, Counted, Command, Argument,
                            Alias, Check, Format, Step)):
                    raise TypeError(f"{where}: a list of a dataclass has no {_name(e)}; "
                                    "the dataclass's fields have")
            if out.optional:
                out.flags |= flag.NULLABLE
            if out.flags & flag.SENSITIVE:
                raise TypeError(f"{where}: a list of a dataclass is not sensitive; "
                                "the dataclass's fields are")
            return out
        if _ANNOTATED is not None and typing.get_origin(tp) is _ANNOTATED:
            tp, *more = typing.get_args(tp)
            extras += more
    _element(where, tp, out)

    if out.is_map:
        pass  # no name is known that lacks a value
    elif f.default is not dataclasses.MISSING:
        out.has_default, out.default = True, f.default
    elif f.default_factory is not dataclasses.MISSING:
        out.has_default, out.default = True, f.default_factory()
    elif not out.optional:
        out.flags |= flag.REQUIRED
    if out.optional and not out.is_map:
        out.flags |= flag.NULLABLE

    if spec:
        out.flags |= spec.flags
        out.doc = spec.doc
        if spec.range is not None:
            out.min, out.max = spec.range
    for e in extras:
        if isinstance(e, Range):
            out.min, out.max = e.min, e.max
        elif isinstance(e, Doc):
            out.doc = e.text
        elif isinstance(e, Format):
            if out.kind is not str:
                raise TypeError(f"{where}: a Format is for a text")
            if e.name not in n.TEXT_FORMATS[1:]:
                raise TypeError(f"{where}: no format is called {e.name!r}")
            out.format = e.name
        elif isinstance(e, Step):
            if out.kind is not int or out.unit:
                raise TypeError(f"{where}: a Step is for an int")
            if e.by < 1:
                raise TypeError(f"{where}: a Step is 1 or more")
            out.step = e.by
        elif e is Unique or isinstance(e, Unique):
            if not out.is_list:
                raise TypeError(f"{where}: Unique is for a list")
            out.flags |= flag.UNIQUE
        elif e is FileRelative or isinstance(e, FileRelative):
            if out.kind is not str:
                raise TypeError(f"{where}: FileRelative is for a text")
            out.flags |= flag.FILE_RELATIVE
        elif e is Counted or isinstance(e, Counted):
            if out.kind is not int or out.is_list or out.unit:
                raise TypeError(f"{where}: Counted is for an int")
            out.flags |= flag.COUNTED
        elif e is Command or isinstance(e, Command):
            if not out.allowed or out.is_list:
                raise TypeError(f"{where}: Command is for one of some texts")
            out.flags |= flag.COMMAND
        elif e is Argument or isinstance(e, Argument):
            out.argument = True
        elif e is Hidden or isinstance(e, Hidden):
            out.flags |= flag.HIDDEN
        elif isinstance(e, Alias):
            out.aliases.append(e.name)
        elif isinstance(e, Check):
            out.checks.append(e.fn)
        elif e is Secret or isinstance(e, Secret):
            if out.kind is not str or out.to_python:
                raise TypeError(f"{where}: a Secret is a str")
            out.flags |= flag.SENSITIVE
            out.to_python = _SecretText
    if (out.min is not None or out.max is not None) and out.kind not in (int, float):
        raise TypeError(f"{where}: a Range is for a number or a timedelta")
    return out


def _fields(cls: type[Any], prefix: str) -> Iterator[_Field]:
    if not (isinstance(cls, type) and dataclasses.is_dataclass(cls)):
        raise TypeError(f"{cls!r} is not a dataclass")
    hints = _hints(cls)
    for f in dataclasses.fields(cls):
        if f.init:
            yield _field(cls, f, hints[f.name], prefix)


def _under(section: type[Any], prefix: str, table: str) -> bool:
    """Whether a key of the section is in the table: setting() may have put it elsewhere."""
    for f in _fields(section, prefix):
        if f.section is None:
            if f.key.startswith(table + "."):
                return True
        elif _under(f.section, f.key + (".*." if f.is_list else ".<name>." if f.is_map else "."),
                    table):
            return True
    return False


def _describe(builder: Builder, section: type[Any], prefix: str, table: str,
              doc: str | None) -> None:
    """The table's text: what is said of the field, or its class's own docstring."""
    # Its own and not a base's; asked of the class, since Python 3.15's dataclass()
    # leaves something there that writes the text when it is asked for.
    said = section.__doc__ if "__doc__" in section.__dict__ else None
    if said and said.startswith(section.__name__ + "("):  # the one dataclass() makes
        said = None
    text = doc or inspect.cleandoc(said or "")
    if text and n.HAVE_DESCRIBE and _under(section, prefix, table):
        builder.describe(table, text)


def _define(builder: Builder, cls: type[Any], prefix: str,
            within: tuple[type[Any], ...] = ()) -> None:
    if cls in within:
        raise TypeError(f"{prefix.rstrip('.*')}: a {cls.__name__} inside itself")
    within = (*within, cls)
    for f in _fields(cls, prefix):
        if f.section is not None and f.is_list:
            if f.flags or f.doc or f.min is not None or f.max is not None:
                builder._define_scalar(f.key + ".count", int, None, f.flags, f.min or 0, f.max,
                                       None, f.doc, None, None)
            _define(builder, f.section, f.key + ".*.", within)
            _describe(builder, f.section, f.key + ".*.", f.key + ".*", None)
            continue
        if f.section is not None:
            inside = f.key + (".<name>." if f.is_map else ".")
            _define(builder, f.section, inside, within)
            _describe(builder, f.section, inside, f.key, f.doc)
            continue
        assert f.kind is not None
        text = f.to_text or (lambda v: v)
        lo = None if f.min is None else text(f.min)
        hi = None if f.max is None else text(f.max)
        unit = n.lib.cf_unit_duration_get() if f.unit else None
        check = f.refusal if f.checks else None
        if f.is_list:
            default = [text(v) for v in f.default] if f.default is not None else None
            if (lo is None) != (hi is None):
                raise TypeError(f"{cls.__name__}.{f.name}: a list's Range has both ends")
            builder.define_list(f.key, f.kind, default, flags=f.flags, min=lo or 0,
                                max=hi or 0, allowed=f.allowed, doc=f.doc, _unit=unit,
                                _ranged=lo is not None, _check=check, _format=f.format,
                                _step=f.step)
        else:
            default = text(f.default) if f.default is not None else None
            builder._define_scalar(f.key + (".<name>" if f.is_map else ""), f.kind, default,
                                   f.flags, lo, hi, f.allowed, f.doc, unit, check, f.format,
                                   f.step)
        for name in f.aliases:
            builder.alias(f.key, name)
        if f.argument:
            builder.argument(f.key)


def define(builder: Builder, cls: type[Any], *, under: str = "") -> Builder:
    """Every field of ``cls``, nested sections included, defined in
    ``builder``; with ``under="cache.a"`` every key is under that one, as
    for a second instance of the class."""
    _define(builder, cls, under + "." if under else "")
    return builder


def _back(cfg: Config, f: _Field, key: str, value: Any) -> Any:
    """``value`` as the field's type; a duration that a timedelta does not hold
    and a text that is no date are the setting's error, as every other value that
    does not fit."""
    if f.to_python is None:
        return value
    try:
        return f.to_python(value)
    except (OverflowError, ValueError) as e:
        place = cfg.where(key)
        message = (f"{key}: the duration is too long for a timedelta"
                   if isinstance(e, OverflowError) else f"{key}: {e}")
        raise Error(_CONVERT, "convert", key, place,
                    f"{place}: {message}" if place else message) from None


def _read(cfg: Config, cls: type[Any], prefix: str) -> Any:
    values: dict[str, Any] = {}
    for f in _fields(cls, prefix):
        if f.section is not None and f.is_list:
            count = cfg.get(f.key + ".count", type=int)
            if count is not None or not f.optional:
                values[f.name] = [_read(cfg, f.section, f"{f.key}.{i}.")
                                  for i in range(count or 0)]
            else:
                values[f.name] = None
        elif f.is_map:
            section, kind = f.section, f.kind
            found = {}
            for name in cfg.children(f.key):
                at = f"{f.key}.{name}"
                found[name] = (_read(cfg, section, at + ".") if section is not None
                               else _back(cfg, f, at, cfg.get(at, type=kind)))
            values[f.name] = found if found or not f.optional else None
        elif f.section is not None:
            values[f.name] = _read(cfg, f.section, f.key + ".")
        elif f.is_list:
            count = cfg.get(f.key + ".count", type=int)
            if count is not None:
                values[f.name] = [_back(cfg, f, f"{f.key}.{i}", cfg[f"{f.key}.{i}"])
                                  for i in range(count)]
            elif f.has_default or f.optional:
                values[f.name] = f.default
        else:
            v = cfg.get(f.key, type=f.kind)
            if v is not None:
                values[f.name] = _back(cfg, f, f.key, v)
            elif f.has_default or f.optional:
                values[f.name] = f.default
    return cls(**values)


def read(cfg: Config, cls: type[T], *, under: str = "") -> T:
    """An instance of ``cls`` filled from ``cfg``; an unset field has its
    default. ``under`` is as ``define`` had it."""
    return typing.cast(T, _read(cfg, cls, under + "." if under else ""))


def _flat(obj: Any, prefix: str) -> Iterator[tuple[str, Any]]:
    for f in _fields(type(obj), prefix):
        v = getattr(obj, f.name)
        if f.is_list:
            if v is None:
                yield f.key, None
                continue
            for i, x in enumerate(v):
                if f.section is not None:
                    yield from _flat(x, f"{f.key}.{i}.")
                else:
                    yield f"{f.key}.{i}", _out(f, f"{f.key}.{i}", x)
            yield f.key + ".count", len(v)
        elif f.is_map:
            yield f.key, None  # the names that are no more
            for name, x in (v or {}).items():
                if not name or "." in name:
                    raise ValueError(f"{f.key}: {name!r} is no part of a key")
                if f.section is not None:
                    yield from _flat(x, f"{f.key}.{name}.")
                else:
                    yield f"{f.key}.{name}", _out(f, f"{f.key}.{name}", x)
        elif f.section is not None:
            yield from _flat(v, f.key + ".")
        else:
            yield f.key, None if v is None else _out(f, f.key, v)


def _out(f: _Field, key: str, value: Any) -> Any:
    """``value`` as the contract holds it."""
    if value is None:
        raise ValueError(f"{key}: None in a list or a map is no value")
    v = f.to_text(value) if f.to_text else value
    if f.kind is str:
        return str.__str__(v) if isinstance(v, str) else v  # a Secret shows its text
    if f.kind is float and isinstance(v, int) and not isinstance(v, bool):
        v = float(v)
    if f.kind is not None and type(v) is not f.kind:
        raise TypeError(f"{key}: {type(v).__name__} where a {f.kind.__name__} belongs")
    return v


def flat(obj: Any, under: str) -> list[tuple[str, Any]]:
    """Every key of the dataclass and its value, None for one that is not there."""
    return list(_flat(obj, under + "." if under else ""))


def load(cls: type[T], *, app: str | None = None, builder: Builder | None = None,
         argv: collections.abc.Sequence[str] | None = None) -> T:
    """An instance of the dataclass ``cls`` from the program's command line,
    its environment (``APP_SERVER__PORT``) and the defaults its fields have.

    ``app`` is the program's name, by default the script's. ``builder`` is a
    builder of the program's own, with its files and its policy for unknown
    keys, in place of those two sources; without one, a key ``cls`` does not
    have is refused. Raises :class:`Error`, whose ``str()`` is for the person
    who runs the program; ``explain`` needs the ``Config`` that
    ``define(builder, cls).create()`` and ``read()`` leave in hand."""
    if builder is None:
        name = app or pathlib.PurePath(sys.argv[0] or "app").stem
        builder = Builder.app(name, argv).unknown(UNKNOWN_REJECT)
    elif app is not None or argv is not None:
        raise TypeError("load() takes a builder, or an app and its argv, not both")
    with define(builder, cls).create() as cfg:
        return read(cfg, cls)
