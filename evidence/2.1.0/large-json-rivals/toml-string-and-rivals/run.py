"""TOML typed parity, independent fixtures and paired measurements."""
import argparse,hashlib,json,math,os,pathlib,random,shlex,statistics,struct,subprocess
p=argparse.ArgumentParser()
p.add_argument('bins',type=pathlib.Path)
p.add_argument('fixtures',type=pathlib.Path)
p.add_argument('seed',type=int)
p.add_argument('--rounds',type=int,default=9)
p.add_argument('--vendor',action='store_true')
p.add_argument('--candidate',action='store_true')
p.add_argument('--word',action='store_true')
p.add_argument('--only-local',action='store_true')
p.add_argument('--case',action='append')
a=p.parse_args()
bins=a.bins.resolve()
fixtures=a.fixtures.resolve()/'tests'
variants=('configforge','tomlpp','toml11')
if a.only_local:variants=('configforge',)
if a.candidate:variants+=('cf_copy',)
if a.word:variants+=('cf_word',)
r=random.Random(a.seed)
prefix=shlex.split(os.getenv('PIN',''))
sha=lambda d:hashlib.sha256(d).hexdigest()
def launch(variant,f,cmd):
    return subprocess.run([*prefix,bins/'child',bins/variant,f,cmd],capture_output=True,timeout=75)
def error(result):
    return '\n'.join(s for s in result.stderr.decode(errors='replace').splitlines() if not s.startswith('PEAK '))[:240]
def receipt(rows):
    u64=lambda x:struct.pack('<Q',x)
    out=[u64(len(rows))]
    for k, v in sorted(rows.items(),key=lambda x:x[0].encode()):
        key=k.encode()
        t=v['type'];s=v['value'];b=0;data=b''
        if t=='integer':t=b'i';b=int(s)%(2**64)
        elif t=='bool':t=b'b';b=int(s=='true')
        elif t=='float':
            t=b'f';f=float(s)
            b=0x7ff8000000000000 if math.isnan(f) else struct.unpack('<Q',struct.pack('<d',f))[0]
        elif t=='string':t=b's';data=s.encode()
        else:raise ValueError(t)
        out.extend([u64(len(key)),key,t,u64(b),u64(len(data)),data])
    return b''.join(out)
if a.vendor:
    keep=[]
    valid=[x for x in (fixtures/'files-toml-1.1.0').read_text().splitlines()
           if x.startswith('valid/') and x.endswith('.toml')]
    for i in valid:
        example=fixtures/i
        expected=json.loads(example.with_suffix('.json').read_text())
        try:gold=receipt(expected)
        except (TypeError,ValueError,KeyError,AttributeError):continue
        xs=[launch(v,example,'exact') for v in variants]
        keep.append(dict(source=i,input_sha256=sha(example.read_bytes()),expected_sha256=sha(gold),
                         backends={v:dict(status=x.returncode,oracle=x.returncode==0 and x.stdout==gold,
                                          output_sha256=sha(x.stdout),error=error(x))
                                   for v,x in zip(variants,xs)}))
    print(json.dumps(dict(fixture_count=len(valid),flat_fixture_count=len(keep),
             oracle_pass={v:sum(x['backends'][v]['oracle'] for x in keep) for v in variants},
             all_match=sum(all(k['oracle'] for k in x['backends'].values()) for x in keep),
             fixtures=keep)),flush=True)
def keys(n,make):
    ids=list(range(n));r.shuffle(ids)
    return ''.join(f'k{i:05d} = '+make(i)+'\n' for i in ids)
def text(n,alphabet):
    # A varying textual motif, same bytes presented to all parsers.
    t=''.join(r.choices(alphabet,k=min(n,8192)))
    return json.dumps((t*(1+n//max(1,len(t))))[:n],ensure_ascii=False)
def radix(i):
    radixfn=r.choice((bin,oct,hex))
    magnitude=r.randrange(2**39,2**63)
    fmt=radixfn(magnitude)
    if i%3==0:
        fmt=fmt[:2]+'_'.join(fmt[j:j+4] for j in range(2,len(fmt),4))
    return fmt
corpus=[
    ('tiny',keys(8,lambda i:r.choice(('true','false','"ok"','-152'))),1500),
    ('short_text',keys(3500,lambda i:text(r.randrange(6,68),'ab Z2ñ界')),4),
    ('large_ascii',keys(2,lambda i:text(1<<20,'abcd ABCD1234 #[]')),3),
    ('escaped',keys(200,lambda i:text(2200,'aañb☀\n"\\')),4),
    ('wide_radix',keys(3200,radix),5),
    ('mixed',keys(2400,lambda i: (
        lambda: text(r.randrange(10,96),'abcñ☀\n'),
        lambda: str(r.randrange(-2**62,2**62)),
        lambda: radix(i),
        lambda: f'{r.randrange(-2**24,2**24)/64:.6f}',
        lambda: r.choice(('true','false')) )[i%5]()),5),
]
if a.rounds==0:raise SystemExit(0)
case_dir=bins/f'inputs-{a.seed}';case_dir.mkdir(exist_ok=True)
for name,s,repeats in corpus:
    if a.case and name not in a.case:continue
    f=case_dir/(name+'.toml');f.write_text(s)
    xs=[launch(v,f,'exact') for v in variants]
    statuses={v:x.returncode for v,x in zip(variants,xs)}
    eq=all(x.returncode==0 and x.stdout==xs[0].stdout for x in xs)
    row=dict(seed=a.seed,case=name,bytes=f.stat().st_size,sha256=sha(f.read_bytes()),
             output={v:sha(x.stdout) for v,x in zip(variants,xs)},status=statuses,
             exact=eq,errors={v:error(x) for v,x in zip(variants,xs) if error(x)})
    if not eq: print(json.dumps(row),flush=True);continue
    runs={v:[] for v in variants}
    for _ in range(a.rounds):
        vs=list(variants);r.shuffle(vs)
        checks=set()
        for v in vs:
            q=launch(v,f,str(repeats))
            q.check_returncode()
            digest,cpu,wall,_child_self_rss=q.stdout.split()
            rss=next(l.split()[1] for l in q.stderr.splitlines() if l.startswith(b'PEAK '))
            checks.add(digest)
            runs[v].append([float(cpu),float(wall),int(rss)])
        assert len(checks)==1,(name,checks)
    row['repeats']=repeats
    row['medians']={v:list(map(statistics.median,zip(*runs[v]))) for v in variants}
    row['samples']=runs
    print(json.dumps(row),flush=True)
