"""Compute paired CPU deltas within each seed; never pool workloads."""
from collections import defaultdict
import csv
from pathlib import Path
import statistics
import sys

for filename in sys.argv[1:]:
    cases = defaultdict(dict)
    with Path(filename).open(newline='') as raw:
        for row in csv.DictReader(raw):
            group = cases[row['case'], row['seed']]
            assert row['variant'] not in group
            group[row['variant']] = row
    assert cases
    print(filename)
    for case in sorted({case for case, _ in cases}):
        group = [rows for (category, _), rows in cases.items() if case == category]
        print(case, 'pairs', len(group))
        for variant in ('A', 'B'):
            for metric in ('first_cpu_s', 'warm_cpu_s_per_parse'):
                d = []
                for rows in group:
                    a, b = rows[variant], rows['base']
                    for key in ('bytes', 'loops', 'events'):
                        assert a[key] == b[key]
                    if float(b[metric]) > 0:
                        d.append(100 * (float(a[metric]) / float(b[metric]) - 1))
                if d:
                    d.sort()
                    print(f'  {variant} {metric}: median {statistics.median(d):+.2f}%, '
                          f'range {d[0]:+.2f}%…{d[-1]:+.2f}% ({len(d)} pairs)')
