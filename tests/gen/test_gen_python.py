"""The contract as a Python module (`configforge gen --lang python`, D-95):
the program writes it from the test contract, the module is imported by its
path, and a configuration is read through its dataclass.

    CONFIGFORGE_LIB=<libconfigforge> python3 test_gen_python.py
        <bindings/python/src> <configforge-gen> <schema> <workdir>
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
print("gen.python ok")
