import hashlib,json,random,subprocess
from pathlib import Path
p=Path.cwd();r=random.Random(101773198)
f=p/'capacity-case.toml'
def run(v,t):
    f.write_text(t+'\n')
    return subprocess.run([p/(v+'-pipeline'),'0','toml',f],capture_output=True,text=True)
ok=failed=unchanged=0
bits=(2,8,16)
for radix,prefix,code in [(2,'0b','b'),(8,'0o','o'),(16,'0x','x')]:
    for n in sorted({0,1,radix-1,radix,2**38,2**39-1,2**39,2**40-1,2**62,2**63-1} |
                    {r.randrange(0,2**63) for _ in range(50)}):
        for pad in (0,3,40,127):
            digits='0'*pad+format(n,code)
            for punct in ('plain','underscores'):
                x=digits if punct=='plain' else '_'.join(digits)
                text='value='+prefix+x
                a=run('capacity',text);b=run('combined',text)
                assert a.returncode==0 and a.stdout==f'I {n:016x}\n' and not a.stderr,(radix,n,pad,punct,a)
                if b.returncode==0:
                    assert a.stdout==b.stdout
                    unchanged+=1
                ok+=1
    for x in ('','_','12__1','1_',format(2**63,code),format(2**64-1,code),format(2**64,code),
              '0'*145+format(2**64,code),('1'*200)+'q',('1'*200)+'.1'):
        q=run('capacity','value='+prefix+x)
        assert q.returncode==3,(radix,x,q)
        failed+=1
for x in ('+0x1','-0b1','+0o1','0x_1','0b2','0o8'):
    assert run('capacity','value='+x).returncode==3
    failed+=1
p.joinpath('limit-63.toml').write_text('v=0b'+'1'*63+'\n')
print(json.dumps(dict(accepted_exact=ok,already_accepted_exact=unchanged,
   newly_accepted_exact=ok-unchanged,invalid_and_overflow_rejected=failed,
   source_limit_case_sha256=hashlib.sha256(p.joinpath('limit-63.toml').read_bytes()).hexdigest())))
