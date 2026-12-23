import sys,json,collections
for line in open(sys.argv[1]):
    r=json.loads(line)
    if r['stage']!='profile':continue
    c=collections.Counter()
    for label,path,no,frame,n in r['detail']:
        if label=='cf_number_grammar' and 441<=no<=468:
            label='number_exponent'
        c[label]+=n
    r.pop('detail')
    samples=sum(c.values())
    r['samples']=c
    r['percent']={k:round(100*v/samples,2) for k,v in sorted(c.items())}
    print(json.dumps(r))
