from pathlib import Path
s=Path('E/array-cursor/cursor-diff.py').read_text().replace("('shared','combined','cursor')","('both','wide')").replace('1962057183','889156771')
at=s.index("raw=('")
s=s[:at]+'''for z in (10**8,10**9-1,10**9,10**10-1,2**53,10**18,2**63-1,2**63,2**64):
  for delta in range(-8,9):
    for neg in ('','-'):
      for t in ('','e0','E-0','.0','.','e+','x',',2'):
        corpus.append('J{"a":['+neg+str(z+delta)+t+']}')
'''+s[at:]
Path('combo-diff-generated.py').write_text(s)
