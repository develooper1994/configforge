from pathlib import Path
e=Path('E/array-cursor')
s=(e/'cursor-diff.py').read_text()
s=s.replace("('shared','combined','cursor')","('shared','unroll0','unroll4','unroll8')").replace('1962057183','601628971')
at=s.index("raw=('")
s=s[:at]+'''for count in (1,2,3,4,5,7,8,9,12,15,16,17,18,19,20,23,24,32,128):
    for divider in range(1,count+1):
        a='7'+'0123456789'*20
        a=a[:count]
        for end in ('','e+3','e-324','e','e+','.',',9]','\\x00',']'):
            number=a[:divider]+('.'+a[divider:] if divider<count else '')+end
            corpus.append('J{"x":['+number+']}')
'''+s[at:]
Path('unroll-diff.py').write_text(s)
s=(e/'cursor-e2e.py').read_text()
s=s.replace("['shared','combined','cursor']","['shared','unroll0','unroll4','unroll8']")
s=s.replace("'shared-checked','combined-checked','cursor-checked'","'shared-checked','unroll0-checked','unroll4-checked','unroll8-checked'")
s=s.replace("'json-combined.c','json-cursor.c'","'json-unroll0.c','json-unroll4.c','json-unroll8.c'")
s=s.replace("else r.randint(36,120)","else r.randint(12,19) if case=='medium' else r.randint(36,120)")
s=s.replace("('mixed',54000)","('medium',90000),('mixed',54000)")
Path('unroll-e2e.py').write_text(s)
