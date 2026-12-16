"""Inventory C/C++ source struct definitions at a Git checkout (triage, not ABI proof)."""
import collections
import csv
from pathlib import Path
import re
import subprocess
import sys

root = Path(sys.argv[1]).resolve()
files = subprocess.check_output(('git','ls-files','-z'), cwd=root).split(b'\0')
noise = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'',
                   re.DOTALL)
struct = re.compile(r'\bstruct\s*(?P<tag>[a-zA-Z_]\w*)?\s*(?:final\s*)?(?::[^;{}]+)?\{')
counts = collections.Counter()
writer = csv.writer(sys.stdout, delimiter='\t', lineterminator='\n')
writer.writerow(('path','line','name','triage'))
for raw in files:
    p = Path(raw.decode())
    if p.suffix not in ('.h', '.hpp', '.c', '.cpp', '.cc'):
        continue
    s = (root / p).read_text(encoding='utf-8', errors='replace')
    clean = noise.sub(lambda m: re.sub(r'[^\n]', ' ', m[0]), s)
    for m in struct.finditer(clean):
        tag = m['tag']
        if not tag:
            depth = 1
            j = m.end()
            while j < len(clean) and depth:
                depth += (clean[j] == '{') - (clean[j] == '}')
                j += 1
            tail = re.match(r'\s*([a-zA-Z_]\w*)\s*;', clean[j:])
            tag = tail[1] if tail else '<anonymous>'
        if any(part in ('tests', 'bench', 'examples', 'fuzz', 'oss-fuzz') for part in p.parts):
            triage = 'test-or-tool-fixture'
        elif 'include' in p.parts or 'bindings' in p.parts:
            triage = 'abi-review-keep-layout'
        elif 'serialize' in p.parts:
            triage = 'serialization-private-verify-lifetime'
        else:
            triage = 'production-review-verify-abi'
        counts[triage] += 1
        writer.writerow((p, clean.count('\n', 0, m.start())+1, tag, triage))
print(dict(counts), file=sys.stderr)
