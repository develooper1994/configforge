"""Compare opt-in routing to explicit modes through the native code."""
import json
import random
import subprocess
import sys
import tempfile
from pathlib import Path

pairs = [("events", "sax"), ("tree", "dom"), ("fields", "select"), ("ranges", "index")]
exe = sys.argv[1]


def invoke(mode, path):
    return subprocess.run([exe, mode, str(path)], capture_output=True, timeout=20)


def check(path, data):
    path.write_bytes(data)
    for intent, mode in pairs:
        a = invoke("auto-" + intent, path)
        b = invoke(mode, path)
        if ((a.returncode, a.stdout) != (b.returncode, b.stdout)
                or a.returncode not in (0, 1)
                or a.stderr.splitlines()[0] != ("auto " + mode).encode()):
            raise AssertionError((intent, a.returncode, b.returncode, a.stdout, b.stdout))


with tempfile.TemporaryDirectory() as temp:
    f = Path(temp) / "document.json"
    cases = [b"{}", b'{"server":{"port":null}}', b'{"server":{}}',
             b'{"server":{"port":-9223372036854775808}}',
             b'{"server":{"port":9223372036854775807}}',
             br'{"server":{"po\u0072t":900},"ignored":"\uD83D\uDE00"}',
             b'{"server":{"port":1},"server":{"port":2}}',
             b'{"server":{"port":1},"server":[]}',
             b'{"server":{"port":1},"junk":[1,]}',
             br'{"server":{"port":7},"ignored":"\q"}',
             b'{"server":{"port":7},"ignored":"\xff"}', b'[]']
    for seed in (727, 1859):
        r = random.Random(seed)
        for i in range(24):
            good = json.dumps({"server":{"port":r.randrange(-(2**63), 2**63)},
                               "ignored":"".join(r.choices('abé\\\n😀', k=i*7))}).encode()
            cases += [good, good + b"!"]
    for case in cases:
        check(f, case)
    # A selected mode must satisfy the requested output; don't switch to SAX
    # when an actual range result can't fit the private byte budget.
    f.write_bytes(b'{"server":{"port":7},"ignored":"' + b'x' * 262144 + b'"}')
    over = invoke("auto-ranges", f)
    if over.returncode != 3 or over.stdout or not over.stderr.startswith(b"auto unavailable"):
        raise AssertionError(over)
    selective = invoke("auto-fields", f)
    if selective.returncode != 0 or selective.stdout not in (b"int:7\n", b"int:7\r\n"):
        raise AssertionError(selective)
    print(f"{len(cases)*len(pairs)} route/diagnostic pairs and 2 budget checks passed")
