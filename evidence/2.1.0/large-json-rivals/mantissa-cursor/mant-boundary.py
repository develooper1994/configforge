from pathlib import Path
p=Path('fusion-diff-generated.py')
s=p.read_text()
i=s.index("raw=('")
s=s[:i]+'''for k in (1,2,17,18,19,20,21,37,120):
  for dot in range(1,k+1):
    for sign in ('','-'):
      rawdigits='1'+'1234567890'*12
      x=sign+rawdigits[:dot]+'.'+rawdigits[dot:k]
      for tail in ('','/','e0','e-325','q',',0','.',']'):
        corpus.append('J{"edge":['+x+tail+']}')
for x in ('0.0','0.0000000000000000001','0.000000000000000000000001','-0.0','0.','00.0','-00.00'):
  for tail in ('','e0','e+308','e-400','e-9999'):
    corpus.append('J{"edge":['+x+tail+']}')
'''+s[i:]
p.write_text(s)
