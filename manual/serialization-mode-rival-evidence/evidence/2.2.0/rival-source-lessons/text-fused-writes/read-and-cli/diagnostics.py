import pathlib,subprocess
root=pathlib.Path('fixtures')
cases={
'ini':['[broken\nx=1\n','[group]\nitem= hello\n','[mixed]\nx=1\ny=2\n'],
'toml':['x = [1, 2\n','[group]\nx = "a"\ny = 10\n','[mixed]\nxs = [1, 2, 3]\n'],
'json':['{"x": 1,}','{"group":{"x":"a\\\"b","y":10}}','{"mixed":{"xs":[1,2,3]}}']}
count=0
for f,arr in cases.items():
 for i,txt in enumerate(arr):
  p=root/f'diagnostic-{i}.{f}';p.write_text(txt,encoding='utf8')
  for op in ('check','convert'):
   def run(build):
    argv=[f'./b-{build}/tools/bin/configforge','codec',op,str(p),'--as',f]
    if op=='convert':argv+=['--to',f]
    r=subprocess.run(argv,capture_output=True)
    return r.returncode,r.stdout,r.stderr
   a=run('base'); b=run('jsonfused' if f=='json' else 'pair')
   assert a==b,(f,i,op,a,b)
   if i==0:assert a[0]!=0,(f,i,op,a)
   print(f,i,op,a[0],len(a[1]),len(a[2]))
   count+=1
print(count,'complete status/stdout/stderr controls')
