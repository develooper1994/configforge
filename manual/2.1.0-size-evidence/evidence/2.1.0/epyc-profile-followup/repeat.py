from pathlib import Path
import hashlib,json,random,statistics,subprocess
root=Path.cwd()
src=root/'src'
inputs=root/'inputs'; inputs.mkdir(exist_ok=True)
p=inputs/'spaced.json'
p.write_text('{' + ',\r\n'.join(' '*128+f'"field_{i}" : {i}' for i in range(60)) + '}\n')
t=inputs/'wide.toml';t.write_text('\n'.join(' '*8+f'key_{i} = {i} # ignored' for i in range(160)))
y=inputs/'wide.yaml';y.write_text('data:\n'+'\n'.join('  '+f'key_{i}: {i} # ignored' for i in range(160)))
ini=inputs/'wide.ini';ini.write_text('[root]\n'+'\n'.join(' '*5+f'key_{i} = {i}' for i in range(160)))
cb=inputs/'plain.cbor';cb.write_bytes(b'\xa1\x61x\x79\x10\x00'+b'a'*4096)
j5=inputs/'comment.json5';j5.write_text('{//one\r\n a: "é", /* two */ b: 2,\u2028 c:3}')
plain=inputs/'plain.json'
plain.write_text(json.dumps({'items':[{'a':'geçerli çok uzun metin ' * 22,'b':'ascii' * 40} for i in range(15)]},ensure_ascii=False))
escaped=inputs/'escape.json'
escaped.write_text('{"k":"'+('a'*40+'\\\"')*7+'","u":"\\u0041\\u20ac\\u0000","s":"\\ud83d\\ude00"}')
m=inputs/'error.json';m.write_text('{\r\n "x": 2,\n\t "y": }')
d=inputs/'error2.json5';d.write_text('{ a: 1, /* no end ')
presets=src/'CMakePresets.json'
heldout=src/'tests/gen/golden_contract.json'
cases={'presets':['check',presets],'heldout':['check',heldout],
       'long-indentation':['check',p], 'multi-format':['check',t,y,ini,cb,j5], 'long-utf8':['check',plain], 'escaped':['check',escaped]}
names=('baseline','onecopy')
rng=random.Random(271828)
checks={**cases,'normal-diagnostic':['check',m], 'json5-diagnostic':['check',d],
        'stripped-output':['convert',p,'--to','json','--compact'], 'long-utf8-output':['convert',plain,'--to','json','--compact'], 'escaping-output':['convert',escaped,'--to','json','--compact']}
parity={}
for label,args in checks.items():
    trial={}
    for name in names:
        x=subprocess.run([root/name,*args],cwd=root,capture_output=True,timeout=20)
        trial[name]=[x.returncode,hashlib.sha256(x.stdout).hexdigest(),hashlib.sha256(x.stderr).hexdigest()]
    expected=(label.endswith('diagnostic'))
    assert all(trial[n]==trial['baseline'] for n in names) and bool(trial['baseline'][0])==expected,(label,trial)
    parity[label]=trial['baseline']
print(json.dumps({'parity':parity}),flush=True)
for label,args in cases.items():
    if label not in {"presets","heldout","long-utf8"}: continue
    result={n:[] for n in names}
    for _ in range(21):
        order=list(names);rng.shuffle(order)
        for n in order:
            m=subprocess.run([root/'measure',root/n,*args],cwd=root,capture_output=True,text=True,timeout=20,check=True)
            wall,user,sys,rss=map(float,m.stdout.split())
            result[n].append([wall,user+sys,rss])
    med={n:[round(statistics.median(z),3) for z in zip(*res)] for n,res in result.items()}
    print(json.dumps(dict(case=label,median=med,repetitions=21,cols=['wall_ms','cpu_ms','maxrss_kib'],raw=result)),flush=True)
