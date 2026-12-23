import hashlib,json,random,shlex,subprocess
from pathlib import Path
p=Path.cwd()
cc=Path('gcc.path').read_text().strip()
cxx=cc[:-3]+'g++'
e=next(x for x in json.loads((p/'build/compile_commands.json').read_text()) if
       x['file'].endswith('/lib/text/src/space.c') and 'configforge_serialize.dir' in x['command'])
opts=[t for t in shlex.split(e['command']) if t.startswith(('-I','-D'))]
e2=next(x for x in json.loads((p/'build/compile_commands.json').read_text()) if
        x['file'].endswith('/lib/numeric/src/numeric.c') and 'configforge_serialize.dir' in x['command'])
opts2=[t for t in shlex.split(e2['command']) if t.startswith(('-I','-D'))]
c=r'''
#include "configforge/cf_text.h"
#include <stdio.h>
static unsigned long blanks_calls, column_calls;
int __real_cf_text_skip(const cf_text_syntax*,cf_text_track*,const char**,const char*,const char**);
unsigned int __real_cf_text_track_col(const cf_text_track*,const char*);
int __wrap_cf_text_skip(const cf_text_syntax* sy, cf_text_track* t,const char** p,
                       const char* end,const char** bad) {
    ++blanks_calls;
    return __real_cf_text_skip(sy,t,p,end,bad);
}
unsigned int __wrap_cf_text_track_col(const cf_text_track* t,const char* p) {
    ++column_calls;
    return __real_cf_text_track_col(t,p);
}
__attribute__((destructor)) static void emit_counts(void) {
    fprintf(stderr,"generic_skip=%lu column_fn=%lu\n",blanks_calls,column_calls);
}
'''
Path('lexer-counter.c').write_text(c)
subprocess.run([cc,'-O3','-march=haswell',*opts,'-c','lexer-counter.c','-o','lexer-counter.o'],check=True)
variants=['shared','ready','strictspace','combined','localcolumn']
for v in variants:
    subprocess.run([cxx,'-std=c++17','-O3','-march=haswell',*opts2,'memory-stage.cpp','lexer-counter.o',
        'shared.o',v+'-json.o','support.a','-lm','-Wl,--wrap=cf_text_skip','-Wl,--wrap=cf_text_track_col',
        '-o',v+'-count'],check=True)
ctx={}
exec(Path('lexer-e2e.py').read_text().split('# Untimed differential')[0],ctx)
f=p/'lexer-counted.json'
for row in map(json.loads,open('lexer-e2e.jsonl')):
 if row.get('stage')!='trial' or row['trial']!=0 or row['case'] not in ('short-large','short-pretty','mixed'):
    continue
 r=random.Random(int(row['seed'],16))
 ts=[ctx['token'](r,row['case']) for _ in range(row['n'])]
 if row['case'].endswith('pretty'):
    bb=('{\r\n  "quotes": [\r\n    '+',\r\n    '.join(ts)+'\r\n  ]\r\n}').encode()
 else: bb=('{"quotes":['+','.join(ts)+']}').encode()
 assert hashlib.sha256(bb).hexdigest()==row['sha256']
 f.write_bytes(bb)
 for v in variants:
    a=subprocess.run(['./'+v+'-count','checked',f,'1'],text=True,capture_output=True,check=True)
    print(row['case'],v,a.stderr.strip())
