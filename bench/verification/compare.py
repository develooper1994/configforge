"""One serial comparison loop; the fixture matrix supplies format semantics."""
import argparse
import csv
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import random
import statistics
import subprocess
import tempfile


@dataclass
class Fixture:
    codec: str
    name: str
    text: str
    valid: bool
    loops: int = 0
    equal_arena: bool = True


def fixtures(seed):
    r = random.Random(seed)
    gen = ''.join(
        f'[[alpha]]\nx={i}\n[[alpha.rows]]\ny={r.randrange(10**8)}\n[[beta]]\nz={i}\n'
        for i in range(5000)
    )
    source = ''.join(f'  - "text_{r.randrange(1 << 32)}"\n' for _ in range(4200))
    result = [
        Fixture('toml', 'planned', gen, True, 8, False),
        Fixture('toml', 'flat', ''.join(f'k{i}={r.randrange(10**8)}\n'
                                       for i in range(700)), True, 180),
        Fixture('toml', 'duplicate', '[[a]]\nx=1\nx=2\n', False, equal_arena=False),
        Fixture('yaml', 'repeated', 'orig: &x\n'+source+'copies:\n'+'  - *x\n'*18, True, 10),
        Fixture('yaml', 'ordinary', 'orig:\n'+source, True, 70),
        Fixture('yaml', 'redefined', 'a: &x small\nb: *x\nc: *x\n'
                 'd: &x [longer, values]\ne: *x\nf: *x\n', True, 1000),
        Fixture('yaml', 'undefined', 'a: *missing\n', False),
        Fixture('json', 'small', json.dumps({'id': seed, 'value': 'a\u00e9\n',
                                            'flags': [True, None, -5]}), True, 100000),
        Fixture('json', 'many_keys', json.dumps({f'k{i}': r.randrange(10**10)
                                                for i in range(3200)}), True, 80),
        Fixture('json', 'truncated', '{"x":[1,2', False),
    ]
    return result


def require(condition, context):
    if not condition:
        raise RuntimeError(context)


def same_observable(reference, candidate):
    return reference[:3] == candidate[:3] and reference[4] == candidate[4]


def execute(binary, fixture, path, loops=0, budget=16*1024*1024):
    r = subprocess.run([binary, fixture.codec, path, str(budget), str(loops)],
                       capture_output=True, check=False)
    require(r.returncode in (0, 4), (binary, fixture.name, r.returncode, r.stderr))
    line, _, msg = r.stderr.partition(b'\n')
    code, reason, ln, col, off, used, events, cpu = line.decode().split(',')
    return (r.returncode, r.stdout, (code, reason, ln, col, off, msg),
            int(used), int(events), float(cpu))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('parent', type=Path)
    ap.add_argument('output', type=Path)
    ap.add_argument('--seed', type=int, default=711)
    ap.add_argument('--count', type=int, default=8)
    ap.add_argument('--pair', nargs=2, metavar=('BASELINE', 'CANDIDATE'),
                    help='compare two sibling builds instead of the archived 3-revision replay')
    ap.add_argument('--format', action='append', choices=('toml','yaml','json'),
                    help='restrict to the chosen codec(s)')
    args = ap.parse_args()
    historical = args.pair is None
    require(1 <= args.count <= 64, "seed count must be 1 through 64")
    labels = ('old', 'middle', 'git') if historical else tuple(args.pair)
    baseline = labels[0]
    require(len(set(labels)) == len(labels), 'build labels must be distinct')
    binaries = {k: args.parent.resolve()/k/'shared-probe' for k in labels}
    args.output.mkdir(parents=True, exist_ok=True)
    changes = {}
    with (args.output/'raw.csv').open('w', newline='') as dest, tempfile.TemporaryDirectory() as tmp:
        out = csv.writer(dest, lineterminator='\n')
        out.writerow(('seed','format','case','variant','result','events_sha256',
                      'failing_line','failing_column','arena_bytes','events','steady_cpu_seconds'))
        path = Path(tmp)/'fixture'
        for index in range(args.count):
            seed = args.seed + index
            samples = [f for f in fixtures(seed) if not args.format or f.codec in args.format]
            random.Random(seed ^ 1867).shuffle(samples)
            for f in samples:
                path.write_text(f.text, encoding='utf-8')
                # Correctness checks run entirely outside the timed trials.
                rotate = (index // 2) % len(labels)
                ordered = labels[rotate:] + labels[:rotate]
                order = ordered if index % 2 == 0 else ordered[::-1]
                exact = {k: execute(binaries[k],f,path) for k in order}
                ref = exact[baseline]
                require(ref[0] == (0 if f.valid else 4), (f.codec, f.name, ref[2]))
                require(all(same_observable(ref, rr) for rr in exact.values()), (seed, f.name))
                if historical and f.equal_arena:
                    require(all(v[3] == ref[3] for v in exact.values()), (seed, f.name))
                elif historical and f.name == 'planned':
                    require(exact['middle'][3] < ref[3] and exact['git'][3] == exact['middle'][3], seed)
                elapsed = {}
                if f.loops:
                    for k in order:
                        tim = execute(binaries[k],f,path,f.loops)
                        require(tim[0] == 0 and tim[3:5] == exact[k][3:5], (seed, f.name, k))
                        elapsed[k] = tim[5]
                for k in order:
                    v = exact[k]
                    out.writerow((seed,f.codec,f.name,k,v[0],hashlib.sha256(v[1]).hexdigest(),
                                  v[2][2],v[2][3],v[3],v[4],elapsed.get(k,'')))
                if elapsed:
                    changes.setdefault((f.codec,f.name),[]).append(tuple(
                        elapsed[b]/elapsed[a]-1 for a,b in zip(labels, labels[1:])
                    ))
                if historical and f.name == 'planned' and index == 0:
                    # The new working-set need is the measured arena usage; allow
                    # for the arena header and a modest margin for both builds.
                    adequate = (ref[3] + exact['git'][3]) // 2
                    a,mid,b = (execute(binaries[k],f,path,budget=adequate) for k in labels)
                    require(a[0] == 4 and same_observable(ref, mid) and same_observable(ref, b), adequate)
                    (args.output/'budget.tsv').write_text(
                        f'budget_bytes\told_status\tnew_status\n{adequate}\t{a[0]}\t{b[0]}\n')
    with (args.output/'summary.csv').open('w', newline='') as out:
        w = csv.writer(out, lineterminator='\n')
        w.writerow(('format','case','pairs',*(f'{b}_vs_{a}_cpu_pct'
                                              for a,b in zip(labels, labels[1:]))))
        for (codec, name), values in sorted(changes.items()):
            w.writerow((codec,name,len(values),*(round(100*statistics.median(group),2)
                                                  for group in zip(*values))))


if __name__ == '__main__':
    main()
