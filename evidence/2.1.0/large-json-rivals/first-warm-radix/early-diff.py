from pathlib import Path
import re
s=Path('E/array-cursor/cursor-diff.py').read_text()
s=s.replace("('shared','combined','cursor')","('both','early9','early19')").replace('1962057183','299345861')
at=s.index("raw=('")
s=s[:at]+'''for boundary in (0,1,9,10,10**8,10**9-1,10**9,2**53,10**18,2**63,2**64,10**20):
  for delta in range(-5,6):
    for sign in ('','-'):
      x=sign+str(abs(boundary+delta))
      for suffix in ('','.0','.','e','e0','e-','e+999','e-400','E-0','x','+1','\\x00',',-0','\\r\\n'):
        corpus.append('J{"a":['+x+suffix+']}')
        corpus.append('5{"a":['+x+suffix+']}')
'''+s[at:]
Path('early-diff-generated.py').write_text(s)
