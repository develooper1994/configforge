from pathlib import Path
import hashlib, json, subprocess
r=Path.cwd()
w=r/'functional';w.mkdir(exist_ok=True)
inputs = {
  'plain.json': json.dumps({('k'*i): 'x'*i+'é' for i in (0,1,31,32,33,63,64,65,99)},ensure_ascii=False),
  'escapes.json': json.dumps({'k': 'x'*31+'\t"'+ 'y'*32+'\\'+'z'*64+'\n'}),
  'ordinary.json5': "{ a: 'words and spaces é', b: 42 }",
  'invalid-newline.json': '{"k":"'+'x'*64+'\n'+'y"}',
  'unclosed.json': '{"k":"'+'x'*65,
}
variants=('scalar','32','64','p32','p64','combo')
for f,v in inputs.items(): (w/f).write_text(v,encoding='utf-8')
cases=[('check',f) for f in inputs]
for f in ('plain.json','escapes.json'): cases.append(('convert',f,'--to','json','--compact'))
for args in cases:
    got=[]
    for v in variants:
        with (w/'out').open('wb') as a,(w/'err').open('wb') as b:
            ret=subprocess.run([r/f'native-{v}',*args],cwd=w,stdout=a,stderr=b,timeout=15)
        with (w/'out').open('rb') as a,(w/'err').open('rb') as b:
            got.append((ret.returncode,hashlib.file_digest(a,'sha256').hexdigest(),hashlib.file_digest(b,'sha256').hexdigest()))
    expected=int(args[1].startswith(('invalid','unclosed')))
    assert len(set(got))==1 and bool(got[0][0])==bool(expected),(args,got)
    print(*args,got[0][0])
(w/'out').unlink();(w/'err').unlink()
