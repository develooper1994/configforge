#!/usr/bin/env python3
"""Isolated research: four JSON reading modes, one bounded scanner."""
import codecs
import json
import os
import random
import re
import resource
import statistics
import sys
import tempfile
import time
from pathlib import Path

WS = re.compile(rb'[ \t\r\n]*')
STRING = re.compile(rb'"(?:[^"\\\x00-\x1f]++|\\(?:["\\/bfnrt]|u[0-9a-fA-F]{4}))*"')
NUMBER = re.compile(rb'-?(?:0|[1-9][0-9]*)(?:\.[0-9]+)?(?:[eE][+-]?[0-9]+)?')
MISSING = object()
TARGET = ('server', 'port')
MAX_BYTES = 32 * 1024 * 1024
MAX_DEPTH = 128

class Scanner:
    def __init__(self, b, mode):
        self.b, self.mode = b, mode
        self.tokens = self.materialized = 0
        decoder = codecs.getincrementaldecoder('utf-8')()
        for i in range(0, len(b), 65536):
            decoder.decode(b[i:i + 65536], final=False)
        decoder.decode(b'', final=True)

    def fail(self, p):
        raise ValueError(f'invalid JSON at byte {p}')

    def ws(self, p):
        return WS.match(self.b, p).end()

    def token(self, p, decode, key=False):
        ch = self.b[p:p + 1]
        if ch == b'"':
            m = STRING.match(self.b, p)
            if not m:
                self.fail(p)
            end = m.end()
        elif not key:
            lit = next((x for x in (b'true', b'false', b'null') if self.b.startswith(x, p)), None)
            m = NUMBER.match(self.b, p) if lit is None else None
            if lit is None and not m:
                self.fail(p)
            end = p + len(lit) if lit is not None else m.end()
        else:
            self.fail(p)
        self.tokens += 1
        if not decode:
            return end, MISSING
        self.materialized += 1
        return end, json.loads(self.b[p:end])

    def value(self, p, level, depth, capture=False):
        if depth > MAX_DEPTH:
            self.fail(p)
        p = self.ws(p)
        start = p
        track = 0 <= level < len(TARGET)
        target = level == len(TARGET)
        dom = self.mode == 'dom'
        sax = self.mode == 'sax'
        build = dom or capture or (target and self.mode != 'index-build')
        ch = self.b[p:p+1]
        if ch in (b'{', b'['):
            obj = ch == b'{'
            endch = b'}' if obj else b']'
            values = ({} if obj else []) if build else MISSING
            result = MISSING
            p = self.ws(p+1)
            if self.b[p:p+1] != endch:
                while True:
                    nextlevel = -1
                    if obj:
                        p, key = self.token(p, build or sax or track, key=True)
                        if track and key == TARGET[level]:
                            nextlevel = level+1
                        p = self.ws(p)
                        if self.b[p:p+1] != b':':
                            self.fail(p)
                        p += 1
                    p, item = self.value(p, nextlevel, depth+1, capture=build)
                    if nextlevel >= 0:
                        result = item
                    if build:
                        if obj:
                            values[key] = item
                        else:
                            values.append(item)
                    p = self.ws(p)
                    if self.b[p:p+1] != b',':
                        break
                    p = self.ws(p+1)
                if self.b[p:p+1] != endch:
                    self.fail(p)
            p += 1
            value = values if build else result
        else:
            p, value = self.token(p, build or sax)
            if not build and not target:
                value = MISSING
        if target and self.mode == 'index-build':
            value = (start,p)
        return p, value

    def run(self):
        p, value = self.value(0, 0, 0)
        if self.ws(p) != len(self.b):
            self.fail(p)
        if self.mode == 'dom':
            for key in TARGET:
                value = value.get(key,MISSING) if isinstance(value,dict) else MISSING
        return value

def load(fd):
    b = fd.read(MAX_BYTES + 1)
    if len(b) > MAX_BYTES:
        raise ValueError('fixture too large')
    return b

def signature(fd):
    s = os.fstat(fd.fileno())
    return s.st_dev,s.st_ino,s.st_size,s.st_mtime_ns,s.st_ctime_ns

def lookup(fd, sig, span):
    if signature(fd) != sig:
        raise ValueError('fixture changed')
    if span is MISSING:
        return MISSING,0
    lo,hi = span
    if not 0 <= lo < hi <= sig[2]:
        raise ValueError('index offset invalid')
    fd.seek(lo)
    b = fd.read(hi-lo)
    if len(b) != hi-lo or signature(fd) != sig:
        raise ValueError('fixture changed')
    return json.loads(b),len(b)

def worker(mode,path):
    with open(path,'rb',buffering=0) as fd:
        start = time.process_time_ns()
        b = load(fd)
        scanner = Scanner(b, 'index-build' if mode == 'indexed' else mode)
        value = scanner.run()
        scanned = len(b)
        first = time.process_time_ns()-start
        rss = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
        per_read = scanned
        if mode == 'indexed':
            indexed = value
            sig = signature(fd)  # This harness owns and does not mutate its fixture.
            del scanner,b
            runs = []
            for i in range(100):
                start = time.process_time_ns()
                value,per_read = lookup(fd,sig,indexed)
                runs.append(time.process_time_ns()-start)
            query = statistics.median(runs)
            materialized = None
        else:
            query = first
            materialized = scanner.materialized
        missing = value is MISSING
        return {'value':None if missing else value,'missing':missing,
                'read_bytes':per_read,'setup_bytes':scanned if mode == 'indexed' else 0,
                'first_cpu_ns':first,'query_cpu_ns':query,'peak_rss_kib':rss,
                'materialized_tokens':materialized}

def checks():
    # Duplicate keys are last-wins in this pilot, including replacing a parent.
    valid = [
        (b'{"server":{"port":7},"drop":[1,{"x":"abc"}]}',7),
        (b'{"server":{"port":7},"server":{"port":8}}',8),
        (b'{"server":{"port":7},"server":1}', MISSING),
        (b'{"server":{"port":7,"port":null}}',None),
        (br'{"s\u0065rver":{"po\u0072t":{"a":[1,true,"hi"]}}}',{'a':[1,True,'hi']}),
        (b'{"x":[]}',MISSING),
        (b'{"server":{"port":[]}}',[]),
    ]
    invalid = [
        b'{"server":{"port":7},"drop":[1,]}',br'{"server":{"port":7},"drop":"bad\q"}',
        b'{"server":{"port":7},"drop":01}',b'{"server":{"port":7}} 0',
        b'{"server":{"port":7},"drop":"\xff"}',b'{"server":{"port":7},}',
        b'{"server":{"port":7},"drop":NaN}',b'{"server":{"port":7},"drop":1e}',
    ]
    modes=('dom','sax','selective','indexed')
    with tempfile.TemporaryDirectory() as td:
        p=Path(td)/'fixture.json'
        for data, want in valid:
            p.write_bytes(data)
            for mode in modes:
                v=worker(mode,p)
                assert v['missing'] == (want is MISSING) and (want is MISSING or v['value']==want), (mode,data,v)
        for data in invalid:
            p.write_bytes(data)
            for mode in modes:
                try:
                    worker(mode,p)
                except ValueError:
                    pass
                else:
                    raise AssertionError((mode,data))
        # A trusted index is invalidated rather than reused on an edited file.
        p.write_bytes(valid[0][0])
        with p.open('rb', buffering=0) as fd:
            sig=signature(fd)
            span=Scanner(load(fd),'index-build').run()
            p.write_bytes(invalid[0]+b' ')
            try:
                lookup(fd,sig,span)
            except ValueError:
                pass
            else:
                raise AssertionError('modified file accepted')
    print('61 semantic checks passed')

def fixture(path,seed,n):
    r=random.Random(seed)
    with open(path,'wb') as f:
        f.write(b'{"logs":[')
        for i in range(n):
            row={'n':r.randrange(100_000_000),'description':''.join(r.choices('abc XYZ01',k=192)),'active':bool(i%2)}
            f.write(((',' if i else '')+json.dumps(row,separators=(',',':'))).encode())
        f.write(b'],"server":{"port":7103},"tail":[1,2,3]}')

def main():
    if sys.argv[1:] == ['test']:
        checks()
    elif len(sys.argv)==5 and sys.argv[1]=='fixture':
        fixture(sys.argv[2],int(sys.argv[3]),int(sys.argv[4]))
    elif len(sys.argv)==3:
        print(json.dumps(worker(sys.argv[1],sys.argv[2]),sort_keys=True))
    else:
        raise SystemExit('test | fixture PATH SEED ROWS | MODE PATH')

if __name__ == '__main__':
    main()

