"""The contract as a Python module (`configforge gen --lang python`, D-95):
the program writes it from the test contract, the module is imported by its
path, and a configuration is read through its dataclass.

    CONFIGFORGE_LIB=<libconfigforge> python3 test_gen_python.py
        <bindings/python/src> <configforge-gen> <schema> <workdir> [<lists> <maps>]

`lists` is a schema with lists of values and of tables (D-278), `maps` one with
names that the user picks (D-291).
"""

import importlib.util
import json
import os
import subprocess
import sys

sys.path.insert(0, sys.argv[1])
GEN, SCHEMA, WORK = sys.argv[2], sys.argv[3], sys.argv[4]

import configforge as cf

os.makedirs(WORK, exist_ok=True)


def load(name, schema):
    """The module `gen` writes from `schema`, imported as `name`."""
    out = os.path.join(WORK, name + ".py")
    subprocess.run([GEN, "--schema", schema, "--lang", "python", "--out", out], check=True)
    spec = importlib.util.spec_from_file_location(name, out)
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


gen = load("gen_contract", SCHEMA)


def settings(**values):
    """Settings read through the generated contract, the token given."""
    values.setdefault("server.token", "t")
    b = gen.contract(cf.Builder()).memory("m", cf.rank.USER_FILE, values)
    return cf.read(b.create(), gen.Settings)


s = settings()
assert s.server.port == 8080, s.server.port
assert s.server.host == "0.0.0.0", s.server.host
assert s.server.mode == "dev" and s.server.tls is False
assert s.ratio == 0.25, s.ratio
assert settings(**{"server.port": 9443}).server.port == 9443
assert s.tags == ["a", "bé"], s.tags

try:
    settings(**{"server.port": 70000})
except cf.Error as err:
    assert "server.port" in str(err), str(err)
else:
    raise AssertionError("a port of 70000 was accepted")

assert "token" not in repr(s), repr(s)

# A key spelled as one of Python's own __names__ is a field like another, not
# the method of the dataclass or of every object that the name would replace.
DUNDERS = ("__init__", "__post_init__", "__repr__", "__eq__", "__class__", "__dict__",
           "x.__init__", "x.__class__", "__hash__.y")
schema = os.path.join(WORK, "dunder.json")
with open(schema, "w", encoding="utf-8") as doc:
    json.dump({"type": "object", "additionalProperties": False,
               "properties": {k: {"type": "integer", "default": n}
                              for n, k in enumerate(DUNDERS)}}, doc)
dunder = load("gen_dunder", schema)
d = cf.read(dunder.contract(cf.Builder()).create(), dunder.Settings)
got = (d.k__init__, d.k__post_init__, d.k__repr__, d.k__eq__, d.k__class__, d.k__dict__,
       d.x.k__init__, d.x.k__class__, d.k__hash__.y)
assert got == tuple(range(9)), got
assert d == cf.read(dunder.contract(cf.Builder()).create(), dunder.Settings) and repr(d)

if len(sys.argv) > 5 and sys.argv[5]:
    lists = load("gen_lists", sys.argv[5])

    def listed(text):
        """Settings of a JSON document, through the contract with lists."""
        path = os.path.join(WORK, "lists.json")
        with open(path, "w", encoding="utf-8") as out:
            json.dump(text, out)
        b = lists.contract(cf.Builder()).file("f", cf.rank.USER_FILE, path)
        return cf.read(b.create(), lists.Settings)

    none = listed({})
    assert none.tags == ["a", 'b"c'] and none.ports == [] and none.srv.up == [], none
    assert none.srv.name == "s" and none.list is True, none
    none.ports.append(1)
    assert listed({}).ports == [], "each has a list of its own"

    some = listed({"tags": ["z"], "ports": [1, 2], "key": [{}, {"type": "ec"}],
                   "srv": {"up": [
                       {"host": "a", "token": "hidden", "class": 3, "tls": {"cert": "c"},
                        "path": [{}, {"name": "/b"}], "tags": []},
                       {"host": "b", "note": "n", "weight": 2.5, "tls": {"on": False}}]}})
    assert some.tags == ["z"] and some.ports == [1, 2], some
    assert [k.type for k in some.key] == ["rsa", "ec"], some
    a, b = some.srv.up
    assert (a.host, a.weight, a.note) == ("a", 0.1, None), a
    assert (b.host, b.weight, b.note) == ("b", 2.5, "n"), b
    assert (a.tls.on, a.tls.cert, b.tls.on, b.tls.cert) == (True, "c", False, None), some
    assert [p.name for p in a.path] == ["/", "/b"] and b.path == [], some
    assert a.tags == [] and b.tags == ["x"], some
    assert a.token == "hidden" and "hidden" not in repr(some), some
    assert not hasattr(a, "class_") and not hasattr(a, "max_conn"), a
    assert not hasattr(some.srv, "a_deep"), some.srv
    try:
        listed({"srv": {"up": [{"note": "n"}]}})
    except cf.Error as err:
        assert "srv.up.0.host" in str(err), str(err)
    else:
        raise AssertionError("a table without its host was accepted")
if len(sys.argv) > 6 and sys.argv[6]:
    maps = load("gen_maps", sys.argv[6])

    def mapped(pairs):
        """Settings of a source's pairs, through the contract with maps."""
        b = maps.contract(cf.Builder()).memory("m", cf.rank.USER_FILE, pairs)
        return cf.read(b.create(), maps.Settings)

    none = mapped({})
    assert (none.server, none.app.labels, none.app.n) == ({}, {}, 1), none
    some = mapped({"server.beta.host": "b", "server.alpha.host": "a",
                   "server.alpha.port": "9", "server.alpha.tls.cert": "c",
                   "server.alpha.env.home": "/root", "server.alpha.up.count": "1",
                   "app.labels.one": "1", "pool.count": "1", "pool.0.limit.x.max": "7"})
    assert list(some.server) == ["alpha", "beta"] and some.app.labels == {"one": 1}, some
    a, b = some.server["alpha"], some.server["beta"]
    assert (a.host, a.port, a.tls.cert, a.env) == ("a", 9, "c", {"home": "/root"}), a
    assert (b.host, b.port, b.tls.cert, b.env, b.up) == ("b", 80, None, {}, []), b
    assert a.up[0].weight == 1 and some.pool[0].limit["x"].max == 7, some
    try:
        mapped({"server.a.port": "1"})
    except cf.Error as err:
        assert err.key == "server.a.host", str(err)
    else:
        raise AssertionError("a table without its host was accepted")
print("gen.python ok")
