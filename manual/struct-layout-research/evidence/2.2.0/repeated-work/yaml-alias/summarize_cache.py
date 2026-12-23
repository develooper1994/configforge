"""Extract exact model parameters and aggregate simulated counters."""
import csv
from pathlib import Path
import sys

root = Path(sys.argv[1])
writer = csv.writer(sys.stdout, lineterminator='\n')
writer.writerow(('case','D1_bytes','variant','Ir','I1mr','ILmr','Dr','D1mr',
                 'DLmr','Dw','D1mw','DLmw'))
for f in sorted(root.glob('*.cg')):
    case, size, mode = f.stem.split('-')
    rows = f.read_text().splitlines()
    assert any(f'D1 cache:         {size} B' in l for l in rows[:4]), f
    assert any('I1 cache:         32768 B' in l for l in rows[:4]), f
    assert any('LL cache:         8388608 B' in l for l in rows[:4]), f
    event = next(l.split()[1:] for l in rows if l.startswith('events:'))
    assert event == ['Ir','I1mr','ILmr','Dr','D1mr','DLmr','Dw','D1mw','DLmw'], f
    result = next(l.split()[1:] for l in rows if l.startswith('summary:'))
    writer.writerow((case,size,mode,*result))
