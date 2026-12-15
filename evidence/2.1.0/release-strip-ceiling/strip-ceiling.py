import hashlib,json,os,shutil,subprocess,sys
from pathlib import Path
src,work=map(Path,sys.argv[1:]); work.mkdir()
tools=['configforge','configforge-doctor','configforge-gen','configforge-codec','configforge-diff']
variants={'original':[], 'debug':['--strip-debug'], 'unneeded':['--strip-unneeded'],
          'all':['--strip-all'], 'all-no-comment':['--strip-all','-R','.comment'],
          'no-section-headers':['--strip-section-headers']}
fixtures=work/'fixtures'; fixtures.mkdir()
for n,s in [('good','{"k":{"n":17,"s":"text"}}'),('changed','{"k":{"n":18,"s":"text"}}'),('bad','{"k":')]:
 (fixtures/(n+'.json')).write_text(s)
tests=[(0,['--version']),(0,['doctor','--version']),(0,['gen','--version']),(0,['codec','formats']),
       (0,['codec','convert',str(fixtures/'good.json'),'--to','json']),
       (1,['codec','check',str(fixtures/'bad.json'),'--as','json']),
       (1,['diff',str(fixtures/'good.json'),str(fixtures/'changed.json')])]
results={}
for mode,opts in variants.items():
 st=work/mode;st.mkdir()
 for tool in tools:
  f=st/tool;shutil.copy2(src/tool,f)
  if opts:subprocess.run(['strip',*opts,f],check=True)
 parity=[]
 for expected,argv in tests:
  r=subprocess.run([st/'configforge',*argv],capture_output=True,timeout=10)
  assert r.returncode == expected,(mode,argv,r.returncode,r.stderr)
  parity.append([r.returncode,hashlib.sha256(r.stdout).hexdigest(),hashlib.sha256(r.stderr).hexdigest()])
 if results:assert parity==reference,(mode,parity)
 else:reference=parity
 loaded={}
 for tool in tools:
  hdr=subprocess.check_output(['readelf','-Wl',st/tool],text=True)
  loaded[tool]=[l.split()[4:6] for l in hdr.splitlines() if l.strip().startswith('LOAD ')]
 if mode=='original': ref_load=loaded
 else:assert loaded==ref_load,(mode,loaded)
 sizes={t:(st/t).stat().st_size for t in tools}
 results[mode]={'total':sum(sizes.values()),'files':sizes,'loaded_segment_sizes_equal':True,'smoke':len(parity)}
print(json.dumps(results,indent=2))
