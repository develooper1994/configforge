import csv, html, pathlib, random, subprocess, tempfile, os, statistics
os.sched_setaffinity(0,{sorted(os.sched_getaffinity(0))[-3]})
def cmd(engine,mode,f,num,form,dump=False):
    c=['java','Prop.java',str(f),str(num)] if engine=='java' else ['./native',engine,mode,str(f),str(num),form]
    return subprocess.run(c+(['dump'] if dump else []),capture_output=True)
def exact(rows):
    return b''.join(str(len(a)).encode()+b':'+a+b'\n' for row in rows for a in map(str.encode,row))
rng=random.Random(977)
with tempfile.TemporaryDirectory() as td,open('raw.csv','w') as fc:
 writer=csv.writer(fc);writer.writerow(('format','size','seed','mode','engine','cpu_ms','wall_ms','peak_kib'))
 for form in ('xml','properties'):
    for n in (24,2048):
     for seed in range(6):
      d=random.Random(seed+999); rows=[('k%05d'%i,'x'+''.join(d.choices('abc&éø 123',k=32))+'x') for i in range(n-1)]
      rows.append(('target','some & text'));d.shuffle(rows)
      f=pathlib.Path(td)/('input.'+form)
      if form=='xml': f.write_text('<doc>'+''.join(f'<{k}>{html.escape(v)}</{k}>' for k,v in rows)+'</doc>')
      else: f.write_text(''.join(k+'='+v.replace(' ','\\ ')+'\n' for k,v in rows))
      modes=('sax','dom','select','index') if form=='xml' else ('dom',)
      for mode in modes:
       expected=exact(sorted(rows) if form=='properties' else rows if mode in ('sax','dom') else [row for row in rows if row[0]=='target'])
       engines=['cf','expat','libxml2'] if form=='xml' else ['cf','java']
       rng.shuffle(engines)
       dg=None
       for e in engines:
        q=cmd(e,mode,f,1,form,True)
        assert q.returncode==0 and q.stdout==expected,(form,n,seed,mode,e,q.stderr,q.stdout[:160],expected[:160])
        nr=100 if n==24 else 60
        q=cmd(e,mode,f,nr,form)
        assert q.returncode==0 and (dg is None or q.stdout==dg),(e,q.stderr)
        dg=q.stdout
        cpu,wall,rss=map(int,q.stderr.split()); writer.writerow((form,n,seed,mode,e,cpu/1e6/nr,wall/1e6/nr,rss));fc.flush()
 for form,invalid,engs in [('xml','<doc><target>valid</target><broken></doc>',['cf','expat','libxml2']),('properties','target=valid\nbroken=\\uQQQQ\n',['cf','java'])]:
  f=pathlib.Path(td)/'invalid';f.write_text(invalid)
  for e in engs:
   for mode in (('sax','dom','select','index') if form=='xml' else ('dom',)):
    assert cmd(e,mode,f,1,form).returncode!=0,(form,e,mode)
