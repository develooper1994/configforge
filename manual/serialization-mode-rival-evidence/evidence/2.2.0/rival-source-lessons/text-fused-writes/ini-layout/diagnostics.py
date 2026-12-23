import pathlib,subprocess
p=pathlib.Path('fixtures');p.mkdir(exist_ok=True)
examples=['[broken\nx=10\n','key = ""\n','[section]\nx = -2\ny = words\n','a = 1\na = 2\n','[long.section]\nname = "has spaces"\n']
count=0
for i,s in enumerate(examples):
 f=p/f'diag-{i}.ini';f.write_text(s,encoding='utf8')
 for op in ('check','convert'):
  def run(a):
   v=[f'./b-{a}/tools/bin/configforge','codec',op,str(f),'--as','ini']
   if op=='convert':v+=['--to','ini']
   w=subprocess.run(v,capture_output=True)
   return w.returncode,w.stdout,w.stderr
  g=run('base')
  for a in ('inline','noinline','split','layout'):
   assert run(a)==g,(a,i,op)
   count+=1
print(count,'exact result/diagnostic comparisons')
