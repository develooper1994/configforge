import json, random, tempfile, subprocess, sys
from pathlib import Path
a,b = map(str, map(Path,sys.argv[1:]))
r=random.Random(258291)
cases=[]
for i in range(80):
    text=("xy é 𝄞 \" \\ \r\n"*r.randint(1,300))
    value={"a":text,"server":{"port":r.randint(-(1<<63),(1<<63)-1)},"other":[i,{"q":None}]}
    raw=json.dumps(value,ensure_ascii=bool(i%2)).encode()
    cases.append(("json",raw,True))
    late=[b"!",b'{"later":"\\q"}',b'\xff',b'\x00'][i%4]
    cases.append(("json",raw+late,False))
cases.extend([
    ("json",b'{"a":"'+b'z'*5000+b'\\q"}',False),
    ("json",b'{"a":"\\uD83D\\uDE00"}',True),
    ("json",b'{"a":"\\uD800"}',False),
    ("json",b'{"a":"\\q"}\xff',False),
    ("json",b'{"a":"\\q","z":"\xff"}',False),
    ("json",b'\xef\xbb\xbf{"a":"valid"}',True),
    ("json5",b'{a:"ok",x:3,}',True),
    ("toml",b'a = "x"\n',True),
])
with tempfile.TemporaryDirectory() as d:
    work=Path(d)
    count=0
    def trial(argv, data=None, expected=None):
        global count
        def run(exe):
            v=subprocess.run([exe,*argv],input=data,capture_output=True,timeout=15)
            return v.returncode,v.stdout,v.stderr
        q,w=map(run,(a,b))
        assert q==w,(argv,str(q)[:150],str(w)[:150])
        if expected is not None: assert q[0]==expected,(argv,str(q)[:160])
        count+=1
    for i,(fmt,raw,ok) in enumerate(cases):
        fn=work/f"test.{fmt}"
        fn.write_bytes(raw)
        trial(["check",str(fn)],expected=0 if ok else 1)
        if fmt=="json":
            trial(["check","--as","json","-"],raw,0 if ok else 1)
            if ok and i%6==0:
                trial(["dump",str(fn)],expected=0)
    print(count,"exact status/stdout/stderr pairs")
