from pathlib import Path
import json,shlex,subprocess
cc=Path('gcc.path').read_text().strip()
cxx=cc[:-3]+'g++'
items=json.loads(Path('build/compile_commands.json').read_text())
e=next(x for x in items if x['file'].endswith('/lib/numeric/src/numeric.c') and 'configforge_serialize.dir' in x['command'])
f=[x for x in shlex.split(e['command']) if x.startswith(('-I','-D'))]
cf=Path('profile-cf.cpp').read_text()
assert cf.count('value->type!=CF_TYPE_REAL')==1
cf=cf.replace('value->type!=CF_TYPE_REAL','value->type!=CF_TYPE_INT').replace(
 'std::memcpy(&bits,&value->u.r,sizeof(bits));','bits=static_cast<uint64_t>(value->u.i);')
Path('int-cf.cpp').write_text(cf)
s=Path('profile-yy.cpp').read_text()
s=s.replace('void take(double d){\n        uint64_t q;\n        std::memcpy(&q,&d,8);','void take(uint64_t q){')
assert 'void take(uint64_t q)' in s
a='''            if(!yyjson_is_real(v)){yyjson_doc_free(doc);return 3;}
            rec.take(yyjson_get_real(v));'''
b='''            if(yyjson_is_sint(v)) {
                rec.take(static_cast<uint64_t>(yyjson_get_sint(v)));
            } else if(yyjson_is_uint(v) && yyjson_get_uint(v)<=INT64_MAX) {
                rec.take(yyjson_get_uint(v));
            } else { yyjson_doc_free(doc); return 3; }'''
assert s.count(a)==1
Path('int-yy.cpp').write_text(s.replace(a,b))
for v in ('shared','cursor','mantissa','both','yy'):
    extra=['-DYY','-I','rival','int-yy.cpp','yyjson.o'] if v=='yy' else [
        *f,'int-cf.cpp',f'json-{v}.o','numeric.o','support.a','-lm']
    subprocess.run([cxx,'-std=c++17','-O3','-march=haswell','-DNDEBUG','-no-pie','stage-sample.o',
                    *extra,'-o',v+'-int'],check=True)
