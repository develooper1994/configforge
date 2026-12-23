import subprocess,re,sys
from pathlib import Path
def proc(*args):return subprocess.check_output(args,text=True)
base=None
for a in ('base','inline','noinline','split','layout','rel'):
 o=next(Path(f'b-{a}').glob('**/src/ini.c.o'))
 m=next(l for l in proc('nm','-S',str(o)).splitlines() if l.endswith(' ini_decode'))
 addr,size=m.split()[:2]
 code=proc('objdump','--no-show-raw-insn','-dr','--disassemble=ini_decode',str(o))
 ins=[]
 for l in code.splitlines():
  q=re.match(r'^\s*[a-f0-9]+:\s+(.+)$',l)
  if not q:continue
  value=q[1].strip()
  value=re.sub(r'\b[0-9a-f]+\s+(<[^>]+>)',r'\1',value)
  value=re.sub(r'0x[0-9a-f]+\(%rip\)',r'RIP_DISP(%rip)',value)
  ins.append(value)
 if base is None:base=ins
 print(a,'offset',addr,'bytes',int(size,16),'normalized_lines',len(ins),'equals_base',ins==base)
 Path(f'{a}-ini-decode-normalized.txt').write_text('\n'.join(ins)+'\n')
