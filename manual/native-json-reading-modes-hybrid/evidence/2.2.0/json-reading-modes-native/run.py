import json, os, random, resource, statistics, subprocess, tempfile
from pathlib import Path
exe=os.environ.get('PROJ_PROBE','./probe')
modes=('dom','sax','select','index')
def run(mode,p):
    # Each probe is a fresh process. Decode CPU timing is emitted by C.
    q=subprocess.run(['./rss',exe,mode,str(p)],capture_output=True)
    if q.returncode not in (0,1):raise RuntimeError((mode,q.returncode,q.stdout,q.stderr))
    peak=[int(ln.split()[1]) for ln in q.stderr.splitlines() if ln.startswith(b'peak ')]
    assert len(peak)==1
    return q.returncode,q.stdout,q.stderr,peak[0]
def check(p,data,want=None):
    p.write_bytes(data)
    x=[run(m,p)[:2] for m in modes]
    assert x.count(x[0])==len(x),(data,x)
    if want is not None:assert x[0]==(0,want),x
    else:assert x[0][0]==1,(data,x)
def tests():
    with tempfile.TemporaryDirectory() as d:
        p=Path(d)/'f.json'
        cases=[
            (b'{}',b'missing\n'),
            (b'{"server":{"port":7},"drop":9223372036854775808}',b'int:7\n'),
            (b'{"server":{"port":3},"server":0}',b'missing\n'),
            (b'{"server":{"port":3},"server":"x"}',b'missing\n'),
            (b'{"server":{"port":3},"server":{}}',b'missing\n'),
            (b'{"server":{"port":3},"server":{"port":7}}',b'int:7\n'),
            (b'{"server":{"port":3,"port":["a"]}}',b'not-int\n'),
            (br'{"s\u0065rver":{"po\u0072t":-9223372036854775808}}',b'int:-9223372036854775808\n'),
            (b'\xef\xbb\xbf{\r\n"server": {"port": 9223372036854775807}}',b'int:9223372036854775807\n'),
            (b'{"server":{"port":null},"drop":["abc"]}',b'not-int\n'),
        ]
        bad=[b'',b'[]',b'{"server":{"port":7}}{}',b'{"server":{"port":7},"drop":01}',
             br'{"server":{"port":7},"drop":"\uD800"}',br'{"server":{"port":7},"drop":"\q"}',
             b'{"server":{"port":7},"drop":"\xff"}',b'{"server":{"port":7},"drop":[1,]}',
             b'{"server":{"port":7},"drop":1e}',
             b'{"server":{"port":7},"drop":'+b'['*80+b']'*80+b'}']
        for data,want in cases:check(p,data,want)
        for data in bad:check(p,data)
        r=random.Random(196)
        for i in range(96):
            val=r.randrange(-9223372036854775808,9223372036854775808)
            obj={'drop':[i,{'test':'a"é\\\n'*i}],'server':{'port':val}}
            data=json.dumps(obj,ensure_ascii=bool(i%2)).encode()
            check(p,data,('int:%d\n'%val).encode())
            check(p,data+b'!',None)
    print('848 mode runs checked')
def bench():
    with tempfile.TemporaryDirectory() as d,open('raw.jsonl','w') as out:
        p=Path(d)/'f.json'
        for kind,n in [('small',120),('plain',30000),('escaped',18000)]:
            for seed in (577,1859):
                r=random.Random(seed)
                pool='abcd XYZ01234' if kind!='escaped' else 'abcd"\\\t\n123'
                data={'logs':[{'n':r.randrange(10000000),'s':''.join(r.choices(pool,k=270)),'b':bool(i%2)} for i in range(n)],'server':{'port':7103}}
                p.write_text(json.dumps(data,separators=(',',':')))
                for i in range(12):
                    order=list(modes)+['sax']
                    r.shuffle(order)
                    for seq,mode in enumerate(order):
                        rc,output,err,peak=run(mode,p)
                        assert rc==0 and output==b'int:7103\n',(mode,rc,output,err)
                        lines=[ln.split() for ln in err.decode().splitlines()]
                        timing=next(ln for ln in lines if ln[0]=='read')
                        index=next((ln for ln in lines if ln[0]=='index'),None)
                        if i:
                            out.write(json.dumps(dict(kind=kind,seed=seed,rep=i,seq=seq,mode=mode,peak_kib=peak,bytes=int(timing[1]),read_ms=float(timing[2])*1000,decode_ms=float(timing[3])*1000,index_bytes=int(index[1]) if index else None,snapshot_ms=float(index[2])*1000 if index else None,index_us=float(index[3])*1e6 if index else None))+'\n')
    rows=[json.loads(x) for x in Path('raw.jsonl').read_text().splitlines()]
    for kind in ('small','plain','escaped'):
        for mode in modes:
            group=[x for x in rows if x['kind']==kind and x['mode']==mode]
            med=lambda k:round(statistics.median(x[k] for x in group),3)
            print(kind,mode,med('bytes'),med('read_ms'),med('decode_ms'),med('peak_kib'),med('snapshot_ms') if mode=='index' else '-',med('index_us') if mode=='index' else '-')
        aa=[]
        for seed in (577,1859):
            for i in range(1,12):
                a,b=[x['decode_ms'] for x in rows if (x['kind'],x['mode'],x['seed'],x['rep'])==(kind,'sax',seed,i)]
                aa.append(abs(a-b)/min(a,b)*100)
        print(kind,'SAX A/A median absolute %',round(statistics.median(aa),2))
if __name__=='__main__':
    import sys
    tests()
    if 'test' not in sys.argv[1:]:bench()
