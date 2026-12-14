from pathlib import Path
p=Path('mant-trials.py')
s=p.read_text().replace("v+'-mem'","v+'-int'")
a=s.index("for case,n,lo,hi,prob,pretty in [")
b=s.index("    med=defaultdict(list)",a)
s=s[:a]+'''for case,n,pretty in [('short-integers',140000,False),('mixed-width-i64',90000,False)]:
'''+s[b:]
old="        nums=[number(r,lo,hi,prob) for _ in range(n)]"
new='''        if case=='short-integers':
            nums=[str(r.randrange(-10**w+1,10**w)) for w in (r.randrange(1,10) for _ in range(n))]
        else:
            edge=(-2**63,-2**63+1,-9007199254740993,9007199254740993,2**63-2,2**63-1,0,-1,1)
            nums=[str(r.choice(edge) if r.randrange(9)==0 else r.randrange(-2**63,2**63)) for _ in range(n)]'''
assert s.count(old)==1
s=s.replace(old,new).replace("struct.pack('>d',float(t)).hex()", "struct.pack('>q',int(t)).hex()")
Path('typed-int-generated.py').write_text(s)
