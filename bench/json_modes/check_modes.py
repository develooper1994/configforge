import json
import random
import subprocess
import sys
import tempfile
from pathlib import Path
exe = sys.argv[1]
depth = int(sys.argv[2])
MODES = ("dom", "sax", "select", "index")


def run(mode, path):
    q = subprocess.run([exe, mode, str(path)], capture_output=True, timeout=20)
    if q.returncode not in (0, 1):
        raise RuntimeError((mode, q.returncode, q.stdout, q.stderr))
    return q.returncode, q.stdout.replace(b"\r\n", b"\n")


def check(path, data, want=None):
    path.write_bytes(data)
    answers = [run(mode, path) for mode in MODES]
    if any(answer != answers[0] for answer in answers):
        raise AssertionError((data[:200], answers))
    if want is not None and answers[0] != (0, want):
        raise AssertionError((want, answers))
    if want is None and (answers[0][0] != 1 or not answers[0][1].startswith(b"error:")):
        raise AssertionError((data[:200], answers))


def tests(seeds=(196, 10729)):
    with tempfile.TemporaryDirectory() as d:
        p=Path(d)/'f.json'
        cases=[
            (b'{}',b'missing\n'),
            (b'{"server":{"port":7},"drop":9223372036854775808}',b'int:7\n'),
            (b'{"server":{"port":3},"server":0}',b'missing\n'),
            (b'{"server":{"port":3},"server":"x"}',b'missing\n'),
            (b'{"server":{"port":3},"server":{}}',b'missing\n'),
            (b'{"server":{"port":3},"server":{"port":7}}',b'int:7\n'),
            (b'{"server":{"port":3,"port":["a"]}}',b'not-int\n'),
            (br'{"s\u0065rver":{"po\u0072t":-9223372036854775808}}',b'int:-9223372036854775808\n'),
            (b'\xef\xbb\xbf{\r\n"server": {"port": 9223372036854775807}}',b'int:9223372036854775807\n'),
            (b'{"server":{"port":null},"drop":["abc"]}',b'not-int\n'),
        ]
        bad=[b'',b'[]',b'{"server":{"port":7}}{}',b'{"server":{"port":7},"drop":01}',
             br'{"server":{"port":7},"drop":"\uD800"}',br'{"server":{"port":7},"drop":"\q"}',
             b'{"server":{"port":7},"drop":"\xff"}',b'{"server":{"port":7},"drop":[1,]}',
             b'{"server":{"port":7},"drop":1e}',
             b'{"server":{"port":7},"drop":'+b'['*(depth+1)+b']'*(depth+1)+b'}']
        for data, want in cases:
            check(p, data, want)
        for data in bad:
            check(p, data)
        count = len(cases) + len(bad)
        for seed in seeds:
            seeded_cases(p, seed)
    print(f"{len(MODES) * (count + 192 * len(seeds))} mode runs checked")


def seeded_cases(p, seed):
    r = random.Random(seed)
    for i in range(96):
        val=r.randrange(-9223372036854775808,9223372036854775808)
        obj={'drop':[i,{'test':'a"é\\\n'*i}],'server':{'port':val}}
        data=json.dumps(obj,ensure_ascii=bool(i%2)).encode()
        check(p,data,('int:%d\n'%val).encode())
        check(p,data+b'!',None)
if __name__ == "__main__":
    tests()
