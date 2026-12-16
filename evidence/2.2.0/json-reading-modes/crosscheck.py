import json,random,tempfile
from pathlib import Path
from probe import worker
good=bad=0
modes=('dom','sax','selective','indexed')
rng=random.Random(20261216)
with tempfile.TemporaryDirectory() as td:
    p=Path(td)/'small.json'
    for i in range(257):
        value=rng.choice([None,False,42,"\n é 𝄞",{'a': [1,False]},[]])
        have=i%7!=0
        obj={'unused': [i, {'m': ['xxxxx', True, None]}], 'server': {'port':value} if have else [value]}
        data=json.dumps(obj,ensure_ascii=i%2==0,separators=(',',':')).encode()
        p.write_bytes(data)
        oracle=json.loads(data)
        for mode in modes:
            x=worker(mode,p)
            assert x['missing']==(not have)
            if have: assert x['value']==oracle['server']['port']
            good+=1
        p.write_bytes(data+b'!')
        for mode in modes:
            try: worker(mode,p)
            except ValueError: bad+=1
            else: raise AssertionError(mode)
print(good,bad)
