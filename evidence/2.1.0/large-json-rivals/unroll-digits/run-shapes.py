# Reconstruct only the observed distributions; no benchmark or runtime tuning.
import ast,hashlib,json,random,re,sys
from collections import Counter,defaultdict
from pathlib import Path
m=ast.parse(Path('unroll-e2e.py').read_text())
func=next(z for z in m.body if isinstance(z,ast.FunctionDef) and z.name=='token')
exec(compile(ast.Module(body=[func],type_ignores=[]),'token-source','exec'))
for name in sys.argv[1:]:
    count=defaultdict(Counter)
    for l in Path(name).read_text().splitlines():
        t=json.loads(l)
        if t.get('stage')!='trial':continue
        case=t['case'];r=random.Random(int(t['seed'],16))
        tokens=[token(r,case) for _ in range(t['n'])]
        if case.endswith('pretty'):
            bb=('{\r\n  "quotes": [\r\n    '+',\r\n    '.join(tokens)+'\r\n  ]\r\n}').encode()
        else:
            bb=('{"quotes":['+','.join(tokens)+']}').encode()
        assert hashlib.sha256(bb).hexdigest()==t['sha256']
        for tok in tokens:
            body=tok.lower().split('e')[0].lstrip('-')
            whole,frac=map(len,body.split('.'))
            for kept,length in ((0,whole),(min(19,whole),frac)):
                w=min(length,19-kept)
                count[case][('0..3' if w<4 else '4..7' if w<8 else '8..19')]+=1
    for case, z in sorted(count.items()):
        print(json.dumps(dict(panel=name,case=case,counts=z,percentage={k:round(100*v/sum(z.values()),2) for k,v in z.items()})))
