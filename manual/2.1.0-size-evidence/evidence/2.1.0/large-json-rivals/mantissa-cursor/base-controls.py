from pathlib import Path
import json,subprocess
p=Path.cwd()
codec=p/'build/tools/bin/configforge-codec'
cases=[
    ('json5','{"value":0xFF}',255),('json5','{"value":-0xFF}',-255),
    ('toml','value=0xFF\n',255),('toml','value=0o377\n',255),('toml','value=0b11111111\n',255),
    ('toml','value=0b1111_1111\n',255),
    ('json','{"value":0xFF}',None),('json','{"value":0o377}',None),('json','{"value":0b11111111}',None),
    ('json5','{"value":0o377}',None),('json5','{"value":0b11111111}',None)
]
for fmt,raw,want in cases:
    f=p/f'base-control.{fmt}'
    f.write_text(raw)
    args=['convert',f,'--as',fmt,'--to','json','--strict'] if want is not None else ['check',f,'--as',fmt]
    q=subprocess.run([codec,*args],capture_output=True,text=True)
    actual=json.loads(q.stdout)['value'] if want is not None and not q.returncode else None
    assert (q.returncode==1 if want is None else q.returncode==0 and type(actual) is int and actual==want),(fmt,raw,q)
    print(json.dumps(dict(format=fmt,source=raw,ret=q.returncode,value=actual)))
