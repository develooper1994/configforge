from pathlib import Path
s=Path('mant-trials.py').read_text()
s=s.replace("('shared','cursor','mantissa','both','yy')","('cursor','merged','both','yy')")
s=s.replace("('long-mixedexp',23000,36,88,.50,False)","('long-mixedexp',23000,36,88,.50,False)")
s=s.replace("    med=defaultdict(list)", "    if case not in ('short-noexponent','short-formatted','medium-mixedexp'):continue\n    med=defaultdict(list)")
Path('prior-holdout-generated.py').write_text(s)
