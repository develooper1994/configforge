"""Isolate XML first-pass duplicate whitespace classification on same archive order."""
import hashlib,json,pathlib,random,shlex,shutil,statistics,subprocess,sys
lab=pathlib.Path(sys.argv[1]).resolve(); out=pathlib.Path(sys.argv[2]).resolve()
out.mkdir(exist_ok=True)
b=lab/'build'
e=next(x for x in json.loads((b/'compile_commands.json').read_text()) if x['file'].endswith('/xml.c') and '/configforge_serialize.dir/' in x['command'])
origin=pathlib.Path(e['file']).read_text()
left=origin.index('static void XMLCALL xml_scan_text')
right=origin.index('static void XMLCALL xml_doctype',left)
old=origin[left:right]
new=old.replace('    int       i;', '    int       i;\n    unsigned long e;')
new=new.replace('    for (i = 0; i < len; ++i) {','    e = s->level[s->depth].element;\n    if ((s->flags[e] & XML_F_TEXT) != 0u) {\n        return;\n    }\n    for (i = 0; i < len; ++i) {')
new=new.replace('            unsigned long e = s->level[s->depth].element;\n','')
assert new!=old
src=out/'xml-probe.c';src.write_text(origin[:left]+new+origin[right:])
cmd=shlex.split(e['command'])
obj=out/'xml.c.o'
cmd[cmd.index('-o')+1]=str(obj);cmd[cmd.index('-c')+1]=str(src)
subprocess.run(cmd,cwd=e['directory'],check=True)
archive=b/'libconfigforge_serialize.a'
candidate=out/'libprobe.a';shutil.copyfile(archive,candidate)
subprocess.run(['ar','r',candidate,obj],check=True)
assert subprocess.check_output(['ar','t',candidate])==subprocess.check_output(['ar','t',archive])
opts=[x for x in cmd if x.startswith(('-D','-I'))]
for key,lib in [('base',archive),('probe',candidate)]:
    subprocess.run(['c++','-O3','-DNDEBUG','-std=c++17',*opts,lab/'xml.cpp',lib,
                    '-lexpat','-lm','-o',out/key],check=True)
sha=lambda x:hashlib.sha256(x).hexdigest()
rng=random.Random(638142)
for p in sorted(lab.glob('*.xml')):
    x=[subprocess.check_output([out/key,p,'exact']) for key in ('base','probe')]
    assert x[0]==x[1]
    ns={key:[] for key in ('base','probe')}
    for _ in range(13):
        ks=list(ns);rng.shuffle(ks);w=set()
        for key in ks:
            timing,proof=subprocess.check_output([out/key,p,'330' if 'small' in p.name else '15']).split()
            ns[key].append(float(timing));w.add(proof)
        assert len(w)==1
    delta=[100*(b/a-1) for a,b in zip(ns['base'],ns['probe'])]
    bs=sorted(statistics.median(rng.choices(delta,k=len(delta))) for _ in range(1900))
    print(json.dumps(dict(case=p.name,input_sha256=sha(p.read_bytes()),exact_output_sha256=sha(x[0]),
                          paired_median_pct=statistics.median(delta),interval=[bs[47],bs[1852]],cpu_samples_ns=ns)),flush=True)
