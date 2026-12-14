"""Untimed instrumentation: confirm numeric digit blocks, not CPU measurements."""
from pathlib import Path
import subprocess,json,shlex
d=Path.cwd()
e=next(x for x in json.loads(Path('build/compile_commands.json').read_text()) if x['file'].endswith('/lib/numeric/src/numeric.c') and 'configforge_serialize.dir' in x['command'])
opts=[t for t in shlex.split(e['command']) if t.startswith(('-D','-I'))]
src=Path('src/lib/numeric/src/numeric.c').read_text()
mark='static cf_bool cf_ascii_digit_word(const char* s) {'
src=src.replace(mark,'__extension__ unsigned long long cf_digit_hits;\n'+mark)
mark='            ndig += 8;'
assert src.count(mark)==2
src=src.replace(mark,'            ++cf_digit_hits;\n'+mark)
Path('count-swar.c').write_text(src)
wrapper=Path('speed.cpp').read_text().replace('#ifdef COUNT_SIMD_TEST','''#ifdef COUNT_CFG_TEST
extern "C" unsigned long long cf_digit_hits;
#endif
#ifdef COUNT_SIMD_TEST''',1)
mark='  return 0;\n}'
assert wrapper.count(mark)==1
wrapper=wrapper.replace(mark,'''  std::fprintf(stderr, "digit8_hits=%llu\\n",cf_digit_hits);
'''+mark)
Path('count-swar.cpp').write_text(wrapper)
subprocess.run(['gcc','-O3','-march=haswell',*opts,'-c','count-swar.c','-o','count-swar.o'],check=True)
subprocess.run(['g++','-std=c++17','-O3','-march=haswell','-DCF','-DCOUNT_CFG_TEST',*opts,'count-swar.cpp','count-swar.o','digits.a','-lm','-o','digits-count'],check=True)
for case in ('long-15-19','long-41-110','mixed'):
    for v in ('digits','simd','simdswar','simdbounded'):
        r=subprocess.run([d/(v+'-count'),d/'tokens'/f'{case}.txt','1'],capture_output=True,text=True,check=True)
        print(case,v,r.stdout.strip(),r.stderr.strip())
