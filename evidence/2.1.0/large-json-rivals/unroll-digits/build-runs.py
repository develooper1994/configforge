"""Build the same decimal-run translation unit with a benchmark-only entry."""
from pathlib import Path
import json,shlex,subprocess
p=Path.cwd()
e=next(z for z in json.loads(Path('build/compile_commands.json').read_text())
       if z['file'].endswith('lib/serialize/src/json.c') and 'configforge_serialize.dir' in z['command'])
opts=[t for t in shlex.split(e['command']) if t.startswith(('-I','-D'))]
cc=Path('gcc.path').read_text().strip()
entry=r'''
/* External call for an isolated decimal run benchmark, not product API. */
cf_u64 trial_digit_run(const char *p, size_t n, size_t before) {
    js_scan s;
    size_t count;
    size_t kept=before;
    cf_u64 w=before ? 1u : 0u;
    s.p=p;
    s.end=p+n;
    count=js_decimal_run(&s,&w,&kept);
    return w ^ ((cf_u64)count << 1) ^ ((cf_u64)kept << 9) ^
           ((cf_u64)(s.p-p) << 17);
}
'''
for v in ('shared','unroll0','unroll4','unroll8'):
    src=Path(f'micro-{v}.c')
    src.write_text(Path(f'json-{v}.c').read_text()+entry)
    subprocess.run([cc,'-O3','-DNDEBUG','-march=haswell','-std=c90','-pedantic',*opts,
                    '-c',str(src),'-o',f'micro-{v}.o'],check=True)
    subprocess.run([cc[:-3]+'g++','-O3','-std=c++17','digit-run-bench.cpp',
                    f'micro-{v}.o','shared.o','support.a','-lm','-o',f'{v}-run'],check=True)
