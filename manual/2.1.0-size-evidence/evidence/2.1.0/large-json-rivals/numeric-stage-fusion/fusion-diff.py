from pathlib import Path
s=Path('E/array-cursor/cursor-diff.py').read_text()
s=s.replace("('shared','combined','cursor')","('shared','cursor','exponent','merged')").replace('1962057183','496231966')
at=s.index("raw=('")
s=s[:at]+'''for spell in ('0.0','-0.0','1.0','-1.123','7','1.98765432109876543210987654321'):
  for case in ('e','E'):
    for sign in ('','+','-'):
      for exp in ('','0','1','9','10','99','100','308','309','324','400','000','0000','0000001','1234','9'*400,'x'):
        for trail in ('','}',']'):
          corpus.append('J{"a":['+spell+case+sign+exp+trail+']}')
'''+s[at:]
Path('fusion-diff-generated.py').write_text(s)
