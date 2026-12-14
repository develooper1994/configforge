"""Fresh production baseline/copy parity on TOML text paths."""
import hashlib,json,pathlib,random,subprocess,sys
out=pathlib.Path(sys.argv[1]).resolve()
seed=int(sys.argv[2])
r=random.Random(seed)
count={}
h=hashlib.sha256()
line_parts=['abc','\\t','\\e','\\x41','\\u00e9','\\U0001F603','\\\\','\\"','é','\t','界']
planned=[
    'v = ""', "v = ''", 'v = "é\"x"', 'v = "abc\tdef"', 'v = "\\x00"',
    'v = """\n\nabc\r\nx"""', "v = '''\nabc\r\nx'''",
    'v = """x\\"y"""', 'v = """x"""""', "v = '''x'''''",
    'v = """x\\  \n\n   y"""', 'v = """x\\  \r\n\r\n   y"""',
    'v = "\\uD800"', 'v = "x\\q"', 'v = "a\x7fb"', 'v = "abc\n"',
    'v = """\\q"""', 'v = """never closed', "v = '''x''''''",
]
for i in range(2600):
    n=(0,1,31,32,63,64,255,256,257,1024)[i%10] if i%3==0 else r.randint(1,320)
    s=''.join(r.choices('abc123 é界',k=n))
    form=i%5
    quote='"""' if form==2 else "'''" if form==3 else "'" if form==1 else '"'
    if len(quote)==3 and i%3: s=r.choice(['\n','\r\n'])+s
    if form==4:s+=''.join(r.choices(line_parts,k=r.randrange(1,8)))
    if form==2:s+=r.choice(('\\\n      c','\r\n\t hi','\n',''))
    if i%17==0:s+=r.choice(('\x07','\x7f','\n','\r'))
    tail=quote+'\nnext = "untouched"\n'
    if i%19==0:tail=tail[:r.randrange(len(tail))]
    planned.append('label = '+quote+s+tail)
f=out/f'differential-{seed}.toml'
for i,s in enumerate(planned):
    raw=s.encode();f.write_bytes(raw);h.update(raw)
    x=[subprocess.run([out/v,f,'exact'],capture_output=True) for v in ('configforge','cf_copy','cf_word')]
    assert x[0].returncode in (0,3),(i,x[0])
    assert all((x[0].returncode,x[0].stdout,x[0].stderr)==(y.returncode,y.stdout,y.stderr) for y in x[1:]),(i,raw,x)
    count[x[0].returncode]=count.get(x[0].returncode,0)+1
print(json.dumps(dict(seed=seed,documents=len(planned),status=count,input_sequence_sha256=h.hexdigest())))
