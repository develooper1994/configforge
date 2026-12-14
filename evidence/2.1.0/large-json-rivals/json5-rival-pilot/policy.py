import subprocess,json,pathlib,hashlib
cases={'array-root': '[1,2,]', 'special-floats': '{x:Infinity,y:NaN}', 'escaped-name':r'{\u0061bc: 1}', 'line-continuation': "{x:'abc\\\nxyz'}", 'negative-zero':'{x:-0}', 'decimal-exponent':'{x:0.5e3}', 'wide-integer':'{x:9007199254740993}', 'invalid-leading-zero':'{x:01}'}
for name,raw in cases.items():
 f=pathlib.Path('policy-case.json5'); f.write_text(raw)
 vals=[subprocess.run(cmd,capture_output=True) for cmd in [['./cf',f,'exact'],['./cpp',f,'exact'],['node','oracle.js',f]]]
 print(json.dumps(dict(case=name,input=raw,statuses=[v.returncode for v in vals],rows=[v.stdout.decode(errors='replace') for v in vals],errors=[v.stderr.decode(errors='replace').replace(str(pathlib.Path.cwd()) + '/', '').splitlines()[:1] for v in vals])))
