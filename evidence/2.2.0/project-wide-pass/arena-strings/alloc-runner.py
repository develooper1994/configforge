import csv,hashlib,json,pathlib,random,subprocess,sys
root=pathlib.Path(sys.argv[1]).resolve()
d=root/"fixtures"
d.mkdir(exist_ok=True)
def run(w,args, transcript=True):
    return subprocess.run([str(root/w/"probe"),*map(str,args)],stdout=subprocess.PIPE if transcript else subprocess.DEVNULL,stderr=subprocess.PIPE,cwd=d)
def require(ok,condition):
    if not condition:
        raise RuntimeError((ok.returncode,ok.stderr.decode(errors="replace")[:700]))
def comp(args):
    rs=[run(w,args) for w in ("base","new","fixed-only")]
    for r in rs: require(r,r.returncode==0)
    assert rs[0].stdout==rs[1].stdout==rs[2].stdout
    return [x.stderr.strip().decode() for x in rs],hashlib.sha256(rs[0].stdout).hexdigest()
with (root/"alloc-result.tsv").open("w") as fp:
    writer=csv.writer(fp,delimiter="\t");writer.writerow(["lane","keys","seed","base","packed","fixed_only","transcript_sha256"])
    for seed in [6431,6803,9017,10403,19561,36653,41177,99527]:
        rng=random.Random(seed)
        for n in (32,2048):
            kv=[(f"k{i:03x}",str(i) if i%4==0 else ("v" + "x"*rng.choice((1,2,7,13,25)))) for i in range(n)]
            rng.shuffle(kv)
            content={"ini":"".join(f"{k} = {v}\n" for k,v in kv),
                     "json":json.dumps({k:(int(v) if v.isdecimal() else v) for k,v in kv})+"\n",
                     "toml":"".join(f"{k} = "+(v if v.isdecimal() else json.dumps(v))+"\n" for k,v in kv)}
            for fmt,body in content.items():
                p=f"source.{fmt}"
                (d/p).write_text(body,encoding="ascii")
                for prefix,cap in (("",0),("filefixed:",3000000)):
                    vals,dig=comp([prefix+p,n,2,seed,cap]);writer.writerow([prefix+fmt,n,seed,*vals,dig])
            for lane,cap in (("mem-short",0),("fixed-short",3000000)):
                vals,dig=comp([lane,n,2,seed,cap]);writer.writerow([lane,n,seed,*vals,dig])
# Confirm deliberately constrained custom allocator and smallest fixed buffer.
for w in ("base","new","fixed-only"):
    c=run(w,["capped",1,1,123,8200]); print("capped",w,c.returncode,c.stderr.decode().strip())
    lo,hi=1,3000000
    while lo<hi:
        mid=(lo+hi)//2
        r=run(w,["fixed-short",2048,1,123,mid],False)
        if r.returncode==0:hi=mid
        else:lo=mid+1
    b=run(w,["fixed-short",2048,1,123,lo]);require(b,b.returncode==0)
    assert run(w,["fixed-short",2048,1,123,lo-1],False).returncode!=0
    print("fixed-min",w,lo,b.stderr.decode().strip(),hashlib.sha256(b.stdout).hexdigest())
