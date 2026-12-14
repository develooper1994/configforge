from pathlib import Path
s=Path('mant-trials.py').read_text()
a=s.index('for case,n,lo,hi,prob,pretty in [')
b=s.index('    med=defaultdict(list)',a)
s=s[:a]+'''for case,n,lo,hi,prob,pretty in [
    ('scientific-short',120000,2,10,1.,False),
    ('scientific-medium',90000,12,19,1.,False)]:
'''+s[b:]
s=s.replace("('shared','cursor','mantissa','both','yy')","('shared','cursor','merged','both','yy')")
Path('pure-scientific-generated.py').write_text(s)
