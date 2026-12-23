import csv, json, os, random, statistics, subprocess, sys, tempfile
from pathlib import Path
new=os.environ.get('HY_EXE','./hyprobe')
old=os.environ.get('OLD_EXE','./oldprobe')
def run(cmd,p):
    v=subprocess.run([*cmd,str(p)],capture_output=True)
    assert v.returncode in (0,1),(cmd,v)
    return v
def values(data):
    root=json.loads(data)
    s=root.get('server')
    if not isinstance(s,dict):s={}
    return [f'int:{s[k]}' if type(s.get(k)) is int else 'not-int' if k in s else 'missing'
            for k in ['port','workers','timeout_ms']]
def check(p,data,valid):
    p.write_bytes(data)
    a=run([new,'check'],p)
    b=run([old,'sax'],p)
    assert a.returncode==b.returncode==int(not valid),(data,a,b)
    if valid:
        expected=values(data)
        assert a.stdout.decode().splitlines()==expected,(data,a,expected)
        assert b.stdout.decode().splitlines()==expected[:1],(data,b)
    else:
        assert a.stdout==b.stdout,(data,a,b)
def checks(p):
    fixtures=[
        b'{"server":{"port":7103},"server":{"workers":18}}',
        b'{"server":{"port":7103,"port":[]},"drop":[{"port":3}]}',
        br'{"s\u0065rver":{"po\u0072t":88,"work\u0065rs":9223372036854775807,"timeout_ms":-9223372036854775808}}',
        b'{"server":{"port":8},"server":null}',
        b'{"server":{"port":9},"server":[{"port":23}]}',
        b'\xef\xbb\xbf{\r\n"server":{"port":-7,"workers":null}}',
    ]
    for doc in fixtures:check(p,doc,True)
    for doc in [b'{} trailing',br'{"server":{"port":1},"drop":"\uD800"}',
                b'{"server":{"port":1},"drop":"\xff"}',b'{"server":{"port":1},"drop":[0,]}',
                br'{"server":{"port":1},"drop":"\q"}',b'{"server":{"port":1},"drop":01}',
                b'{"server":{"port":1},"drop":1e}',b'[]',b'']:
        check(p,doc,False)
    r=random.Random(92151)
    for i in range(128):
        obj={'server':{k:r.choice([None,0,True,[],{'x':1},r.randrange(-1000000,1000000),'é\\\n']) for k in ['port','workers','timeout_ms'] if r.randrange(4)},
             'ignored':['a'*i,{'arr':[i,1e-30]}]}
        data=json.dumps(obj,ensure_ascii=bool(i%2)).encode()
        check(p,data,True);check(p,data+b'!',False)
    print('271 documents matched: independent expected values and original C diagnostics')
def benchmark(p):
    rows=[]
    for kind,num in [('small',120),('plain',28000),('escaped',16000)]:
        for seed in (347,743):
            r=random.Random(seed)
            pool='abc012345XYZ' if kind!='escaped' else 'abc"\\\t\n123'
            data={'logs':[{'s':''.join(r.choices(pool,k=260)),'n':r.randrange(1000000)} for _ in range(num)],
                  'server':{'port':7103,'workers':12,'timeout_ms':900}}
            p.write_text(json.dumps(data,separators=(',',':')))
            assert run([old,'select'],p).stdout==b'int:7103\n'
            assert run([new,'check'],p).stdout==b'int:7103\nint:12\nint:900\n'
            for i in range(8):
                order=['old','hybrid']
                r.shuffle(order)
                data={}
                for mode in order:
                    if mode=='old':
                        z=run([old,'select'],p)
                        assert z.returncode==0 and z.stdout==b'int:7103\n'
                        data['baseline_ms']=float(next(l for l in z.stderr.splitlines() if l.startswith(b'read ')).split()[3])*1000
                    else:
                        z=run([new,'bench'],p)
                        assert z.returncode==0
                        size,first,hit,checksum,retained=z.stdout.split()
                        assert int(checksum)==(3333334*7103+3333333*12+3333333*900) % 2**64
                        data.update(bytes=int(size),hybrid_first_ms=float(first)*1000,
                                    warm_ns=float(hit)*1e9,index_bytes=int(retained))
                if i:rows.append(dict(kind=kind,seed=seed,rep=i,**data))
    fields=['kind','seed','rep','bytes','baseline_ms','hybrid_first_ms','warm_ns','index_bytes']
    with open('trials.csv','w',newline='') as fp:
        w=csv.DictWriter(fp,fields,lineterminator='\n');w.writeheader();w.writerows(rows)
    for kind in ('small','plain','escaped'):
        group=[x for x in rows if x['kind']==kind]
        print(kind, *(round(statistics.median(row[k] for row in group),3)
                      for k in fields[3:]))
with tempfile.TemporaryDirectory() as d:
    p=Path(d)/'fixture.json'
    checks(p)
    if 'test' not in sys.argv[1:]:benchmark(p)
