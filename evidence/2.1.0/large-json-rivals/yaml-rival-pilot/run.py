import hashlib,json,pathlib,random,statistics,subprocess,sys
path=pathlib.Path(sys.argv[1]).resolve()
seed=int(sys.argv[2])
variants=sys.argv[3:]
assert len(variants)>=3
g=random.Random(seed)
for case,rows in [('small',21),('large',4200),('escaped',550)]:
    ids=list(range(rows));g.shuffle(ids)
    values={}
    for i in ids:
        pool='abcAB CD012ç界:!#'
        if case=='escaped':pool+='\n"\\\t'
        values[f'k{i:05}']=''.join(g.choices(pool,k=g.randrange(14,87) if case!='escaped' else g.randrange(220,420)))
    raw=''.join(f'{k}: {json.dumps(v,ensure_ascii=False)}\n' for k,v in values.items()).encode()
    f=path/f'{case}-{seed}.yaml';f.write_bytes(raw)
    gold=b''.join(f'{len(k)}:{k}{len(v.encode())}:{v}\n'.encode() for k,v in sorted(values.items()))
    for v in variants:assert subprocess.check_output([path/v,f,'exact'])==gold,(v,case)
    samples={v:[] for v in variants}
    for _ in range(11):
        order=variants.copy();g.shuffle(order);w=set()
        for v in order:
            ns,n=subprocess.check_output([path/v,f,'300' if case=='small' else '8']).split()
            samples[v].append(float(ns));w.add(n)
        assert len(w)==1
    print(json.dumps(dict(case=case,seed=seed,bytes=len(raw),input_sha=hashlib.sha256(raw).hexdigest(),
                          output_sha=hashlib.sha256(gold).hexdigest(),
                          cpu_ns_medians={v:statistics.median(a) for v,a in samples.items()},
                          cpu_ns_samples=samples)),flush=True)
