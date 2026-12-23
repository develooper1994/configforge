import collections,csv,random,statistics,sys
data=collections.defaultdict(lambda:collections.defaultdict(list))
for r in csv.DictReader(open(sys.argv[1]),delimiter="\t"):
    key=(r["format"],int(r["generated_keys"]),int(r["seed"]))
    data[key][r["binary"]].append([int(r[s]) for s in ("untouched_cpu_us","rejected_rewrite_cpu_us","changed_cpu_us")])
scores=collections.defaultdict(list)
for (fmt,n,seed),x in data.items():
    if set(x)!=set("ABLR") or any(len(z)!=2 for z in x.values()):
        continue
    t={k:list(map(sum,zip(*v))) for k,v in x.items()}
    def ratio(a,b,i): return (t[a][i]/t[b][i]-1)*100
    scores[(fmt,n)].append((ratio("B","A",2),ratio("R","L",2),ratio("B","A",1)))
rng=random.Random(58133)
for (fmt,n),rows in sorted(scores.items()):
    z=[x[0] for x in rows]
    med=statistics.median(z)
    b=sorted(statistics.median(rng.choices(z,k=len(z))) for _ in range(4000))
    aa=[x[1] for x in rows]
    print(fmt,n,len(rows),round(med,2),[round(b[i],2) for i in (99,3899)],round(statistics.median(aa),2),round(statistics.median(abs(y) for y in aa),2),round(statistics.median(x[2] for x in rows),2),sum(v<0 for v in z))
