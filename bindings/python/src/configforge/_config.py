"""Builder, Config and Error: the configuration itself."""

from __future__ import annotations

import collections.abc
import ctypes
import logging
import os
import sys
from typing import Any, Callable, Iterator, Mapping, Sequence, Union

from . import _native as n

Scalar = Union[bool, int, float, str]


class Error(Exception):
    """What went wrong, with the key and the source: the C library's one
    error. ``str(error)`` is the message a person reads."""

    def __init__(self, code: int, name: str, key: str, source: str, message: str,
                 *, reason: str = "", line: int = 0, column: int = 0):
        super().__init__(message)
        self.code = code
        self.name = name
        self.key = key
        self.source = source
        self.message = message
        self.reason = reason
        self.line = line
        self.column = column

    @classmethod
    def _from(cls, e: n.cf_error) -> Error:
        name_of = getattr(n.lib, "cf_reason_name", None)
        return cls(
            e.code,
            n.decode(n.lib.cf_code_name(e.code)),
            n.error_text(e.key),
            n.error_text(e.source),
            n.error_text(e.message),
            reason=n.decode(name_of(e.reason)) if e.reason and name_of else "",
            line=e.where_line,
            column=e.where_col,
        )


class rank:
    """Source ranks: lower wins."""

    OVERRIDE = -10
    CLI = 0
    ENV = 10
    USER_FILE = 20
    SYS_FILE = 30
    DEFAULT = 40


class flag:
    """Definition flags."""

    REQUIRED = 1 << 0
    SENSITIVE = 1 << 1
    DEPRECATED = 1 << 2
    TRANSIENT = 1 << 3
    RESTART = 1 << 4
    UNIQUE = 1 << 5
    FILE_RELATIVE = 1 << 6
    """A relative path in a file is relative to that file."""
    COUNTED = 1 << 7
    """Each time an int's option stands on the command line adds one: -vvv is 3."""
    COMMAND = 1 << 8
    """A text with allowed values: the program's command, the first argument without a
    dash. The table of its name has its keys."""
    HIDDEN = 1 << 9
    NULLABLE = 1 << 10
    NOT_SECRET = 1 << 11
    """Not in the usage, a sample or a shell's completion; read like any other key."""


OPTIONAL = 1 << 16
"""A file or directory that may be absent."""

TRUSTED_DIR = 1 << 17
"""A drop-in directory held to the check a secrets directory is (D-83)."""

STREAM = 1 << 19
"""A file read a window at a time and not whole, for a large one (D-174)."""

ANY_WRITER = 1 << 18
"""A secrets or credentials directory others may write to, read all the same (D-83)."""

FOLD_NAMES = 1 << 20
"""A file or drop-in directory whose names are made into keys: `Label` is label and
`creation date` creation_date; two that are one key are refused (D-271)."""

COMPRESSED_NONE = 1 << 28
"""A file or drop-in directory that refuses compressed bytes (D-200)."""

COMPRESSED_GZIP = 2 << 28
"""One whose bytes are gzip, whatever it is called (D-200)."""

COMPRESSED_ZSTD = 3 << 28
"""One whose bytes are zstd, whatever it is called (D-200)."""

UNKNOWN_IGNORE, UNKNOWN_WARN, UNKNOWN_REJECT = 0, 1, 2


class _Keep:
    """What the C side borrows - strings, pair arrays, argv - kept alive
    with every configuration that may point into it."""

    __slots__ = ("items", "raised")

    def __init__(self) -> None:
        self.items: list[Any] = []
        # What a check raised that is no Exception: Ctrl-C, sys.exit().
        self.raised: list[BaseException] = []

    def s(self, v: str | None) -> bytes | None:
        b = n.encode(v)
        if b is not None:
            self.items.append(b)
        return b

    def b(self, data: bytes) -> bytes:
        self.items.append(data)
        return data

    def argv(self, items: Sequence[str]):
        arr = (ctypes.c_char_p * (len(items) + 1))(*[self.s(i) for i in items], None)
        self.items.append(arr)
        return arr

    def pairs(self, items: Mapping[str, Any]):
        arr = (n.cf_pair * max(len(items), 1))()
        for i, (k, v) in enumerate(items.items()):
            arr[i].key = self.s(k)
            arr[i].value = self.s(_text_of(v))
        self.items.append(arr)
        return arr, len(items)


def _raise_on(keep: Any) -> None:
    """A KeyboardInterrupt or SystemExit out of a check, which could not pass
    the C frames, goes on from here. ``keep`` is a _Keep, or some of them."""
    if isinstance(keep, _Keep):
        if keep.raised:
            exc = keep.raised[0]
            keep.raised.clear()
            raise exc
        return
    for k in keep:
        _raise_on(k)


def _text_of(v: Any) -> str:
    """A Python value as the text a source holds: the contract types it."""
    if isinstance(v, bool):
        return "true" if v else "false"
    return str(v)


def _as_text(key: str, v: Any) -> str | None:
    """A default or a bound for define: None stays None, a scalar its text."""
    if v is None:
        return None
    if not isinstance(v, (bool, int, float, str)):
        raise TypeError(f"define({key!r}): {v!r} is not a bool, int, float or str")
    return _text_of(v)


def log_sink(logger: logging.Logger | None = None):
    """A cf_log function that hands each event to ``logger`` (by default
    the ``configforge`` logger): its level is the event's - the library's
    levels are Python's numbers - and the event's name, key, source and
    code travel as the record's ``cf_event``, ``cf_key``, ``cf_source``
    and ``cf_code`` attributes; a reload's fingerprints, before and after,
    as ``cf_previous`` and ``cf_fingerprint``, where the library has them."""
    target = logger or logging.getLogger("configforge")

    def emit(_user, ev):
        e = ev.contents
        try:
            extra = {"cf_event": n.decode(e.event), "cf_key": n.decode(e.key) or None,
                     "cf_source": n.decode(e.source) or None, "cf_code": e.code}
            # Past 1.0's members only where the library's struct reaches.
            if e.size >= ctypes.sizeof(n.cf_log_event) and e.fingerprint:
                extra["cf_previous"] = n.fingerprint_text(e.previous)
                extra["cf_fingerprint"] = n.fingerprint_text(e.fingerprint)
            target.log(e.level, "%s: %s", n.decode(e.event), n.decode(e.message),
                       extra=extra)
        except Exception:  # noqa: BLE001,S110 - never across the C frame
            pass

    return n.LOG_FN(emit)


class Builder:
    """A configuration being assembled. Each call adds a source or a
    definition and returns the builder; :meth:`create` resolves it all,
    once, and is where every error is raised."""

    def __init__(self, _raw: int | None = None, _keep: _Keep | None = None):
        self._keep = _keep or _Keep()
        self._b = _raw if _raw is not None else n.lib.cf_build(None)

    @classmethod
    def app(cls, name: str, argv: Sequence[str] | None = None) -> Builder:
        """The usual sources for a program: its command line, the
        environment (``NAME_`` prefix) and the defaults."""
        keep = _Keep()
        args = list(sys.argv if argv is None else argv)
        raw = n.lib.cf_app_builder(keep.s(name), len(args), keep.argv(args))
        return cls(raw, keep)

    def _live(self) -> int:
        if not self._b:
            raise RuntimeError("this builder was already consumed")
        return self._b

    def cli(self, name: str, rank: int, argv: Sequence[str]) -> Builder:
        args = list(argv)
        n.lib.cf_builder_cli(self._live(), self._keep.s(name), rank, len(args),
                             self._keep.argv(args))
        return self

    def response_files(self) -> Builder:
        """Expand ``@file`` arguments on the command line of a builder made
        by :meth:`app` (off by default: an argument that starts with ``@``
        is an ordinary argument, so an untrusted one cannot inject options
        or tell which files exist). A file that cannot be read is an error
        from :meth:`create`."""
        if not n.HAVE_RESPONSE_FILES:
            raise RuntimeError(
                "configforge: the loaded library has no response-file switch (1.4.1); "
                "rebuild the library from sources containing this API"
            )
        n.lib.cf_builder_response_files(self._live())
        return self

    def env(self, name: str, rank: int, prefix: str,
            environ: Mapping[str, str] | None = None) -> Builder:
        """Variables with ``prefix``: the process's own, or ``environ``."""
        env = os.environ if environ is None else environ
        items = [f"{k}={v}" for k, v in env.items()]
        n.lib.cf_builder_env(self._live(), self._keep.s(name), rank, self._keep.s(prefix),
                             self._keep.argv(items))
        return self

    def overrides(self, name: str, path: str, rank: int = rank.USER_FILE) -> Builder:
        """A file that the program writes too, through :func:`edit` (2.9): the file
        may be missing until the first write. It is the program's own: a write keeps
        its values and not its comments."""
        if n.lib.cf_builder_overrides(self._live(), n.text(name), rank, n.text(path)):
            n.lib.cf_builder_writable(self._live(), n.text(name))
        return self

    def app_files(self, name: str, format: str) -> Builder:
        """A program's files from where its platform keeps them, ``config.toml`` of
        the system and of the user, and a profile's; one that is not there is no
        error."""
        n.lib.cf_builder_app_files(self._live(), n.text(name), n.text(format))
        return self

    def search_up(self, name: str, files: Sequence[str], *, rank: int = rank.USER_FILE,
                  start: str | None = None, roots: Sequence[str] | None = None,
                  flags: int = 0) -> Builder:
        """A file looked for from the directory ``start`` (None: the current one) up
        to the root of its project (2.9): the nearest directory with one of ``files``
        gives it. The root has one of ``roots`` (None: ``.git``); nothing above it is
        read, and without one only ``start`` itself is."""
        n.needs("search_up", "cf_builder_search_up")
        n.lib.cf_builder_search_up(
            self._live(), self._keep.s(name), rank, self._keep.s(start),
            self._keep.argv(files), None if roots is None else self._keep.argv(roots), flags)
        return self

    def file_by(self, key: str, pattern: str, rank: int = rank.USER_FILE, *,
                under: str | None = None, format: str | None = None, flags: int = 0,
                name: str | None = None) -> Builder:
        """The file that the value of ``key`` chooses (2.9): the value goes in the
        place of the ``*`` in ``pattern``, ``"conf/db-*.toml"``. It is a name of
        letters, digits, ``_`` and ``-``; with none, no file is read. ``under`` as in
        `file`."""
        n.needs("file_by", "cf_builder_file_by")
        o = n.cf_file_source_options()
        n.lib.cf_file_source_options_init_sized(ctypes.byref(o), ctypes.sizeof(o))
        o.format, o.flags, o.under = self._keep.s(format), flags, self._keep.s(under)
        n.lib.cf_builder_file_by(self._live(), self._keep.s(name), rank,
                                 self._keep.s(key), self._keep.s(pattern),
                                 ctypes.byref(o))
        return self

    def profiles(self, active: str | None = None, table: str | None = None) -> Builder:
        """In every file added after this, ``[profile.production]`` is over the keys
        beside it when that is the profile (2.9). ``active`` is its name, ``""`` for
        none; None finds it in the command line and the environment, as `app_files`
        does. ``table`` is what the table is called, None for ``profile``."""
        n.needs("profiles", "cf_builder_profiles")
        n.lib.cf_builder_profiles(self._live(), self._keep.s(table), self._keep.s(active))
        return self

    def decoder(self, name: str, decode: Callable[[str], str | bytes], *,
                secret: bool = True) -> Builder:
        """``${name::text}`` in a value is what ``decode`` makes of the text (2.9):
        a file that anybody may read then has one secret in it, and the key to it is
        the program's. The key of such a value must be sensitive, unless ``secret``
        is False. One that raises refuses the text; the message has the exception's
        type and not what it says, which may have the text in it."""
        n.needs("decoder", "cf_builder_decoder")
        raised = self._keep.raised

        def call(text: Any, size: int, out: Any, cap: int, need: Any, _user: Any,
                 why: Any, whycap: int) -> int:
            try:
                made = decode(ctypes.string_at(text, size).decode("utf-8", "replace"))
                data = made.encode("utf-8") if isinstance(made, str) else bytes(made)
            except BaseException as exc:  # noqa: BLE001 - never across the C frame
                if not isinstance(exc, Exception):
                    raised.append(exc)
                said = f"its decoder raised {type(exc).__name__}"
                text = said.encode("ascii", "replace")[:whycap - 1]
                ctypes.memmove(why, text + b"\0", len(text) + 1)
                return 0
            need[0] = len(data)
            if len(data) <= cap:
                ctypes.memmove(out, data, len(data))
            return 1

        fn = n.DECODE_FN(call)
        self._keep.items.append(fn)  # the C side keeps the pointer
        n.lib.cf_builder_decoder(self._live(), self._keep.s(name), fn, None,
                                 0 if secret else 1)
        return self

    def file(self, name: str, rank: int, path: str, format: str | None = None,
             flags: int = 0, encoding: str | None = None, *, part: str | None = None,
             under: str | None = None) -> Builder:
        """A file. ``part`` is the one table of it that is read, as if it were
        the file (``"tool.myapp"`` of a pyproject.toml; a file without it has no
        keys), and ``under`` the key that all its keys are under. ``encoding`` names the encoding it is written in when that
        is not UTF-8 (``"windows-1254"``, ``"latin5"``, ``"utf-16le"``...; a
        UTF-16 file with its byte-order mark needs none), and it is recoded
        to UTF-8 as it is read (D-108)."""
        if encoding is not None:
            if not n.HAVE_ENCODING:
                raise RuntimeError("encoding needs libconfigforge 1.8 (cf_encoding_by_name)")
            found = ctypes.c_uint()
            if not n.lib.cf_encoding_by_name(encoding.encode(), ctypes.byref(found)):
                raise ValueError(f"{encoding!r} is not an encoding this library reads")
            flags |= found.value
        if part is not None or under is not None:
            o = n.cf_file_source_options()
            if n.HAVE_FILE_SIZED:
                n.lib.cf_file_source_options_init_sized(ctypes.byref(o), ctypes.sizeof(o))
            if o.size < ctypes.sizeof(o):
                raise RuntimeError("part and under need libconfigforge 2.9")
            o.format, o.flags = self._keep.s(format), flags
            o.part, o.under = self._keep.s(part), self._keep.s(under)
            n.lib.cf_builder_file_with(self._live(), self._keep.s(name), rank,
                                       self._keep.s(path), ctypes.byref(o))
            return self
        n.lib.cf_builder_file(self._live(), self._keep.s(name), rank, self._keep.s(path),
                              self._keep.s(format), flags)
        return self

    def read(self, path: str, format: str | None = None) -> Builder:
        """Add a required user file, detecting its format if omitted."""
        return self.file(path, rank.USER_FILE, path, format)

    def dir(self, name: str, rank: int, path: str, format: str | None = None,
            flags: int = 0) -> Builder:
        """A drop-in directory, conf.d style."""
        n.lib.cf_builder_dir(self._live(), self._keep.s(name), rank, self._keep.s(path),
                             self._keep.s(format), flags)
        return self

    def dotenv(self, name: str, rank: int, path: str, prefix: str | None = None,
               flags: int = 0) -> Builder:
        n.lib.cf_builder_dotenv(self._live(), self._keep.s(name), rank, self._keep.s(path),
                                self._keep.s(prefix), flags)
        return self

    def secrets(self, name: str, rank: int, path: str, prefix: str | None = None,
                flags: int = 0) -> Builder:
        """A directory of secrets, one file a key."""
        n.lib.cf_builder_secrets(self._live(), self._keep.s(name), rank, self._keep.s(path),
                                 self._keep.s(prefix), flags)
        return self

    def credentials(self, name: str | None, rank: int, prefix: str | None = None,
                    flags: int = 0) -> Builder:
        """systemd's credentials: the directory ``$CREDENTIALS_DIRECTORY``
        names, one file a key, read as :meth:`secrets` reads one. Every
        value's place in :meth:`Config.explain` is ``systemd credential
        <id> (<file>)``. Unset, it is an error that names the variable from
        :meth:`create`, and nothing with ``OPTIONAL``. ``name`` None is
        ``credentials``."""
        if not n.HAVE_CREDENTIALS:
            raise RuntimeError(
                "configforge: the loaded library has no credentials source (1.4.1); "
                "rebuild the library from sources containing this API"
            )
        n.lib.cf_builder_credentials(self._live(), self._keep.s(name), rank,
                                     self._keep.s(prefix), flags)
        return self

    def preferences(self, name: str | None, rank: int, domain: str,
                    flags: int = 0) -> Builder:
        """macOS's user defaults for a domain, what ``defaults read
        <domain>`` shows: the current user's, on any host. ``Server/Port``
        is ``server.port``, and each value's place in :meth:`Config.explain`
        is ``defaults <domain> <path>``. Off macOS, or in a library built
        without ``CF_WITH_PREFERENCES`` (the default), :meth:`create` fails
        naming macOS's user defaults, ``OPTIONAL`` or not. ``name`` None is
        the domain."""
        if not n.HAVE_PREFERENCES:
            raise RuntimeError(
                "configforge: the loaded library has no user defaults source; "
                "rebuild the library from sources containing this API"
            )
        n.lib.cf_builder_preferences(self._live(), self._keep.s(name), rank,
                                     self._keep.s(domain), flags)
        return self

    def memory(self, name: str, rank: int, values: Mapping[str, Any]) -> Builder:
        """Values given by the program, as text the contract types."""
        arr, count = self._keep.pairs(values)
        n.lib.cf_builder_memory(self._live(), self._keep.s(name), rank, arr, count)
        return self

    def define_bool(self, key: str, default: bool = False, flags: int = 0) -> Builder:
        n.lib.cf_builder_bool(self._live(), self._keep.s(key), int(default), flags)
        return self

    def define_int(self, key: str, default: int = 0, min: int = 0, max: int = 0,
                   flags: int = 0) -> Builder:
        """An integer; ``min == max`` means no range."""
        n.lib.cf_builder_int(self._live(), self._keep.s(key), default, min, max, flags)
        return self

    def define_text(self, key: str, default: str | None = None,
                    flags: int = 0) -> Builder:
        n.lib.cf_builder_text(self._live(), self._keep.s(key), self._keep.s(default), flags)
        return self

    def define_real(self, key: str, default: float = 0.0, min: float = 0.0,
                    max: float = 0.0, flags: int = 0) -> Builder:
        if not n.HAVE_REAL:
            raise RuntimeError("this libconfigforge was built without reals")
        n.lib.cf_builder_real(self._live(), self._keep.s(key), default, min, max, flags)
        return self

    def define(self, key: str, default: Scalar | None = None,
               type: type | None = None, *, min: Scalar | None = None,
               max: Scalar | None = None, flags: int = 0) -> Builder:
        """One spelling for every scalar type (D-74), through the library's
        one call for it (cf_builder_key): ``type`` names the type, or the
        default decides - ``define("port", 8080)`` is an int. The library
        checks the rest, and ``create`` raises what it refuses: a default
        or a bound not of the type, half a range, a key with neither a
        type nor a default."""
        if not n.HAVE_KEY:
            raise RuntimeError("define needs libconfigforge 1.3 (cf_builder_key)")
        if type is None and default is not None:
            # bool before int, which a bool also is
            type = next((t for t in (bool, int, float, str) if isinstance(default, t)), None)
        kinds = {None: n.TYPE_NULL, bool: n.TYPE_BOOL, int: n.TYPE_INT,
                 float: n.TYPE_REAL, str: n.TYPE_TEXT}
        if type not in kinds:
            raise TypeError(f"define({key!r}): the type must be bool, int, float or str")
        n.lib.cf_builder_key(self._live(), self._keep.s(key), kinds[type],
                             self._keep.s(_as_text(key, default)),
                             self._keep.s(_as_text(key, min)),
                             self._keep.s(_as_text(key, max)), flags)
        return self

    def define_list(self, key: str, element_type: type,
                    default: Sequence[Scalar] | None = None, *,
                    append: bool = False, separator: str = ",", flags: int = 0,
                    min: float = 0, max: float = 0,
                    allowed: Sequence[str] | None = None,
                    aliases: Sequence[str] | None = None,
                    policy: Sequence[str] | None = None,
                    doc: str | None = None, _unit: int | None = None,
                    _ranged: bool = False,
                    _check: Callable[[Any], str | None] | None = None,
                    _format: str | None = None, _step: int | None = None) -> Builder:
        """Declare a scalar list; defaults are copied, and ``[]`` is an
        empty default. ``append`` combines lower-precedence lists.
        ``separator=""`` disables environment splitting. Numeric bounds
        apply to elements; equal bounds mean no range, as in define_int.
        Read ``key.count`` and ``key.0`` etc. with the existing getters."""
        raw = self._live()
        if not n.HAVE_LIST:
            raise RuntimeError("this libconfigforge does not support list contracts")
        kinds = {bool: n.TYPE_BOOL, int: n.TYPE_INT, float: n.TYPE_REAL, str: n.TYPE_TEXT}
        if element_type not in kinds:
            raise TypeError("a list element type must be bool, int, float or str")
        if element_type is float and not n.HAVE_REAL:
            raise RuntimeError("this libconfigforge was built without reals")
        if not isinstance(separator, str) or len(separator) > 1:
            raise ValueError("a separator must be one ASCII character, or empty")
        encoded_separator = separator.encode("ascii") if separator else b"\0"
        if isinstance(default, (str, bytes)):
            raise TypeError("list defaults must be a sequence of elements, not text")
        d = n.cf_def()
        n.lib.cf_def_init_sized(ctypes.byref(d), ctypes.sizeof(d),
                                kinds[element_type], self._keep.s(key))
        d.flags = n.fit(flags, ctypes.c_uint)
        d.list_mode = n.LIST_APPEND if append else n.LIST_REPLACE
        d.list_separator = encoded_separator
        d.description = self._keep.s(doc)
        d.unit = _unit
        if _ranged or min != max:
            if element_type is int:
                if not isinstance(min, int) or not isinstance(max, int):
                    raise TypeError("integer list bounds must be integers")
                if not -(1 << 63) <= min < (1 << 63) or not -(1 << 63) <= max < (1 << 63):
                    raise OverflowError("integer list bounds must fit a signed 64-bit value")
                d.imin, d.imax = min, max
            elif element_type is float:
                d.rmin, d.rmax = min, max
            else:
                raise TypeError("numeric bounds apply only to int or float lists")
            d.has_range = 1
        if allowed is not None:
            d.allowed = self._keep.argv(allowed)
        if aliases is not None:
            d.aliases = self._keep.argv(aliases)
        if policy is not None:
            d.policy = self._keep.argv(policy)
        self._formatted(d, _format, _step)
        if _check is not None:
            self._checked(d, _check)
        if default is not None:
            values = (n.cf_value * len(default))()
            for i, value in enumerate(default):
                if type(value) is not element_type:
                    raise TypeError("each list default must match its element type")
                values[i].type = kinds[element_type]
                if isinstance(value, bool):
                    values[i].u.b = int(value)
                elif isinstance(value, int):
                    if not -(1 << 63) <= value < (1 << 63):
                        raise OverflowError("a list integer must fit a signed 64-bit value")
                    values[i].u.i = value
                elif isinstance(value, float):
                    values[i].u.r = value
                else:
                    text = value.encode("utf-8")
                    self._keep.items.append(text)
                    values[i].u.t.p = text
                    values[i].u.t.n = len(text)
            self._keep.items.append(values)
            d.has_default = 1
            d.list_defaults = values
            d.list_default_count = len(default)
        n.lib.cf_builder_define(raw, ctypes.byref(d))
        return self

    def _formatted(self, d: n.cf_def, name: str | None, step: int | None) -> None:
        """The format of a text, by its name, and the step of an int; None for none."""
        if name is None and step is None:
            return
        if not n.HAVE_ENV_NAME:  # of the same version
            raise RuntimeError("a Format and a Step need libconfigforge 2.8 (cf_def)")
        if name is not None:
            d.format = n.TEXT_FORMATS.index(name)
        if step is not None:
            d.step = n.fit(step, ctypes.c_int64)

    def _checked(self, d: n.cf_def, check: Callable[[Any], str | None]) -> None:
        """``check`` as the contract's own: what it says of a value, a bool,
        int, float or str, is why the value is refused, and None takes it."""
        if not n.HAVE_CHECK:
            raise RuntimeError("a Check needs libconfigforge 2.6 (cf_def.check)")

        raised = self._keep.raised

        def call(value: Any, _user: Any, why: Any, cap: int) -> int:
            v = value.contents
            try:
                said = check(bool(v.u.b) if v.type == n.TYPE_BOOL else v.u.i
                             if v.type == n.TYPE_INT else v.u.r if v.type == n.TYPE_REAL
                             else ctypes.string_at(v.u.t.p, v.u.t.n).decode("utf-8", "replace"))
            except BaseException as exc:  # noqa: BLE001 - never across the C frame
                raised.append(exc)
                said = f"its check was left by {type(exc).__name__}"
            if said is None:
                return 1
            text = said.encode("utf-8", "replace")[:cap - 1]
            text = text.decode("utf-8", "ignore").encode("utf-8")
            ctypes.memmove(why, text + b"\0", len(text) + 1)
            return 0

        fn = n.VALUE_CHECK_FN(call)
        self._keep.items.append(fn)  # the C side keeps the pointer
        d.check = ctypes.cast(fn, ctypes.c_void_p)

    def _define_scalar(self, key: str, kind: type, default: Scalar | None, flags: int,
                       lo: float | None, hi: float | None,
                       allowed: Sequence[str] | None, doc: str | None,
                       unit: int | None,
                       check: Callable[[Any], str | None] | None = None,
                       text_format: str | None = None, step: int | None = None) -> None:
        """One scalar with all a dataclass's field says of it."""
        kinds = {bool: n.TYPE_BOOL, int: n.TYPE_INT, float: n.TYPE_REAL, str: n.TYPE_TEXT}
        if kind is float and not n.HAVE_REAL:
            raise RuntimeError("this libconfigforge was built without reals")
        d = n.cf_def()
        n.lib.cf_def_init_sized(ctypes.byref(d), ctypes.sizeof(d), kinds[kind],
                                self._keep.s(key))
        d.flags = n.fit(flags, ctypes.c_uint)
        d.description = self._keep.s(doc)
        d.unit = unit
        if lo is not None or hi is not None:
            d.has_range = 1
            if kind is int:
                d.imin = n.fit(-(1 << 63) if lo is None else int(lo), ctypes.c_int64)
                d.imax = n.fit((1 << 63) - 1 if hi is None else int(hi), ctypes.c_int64)
            else:
                d.rmin = float("-inf") if lo is None else float(lo)
                d.rmax = float("inf") if hi is None else float(hi)
        if allowed is not None:
            d.allowed = self._keep.argv(allowed)
        self._formatted(d, text_format, step)
        if check is not None:
            self._checked(d, check)
        if default is not None:
            d.has_default = 1
            d.default_value.type = kinds[kind]
            if kind is bool:
                d.default_value.u.b = int(default)
            elif kind is int:
                d.default_value.u.i = n.fit(int(default), ctypes.c_int64)
            elif kind is float:
                d.default_value.u.r = float(default)
            else:
                text = self._keep.b(str(default).encode("utf-8"))
                d.default_value.u.t.p = text
                d.default_value.u.t.n = len(text)
        n.lib.cf_builder_define(self._live(), ctypes.byref(d))

    def schema(self, text: str, name: str = "<schema>") -> Builder:
        """The contract from a JSON Schema's text, as the library reads one
        (cf_builder_schema); a keyword it does not read is refused, by name
        and place, at create()."""
        if not n.HAVE_SCHEMA:
            raise RuntimeError("schema needs libconfigforge 1.2 (cf_builder_schema)")
        data = text.encode("utf-8")
        n.lib.cf_builder_schema(self._live(), self._keep.b(data), len(data),
                                self._keep.s(name))
        return self

    def schema_file(self, path: str) -> Builder:
        """:meth:`schema` from a file; one that cannot be read is refused
        at create()."""
        if not n.HAVE_SCHEMA:
            raise RuntimeError("schema needs libconfigforge 1.2 (cf_builder_schema)")
        n.lib.cf_builder_schema_file(self._live(), self._keep.s(path))
        return self

    def alias(self, key: str, name: str) -> Builder:
        """One more option that gives ``key``, without its dashes: ``alias("port",
        "p")`` is ``-p 80`` and ``-p80``, and flags of one letter are one word,
        ``-xvf``. The key is defined before."""
        if not n.HAVE_ARGUMENT:
            raise RuntimeError("alias needs libconfigforge 2.9 (cf_builder_alias)")
        n.lib.cf_builder_alias(self._live(), self._keep.s(key), self._keep.s(name))
        return self

    def argument(self, key: str) -> Builder:
        """The next argument without a dash gives ``key``; a list takes all that are
        left. One more than the program takes is then refused."""
        if not n.HAVE_ARGUMENT:
            raise RuntimeError("argument needs libconfigforge 2.9 (cf_builder_argument)")
        n.lib.cf_builder_argument(self._live(), self._keep.s(key))
        return self

    def env_name(self, key: str, name: str) -> Builder:
        """An environment variable that also gives ``key``, by its whole name:
        ``env_name("server.port", "PORT")``. The key is defined before."""
        if not n.HAVE_ENV_NAME:
            raise RuntimeError("env_name needs libconfigforge 2.8 (cf_builder_env_name)")
        n.lib.cf_builder_env_name(self._live(), self._keep.s(key), self._keep.s(name))
        return self

    def describe(self, table: str, text: str) -> Builder:
        """What a table of keys is for, or a command: ``describe("server", "Where it
        listens")``. The usage has its keys under that line. The keys are defined
        before."""
        if not n.HAVE_DESCRIBE:
            raise RuntimeError("describe needs libconfigforge 2.9 (cf_builder_describe)")
        n.lib.cf_builder_describe(self._live(), self._keep.s(table), self._keep.s(text))
        return self

    def open(self, prefix: str) -> Builder:
        """Exempt a prefix from unknown-key rejection: a plugin's settings."""
        n.lib.cf_builder_open(self._live(), self._keep.s(prefix))
        return self

    def unknown(self, policy: int) -> Builder:
        n.lib.cf_builder_unknown(self._live(), policy)
        return self

    def document_limits(self, max_depth: int = 0, max_bytes: int = 0,
                        max_write_depth: int = 0) -> Builder:
        """Lower limits for every document: levels of nesting, the document
        the first, and bytes of keys and values. 0 keeps the usual one, and
        for ``max_write_depth``, of a document that is written, it is the
        depth of the readers; a depth past the library's own is a ``ValueError``."""
        if min(max_depth, max_bytes, max_write_depth) < 0:
            raise ValueError("a limit is not negative")
        if max_write_depth:
            n.needs("document_limits(max_write_depth=...)",
                    "cf_builder_document_write_depth")
        b = self._live()
        own = getattr(n.lib, "cf_builder_document_write_depth", None)
        if not (n.lib.cf_builder_document_limits(b, max_depth, max_bytes)
                and (own is None or own(b, max_write_depth))):
            raise ValueError("a depth past the most the library takes: "
                             f"{max(max_depth, max_write_depth)}")
        return self

    def numbers(self, *, keep_text: bool = False, refuse_underflow: bool = False,
                accept_nonfinite: bool = False, overflow_text: bool = False) -> Builder:
        """How numbers are read (needs a library with
        ``cf_builder_numbers``). ``keep_text`` keeps each number's literal
        for ``Config.number_text``; ``refuse_underflow`` refuses a real that
        would read as zero though its digits are not; ``accept_nonfinite``
        reads TOML's ``inf`` and ``nan`` and YAML's ``.inf`` and ``.nan`` as
        floats; ``overflow_text`` keeps a number past 64 bits or a double as
        its text, for ``int`` or ``decimal.Decimal``."""
        if not n.HAVE_NUMBER_TEXT:
            raise RuntimeError("numbers needs libconfigforge 2.1 (cf_builder_numbers)")
        o = n.cf_number_options()
        n.lib.cf_number_options_init(ctypes.byref(o))
        o.keep_text = 1 if keep_text else 0
        o.underflow = 1 if refuse_underflow else 0
        o.nonfinite = 1 if accept_nonfinite else 0
        o.overflow = 1 if overflow_text else 0
        n.lib.cf_builder_numbers(self._live(), ctypes.byref(o))
        return self

    def track_reads(self) -> Builder:
        """Record which keys the program reads. Reading a value, ``in`` and
        ``get`` count; iterating keys, explaining and reporting do not, but
        ``items()`` and ``to_dict()`` read every key they return. The
        report then marks each key ``"read": true`` or ``false``."""
        if not n.HAVE_READ_TRACKING:
            raise RuntimeError(
                "configforge: the loaded library does not support read tracking; "
                "rebuild the library from sources containing this API"
            )
        n.lib.cf_builder_track_reads(self._live())
        return self

    def log(self, logger: logging.Logger | None = None,
            level: int = logging.INFO) -> Builder:
        """Send what is not an error - an unknown key under
        ``UNKNOWN_WARN``, a deprecated key in use, a value fallen back
        from - to ``logger`` (the ``configforge`` logger by default),
        from ``level`` up. Configurations derived from this one log
        there too."""
        fn = log_sink(logger)
        self._keep.items.append(fn)  # the C side keeps the pointer
        n.lib.cf_builder_log(self._live(), fn, None, level)
        return self

    def missing(self, what: str | None = None, level: int = logging.WARNING) -> Builder:
        """How loud it is that ``what`` is not there (2.15): an optional source, by
        its name or path, a key that no source gives, or with None every optional
        source and every key left with no value. ``logging.DEBUG`` to
        ``logging.WARNING`` go to :meth:`log`'s logger, ``logging.ERROR`` fails
        :meth:`create`, and ``logging.NOTSET`` says nothing. What must be there stays
        an error at every level."""
        n.needs("missing", "cf_builder_missing")
        if not n.lib.cf_builder_missing(self._live(), self._keep.s(what), level):
            raise ValueError(f"not a level of logging the library knows: {level}")
        return self

    def ask(self, answer: Callable[[str], str | None]) -> Builder:
        """``answer(key)`` is asked for each required key that no source gives (2.15),
        ``getpass.getpass`` for one: its text is read and checked like any other's.
        None leaves the key missing. What it raises goes on from :meth:`create`."""
        n.needs("ask", "cf_builder_ask")
        raised = self._keep.raised

        def call(_user: Any, key: bytes, buf: Any, cap: int) -> int:
            if raised:
                return 0
            try:
                made = answer(key.decode("utf-8"))
                if made is None:
                    return 0
                data = made.encode("utf-8")
                if len(data) >= cap or b"\0" in data:
                    raise ValueError(f"the answer for '{n.decode(key)}' is not a text "
                                     f"of fewer than {cap} bytes")
                ctypes.memmove(buf, data + b"\0", len(data) + 1)
            except BaseException as exc:  # noqa: BLE001 - never across the C frame
                raised.append(exc)
                return 0
            return 1

        fn = n.ASK_FN(call)
        self._keep.items.append(fn)  # the C side keeps the pointer
        if not n.lib.cf_builder_ask(self._live(), fn, None):
            raise ValueError("the builder has one to ask, or no room for a source")
        return self

    def create(self) -> Config:
        """Resolve everything, once. Raises :class:`Error`, which names the
        key and the place."""
        e = n.new_error()
        raw = n.lib.cf_builder_create(self._live(), ctypes.byref(e))
        self._b = None  # consumed either way
        cfg = Config(raw, self._keep) if raw else None
        _raise_on(self._keep)
        if cfg is None:
            raise Error._from(e)
        return cfg

    def _release(self) -> tuple[int, _Keep]:
        """The C builder, uncreated, and what it borrows: for cf_live."""
        raw, self._b = self._live(), None
        return raw, self._keep

    def __del__(self) -> None:
        if getattr(self, "_b", None):
            n.lib.cf_builder_abort(self._b)


class _Node:
    """``cfg.server`` where ``server`` is a table: a prefix, read on."""

    __slots__ = ("_cfg", "_prefix")

    def __init__(self, cfg: Config, prefix: str):
        self._cfg = cfg
        self._prefix = prefix

    def __getattr__(self, name: str) -> Any:
        return self._cfg._at(self._prefix + "." + name)

    def __getitem__(self, name: str) -> Any:
        return self._cfg[self._prefix + "." + name]

    def __iter__(self) -> Iterator[str]:
        return iter(self._cfg.children(self._prefix))

    def __repr__(self) -> str:
        return f"<configforge table {self._prefix!r}>"


class Config(collections.abc.Mapping):
    """A resolved configuration: an immutable snapshot whose reads cannot
    fail, and which can say why each value is what it is.

    A read-only Mapping of dotted keys to values, so everything that takes
    a mapping takes it - ``dict(cfg)``, ``**cfg``, ``json.dumps(dict(cfg))``.
    Three ways to read, by taste::

        cfg.server.port                   # attributes; a table is a node
        cfg["server.port"]                # KeyError when absent
        cfg.get("server.port", type=int)  # None when absent or another type

    An attribute that is also a method's name (``get``, ``keys``) is read
    with ``cfg["get"]``; methods win, as they do on any Python object. So
    that no key a program reads this way is hidden by a later release, the
    methods and properties below are the whole set for 1.x: what 1.x adds
    comes as a function of the ``configforge`` module that takes a Config
    (D-51).
    """

    def __init__(self, raw: int, keep: Any):
        self._c = raw
        self._keep = keep

    def __del__(self) -> None:
        if getattr(self, "_c", None):
            n.lib.cf_config_free(self._c)

    def write_file(self, path: str, format: str | None = None) -> None:
        """Export configured values; omitted format uses the target extension."""
        if "\0" in path:
            raise ValueError("output path must not contain a NUL")
        if format is not None and "\0" in format:
            raise ValueError("output format must not contain a NUL")
        emit = getattr(n.lib, "cf_emit_file", None)
        if emit is None:
            raise RuntimeError("writing a file needs libconfigforge's cf_emit_file")
        err = n.new_error()
        if not emit(self._c, path.encode("utf-8"),
                    format.encode("utf-8") if format is not None else None,
                    1, 0, None, ctypes.byref(err)):
            raise Error._from(err)

    # Reading -----------------------------------------------------------

    def _read(self, key: str) -> tuple[bool, Any]:
        k = n.text(key)
        t = n.lib.cf_type_of(self._c, k)
        if t == n.TYPE_BOOL:
            b = ctypes.c_int()
            n.lib.cf_try_bool(self._c, k, ctypes.byref(b))
            return True, b.value != 0
        if t == n.TYPE_INT:
            i = ctypes.c_int64()
            n.lib.cf_try_int(self._c, k, ctypes.byref(i))
            return True, i.value
        if t == n.TYPE_REAL and n.HAVE_REAL:
            r = ctypes.c_double()
            n.lib.cf_try_real(self._c, k, ctypes.byref(r))
            return True, r.value
        if t == n.TYPE_TEXT:
            p = ctypes.POINTER(ctypes.c_char)()
            ln = ctypes.c_size_t()
            n.lib.cf_try_text(self._c, k, ctypes.byref(p), ctypes.byref(ln))
            return True, ctypes.string_at(p, ln.value).decode("utf-8", "replace")
        return False, None

    def _is_table(self, prefix: str) -> bool:
        it = n.cf_iter()
        p = n.text(prefix)  # the iterator points into it
        n.lib.cf_iter_keys(ctypes.byref(it), self._c, p)
        return n.lib.cf_iter_next(ctypes.byref(it)) != 0

    def _at(self, key: str) -> Any:
        found, v = self._read(key)
        if found:
            return v
        if self._is_table(key):
            return _Node(self, key)
        raise AttributeError(f"no key or table {key!r} in this configuration")

    def __getattr__(self, name: str) -> Any:
        if name.startswith("_"):
            raise AttributeError(name)
        return self._at(name)

    def __getitem__(self, key: str) -> Scalar:
        found, v = self._read(key)
        if not found:
            raise KeyError(key)
        return v

    def __contains__(self, key: object) -> bool:
        return isinstance(key, str) and self._read(key)[0]

    def __iter__(self) -> Iterator[str]:
        return iter(self.keys())

    def get(self, key: str, default: Any = None, *, type: type | None = None) -> Any:
        """The value of ``key``, as ``Mapping.get`` gives it; ``default``
        when it is absent or, with ``type``, of another type. An ``int``
        asked for as ``float`` is another type: nothing is converted behind
        the contract's back."""
        found, v = self._read(key)
        if not found:
            return default
        if type is not None and not (isinstance(v, type) and
                                     (type is not int or not isinstance(v, bool))):
            return default
        return v

    def number_text(self, key: str) -> str | None:
        """The literal of an int or real as its document spelt it, when the
        builder asked for it (``Builder.numbers(keep_text=True)``); ``None``
        when the key is absent, not a number, or nothing was kept."""
        if not n.HAVE_NUMBER_TEXT:
            raise RuntimeError("number_text needs libconfigforge 2.1 (cf_get_number_text)")
        ln = ctypes.c_size_t()
        p = n.lib.cf_get_number_text(self._c, n.encode(key), ctypes.byref(ln))
        return None if p is None else p[:ln.value].decode("utf-8", "replace")

    def _walk(self, prefix: str | None, children: bool) -> list[str]:
        it = n.cf_iter()
        p = n.encode(prefix)
        (n.lib.cf_iter_children if children else n.lib.cf_iter_keys)(
            ctypes.byref(it), self._c, p)
        out = []
        while n.lib.cf_iter_next(ctypes.byref(it)):
            s, ln = (it.name, it.namelen) if children else (it.key, it.keylen)
            out.append(ctypes.string_at(s, ln).decode("utf-8", "replace"))
        return out

    def keys(self, prefix: str | None = None) -> list[str]:  # type: ignore[override]
        """Every key under a prefix (a segment boundary: "server" is not
        "servername")."""
        return self._walk(prefix, False)

    def children(self, prefix: str | None = None) -> list[str]:
        """Each immediate child of a prefix, once."""
        return self._walk(prefix, True)

    def items(self, prefix: str | None = None) -> list[tuple[str, Scalar]]:  # type: ignore[override]
        """(key, value) for every key under a prefix."""
        return [(k, self[k]) for k in self.keys(prefix)]

    def to_dict(self, prefix: str | None = None) -> dict[str, Any]:
        """The keys under ``prefix`` as nested dictionaries."""
        out: dict[str, Any] = {}
        cut = len(prefix) + 1 if prefix else 0
        for k, v in self.items(prefix):
            node = out
            parts = k[cut:].split(".")
            for part in parts[:-1]:
                node = node.setdefault(part, {})
            node[parts[-1]] = v
        return out

    def __len__(self) -> int:
        return len(self.keys())

    # Asking why -------------------------------------------------------

    def explain(self, key: str) -> str:
        """Every candidate for one key, the winner, and why."""
        k = n.text(key)
        return n.render(lambda buf, cap: n.lib.cf_explain(self._c, k, buf, cap))

    def explain_revealed(self, key: str) -> str:
        """``explain`` with every secret shown: who reads the text is the
        caller's to answer for."""
        n.needs("explain_revealed", "cf_explain_revealed")
        k = n.text(key)
        return n.render(lambda buf, cap: n.lib.cf_explain_revealed(self._c, k, buf, cap))

    def where(self, key: str) -> str:
        """Where the value of ``key`` was set, as an error says it:
        ``app.toml:3:8`` or ``MYAPP_PORT``. Empty without a value, or with a
        library older than 2.5."""
        find = getattr(n.lib, "cf_where", None)
        return n.decode(find(self._c, n.text(key))) if find else ""

    def inspect(self) -> str:
        return n.render(lambda buf, cap: n.lib.cf_inspect(self._c, buf, cap))

    def changes_since(self, before: Config) -> str:
        """What changed since ``before``, a line a key, secrets redacted."""
        return n.render(lambda buf, cap: n.lib.cf_diff_text(before._c, self._c, buf, cap))

    def usage(self, program: str, env_prefix: str | None = None) -> str:
        """The ``--help`` text of the program, from its contract; with ``env_prefix``
        the variable of each key too."""
        p, e = n.text(program), n.text(env_prefix) if env_prefix is not None else None
        return n.render(lambda buf, cap: n.lib.cf_usage(self._c, p, e, buf, cap))

    def schema(self, title: str) -> str:
        """The contract as a JSON Schema, for editors."""
        t = n.text(title)
        return n.render(lambda buf, cap: n.lib.cf_schema(self._c, t, buf, cap))

    @property
    def digest(self) -> int:
        return n.lib.cf_digest(self._c)

    @property
    def fingerprint(self) -> str:
        """What identifies this configuration in a log or a trace, as a
        report's ``fingerprint`` field says it: "fnv1a:" and sixteen hex
        digits. A secret counts only by the digest a blind report shows."""
        if not n.HAVE_FINGERPRINT:
            raise RuntimeError(
                "configforge: the loaded library does not support fingerprints; "
                "rebuild the library from sources containing this API"
            )
        return n.fingerprint_text(n.lib.cf_fingerprint(self._c))

    @property
    def changed(self) -> bool:
        """Whether a file it was read from has moved on: a hint."""
        return n.lib.cf_changed(self._c) != 0

    @property
    def tracks_reads(self) -> bool:
        """Whether the builder asked for :meth:`Builder.track_reads`."""
        return n.HAVE_READ_TRACKING and n.lib.cf_tracks_reads(self._c) != 0

    def was_read(self, key: str) -> bool:
        """Whether the program has read ``key``; asking is not a read."""
        return n.HAVE_READ_TRACKING and n.lib.cf_was_read(self._c, n.text(key)) != 0

    @property
    def read_count(self) -> int:
        """How many keys the program has read, each counted once."""
        return n.lib.cf_read_count(self._c) if n.HAVE_READ_TRACKING else 0

    # Changing ------------------------------------------------------------

    def derive(self, source: str, values: Mapping[str, Any]) -> Config:
        """A new snapshot with ``values`` applied as a source named
        ``source``; this one is unchanged. Raises :class:`Error` when the
        contract refuses a value."""
        keep = _Keep()
        arr, count = keep.pairs(values)
        e = n.new_error()
        raw = n.lib.cf_derive(self._c, keep.s(source), arr, count, ctypes.byref(e))
        cfg = Config(raw, (self._keep, keep)) if raw else None
        _raise_on(self._keep)
        if cfg is None:
            raise Error._from(e)
        return cfg

    def __enter__(self) -> Config:  # noqa: PYI034 - typing_extensions is no dependency
        return self

    def __exit__(self, *_exc: object) -> None:
        """Lets the snapshot go, its secrets wiped; it is empty after."""
        raw, self._c = self._c, None
        if raw:
            n.lib.cf_config_free(raw)

    def __repr__(self) -> str:
        return f"<configforge.Config {len(self)} keys, digest {self.digest:016x}>"
