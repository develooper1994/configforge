import json, shlex, subprocess, pathlib
p=pathlib.Path.cwd()
e=next(x for x in json.load(open('base/compile_commands.json')) if x['file'].endswith('/yaml.c'))
orig=shlex.split(e['command'])
for label,flags in [('base',[]),('conserve',['-fconserve-stack']),('frame',['--param=large-stack-frame=1024','--param=large-stack-frame-growth=100']),('O2',['-O2']),('Os',['-Os'])]:
 out=p/(label+'.o'); a=orig[:];a[a.index('-o')+1]=str(out)
 subprocess.run(a+flags,cwd=e['directory'],check=True)
 print(label,subprocess.check_output(['size',out],text=True).splitlines()[-1])
 for l in out.with_suffix('.su').read_text().splitlines():
  if 'yaml_decode' in l or 'yaml_alias' in l or 'yaml_ly_event' in l or int(l.split('\t')[1])>=256: print(l)
