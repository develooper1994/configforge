"""The Python binding (bindings/python/src/configforge) against a shared
build of the library: reads by attribute, item and type; refusals with
the key; explain; derive; the dataclass contract; and Live.

    CONFIGFORGE_LIB=<libconfigforge> python3 test_binding.py <bindings/python/src> <workdir>
"""

from __future__ import annotations

import dataclasses
import datetime
import enum
import gc
import json
import logging
import os
import pathlib
import subprocess
import sys
import tempfile
import threading
import typing
import unittest
from typing import Annotated, Dict, List, Literal, Optional, Union
from unittest import mock

sys.path.insert(0, sys.argv.pop(1))
WORK = sys.argv.pop(1) if len(sys.argv) > 1 else tempfile.mkdtemp()

import configforge as cf
from configforge import _native as native
from configforge import flag, rank, section, setting


def server_cfg(values=None):
    return (cf.Builder()
            .memory("file", rank.USER_FILE, values or {"server.port": 9443, "server.host": "web1"})
            .define_int("server.port", 8080, 1, 65535)
            .define_text("server.host", "0.0.0.0")
            .define_bool("tls.enabled", False)
            .create())


class Refusal(unittest.TestCase):
    def test_json_reason_and_place(self):
        path = os.path.join(WORK, "refusal.json")
        with open(path, "w", encoding="utf-8") as doc:
            doc.write('{"a" 1}')
        with self.assertRaises(cf.Error) as refused:
            cf.Builder().file("doc", rank.USER_FILE, path).create()
        error = refused.exception
        self.assertEqual((error.reason, error.line, error.column), ("syntax", 1, 6))


class NulCharacter(unittest.TestCase):
    """A C text ends at its first NUL: such a str is refused, not cut."""

    def test_a_definition_or_a_source_refuses_it(self):
        for add in (lambda b: b.define_text("title", "abc\0def"),
                    lambda b: b.define_text("title\0x", "abc"),
                    lambda b: b.memory("m", 40, {"title": "abc\0def"}),
                    lambda b: b.cli("cli", 20, ["app", "--title=abc\0def"])):
            with self.assertRaises(ValueError):
                add(cf.Builder())

    def test_a_key_that_is_read_refuses_it(self):
        cfg = cf.Builder().define_text("title", "abc").create()
        with self.assertRaises(ValueError):
            cfg["title\0x"]


class Lists(unittest.TestCase):
    @staticmethod
    def values(cfg, key):
        return [cfg[f"{key}.{i}"] for i in range(cfg[key + ".count"])]

    def test_append_defaults_aliases_and_derivation(self):
        defaults = ["base"]
        b = (cf.Builder()
             .define_list("tags", str, defaults, append=True, aliases=["t"])
             .env("env", rank.ENV, "APP_", {"APP_TAGS": "e1,e2"})
             .cli("cli", rank.CLI, ["app", "--tags=c1", "-t", "c2"]))
        defaults[0] = "changed after definition"
        cfg = b.create()
        expected = ["base", "e1", "e2", "c1", "c2"]
        self.assertEqual(self.values(cfg, "tags"), expected)
        self.assertEqual(json.loads(cfg.schema("Lists"))["properties"]["tags"]["default"], ["base"])
        derived = cfg.derive("view", {})
        del cfg
        self.assertEqual(self.values(derived, "tags"), expected)

    def test_empty_and_unsplit_inputs(self):
        cfg = (cf.Builder()
               .define_list("empty", str, [])
               .define_list("whole", str, separator="")
               .define_list("cli_empty", str)
               .env("env", rank.ENV, "APP_", {"APP_EMPTY": "", "APP_WHOLE": "a,b"})
               .cli("cli", rank.CLI, ["app", "--cli_empty="])
               .create())
        self.assertEqual(self.values(cfg, "empty"), [])
        self.assertEqual(self.values(cfg, "whole"), ["a,b"])
        self.assertEqual(self.values(cfg, "cli_empty"), [""])

    def test_element_types_constraints_and_policy(self):
        cfg = (cf.Builder()
               .define_list("ports", int, [1], min=1, max=9, policy=["env"])
               .define_list("switches", bool, [False], append=True)
               .define_list("required", str, flags=flag.REQUIRED)
               .env("env", rank.ENV, "APP_", {"APP_PORTS": "2,3"})
               .cli("cli", rank.CLI,
                    ["app", "--ports=8", "--switches=true", "--required=present"])
               .create())
        self.assertEqual(self.values(cfg, "ports"), [2, 3])
        self.assertEqual(self.values(cfg, "switches"), [False, True])
        self.assertEqual(self.values(cfg, "required"), ["present"])
        with self.assertRaises(cf.Error):
            cf.Builder().define_list("ports", int, [10], min=1, max=9).create()
        with self.assertRaises(cf.Error):
            cf.Builder().define_list("tags", str, ["bad"], allowed=["good"]).create()
        with self.assertRaises(cf.Error):
            cf.Builder().define_list("required", str, flags=flag.REQUIRED).create()

    @unittest.skipUnless(cf.has_feature("real"), "real-valued build")
    def test_real_elements(self):
        cfg = (cf.Builder().define_list("ratios", float, [0.125], append=True, min=0, max=1)
               .cli("cli", rank.CLI, ["app", "--ratios=0.25"]).create())
        self.assertEqual(self.values(cfg, "ratios"), [0.125, 0.25])

    def test_invalid_binding_arguments_are_not_coerced(self):
        with self.assertRaises(TypeError):
            cf.Builder().define_list("ports", int, [True])
        with self.assertRaises(OverflowError):
            cf.Builder().define_list("ports", int, [1 << 64])
        with self.assertRaises(OverflowError):
            cf.Builder().define_list("ports", int, min=0, max=1 << 64)
        with self.assertRaises(TypeError):
            cf.Builder().define_list("tags", str, "not a sequence of defaults")
        for separator in (",;", "\u00e9"):
            with self.assertRaises(ValueError):
                cf.Builder().define_list("tags", str, separator=separator)
        from configforge import _native
        with mock.patch.object(_native, "HAVE_LIST", False),                 self.assertRaisesRegex(RuntimeError, "list contracts"):
            cf.Builder().define_list("tags", str)

    def test_secret_defaults_and_live_reload(self):
        state = {"tags": "$${literal}", "level": "info"}

        def build():
            return (cf.Builder()
                    .define_list("tags", str, ["default-canary"], append=True,
                                 flags=flag.SENSITIVE | flag.RESTART, policy=["env"])
                    .define_text("level", "info")
                    .env("env", rank.ENV, "APP_", {"APP_TAGS": state["tags"]})
                    .memory("file", rank.USER_FILE, {"level": state["level"]}))

        with cf.Live(cf.Mode.MANUAL, build) as live:
            cfg = live.get()
            self.assertNotIn("default-canary", cfg.schema("Lists"))
            state.update(tags="changed,extra", level="debug")
            live.reload()
            cfg = live.get()
            self.assertEqual(self.values(cfg, "tags"), ["default-canary", "${literal}"])
            self.assertEqual(cfg["level"], "debug")


class Reading(unittest.TestCase):
    def test_attributes_items_and_get(self):
        cfg = server_cfg()
        self.assertEqual(cfg.server.port, 9443)
        self.assertEqual(cfg.server.host, "web1")
        self.assertIs(cfg.tls.enabled, False)
        self.assertEqual(cfg["server.port"], 9443)
        self.assertEqual(cfg.server["port"], 9443)
        self.assertIn("server.port", cfg)
        self.assertIsNone(cfg.get("server.nope"))
        self.assertEqual(cfg.get("server.port", "x", type=str), "x", "another type is the default")
        self.assertIsNone(cfg.get("tls.enabled", type=int), "a bool is not an int here")
        self.assertEqual(cfg.get("server.port"), 9443)
        with self.assertRaises(KeyError):
            _ = cfg["server.nope"]
        with self.assertRaises(AttributeError):
            _ = cfg.server.nope
        self.assertEqual(sorted(cfg.server), ["host", "port"])
        self.assertEqual(cfg.to_dict()["server"], {"host": "web1", "port": 9443})
        import collections.abc
        self.assertIsInstance(cfg, collections.abc.Mapping)
        d = dict(cfg)
        self.assertEqual(d["server.port"], 9443)
        self.assertEqual(len(cfg), len(d))
        self.assertEqual(sorted(cfg), sorted(d))
        self.assertNotIn("server.nope", cfg)
        self.assertNotIn(7, cfg)

    def test_refused_with_the_key(self):
        with self.assertRaises(cf.Error) as e:
            server_cfg({"server.port": 99999})
        self.assertEqual(e.exception.key, "server.port")
        self.assertIn("65535", str(e.exception))
        self.assertEqual(e.exception.name, "validate")

    def test_names_made_into_keys(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "job.json")
            with open(path, "w", encoding="utf-8") as f:
                f.write('{"Label": "a", "creation date": "b"}')
            c = cf.Builder().file("job", rank.USER_FILE, path, flags=cf.FOLD_NAMES).create()
            self.assertEqual((c.label, c.creation_date), ("a", "b"))
            with open(path, "w", encoding="utf-8") as f:
                f.write('{"Label": "a", "label": "b"}')
            with self.assertRaisesRegex(cf.Error, "'Label' is the key 'label'"):
                cf.Builder().file("job", rank.USER_FILE, path, flags=cf.FOLD_NAMES).create()

    def test_explain_and_derive(self):
        cfg = server_cfg()
        self.assertRegex(cfg.explain("server.port"), r"file +9443 +selected")
        admin = cfg.derive("admin", {"server.port": 7000})
        self.assertEqual(admin.server.port, 7000)
        self.assertEqual(cfg.server.port, 9443, "the snapshot derived from is unchanged")
        self.assertIn("server.port: 9443 -> 7000", admin.changes_since(cfg))
        with self.assertRaises(cf.Error):
            cfg.derive("admin", {"server.port": 0})

    def test_one_define_matches_the_typed_calls(self):
        # D-74: the same contract, byte for byte, from either spelling.
        typed = (cf.Builder()
                 .define_int("server.port", 8080, 1, 65535)
                 .define_text("server.host", "0.0.0.0")
                 .define_bool("tls.enabled", False)
                 .define_text("tls.ca", None)
                 .create())
        one = (cf.Builder()
               .define("server.port", 8080, min=1, max=65535)
               .define("server.host", "0.0.0.0")
               .define("tls.enabled", False)
               .define("tls.ca", type=str)
               .create())
        self.assertEqual(one.schema("t"), typed.schema("t"))
        self.assertEqual(one.server.port, 8080)
        self.assertIs(one.tls.enabled, False)
        # The library refuses, at create, through the one call.
        for bad in (lambda b: b.define("k"),
                    lambda b: b.define("k", "eighty", type=int),
                    lambda b: b.define("k", True, min=0, max=1),
                    lambda b: b.define("k", 5, min=1)):
            with self.assertRaises(cf.Error) as e:
                bad(cf.Builder()).create()
            self.assertEqual(e.exception.name, "definition")
        with self.assertRaises(TypeError):
            cf.Builder().define("k", [1])

    def test_define_takes_its_type_from_the_default(self):
        # The default decides, not its text: "007" stays a text.
        cfg = (cf.Builder()
               .define("code", "007").define("word", "true").define("version", "1.5")
               .create())
        self.assertEqual([cfg.get(k) for k in ("code", "word", "version")],
                         ["007", "true", "1.5"])
        for value in (float("nan"), float("inf")):
            with self.assertRaises(cf.Error):
                cf.Builder().define("x", value).create()

    def test_an_integer_c_cannot_hold_is_refused(self):
        for add in (lambda b: b.define_int("k", 2**64 + 5),
                    lambda b: b.define_int("k", 2**63),
                    lambda b: b.define_int("k", -(2**63) - 1),
                    lambda b: b.define_int("k", 1, 0, 2**64),
                    lambda b: b.define_int("k", 1, flags=2**32),
                    lambda b: b.define_bool("k", flags=-1),
                    lambda b: b.define("k", 1, flags=2**32),
                    lambda b: b.define_list("k", int, flags=2**32),
                    lambda b: b.memory("m", 2**32, {})):
            with self.assertRaises(OverflowError):
                add(cf.Builder())
        cfg = cf.Builder().define_int("k", 2**63 - 1).define_int("j", -(2**63)).create()
        self.assertEqual((cfg.k, cfg.j), (2**63 - 1, -(2**63)))
        with self.assertRaises(OverflowError):
            cf.edit(server_cfg(), "file").set("server.port", 2**64 + 5)

    def test_a_consumed_builder(self):
        b = cf.Builder()
        b.create()
        with self.assertRaises(RuntimeError):
            b.create()

    def test_read_coverage(self):
        self.assertFalse(server_cfg().tracks_reads, "off unless asked for")
        with mock.patch("configforge._native.HAVE_READ_TRACKING", False):
            with self.assertRaisesRegex(RuntimeError, "does not support read tracking"):
                cf.Builder().track_reads()
            plain = server_cfg()
            self.assertFalse(plain.tracks_reads)
            self.assertFalse(plain.was_read("server.port"))
            self.assertEqual(plain.read_count, 0)
        if not native.HAVE_READ_TRACKING:
            return
        cfg = (cf.Builder()
               .memory("file", rank.USER_FILE, {"server.port": 9443})
               .define_int("server.port", 8080, 1, 65535)
               .define_text("server.host", "0.0.0.0")
               .define_bool("tls.enabled", False)
               .track_reads()
               .create())
        self.assertTrue(cfg.tracks_reads)
        cfg.explain("server.port")
        cfg.keys()
        self.assertFalse(cfg.was_read("server.port"), "explaining and listing are not reads")
        self.assertEqual(cfg.server.port, 9443)
        self.assertIn("tls.enabled", cfg)
        self.assertTrue(cfg.was_read("server.port"))
        self.assertTrue(cfg.was_read("tls.enabled"))
        self.assertFalse(cfg.was_read("server.host"))
        self.assertEqual(cfg.read_count, 2)
        self.assertEqual(cfg.derive("admin", {}).read_count, 0, "a derived snapshot starts afresh")


@dataclasses.dataclass
class Server:
    host: str = setting("server.host", "0.0.0.0")
    port: int = setting("server.port", 8080, range=(1, 65535), flags=flag.RESTART)


@dataclasses.dataclass
class Settings:
    server: Server = section(Server)  # noqa: RUF009 - the descriptor is the default
    debug: bool = setting("app.debug", False)
    workers: int = setting("app.workers", 4, range=(1, 64))


class Dataclasses(unittest.TestCase):
    def test_the_dataclass_is_the_contract(self):
        b = cf.Builder().memory("file", rank.USER_FILE, {"server.port": "9443", "app.debug": "true"})
        cfg = cf.define(b, Settings).create()
        s = cf.read(cfg, Settings)
        self.assertEqual(s, Settings(Server("0.0.0.0", 9443), True, 4))
        bad = cf.Builder().memory("file", rank.USER_FILE, {"app.workers": "65"})
        with self.assertRaises(cf.Error) as e:
            cf.define(bad, Settings).create()
        self.assertEqual(e.exception.key, "app.workers")

    def test_a_secret_is_not_in_the_repr(self):
        # A settings object is printed and logged; a field the contract
        # calls sensitive is left out of what printing it shows.
        @dataclasses.dataclass
        class Db:
            host: str = setting("db.host", "localhost")
            password: str = setting("db.password", "MARKER-ALPHA-7731", flags=flag.SENSITIVE)

        db = Db()
        self.assertIn("localhost", repr(db))
        self.assertNotIn("MARKER", repr(db))
        self.assertNotIn("MARKER", str(db))
        self.assertEqual(db.password, "MARKER-ALPHA-7731", "the value itself is kept")

    def test_the_field_is_its_key(self):
        # Before 2.5.0 a field without setting() was refused.
        @dataclasses.dataclass
        class Plain:
            x: int = 3

        cfg = cf.define(cf.Builder().memory("m", rank.USER_FILE, {"x": "4"}), Plain).create()
        self.assertEqual(cf.read(cfg, Plain), Plain(4))


class Level(enum.Enum):
    DEBUG = "debug"
    INFO = "info"


class Colour(enum.Enum):
    RED = 1
    GREEN = 2


@dataclasses.dataclass
class Tls:
    cert: pathlib.Path | None = None
    enabled: bool = False


@dataclasses.dataclass
class Web:
    port: Annotated[int, cf.Range(1, 65535), cf.Doc("The port to listen on.")] = 8080
    ratio: Annotated[float, cf.Range(min=0.0)] = 0.5
    timeout: datetime.timedelta = datetime.timedelta(seconds=30)
    tls: Tls = dataclasses.field(default_factory=Tls)


@dataclasses.dataclass
class Whole:
    token: Annotated[str, cf.Secret]
    web: Web = dataclasses.field(default_factory=Web)
    mode: Literal["fast", "safe"] = "safe"
    level: Level = Level.INFO
    colour: Colour = Colour.RED
    hosts: list[str] = dataclasses.field(default_factory=lambda: ["a"])
    ports: Annotated[list[int], cf.Range(1, 9)] = dataclasses.field(default_factory=list)
    levels: list[Level] = dataclasses.field(default_factory=lambda: [Level.DEBUG])
    limit: int | None = None
    label: str | None = "none given"


def of(values):
    return cf.Builder().memory("m", rank.USER_FILE, values)


def even(v):
    if v % 2:
        raise ValueError(f"{v} is an odd port")


def short(v):
    return v < datetime.timedelta(minutes=1)


@dataclasses.dataclass
class Formats:
    url: Annotated[str, cf.Format("uri")] = "https://example.org/"
    peers: Annotated[list[str], cf.Format("ipv4")] = dataclasses.field(default_factory=list)


@dataclasses.dataclass
class Path:
    name: str
    max: Annotated[int, cf.Range(1, 100)] = 10


@dataclasses.dataclass
class Upstream:
    host: str
    port: Annotated[int, cf.Range(1, 65535)] = 80
    wait: datetime.timedelta = datetime.timedelta(seconds=1)
    tags: list[str] = dataclasses.field(default_factory=lambda: ["x"])
    path: list[Path] = dataclasses.field(default_factory=list)
    secret: Optional[Annotated[str, cf.Secret]] = None  # noqa: UP045


@dataclasses.dataclass
class Tree:
    each: list[Tree] = dataclasses.field(default_factory=list)


@dataclasses.dataclass
class Balancer:
    upstream: Annotated[list[Upstream], cf.Range(1, 2), cf.Doc("The servers.")]
    spare: Optional[list[Path]] = None  # noqa: UP045


@dataclasses.dataclass
class Fleet:
    server: dict[str, Upstream]
    labels: dict[str, Annotated[int, cf.Range(1, 9)]]
    tokens: Annotated[dict[str, str], cf.Secret]
    far: dict[str, Path] = dataclasses.field(default_factory=dict)
    other: Optional[dict[str, Path]] = None  # noqa: UP045


@dataclasses.dataclass
class Knot:
    each: dict[str, Knot]


@dataclasses.dataclass
class Own:
    port: Annotated[int, cf.Range(1, 65535), cf.Check(even)] = 8080
    wait: Annotated[datetime.timedelta, cf.Check(short)] = datetime.timedelta(seconds=1)
    name: Annotated[str, cf.Check(str.isidentifier), cf.Check(len)] = "a"
    more: Annotated[list[int], cf.Check(even)] = dataclasses.field(default_factory=list)
    key: Annotated[str, cf.Secret, cf.Check(lambda v: int(v) > 0)] = "1"
    bug: Annotated[bool, cf.Check(lambda v: {}[v] if v else None)] = False
    open: Annotated[int | None, cf.Check(even)] = None


def leave(v):
    if v == 7:
        raise KeyboardInterrupt
    if v == 9:
        sys.exit(3)


@dataclasses.dataclass
class In:
    host: str = "h"


class Verb(enum.Enum):
    SERVE = "serve"
    BUILD = "build"


@dataclasses.dataclass
class Peer:
    host: str = "here"
    load: float = 0.5


@dataclasses.dataclass
class Window:
    token: Annotated[str | None, cf.Secret] = None
    width: int = 640
    verb: Verb = Verb.SERVE
    wait: datetime.timedelta = datetime.timedelta(seconds=5)
    recent: list[str] = dataclasses.field(default_factory=list)
    peers: list[Peer] = dataclasses.field(default_factory=list)
    by: dict[str, Peer] = dataclasses.field(default_factory=dict)
    labels: dict[str, str] = dataclasses.field(default_factory=dict)
    home: Peer = dataclasses.field(default_factory=Peer)


@dataclasses.dataclass
class ToldTls:
    """The certificate."""

    cert: str = ""


@dataclasses.dataclass
class ToldServer:
    port: Annotated[int, cf.Doc("The port")] = 80
    tls: ToldTls = section(ToldTls)  # noqa: RUF009


@dataclasses.dataclass
class Elsewhere:
    """Its keys are another table's."""
    port: int = cf.setting("external.port", 80)


@dataclasses.dataclass
class Holder:
    server: Elsewhere = dataclasses.field(default_factory=Elsewhere)


@dataclasses.dataclass
class MaybeItem:
    tags: list[str] | None = None


@dataclasses.dataclass
class Maybe:
    tags: list[str] | None = None
    items: list[MaybeItem] = dataclasses.field(default_factory=list)


@dataclasses.dataclass
class ToldTool:
    server: Annotated[ToldServer, cf.Doc("Where it listens")] = section(ToldServer)  # noqa: RUF009
    other: ToldServer = section(ToldServer)  # noqa: RUF009
    peers: list[ToldTls] = dataclasses.field(default_factory=list)
    dump: Annotated[bool, cf.Hidden] = False


class Loading(unittest.TestCase):
    maxDiff = None

    def test_the_defaults_are_the_fields(self):
        s = cf.load(Whole, builder=of({"token": "t"}))
        self.assertEqual(s, Whole("t"))
        self.assertIsNone(s.limit)
        self.assertEqual(s.web.timeout, datetime.timedelta(seconds=30))

    def test_every_type_is_read(self):
        s = cf.load(Whole, builder=of({
            "token": "t", "web.port": "81", "web.ratio": "2.5", "web.timeout": "1h30m",
            "web.tls.cert": "/etc/x.pem", "web.tls.enabled": "true", "mode": "fast",
            "level": "debug", "colour": "GREEN", "hosts.count": "2", "hosts.0": "b", "hosts.1": "c",
            "ports.count": "1", "ports.0": "7", "levels.0": "info", "limit": "5", "label": "L"}))
        self.assertEqual(s, Whole(
            "t", Web(81, 2.5, datetime.timedelta(hours=1, minutes=30),
                     Tls(pathlib.Path("/etc/x.pem"), True)),
            "fast", Level.DEBUG, Colour.GREEN, ["b", "c"], [7], [Level.INFO], 5, "L"))
        self.assertIsInstance(s.web.tls.cert, pathlib.Path)

    def test_what_is_refused_names_its_key(self):
        for key, value in (("web.port", "0"), ("web.port", "x"), ("web.ratio", "-1"),
                           ("web.timeout", "soon"), ("mode", "slow"), ("level", "INFO"),
                           ("colour", "2"), ("limit", "many"), ("web.tls.enabled", "perhaps")):
            with self.subTest(key=key, value=value), self.assertRaises(cf.Error) as e:
                cf.load(Whole, builder=of({"token": "t", key: value}))
            self.assertEqual(e.exception.key, key)
        with self.assertRaises(cf.Error) as e:
            cf.load(Whole, builder=of({"token": "t", "ports.count": "1", "ports.0": "10"}))
        self.assertTrue(e.exception.key.startswith("ports"))

    def test_a_field_without_a_default_is_required(self):
        with self.assertRaises(cf.Error) as e:
            cf.load(Whole, builder=cf.Builder())
        self.assertEqual(e.exception.key, "token")

    def test_a_secret_is_shown_nowhere(self):
        s = cf.load(Whole, builder=of({"token": "MARKER-3391"}))
        self.assertEqual(s.token, "MARKER-3391")
        self.assertNotIn("MARKER", repr(s))
        cfg = cf.define(of({"token": "MARKER-3391"}), Whole).create()
        self.assertNotIn("MARKER", cfg.explain("token") + cfg.inspect())

    def test_the_command_line_and_the_environment(self):
        # In a child process, as in Credentials: the library's own runtime
        # does not always see a change of os.environ on Windows.
        child = (
            "import dataclasses, os, sys\n"
            "sys.path.insert(0, os.environ['LOAD_SRC'])\n"
            "import configforge as cf\n"
            "@dataclasses.dataclass\n"
            "class Few:\n"
            "    token: str\n"
            "    port: int = 80\n"
            "    name: str = 'n'\n"
            "s = cf.load(Few, app='loaded', argv=['loaded', '--port=83'])\n"
            "print(s.token, s.port, s.name)\n"
        )
        env = dict(os.environ, LOAD_SRC=sys.path[0], LOADED_PORT="82", LOADED_TOKEN="e")
        out = subprocess.run([sys.executable, "-c", child], env=env,
                             capture_output=True, text=True, check=True)
        self.assertEqual(out.stdout.split(), ["e", "83", "n"])
        with self.assertRaises(cf.Error):
            cf.load(Whole, app="loaded", argv=["loaded", "--token=t", "--web.prot=83"])
        with self.assertRaises(TypeError):
            cf.load(Whole, app="loaded", builder=cf.Builder())

    def test_the_command_line(self):
        @dataclasses.dataclass
        class Job:
            source: Annotated[str, cf.Argument]
            verbose: Annotated[int, cf.Alias("v"), cf.Counted] = 0
            port: Annotated[int, cf.Alias("p"), cf.Alias("listen")] = 80
            files: Annotated[list[str], cf.Argument] = dataclasses.field(
                default_factory=list)

        def run(*argv):
            b = cf.define(cf.Builder(), Job).cli("cli", rank.CLI, ["prog", *argv])
            with b.create() as cfg:
                return cf.read(cfg, Job)

        self.assertEqual(run("a", "-vvp8080", "b", "c", "-v"), Job("a", 3, 8080, ["b", "c"]))
        self.assertEqual(run("--", "-a").source, "-a")
        self.assertEqual(run("a", "--listen", "9").port, 9)
        with self.assertRaisesRegex(cf.Error, "source"):
            run()

        b = cf.Builder().define_int("n", 1).alias("n", "n").define_text("t", "").argument("t")
        with b.cli("cli", rank.CLI, ["prog", "x", "-n3"]).create() as cfg:
            self.assertEqual((cfg["n"], cfg["t"]), (3, "x"))
        b = cf.Builder().define_text("t", "").argument("t")
        with self.assertRaisesRegex(cf.Error, "one argument too many"):
            b.cli("cli", rank.CLI, ["prog", "x", "y"]).create()

    def test_the_usage(self):
        with cf.define(cf.Builder(), ToldTool).create() as cfg:
            text = cfg.usage("tool", "TOOL_")
        self.assertIn("Usage: tool [options]\n\nOptions:\n  --other.port <int>\n", text)
        self.assertIn("\n\n[server] Where it listens\n  --server.port <int>\n"
                      "        The port\n        default 80; env TOOL_SERVER_PORT\n", text)
        self.assertIn("\n[server.tls] The certificate.\n", text)
        self.assertIn("\n[peers.<n>] The certificate.\n", text)
        self.assertNotIn("Server(", text)
        self.assertNotIn("dump", text)

        b = cf.Builder().define_int("a.n", 1).define_int("x", 1, flags=flag.HIDDEN)
        with b.describe("a", "One").create() as cfg:
            self.assertEqual(cfg.usage("t"), "Usage: t [options]\n\n[a] One\n"
                             "  --a.n <int>\n        default 1\n")

    def test_a_section_with_no_key_of_its_own(self):
        with cf.define(cf.Builder(), Holder).create() as cfg:
            self.assertEqual(cf.read(cfg, Holder).server.port, 80)
            self.assertNotIn("another table's", cfg.usage("t"))

    def test_none_and_an_empty_list(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "a.json")

            def opened():
                return cf.define(cf.Builder().overrides("user", path), Maybe).create()

            for s in (Maybe([], [MaybeItem([])]), Maybe(),
                      Maybe(["x"], [MaybeItem(["y"]), MaybeItem([])])):
                with opened() as cfg, cf.edit(cfg, "user") as e:
                    e.put(s)
                with opened() as cfg:
                    self.assertEqual(cf.read(cfg, Maybe), s)
                    e = cf.edit(cfg, "user").put(s)
                    self.assertEqual(len(e), 0)
                    e.abort()

    def test_none_is_absent(self):
        @dataclasses.dataclass
        class Spare:
            n: int
            port: int | None = 80
            host: str | None = None
            tags: list[str] | None = None

        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "a.json")
            for text, want in (('{"n": 1, "port": null, "host": null, "tags": null}', Spare(1)),
                               ('{"n": 1, "port": 2, "tags": ["x"]}', Spare(1, 2, None, ["x"])),
                               ('{"n": null}', None)):
                with open(path, "w", encoding="utf-8") as f:
                    f.write(text)
                b = cf.define(cf.Builder().file("f", rank.USER_FILE, path), Spare)
                if want is None:
                    with self.assertRaisesRegex(cf.Error, "null where int"):
                        b.create()
                    continue
                with b.create() as cfg:
                    self.assertEqual(cf.read(cfg, Spare), want)

    def test_written_back(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "window.json")

            def opened():
                b = cf.Builder().overrides("user", path)
                return cf.define(b, Window, under="ui").create()

            cfg = opened()
            w = cf.read(cfg, Window, under="ui")
            e = cf.edit(cfg, "user").put(w, under="ui")
            self.assertEqual(len(e), 0)
            e.abort()
            w.token, w.width, w.verb = "hunter2", 800, Verb.BUILD
            w.wait = datetime.timedelta(milliseconds=1500)
            w.recent, w.peers = ["a", "b"], [Peer("h", 0.1), Peer("i")]
            w.by, w.labels = {"x": Peer("j", 2)}, {"k": "v", "l": "w"}
            w.home.load = 1.25
            with cf.edit(cfg, "user") as e:
                e.put(w, under="ui")
            del cfg
            cfg = opened()
            again = cf.read(cfg, Window, under="ui")
            self.assertEqual(again, w)
            self.assertEqual(cfg.where("ui.home.host"), "default")

            again.token, again.recent, again.labels = None, ["b"], {"l": "w"}
            again.peers.pop(0)
            with cf.edit(cfg, "user") as e:
                e.put(again, under="ui")
            self.assertEqual(cf.read(opened(), Window, under="ui"), again)

            with cf.edit(opened(), "user") as e:  # the last one is what is written
                more = dataclasses.replace(again, width=1, recent=["q", "r", "s"],
                                           labels={"l": "x", "m": "y"})
                e.put(more, under="ui").put(again, under="ui")
                self.assertEqual(len(e), 0)

            for field, value in (("labels", {"a.b": "x"}), ("recent", [None]),
                                 ("wait", datetime.timedelta(microseconds=1))):
                bad = dataclasses.replace(again, **{field: value})
                with self.assertRaises(ValueError):
                    cf.edit(cfg, "user").put(bad, under="ui")
            with self.assertRaises(TypeError):
                cf.edit(cfg, "user").put(dataclasses.replace(again, width="800"), under="ui")

    def test_commands(self):
        @dataclasses.dataclass
        class Tool:
            command: Annotated[typing.Literal["serve", "build"], cf.Command]
            verbose: bool = False

        @dataclasses.dataclass
        class Serve:
            root: Annotated[str, cf.Argument]
            port: Annotated[int, cf.Alias("p")] = 80

        @dataclasses.dataclass
        class Build:
            path: Annotated[str, cf.Alias("p")] = "out"

        parts = {"serve": Serve, "build": Build}

        def run(*argv):
            b = cf.define(cf.Builder(), Tool)
            for name, part in parts.items():
                cf.define(b, part, under=name)
            with b.cli("cli", rank.CLI, ["prog", *argv]).create() as cfg:
                tool = cf.read(cfg, Tool)
                return tool, cf.read(cfg, parts[tool.command], under=tool.command)

        self.assertEqual(run("serve", "-p", "81", "www"), (Tool("serve"), Serve("www", 81)))
        self.assertEqual(run("build", "--path=x", "--verbose"), (Tool("build", True), Build("x")))
        with self.assertRaisesRegex(cf.Error, "serve.root"):
            run("serve")
        with self.assertRaisesRegex(TypeError, "one of some texts"):
            @dataclasses.dataclass
            class Bad:
                command: Annotated[str, cf.Command] = ""
            cf.define(cf.Builder(), Bad)

    def test_a_path_relative_to_its_file(self):
        @dataclasses.dataclass
        class Paths:
            data: Annotated[str, cf.FileRelative] = "here"
            more: Annotated[list[str], cf.FileRelative] = dataclasses.field(
                default_factory=list)
            none: Annotated[str, cf.FileRelative] = "here"

        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "f.toml")
            with open(path, "w", encoding="utf-8") as f:
                f.write("data = \"x\"\nmore = [\"y\", \"/z\"]\n")
            b = cf.define(cf.Builder(), Paths).file("f", rank.USER_FILE, path)
            with b.create() as cfg:
                p = cf.read(cfg, Paths)
            self.assertEqual(p.data, path[:-len("f.toml")] + "x")
            self.assertEqual(p.more, [path[:-len("f.toml")] + "y", "/z"])
            self.assertEqual(p.none, "here")

    def test_a_part_of_a_file(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "pyproject.toml")
            with open(path, "w", encoding="utf-8") as f:
                f.write("[tool.Other]\nA = 1\n[tool.app]\nsize = 9\n")
            b = cf.Builder().file("f", rank.USER_FILE, path, part="tool.app",
                                  under="cache")
            with b.create() as cfg:
                self.assertEqual(cfg["cache.size"], 9)
            with self.assertRaises(cf.Error):
                cf.Builder().file("f", rank.USER_FILE, path, part="tool.app.size").create()

    def test_under_a_key(self):
        b = of({"cache.a.host": "a", "cache.b.host": "b", "cache.b.port": "9"})
        cf.define(b, Upstream, under="cache.a")
        cf.define(b, Upstream, under="cache.b")
        with b.unknown(cf.UNKNOWN_REJECT).create() as cfg:
            self.assertEqual(cf.read(cfg, Upstream, under="cache.a"), Upstream("a"))
            self.assertEqual(cf.read(cfg, Upstream, under="cache.b"), Upstream("b", 9))
        with self.assertRaises(cf.Error) as e:
            cf.define(cf.Builder(), Upstream, under="cache.c").create()
        self.assertEqual(e.exception.key, "cache.c.host")

    def test_names_that_the_user_picks(self):
        s = cf.load(Fleet, builder=of({
            "server.beta.host": "b", "server.alpha.host": "a", "server.alpha.port": "9",
            "server.beta.path.count": "1", "server.beta.path.0.name": "/",
            "labels.one": "1", "tokens.t": "MARKER-3391", "far.x.name": "y"}))
        self.assertEqual(s.server, {"alpha": Upstream("a", 9),
                                    "beta": Upstream("b", path=[Path("/")])})
        self.assertEqual((s.labels, s.far, s.other), ({"one": 1}, {"x": Path("y")}, None))
        self.assertEqual(s.tokens["t"], "MARKER-3391")
        self.assertNotIn("MARKER", repr(s))
        self.assertEqual(cf.load(Fleet, builder=cf.Builder()), Fleet({}, {}, {}))
        for values, key in (({"server.a.port": "1"}, "server.a.host"),
                            ({"labels.a": "10"}, "labels.a"),
                            ({"server.a.host": "a", "server.a.nope": "1"}, "server.a.nope")):
            with self.subTest(key=key), self.assertRaises(cf.Error) as e:
                cf.load(Fleet, builder=of(values).unknown(cf.UNKNOWN_REJECT))
            self.assertEqual(e.exception.key, key)
        with self.assertRaisesRegex(TypeError, "a Knot inside itself"):
            cf.load(Knot, builder=cf.Builder())

    def test_a_type_the_contract_cannot_hold(self):
        def one(tp, default=dataclasses.MISSING):
            f = dataclasses.field() if default is dataclasses.MISSING else dataclasses.field(default=default)
            return dataclasses.make_dataclass("One", [("x", tp, f)])

        for tp in (dict, Dict[int, int], Dict[str, List[int]],
                   Annotated[Dict[str, Tls], cf.Range(1, 2)], bytes, Union[int, str], List[List[int]], list, Literal[1, 2],
                   Optional[Tls], Annotated[int, cf.Secret], Annotated[str, cf.Range(1, 2)],
                   Annotated[List[int], cf.Range(1)]):
            with self.subTest(tp=tp), self.assertRaises(TypeError) as e:
                cf.load(one(tp), builder=cf.Builder())
            self.assertIn("One.x", str(e.exception))
        with self.assertRaises(ValueError):
            cf.load(one(datetime.timedelta, datetime.timedelta(microseconds=1)), builder=cf.Builder())
        with self.assertRaises(TypeError):
            cf.load(int, builder=cf.Builder())

    def test_a_default_outside_the_contract(self):
        @dataclasses.dataclass
        class Off:
            x: Annotated[int, cf.Range(1, 5)] = 9

        with self.assertRaises(cf.Error) as e:
            cf.load(Off, builder=cf.Builder())
        self.assertEqual(e.exception.key, "x")

    def test_a_check_of_the_programs_own(self):
        def load(*argv):
            return cf.load(Own, app="app", argv=["app", *argv])

        got = load("--port=80", "--wait=2s", "--more=2", "--more=4", "--open=6")
        self.assertEqual((got.port, got.more, got.open), (80, [2, 4], 6))
        self.assertIsNone(load().open)
        for arg, key, words in (("--port=81", "port", "81 is an odd port"),
                                ("--port=70001", "port", "outside"),
                                ("--wait=1h", "wait", "refused by the program"),
                                ("--name=a-b", "name", "refused by the program"),
                                ("--more=3", "more", "3 is an odd port"),
                                ("--key=hush", "key", "refused by the program"),
                                ("--bug=true", "bug", "its check failed with KeyError")):
            with self.subTest(arg=arg), self.assertRaises(cf.Error) as e:
                load(arg)
            self.assertEqual(e.exception.key, key)
            self.assertIn(words, str(e.exception))
            self.assertNotIn("hush", str(e.exception))

        @dataclasses.dataclass
        class Off:
            port: Annotated[int, cf.Check(even)] = 81

        with self.assertRaises(cf.Error) as e:
            cf.load(Off, builder=cf.Builder())
        self.assertIn("its own check", str(e.exception))

    def test_a_check_that_is_left(self):
        @dataclasses.dataclass
        class Left:
            port: Annotated[int, cf.Check(leave)] = 1

        for text, left in (("7", KeyboardInterrupt), ("9", SystemExit)):
            with self.assertRaises(left):
                cf.load(Left, builder=of({"port": text}))
        c = cf.define(of({"port": "2"}), Left).create()
        with self.assertRaises(KeyboardInterrupt):
            c.derive("d", {"port": "7"})
        self.assertEqual(c.derive("d", {"port": "3"})["port"], 3)

    def test_step_and_unique(self):
        @dataclasses.dataclass
        class Steps:
            block: Annotated[int, cf.Step(512)] = 4096
            sizes: Annotated[list[int], cf.Step(8), cf.Unique] = \
                dataclasses.field(default_factory=list)

        def load(*argv):
            return cf.load(Steps, app="cftest", argv=["cftest", *argv])

        self.assertEqual(load("--block=1024", "--sizes=8", "--sizes=16"), Steps(1024, [8, 16]))
        for argv, says in ((["--block=1000"], "1000 is not a multiple of 512"),
                           (["--sizes=12"], "12 is not a multiple of 8"),
                           (["--sizes=8", "--sizes=8"], "'sizes.1' has the value of 'sizes.0'")):
            with self.assertRaisesRegex(cf.Error, says):
                load(*argv)

        @dataclasses.dataclass
        class Text:
            a: Annotated[str, cf.Step(2)] = ""

        @dataclasses.dataclass
        class Zero:
            a: Annotated[int, cf.Step(0)] = 0

        @dataclasses.dataclass
        class One:
            a: Annotated[int, cf.Unique] = 0

        for of, says in ((Text, "a Step is for an int"), (Zero, "1 or more"),
                         (One, "Unique is for a list")):
            with self.assertRaisesRegex(TypeError, says):
                cf.load(of, app="cftest", argv=["cftest"])

    def test_format(self):
        s = cf.load(Formats, app="cftest", argv=["cftest", "--peers=10.0.0.1"])
        self.assertEqual(s, Formats(peers=["10.0.0.1"]))
        with self.assertRaisesRegex(cf.Error, "url: not in the format uri"):
            cf.load(Formats, app="cftest", argv=["cftest", "--url=example.org"])
        with self.assertRaisesRegex(cf.Error, "not in the format ipv4"):
            cf.load(Formats, app="cftest", argv=["cftest", "--peers=10.0.0.1", "--peers=here"])

        @dataclasses.dataclass
        class Unknown:
            a: Annotated[str, cf.Format("ipv5")] = ""

        @dataclasses.dataclass
        class Number:
            a: Annotated[int, cf.Format("uri")] = 1

        for of, says in ((Unknown, "no format is called 'ipv5'"), (Number, "is for a text")):
            with self.assertRaisesRegex(TypeError, says):
                cf.load(of, app="cftest", argv=["cftest"])
        with mock.patch("configforge._native.HAVE_ENV_NAME", False), \
                self.assertRaisesRegex(RuntimeError, "2.8"):
            cf.load(Formats, app="cftest", argv=["cftest"])

    def test_checks_of_earlier_builds(self):
        """A snapshot of a Live has its checks as long as it is there."""
        port = ["2"]

        def build():
            @dataclasses.dataclass
            class Even:
                port: Annotated[int, cf.Check(lambda v: v % 2 == 0)] = 2

            return cf.define(of({"port": port[0]}), Even)

        live = cf.Live(cf.Mode.MANUAL, build)
        first = live.get()
        port[0] = "7"
        with self.assertRaises(cf.Error):
            live.reload()
        gc.collect()
        self.assertEqual(live.get().derive("d", {"port": "4"})["port"], 4)
        port[0] = "8"
        live.reload()
        gc.collect()
        self.assertEqual(first.derive("d", {"port": "6"})["port"], 6)
        with self.assertRaises(cf.Error):
            first.derive("d", {"port": "5"})
        live.close()

    def test_marks_a_section_cannot_have(self):
        def factory(tp):
            return list if typing.get_origin(typing.get_args(tp)[0]) is list else In

        for tp in (Annotated[In, cf.Secret], Annotated[In, cf.Range(1, 2)],
                   Annotated[In, cf.Check(len)], Annotated[list[In], cf.Secret],
                   Annotated[list[In], cf.Check(len)]):
            out = dataclasses.make_dataclass(
                "Out", [("server", tp, dataclasses.field(default_factory=factory(tp)))])
            with self.assertRaises(TypeError) as e:
                cf.load(out, builder=cf.Builder())
            self.assertIn("Out.server", str(e.exception))

        counted = setting("srv", None, range=(1, 2))

        @dataclasses.dataclass
        class Many:
            server: list[In] = counted

        with self.assertRaises(cf.Error) as e:
            cf.load(Many, builder=of({"srv.count": "3"}))
        self.assertIn("outside 1..2", str(e.exception))

    def test_a_list_of_a_dataclass(self):
        def load(text):
            with tempfile.TemporaryDirectory() as d:
                path = pathlib.Path(d, "b.json")
                path.write_text(text, encoding="utf-8")
                b = cf.Builder().unknown(cf.UNKNOWN_REJECT).read(str(path))
                return cf.load(Balancer, builder=b)

        got = load('{"upstream": [{"host": "a", "tags": ["p", "q"], "secret": "s",'
                   ' "path": [{"name": "/"}, {"name": "/x", "max": 3}]},'
                   ' {"host": "b", "port": 9, "wait": "2s"}]}')
        second = datetime.timedelta(seconds=1)
        self.assertEqual(got, Balancer([
            Upstream("a", tags=["p", "q"], path=[Path("/"), Path("/x", 3)], secret="s"),
            Upstream("b", 9, 2 * second)]))
        for text, key in (('{"upstream": [{"host": "a"}, {}]}', "upstream.1.host"),
                          ('{"upstream": [{"host": "a", "port": 0}]}', "upstream.0.port"),
                          ('{"upstream": [{"host": "a", "prt": 1}]}', "upstream.0.prt"),
                          ('{"upstream": []}', "upstream.count"),
                          ("{}", "upstream.count")):
            with self.subTest(text=text), self.assertRaises(cf.Error) as e:
                load(text)
            self.assertEqual(e.exception.key, key)

        @dataclasses.dataclass
        class Full:
            up: list[Path] = dataclasses.field(default_factory=lambda: [Path("/")])

        with self.assertRaises(TypeError):
            cf.load(Full, builder=cf.Builder())
        with self.assertRaisesRegex(TypeError, "each: a Tree inside itself"):
            cf.load(Tree, builder=cf.Builder())

    def test_the_ends_of_a_lists_range_may_be_equal(self):
        @dataclasses.dataclass
        class Five:
            x: list[Annotated[int, cf.Range(5, 5)]]
            zero: list[Annotated[int, cf.Range(0, 0)]] = dataclasses.field(default_factory=list)
            y: int = cf.setting("y", 7, range=(7, 7))
            z: list[int] = cf.setting("z", None, range=(3, 3))  # noqa: RUF009

        self.assertEqual(cf.load(Five, app="app", argv=["app", "--x=5"]).x, [5])
        for bad in (["--x=1"], ["--x=5", "--zero=1"], ["--x=5", "--y=1"],
                    ["--x=5", "--z=1"]):
            with self.assertRaises(cf.Error):
                cf.load(Five, app="app", argv=["app", *bad])

    def test_a_duration_that_no_timedelta_holds(self):
        @dataclasses.dataclass
        class Wait:
            wait: datetime.timedelta = datetime.timedelta(seconds=1)

        with self.assertRaises(cf.Error) as e:
            cf.load(Wait, app="app", argv=["app", "--wait=1000000000d"])
        self.assertEqual((e.exception.key, e.exception.name), ("wait", "convert"))
        self.assertIn("argv[1]: wait: the duration is too long", str(e.exception))

    def test_dates_are_pythons_own(self):
        utc = datetime.timezone.utc

        @dataclasses.dataclass
        class Job:
            at: datetime.datetime = datetime.datetime(2026, 1, 1, tzinfo=utc)
            day: datetime.date = datetime.date(2026, 1, 1)
            hour: datetime.time = datetime.time(7, 30)
            days: list[datetime.date] = dataclasses.field(default_factory=list)

        s = cf.load(Job, app="app", argv=["app"])
        self.assertEqual((s.at, s.day, s.hour), (Job.at, Job.day, Job.hour))
        three = datetime.timezone(datetime.timedelta(hours=3))
        for text, want in (("2026-12-27T10:20:30Z", datetime.datetime(2026, 12, 27, 10, 20, 30, 0, utc)),
                           ("2026-12-27T10:20:30.5+03:00",
                            datetime.datetime(2026, 12, 27, 10, 20, 30, 500000, three)),
                           ("2026-12-27T10:20:30.123456789z",
                            datetime.datetime(2026, 12, 27, 10, 20, 30, 123456, utc)),
                           ("2026-12-27 10:20:30", datetime.datetime.fromisoformat("2026-12-27T10:20:30"))):
            s = cf.load(Job, app="app", argv=["app", "--at=" + text])
            self.assertEqual((s.at, s.at.tzinfo is None), (want, want.tzinfo is None))
        s = cf.load(Job, app="app", argv=["app", "--day=2024-02-29", "--hour=23:59:59.25",
                                          "--days=2026-01-02", "--days=2026-01-03"])
        self.assertEqual((s.day, s.hour), (datetime.date(2024, 2, 29),
                                           datetime.time(23, 59, 59, 250000)))
        self.assertEqual(s.days, [datetime.date(2026, 1, 2), datetime.date(2026, 1, 3)])
        for bad in ("--at=soon", "--day=2026-02-30", "--day=2026-12-27T10:00", "--day=20261227",
                    "--hour=25:00"):
            with self.assertRaises(cf.Error, msg=bad) as e:
                cf.load(Job, app="app", argv=["app", bad])
            self.assertEqual((e.exception.key, e.exception.name),
                             (bad[2:].split("=")[0], "convert"))
            self.assertIn("argv[1]", str(e.exception))

    def test_a_list_is_new_each_time(self):
        a, b = (cf.load(Whole, builder=of({"token": "t"})) for _ in range(2))
        a.hosts.append("z")
        self.assertEqual(b.hosts, ["a"])

    def test_the_doc_is_the_contracts(self):
        cfg = cf.define(of({"token": "t"}), Whole).create()
        self.assertIn("The port to listen on.", cfg.schema("t"))

    def test_a_config_ends_with_its_block(self):
        with of({"a": "1"}).create() as cfg:
            self.assertEqual(cfg["a"], 1)
        self.assertNotIn("a", cfg)
        self.assertEqual(cfg.keys(), [])


class Reloading(unittest.TestCase):
    def setUp(self):
        self.path = os.path.join(WORK, "py_live.ini")
        with open(self.path, "w") as f:
            f.write("[server]\nport = 8080\n")

    def build(self):
        return cf.define(cf.Builder().file("app.ini", rank.USER_FILE, self.path), Settings)

    def write(self, text):
        with open(self.path, "w") as f:
            f.write(text)

    def test_approve_restart_and_refuse(self):
        with cf.Live(cf.Mode.APPROVE, self.build) as live:
            self.assertEqual(live.generation, 1)
            self.write("[server]\nport = 9443\n[app]\ndebug = true\n")
            self.assertEqual(live.poll(), cf.Reload.PENDING)
            self.assertIs(live.get().app.debug, False, "not before approval")
            self.assertIs(live.pending.app.debug, True)
            self.assertEqual(live.approve(), cf.Reload.SWAPPED)
            cfg = live.get()
            self.assertIs(cfg.app.debug, True)
            self.assertEqual(cfg.server.port, 8080, "the port waits for a restart")
            self.assertEqual(live.restarts, ["server.port"])
            self.assertRegex(cfg.explain("server.port"), r"running +8080 +selected")
            self.write("[app]\nworkers = lots\n")
            with self.assertRaises(cf.Error) as e:
                live.poll()
            self.assertIn("lots", str(e.exception))
            self.assertIs(live.get().app.debug, True, "still serving")
            st = live.status
            self.assertEqual((st.generation, st.reloads, st.failures, st.pending), (2, 2, 1, False))
            self.assertIsNone(st.last)
            self.assertIn("lots", st.last_error.message)
        self.assertEqual(cfg.server.port, 8080, "a snapshot outlives its Live")

    def test_probation_and_rollback(self):
        healthy = [True]

        def health(cfg):
            if not healthy[0]:
                raise RuntimeError(f"upstream answered 503 with debug={cfg.app.debug}")
            return True

        with cf.Live(cf.Mode.AUTO, self.build, probation=2, health=health) as live:
            self.write("[app]\ndebug = true\n")
            self.assertEqual(live.poll(), cf.Reload.SWAPPED)
            self.assertTrue(live.status.probation)
            self.assertEqual(live.rollback("errors doubled"), cf.Reload.ROLLED_BACK)
            self.assertIs(live.get().app.debug, False, "back to the snapshot before")
            self.assertEqual(live.poll(), cf.Reload.UNCHANGED,
                             "the file it rolled back from does not come back")
            self.assertIs(live.get().app.debug, False)
            st = live.status
            self.assertEqual((st.rollbacks, st.probation, st.last), (1, False, cf.Reload.ROLLED_BACK))
            with self.assertRaises(cf.Error):
                live.rollback()
            self.assertEqual(live.reload(), cf.Reload.SWAPPED, "asked for, it is a retry")
            healthy[0] = False
            self.assertEqual(live.poll(), cf.Reload.ROLLED_BACK, "the health function says no")
            self.assertIs(live.get().app.debug, False)
            healthy[0] = True
            self.write("[app]\nworkers = 3\n")
            self.assertEqual(live.poll(), cf.Reload.SWAPPED)
            self.assertTrue(live.confirm())
            self.assertFalse(live.status.probation)
            self.assertFalse(live.confirm(), "nothing left to confirm")

    def test_reloads_do_not_keep_every_builds_strings(self):
        with cf.Live(cf.Mode.MANUAL, self.build) as live:
            for _ in range(50):
                live.reload()
            self.assertLessEqual(len(live._kept), 1)
            self.assertIs(live.get().app.debug, False)

    def test_a_build_that_raises(self):
        calls = []

        def build():
            calls.append(1)
            if len(calls) > 1:
                raise ValueError("no builder today")
            return cf.Builder()

        with cf.Live(cf.Mode.MANUAL, build) as live:
            with self.assertRaises(cf.Error) as e:
                live.reload()
            self.assertIsInstance(e.exception.__cause__, ValueError)

    def test_readers_on_threads(self):
        with cf.Live(cf.Mode.MANUAL, self.build) as live:
            seen = set()

            def reader():
                for _ in range(500):
                    seen.add(live.get().app.debug)

            threads = [threading.Thread(target=reader) for _ in range(4)]
            for t in threads:
                t.start()
            for i in range(50):
                self.write("[app]\ndebug = {}\n{}".format("true" if i % 2 else "false", "#" * i))
                live.reload()
            for t in threads:
                t.join()
            self.assertTrue(seen <= {True, False})


class Editing(unittest.TestCase):
    def test_an_edit_is_checked_at_commit(self):
        cfg = server_cfg()
        e = cf.edit(cfg, "file")
        e["server.port"] = 9443
        e["server.host"] = "web2"
        del e["tls.enabled"]
        self.assertEqual(len(e), 3)
        with self.assertRaises(cf.Error) as x:
            e.commit("note")
        self.assertIn("cannot be written", str(x.exception))
        with self.assertRaises(RuntimeError):
            e.commit()

    def test_a_note_that_is_refused_leaves_the_edit(self):
        e = cf.edit(server_cfg(), "file")
        e["server.port"] = 9443
        with self.assertRaises(ValueError):
            e.commit("a\0b")
        self.assertEqual(len(e), 1)
        e.abort()

    def test_a_block_that_raises_writes_nothing(self):
        cfg = server_cfg()
        with self.assertRaises(KeyError), cf.edit(cfg, "file") as e:
            e.set("server.port", 1)
            raise KeyError("stop")
        with self.assertRaises(TypeError):
            cf.edit(cfg, "file").set("server.port", [1])


class Logging(unittest.TestCase):
    class Capture(logging.Handler):
        def __init__(self):
            super().__init__(logging.DEBUG)
            self.records = []

        def emit(self, record):
            self.records.append(record)

    def setUp(self):
        self.cap = self.Capture()
        self.logger = logging.getLogger("configforge.test")
        self.logger.addHandler(self.cap)
        self.logger.setLevel(logging.DEBUG)

    def tearDown(self):
        self.logger.removeHandler(self.cap)

    def test_a_warning_is_a_log_record(self):
        cfg = (cf.Builder()
               .memory("file", rank.USER_FILE, {"server.prot": "1"})
               .define_int("server.port", 8080, 1, 65535)
               .unknown(cf.UNKNOWN_WARN)
               .log(self.logger)
               .create())
        self.assertEqual(cfg.server.port, 8080)
        r = [x for x in self.cap.records if getattr(x, "cf_event", None) == "unknown-key"]
        self.assertEqual(len(r), 1)
        self.assertEqual(r[0].levelno, logging.WARNING)
        self.assertEqual(r[0].cf_key, "server.prot")
        self.assertIn("unknown key", r[0].getMessage())

    def test_reloads_are_logged(self):
        values = {"server.port": "8080"}

        def build():
            return (cf.Builder().memory("m", rank.USER_FILE, dict(values))
                    .define_int("server.port", 80, 1, 65535, flag.RESTART))

        with cf.Live(cf.Mode.MANUAL, build, logger=self.logger, level=logging.DEBUG) as live:
            values["server.port"] = "9443"
            live.reload()
            now = live.get().fingerprint
        events = [getattr(x, "cf_event", None) for x in self.cap.records]
        self.assertIn("reload", events)
        self.assertIn("restart-pending", events)
        reload = [x for x in self.cap.records if getattr(x, "cf_event", None) == "reload"][-1]
        self.assertEqual(reload.cf_fingerprint, now, "the reload names the new fingerprint")
        # The port is RESTART: readers keep 8080, so what they see - and with
        # it the fingerprint - is what it was.
        self.assertEqual(reload.cf_previous, now, "a pinned change leaves it as it was")
        self.assertRegex(now, r"^fnv1a:[0-9a-f]{16}$")

    def test_fingerprint_counts_a_secret_by_digest(self):
        def cfg(secret, port):
            return (cf.Builder()
                    .memory("m", rank.USER_FILE, {"db.password": secret, "port": port})
                    .define_text("db.password", None, flag.SENSITIVE)
                    .define_int("port", 1, 1, 65535)
                    .create())

        a = cfg("hunter2", "80")
        self.assertEqual(a.fingerprint, cfg("hunter2", "80").fingerprint)
        self.assertNotEqual(a.fingerprint, cfg("hunter3", "80").fingerprint)
        self.assertNotEqual(a.fingerprint, cfg("hunter2", "81").fingerprint)
        self.assertNotEqual(a.fingerprint, f"fnv1a:{a.digest:016x}",
                            "the digest hashes the secret itself; the fingerprint does not")


class Library(unittest.TestCase):
    def test_version_and_features(self):
        self.assertTrue(cf.version().startswith(cf.__version__))
        self.assertTrue(cf.has_feature("ini"))
        self.assertFalse(cf.has_feature("no-such-thing"))


RSP_CHILD = (
    "import os, sys\n"
    "sys.path.insert(0, os.environ['RSP_SRC'])\n"
    "import configforge as cf\n"
    "b = cf.Builder.app('rsp')\n"
    "if os.environ['RSP_ON'] == '1':\n"
    "    b.response_files()\n"
    "try:\n"
    "    print('ok', b.create().get('rsp.key'))\n"
    "except cf.Error as e:\n"
    "    print('err', e)\n"
)


@unittest.skipUnless(native.HAVE_RESPONSE_FILES, "library with response_files")
class ResponseFiles(unittest.TestCase):
    """Response files are opt-in. Run in a child process because on Windows
    the library reads the process's real command line, not a list made up
    here."""

    def child(self, on, path):
        env = dict(os.environ, RSP_SRC=sys.path[0], RSP_ON="1" if on else "0")
        out = subprocess.run([sys.executable, "-c", RSP_CHILD, "@" + path], env=env,
                             capture_output=True, text=True, check=True)
        return out.stdout.strip()

    def test_off_by_default_and_on_when_asked(self):
        path = os.path.join(WORK, "rsp_args.txt")
        with open(path, "w") as f:
            f.write("--rsp.key=from-file\n")
        absent = os.path.join(WORK, "rsp_absent.txt")
        self.assertEqual(self.child(False, path), "ok None", "the file is not read")
        self.assertEqual(self.child(False, absent), "ok None", "and a missing one is fine")
        self.assertEqual(self.child(True, path), "ok from-file")
        refused = self.child(True, absent)
        self.assertTrue(refused.startswith("err ") and "rsp_absent" in refused, refused)

    def test_a_builder_with_no_command_line_takes_it_harmlessly(self):
        cf.Builder().response_files().response_files().create()

    def test_a_library_without_the_switch(self):
        with mock.patch("configforge._native.HAVE_RESPONSE_FILES", False),                 self.assertRaisesRegex(RuntimeError, "no response-file switch"):
            cf.Builder().response_files()


CRED_CHILD = (
    "import os, sys\n"
    "sys.path.insert(0, os.environ['CRED_SRC'])\n"
    "import configforge as cf\n"
    "b = cf.Builder().credentials(None, cf.rank.ENV, flags=int(os.environ['CRED_FLAGS']))\n"
    "try:\n"
    "    cfg = b.create()\n"
    "    print('ok', cfg.get('db.password'), cfg.get('token'))\n"
    "    print(cfg.explain('db.password'))\n"
    "except cf.Error as e:\n"
    "    print('err', e)\n"
)


@unittest.skipUnless(native.HAVE_CREDENTIALS, "library with credentials")
class Credentials(unittest.TestCase):
    """systemd's credentials. Run in a child process because the library
    reads the variable through the C runtime, which an os.environ change in
    this process does not always reach on Windows."""

    def child(self, directory, flags=0):
        env = dict(os.environ, CRED_SRC=sys.path[0], CRED_FLAGS=str(flags))
        env.pop("CREDENTIALS_DIRECTORY", None)
        if directory is not None:
            env["CREDENTIALS_DIRECTORY"] = directory
        out = subprocess.run([sys.executable, "-c", CRED_CHILD], env=env,
                             capture_output=True, text=True, check=True)
        return out.stdout.strip()

    def test_a_directory_of_credentials_loads_and_says_where_from(self):
        directory = os.path.join(WORK, "py_credentials")
        os.makedirs(directory, exist_ok=True)
        for name, text in (("db.password", "hunter2\n"), ("token", "abc")):
            with open(os.path.join(directory, name), "w") as f:
                f.write(text)
        out = self.child(directory)
        self.assertTrue(out.startswith("ok hunter2 abc"), out)
        self.assertIn("systemd credential", out)

    def test_unset_is_nothing_when_optional(self):
        out = self.child(None, cf.OPTIONAL)
        self.assertTrue(out.startswith("ok None None"), out)

    def test_unset_names_the_variable(self):
        out = self.child(None)
        self.assertTrue(out.startswith("err "), out)
        self.assertIn("CREDENTIALS_DIRECTORY", out)

    def test_a_library_without_the_source(self):
        with mock.patch("configforge._native.HAVE_CREDENTIALS", False),                 self.assertRaisesRegex(RuntimeError, "no credentials source"):
            cf.Builder().credentials(None, rank.ENV)


@unittest.skipUnless(native.HAVE_PREFERENCES, "library with the user defaults source")
@unittest.skipIf(sys.platform == "darwin", "macOS reads the defaults")
class Preferences(unittest.TestCase):
    """macOS's user defaults, which fail by name everywhere else."""

    def test_off_macos_building_with_the_source_fails_by_name(self):
        with self.assertRaisesRegex(cf.Error, "macOS's user defaults"):
            cf.Builder().preferences(None, rank.ENV, "com.example.app").create()

    def test_a_library_without_the_source(self):
        with mock.patch("configforge._native.HAVE_PREFERENCES", False),                 self.assertRaisesRegex(RuntimeError, "no user defaults source"):
            cf.Builder().preferences(None, rank.ENV, "com.example.app")


@unittest.skipUnless(native.HAVE_SCHEMA, "library with cf_builder_schema")
class Schema(unittest.TestCase):
    """The contract from a JSON Schema (Builder.schema, schema_file)."""

    TEXT = json.dumps({
        "$schema": "https://json-schema.org/draft/2020-12/schema",
        "type": "object",
        "properties": {"server": {"type": "object", "properties": {
            "port": {"type": "integer", "minimum": 1, "maximum": 65535, "default": 8080}}}},
    })

    def test_a_schema_defines_the_contract(self):
        cfg = cf.Builder().schema(self.TEXT, "s.json").create()
        self.assertEqual(cfg.get("server.port", 0, type=int), 8080)

    def test_a_value_outside_the_schema_is_refused_at_create(self):
        b = (cf.Builder().schema(self.TEXT, "s.json")
             .memory("m", rank.USER_FILE, {"server.port": 70000}))
        with self.assertRaisesRegex(cf.Error, "server.port"):
            b.create()

    def test_a_variable_of_a_chosen_name(self):
        def made(key):
            return (cf.Builder().define_int("server.port", 80, 1, 65535)
                    .env_name(key, "PORT")
                    .env("env", rank.ENV, "APP_", {"PORT": "9092"}).create())
        self.assertEqual(made("server.port").get("server.port", 0, type=int), 9092)
        with self.assertRaisesRegex(cf.Error, "server.prot"):
            made("server.prot")
        with mock.patch("configforge._native.HAVE_ENV_NAME", False), \
                self.assertRaises(RuntimeError):
            made("server.port")

    def test_a_schema_file(self):
        path = os.path.join(WORK, "s.schema.json")
        with open(path, "w", encoding="utf-8") as f:
            f.write(self.TEXT)
        cfg = cf.Builder().schema_file(path).create()
        self.assertEqual(cfg.get("server.port", 0, type=int), 8080)
        with self.assertRaises(cf.Error):
            cf.Builder().schema_file(os.path.join(WORK, "no-such.schema.json")).create()

    def test_a_library_without_the_calls(self):
        with mock.patch("configforge._native.HAVE_SCHEMA", False):
            with self.assertRaisesRegex(RuntimeError, "cf_builder_schema"):
                cf.Builder().schema(self.TEXT)
            with self.assertRaisesRegex(RuntimeError, "cf_builder_schema"):
                cf.Builder().schema_file("s.json")


class Profiles(unittest.TestCase):
    """A profile's settings in the file itself (D-301)."""

    def test_table(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "p.json")
            for table in ("profile", "envs"):
                with open(path, "w", encoding="utf-8") as f:
                    json.dump({"n": 1, table: {"live": {"n": 2}}}, f)
                for active, want in (("live", 2), ("", 1), (None, 1)):
                    b = cf.Builder().define_int("n", 0).profiles(active, table)
                    with b.file("file", cf.rank.USER_FILE, path).create() as c:
                        self.assertEqual(c["n"], want)
        with self.assertRaises(cf.Error):
            cf.Builder().profiles("../x").create()

    def test_file_by(self):
        """A file that a key's value chooses (D-302)."""
        with tempfile.TemporaryDirectory() as d:
            for name, size in (("a", 1), ("b", 2)):
                with open(os.path.join(d, name + ".json"), "w", encoding="utf-8") as f:
                    json.dump({"size": size}, f)
            for value, want in (("a", 1), ("b", 2)):
                b = cf.Builder().define_text("db", value)
                with b.file_by("db", os.path.join(d, "*.json"), under="c").create() as c:
                    self.assertEqual(c["c.size"], want)
            with self.assertRaisesRegex(cf.Error, "chosen by 'db'"):
                (cf.Builder().define_text("db", "none")
                 .file_by("db", os.path.join(d, "*.json")).create())


class Decoder(unittest.TestCase):
    """A text that the program decodes (D-300)."""

    def build(self, text, decode, **more):
        return (cf.Builder().memory("file", cf.rank.USER_FILE, {"key": text})
                .define_text("key", "", flags=flag.SENSITIVE if more.get("secret", True) else 0)
                .decoder("vault", decode, **more).create())

    def test_values(self):
        self.assertEqual(self.build("a ${vault::cba}", lambda t: t[::-1])["key"], "a abc")
        self.assertEqual(self.build("${vault::9}", lambda t: b"z" * 9000)["key"], "z" * 9000)
        self.assertEqual(self.build("${vault::x}", str.upper, secret=False)["key"], "X")

    def test_refused(self):
        def fails(text):
            raise ValueError(f"no such key: {text}")

        with self.assertRaises(cf.Error) as e:
            self.build("${vault::TOP}", fails)
        self.assertIn("ValueError", str(e.exception))
        self.assertNotIn("TOP", str(e.exception))
        self.assertEqual(e.exception.reason, "decoder")
        with self.assertRaises(cf.Error):
            self.build("${vault::x}", lambda t: 5.5)

    def test_interrupt(self):
        def stops(_text):
            raise KeyboardInterrupt

        with self.assertRaises(KeyboardInterrupt):
            self.build("${vault::x}", stops)


class SearchUp(unittest.TestCase):
    """A file looked for up to the project's root (D-298)."""

    def setUp(self):
        self.top = os.path.join(WORK, "py_search")
        self.deep = os.path.join(self.top, "p", "a", "b")
        os.makedirs(self.deep, exist_ok=True)
        os.makedirs(os.path.join(self.top, "p", ".git"), exist_ok=True)
        for path, text in (("app.ini", "9"), ("p/app.ini", "1"), ("p/a/x.ini", "2")):
            with open(os.path.join(self.top, path), "w", encoding="utf-8") as f:
                f.write(f"n = {text}\n")

    def found(self, files, roots=None):
        return (cf.Builder().define_int("n", 0, 0, 100)
                .search_up("project", files, start=self.deep, roots=roots, flags=cf.OPTIONAL)
                .create()["n"])

    def test_up_to_the_root(self):
        self.assertEqual(self.found(["app.ini"]), 1)
        self.assertEqual(self.found(["app.ini", "x.ini"]), 2)
        self.assertEqual(self.found(["app.ini"], ["b"]), 0)
        self.assertEqual(self.found(["app.ini"], ["no-such-marker"]), 0)

    def test_a_relative_directory_is_refused(self):
        with self.assertRaisesRegex(cf.Error, "absolute path"):
            cf.Builder().search_up("p", ["app.ini"], start="rel").create()

    def test_app_files(self):
        cfg = (cf.Builder().define_int("n", 3, 0, 100)
               .app_files("cf-no-such-program", "ini").create())
        self.assertEqual(cfg["n"], 3)
        with self.assertRaises(cf.Error):
            cf.Builder().app_files("..", "ini").create()


class NumberText(unittest.TestCase):
    """A number's literal, kept when the program asks (K-10a, D-241)."""

    def setUp(self):
        self.path = os.path.join(WORK, "py_number_text.json")
        with open(self.path, "w") as f:
            f.write('{"a": 6.62607015e-34}')

    def _build(self, keep):
        b = cf.Builder()
        if keep:
            b.numbers(keep_text=True)
        return b.file("n", rank.USER_FILE, self.path).create()

    def test_the_literal_is_kept_on_request(self):
        cfg = self._build(True)
        self.assertEqual(cfg.number_text("a"), "6.62607015e-34")
        self.assertIsNone(cfg.number_text("nope"))

    def test_nothing_is_kept_by_default(self):
        self.assertIsNone(self._build(False).number_text("a"))

    def test_a_number_past_the_range_is_its_text(self):
        with open(self.path, "w") as f:
            f.write('{"a": 123456789012345678901234567890}')
        cfg = (cf.Builder().numbers(overflow_text=True)
               .file("n", rank.USER_FILE, self.path).create())
        self.assertEqual(int(cfg.number_text("a")), 123456789012345678901234567890)

    def test_an_underflow_is_refused_on_request(self):
        with open(self.path, "w") as f:
            f.write('{"a": 1e-400}')
        b = (cf.Builder().numbers(refuse_underflow=True)
             .file("n", rank.USER_FILE, self.path))
        with self.assertRaises(cf.Error):
            b.create()


@unittest.skipUnless(native.HAVE_ENCODING, "library with another encoding by name")
class Encoding(unittest.TestCase):
    """A file in another encoding, named (Builder.file's encoding, D-108)."""

    def setUp(self):
        self.path = os.path.join(WORK, "py_encoding.ini")
        with open(self.path, "wb") as f:
            f.write(b"ad=\xde\xfckr\xfc\n")  # the Turkish letters, in Windows-1254

    def test_a_file_is_recoded_to_utf8_when_its_encoding_is_named(self):
        cfg = (cf.Builder().file("f", rank.USER_FILE, self.path, encoding="windows-1254")
               .define_text("ad", "").create())
        self.assertEqual(cfg["ad"], "Şükrü")

    def test_an_unknown_name_is_a_value_error(self):
        with self.assertRaisesRegex(ValueError, "klingon"):
            cf.Builder().file("f", rank.USER_FILE, self.path, encoding="klingon")

    def test_a_compression_flag_reaches_the_library(self):
        """Plain text is not gzip, or the build names the option it needs (D-200)."""
        with self.assertRaisesRegex(cf.Error, "is not gzip|CF_WITH_COMPRESS"):
            cf.Builder().file("f", rank.USER_FILE, self.path, flags=cf.COMPRESSED_GZIP).create()

    def test_a_library_without_the_calls(self):
        patched = mock.patch("configforge._native.HAVE_ENCODING", False)
        raised = self.assertRaisesRegex(RuntimeError, "cf_encoding_by_name")
        with patched, raised:
            cf.Builder().file("f", rank.USER_FILE, self.path, encoding="windows-1254")

    def test_what_is_not_there(self):
        def make():
            return cf.Builder().define_text("db.password", flags=flag.REQUIRED)
        with self.assertRaisesRegex(cf.Error, "is required"):
            make().ask(lambda key: None).create()
        self.assertEqual(make().ask(lambda key: key + "!").create()["db.password"],
                         "db.password!")
        with self.assertRaises(KeyError):
            make().ask(lambda key: {}[key]).create()
        with self.assertLogs("configforge", "WARNING") as log:
            cf.Builder().file("f", rank.USER_FILE, "no.json", flags=cf.OPTIONAL).log(
            ).missing("f").create()
        self.assertIn("no.json", log.output[0])
        with self.assertRaisesRegex(cf.Error, "no.json"):
            cf.Builder().file("f", rank.USER_FILE, "no.json", flags=cf.OPTIONAL).missing(
                level=logging.ERROR).create()
        with self.assertRaises(ValueError):
            cf.Builder().missing("f", 5)

    def test_a_library_of_an_earlier_version_names_what_it_has_not(self):
        b = cf.Builder()
        for name, call in {
            "cf_builder_profiles": lambda: b.profiles("dev"),
            "cf_builder_search_up": lambda: b.search_up("f", ["a.json"]),
            "cf_builder_decoder": lambda: b.decoder("d", str),
            "cf_builder_file_by": lambda: b.file_by("k", "a-*.json"),
        }.items():
            old = mock.patch("configforge._native.lib", object())
            with old, self.assertRaisesRegex(RuntimeError, name):
                call()


if __name__ == "__main__":
    unittest.main(verbosity=1)
