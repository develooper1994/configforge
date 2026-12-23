import hashlib,json,random,subprocess,shlex
from pathlib import Path
p=Path.cwd()
cc=Path('gcc.path').read_text().strip()
cxx=cc[:-3]+'g++'
e=next(x for x in json.loads((p/'build/compile_commands.json').read_text()) if
       x['file'].endswith('/lib/numeric/src/numeric.c') and 'configforge_serialize.dir' in x['command'])
opts=[t for t in shlex.split(e['command']) if t.startswith(('-I','-D'))]
variants=('shared','combined','cursor')
for v in variants:
    objs=['shared.o']
    objs.append(v+'-json.o')
    subprocess.run([cxx,'-std=c++17','-O2',*opts,'lexer-diff.cpp',*objs,'support.a','-lm','-o',v+'-jsondiff'],check=True)
seed=1962057183
r=random.Random(seed)
corpus=[]
bad=['0.','01.1','-.1','+2.5','1e','1e+','1.2suffix','-0x2','2e999','1.23.4','/','0e+','1e-']
def token():
    k=r.randint(2,140) if r.randrange(4)==0 else r.randint(2,16)
    digits=str(r.randrange(1,10))+''.join(str(r.randrange(10)) for _ in range(k-1))
    i=r.randint(1,k-1)
    s=digits[:i]+'.'+digits[i:]
    if r.randrange(3)!=0:
        s+=r.choice('eE')+str(r.randrange(-420,335))
    return ('-' if r.randrange(2) else '')+s
for j in range(24064):
    ts=[token() for _ in range(1+r.randrange(12))]
    if j%3==0:
        ts.append(str(r.choice([-1,1])*(2**63+r.randrange(-8,9))))
        ts.append(str(r.randrange(-(2**64),2**64)))
    if j%7==0:
        ts.append(('0.'+'0'*r.randrange(1,48)+'1e'+str(r.randrange(-40,30))))
    if j%17==0:
        ts.append('9'*r.randrange(18,360)+'e'+str(-r.randrange(90,380)))
    if j%4==0: ts[r.randrange(len(ts))]=r.choice(bad)
    if j%13==0: ts.append(r.choice(('-0.0','0.0','9007199254740993','2.2250738585072014e-308','4.9406564584124654e-324','1.7976931348623157e308')))
    mode='5' if j%19==0 else 'J'
    if j%8==0:
        ts.append('{"x":[1,2.0,{"escaped":"a\\nb"}],"flag":true}')
        ts.append('[]')
    if j%9==0:
        ts.append('{"s":"a\\u00e9"}')
    ws=r.choice(('',' ','\t','\n','\r','\r\n    '))
    if mode=='5' and j%2==0: ws += '/* comment \r\n note */'
    body='{'+ws+'"a"'+ws+':'+ws+'['+ws+(','+ws).join(ts)+ws+']'+ws+'}'+ws
    if j%23==0: body=body[:-r.randint(1,min(9,len(body)))]
    if j%131==0: body='\ufeff'+body
    corpus.append(mode+body)
for ws in ('',' ','\t','\r','\n','\r\n   '):
    for x in ('[', '[,', '[1', '[1,', '[1,]', '[1,,0]', '[1 2]', '[1}', '[1, [', '[1,[1,]]', '[[],{}]', '[[]]', '[true,false,null]', '[{"key":"value"}]', '[  ,  ]','[1.,2]','[1,{} 9]', '[1,/*c*/]','[1,/*a*/2]','[1, // line\r\n]'):
        for mode in ('J','5'):
            corpus.append(mode+'{"v":'+x.replace('[','['+ws).replace(',',','+ws).replace(']',ws+']')+'}')
raw=('\x1e'.join(corpus)+'\x1e').encode('utf-8')
results=[]
for v in variants:
    results.append(subprocess.check_output([p/(v+'-jsondiff')],input=raw,timeout=50))
assert all(a==results[0] for a in results),[hashlib.sha256(x).hexdigest() for x in results]
assert len(results[0].splitlines())==len(corpus)
print(json.dumps(dict(seed=seed,documents=len(corpus),sha256=hashlib.sha256(raw).hexdigest(),
         receipt=hashlib.sha256(results[0]).hexdigest(),exact_variants=variants)))
