from pathlib import Path
import subprocess
examples=[
 '[broken\nx=1\n','root = 1\n[section]\nname = words\n',
 '[a.b]\nlist[] = 1\nlist[] = 2\nname = "value"\n',
 '[a]\nlist[0] = 9\nlist[2] = 11\n','[a]\nlist[] = 1\nother=2\nlist[] = 3\n',
 'name = "has spaces"\n[header]\ntext = "# comment-looking"\n',
 'root = 1\n[.bad]\nx = 3\n','empty = ""\n','dup = 2\ndup = 6\n',
 '\ufeff[section]\r\na = 123\r\nb = -456\r\n',
 'name='+'x'*300+'\n','[a]\nq = \'hello\'\n']
count=0
for i,v in enumerate(examples):
 p=Path('fixtures')/f'ini-complex-{i}.ini';p.parent.mkdir(exist_ok=True);p.write_text(v,encoding='utf8')
 for op in ('check','convert'):
  def invoke(a):
   cmd=[f'./b-{a}/tools/bin/configforge','codec',op,str(p),'--as','ini']
   if op=='convert':cmd+=['--to','ini']
   r=subprocess.run(cmd,capture_output=True)
   return (r.returncode,r.stdout,r.stderr)
  base=invoke('base')
  for a in ('split','fused','inline'):
   assert invoke(a)==base,(a,i,op)
   count+=1
  if i in (0,6):assert base[0]!=0,(i,op)
print(count,'exact status/output/diagnostic comparisons')
