from pathlib import Path
import collections,hashlib,json,os,random,re,secrets,struct,subprocess
p=Path.cwd()
variants=('shared','cursor','yy')
os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
master=secrets.randbits(128); rng=random.Random(master)
def digest(b):return hashlib.sha256(b).hexdigest()
def classify(path,no,frames):
    p=Path(path).name
    if p.startswith('json-'):
        if 'js_decimal_run' in frames:return 'digit_run'
        if 'js_number' in frames and 404<=no<=479:return 'cf_number_grammar'
        if 'js_number_value' in frames or 'js_number' in frames:return 'number_dispatch'
        return 'parser_structure'
    if p=='numeric-shared.c':
        if 'cf_text_to_f64' in frames or 'cf_decimal_to_f64' in frames:return 'number_fallback'
        return 'number_conversion'
    if p=='yyjson.c':
        if 4140<=no<=4175 and 'read_num' in frames:return 'number_exponent'
        if 3855<=no<4140 and 'read_num' in frames:return 'yy_number_grammar'
        if 4176<=no<4490 and 'read_num' in frames:return 'number_conversion'
        if ('read_num' in frames and ('f64' in frames or 'pow10' in frames or 'u128' in frames)):
            return 'number_conversion_glue'
        return 'parser_structure' if 'read_num' not in frames else 'number_attribution_uncertain'
    if 'utf8' in frames or 'encoding_check' in frames:return 'utf8_validation'
    if '/lib/text/' in path:return 'text_helpers'
    if p.startswith('profile-') or '/include/c++/' in path:return 'output_and_harness'
    if 'stage-sample' in path or not no:return 'unresolved_or_system'
    return 'remaining_mapped'
def sample_map(exe,data):
    addresses=collections.Counter(data.splitlines()); counts=collections.Counter()
    keys=list(addresses)
    results=subprocess.check_output(['addr2line','-a','-f','-i','-e',exe],input=b'\n'.join(keys)+b'\n').decode()
    details=collections.Counter()
    xs=re.split(r'(?m)^(0x[0-9a-f]+)\n',results)
    canonical={int(k,16):n for k,n in addresses.items()}
    for a,text in zip(xs[1::2],xs[2::2]):
        ls=text.splitlines(); no=0; path=''
        for line in ls[1::2]:
            m=re.match(r'(.+?):([0-9]+)',line)
            if m: path,no=m.group(1),int(m.group(2));break
        label=classify(path,no,'|'.join(ls[::2]))
        n=canonical[int(a,16)];counts[label]+=n
        details[(label,Path(path).name,no,'|'.join(ls[::2]))]+=n
    assert sum(counts.values())==len(data.splitlines())
    return dict(counts), [[*k,n] for k,n in details.most_common()]
print(json.dumps(dict(stage='freeze',seed=master,executables={v:digest((p/(v+'-mem')).read_bytes()) for v in variants})),flush=True)
for case,count in [('short',150000),('medium',90000),('long',22000)]:
    for panel,usec in enumerate((1003,2003)):
        seed=rng.getrandbits(64);r=random.Random(seed)
        tokens=[]
        for _ in range(count):
            k=r.randint(*( (2,10) if case=='short' else (12,19) if case=='medium' else (36,88)))
            ds=str(r.randrange(1,10))+''.join(str(r.randrange(10)) for _ in range(k-1))
            d=r.randrange(1,k)
            tokens.append(('-' if r.randrange(2) else '')+ds[:d]+'.'+ds[d:]+'e'+str(r.randrange(-22,20)))
        raw=('{"quotes":['+','.join(tokens)+']}').encode();Path('stage-input.json').write_bytes(raw)
        bits=[struct.pack('>d',float(t)).hex() for t in tokens]
        wanted=digest(('\n'.join(bits)+'\n').encode()); total=sum(int(b,16) for b in bits)&((1<<64)-1)
        order=list(variants);r.shuffle(order)
        for v in order:
            exe=p/(v+'-mem')
            args=[exe,'checked','stage-input.json']
            out=subprocess.check_output(args+['0'])
            assert digest(out)==wanted,(case,panel,v)
            repeats=240 if case!='long' else 440
            q=subprocess.run(args+[str(repeats)],check=True,capture_output=True,env={**os.environ,'CF_SAMPLE_US':str(usec)},timeout=55)
            ms,n,h=q.stdout.split()
            assert int(n)==count*repeats and int(h,16)==total*repeats%(1<<64)
            categories,detail=sample_map(exe,q.stderr)
            print(json.dumps(dict(stage='profile',case=case,panel=panel,poll_us=usec,seed=seed,n=count,
              sha256=digest(raw),ordered_sha256=wanted,reader=v,profile_ms_per_file=float(ms),
              samples=categories,detail=detail)),flush=True)
