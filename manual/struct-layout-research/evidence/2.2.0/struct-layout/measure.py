"""Run identical generated corpora across all binaries in counterbalanced order."""
import csv
import itertools
import json
from pathlib import Path
import random
import subprocess
import sys
import tempfile

root = Path(sys.argv[1]).resolve()  # <root>/{base,A,B}/{probe,codec}
variants = ('base', 'A', 'B')
seed_start = int(sys.argv[2]) if len(sys.argv) > 2 else 77901
legacy_order = '--initial-order' in sys.argv[3:]
writer = csv.writer(sys.stdout, lineterminator='\n')
writer.writerow(('seed', 'case', 'variant', 'bytes', 'loops', 'first_cpu_s',
                 'warm_cpu_s_per_parse', 'events'))

def fixtures(seed):
    r = random.Random(seed)
    def word(n):
        return ''.join(r.choices('abcABC0139 xyz', k=n))
    def dump(x):
        return json.dumps(x, ensure_ascii=True, separators=(',', ':'))
    return {
        'large': (dump({'big': word(4 * 1024 * 1024)}), 'json', 16),
        'small': (dump({'id': r.randrange(1 << 48), word(12): word(40)}),
                  'json', 150000),
        'keys': (dump({'entries': [{word(21): r.randrange(1 << 50)
                                     for _ in range(10)} for _ in range(3200)]}), 'json', 20),
        'escapes': (dump({'entries': [word(30) + '\u00e9\n\t"\\' for _ in range(8000)]}), 'json', 30),
        'numbers': (dump({'entries': [r.uniform(-1e8, 1e8) for _ in range(50000)]}), 'json', 12),
        'json5': ('{ // heading\n entries: [' + ''.join(
            "{n:+0x%x,s:'%s'},\n" % (r.randrange(1 << 30), word(20))
            for _ in range(15000)) + '], }', 'json5', 20),
    }

def exec_cli(v, format_, path):
    r = subprocess.run([root / v / 'codec', 'dump', path, '--as', format_],
                       capture_output=True)
    return r.returncode, r.stdout, r.stderr

with tempfile.TemporaryDirectory() as work:
    root_path = Path(work)
    orders = list(itertools.permutations(variants))
    for index in range(12):
        seed = seed_start + index
        cases = list(fixtures(seed).items())
        case_order = {case: shift for shift, (case, _) in enumerate(cases)}
        random.Random(seed ^ 7351).shuffle(cases)
        for pos, (case, (doc, format_, loops)) in enumerate(cases):
            path = root_path / ('input.' + format_)
            data = doc.encode()
            path.write_bytes(data)
            parity = [exec_cli(v, format_, path) for v in variants]
            assert parity[0][0] == 0 and parity[0] == parity[1] == parity[2], case
            events = []
            shift = pos if legacy_order else case_order[case]
            for v in orders[(index + shift) % len(orders)]:
                first, warm, count = subprocess.check_output(
                    [root / v / 'probe', format_, path, str(loops)],
                    text=True).strip().split(',')
                writer.writerow((seed, case, v, len(data), loops, first, warm, count))
                events.append(count)
            assert len(set(events)) == 1 and int(events[0]) > 0
        # Ordinary boundary/syntax failures: exact diagnostics, never timed.
        for format_, doc in [('json', '{"a":[1,]}'), ('json', '{"a":'),
                             ('json', '{"' + 'a' * (254 + index) + '":}'),
                             ('json5', '{a: /* never closed')]:
            path = root_path / ('bad.' + format_)
            path.write_text(doc)
            parity = [exec_cli(v, format_, path) for v in variants]
            assert parity[0][0] != 0 and parity[0] == parity[1] == parity[2]
