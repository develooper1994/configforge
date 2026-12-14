"""Build isolated variants against the same serialized library and compile flags."""
import json, os, pathlib, shlex, subprocess, sys
root = pathlib.Path(__file__).resolve().parents[4]
build, out = map(lambda s: pathlib.Path(s).resolve(), sys.argv[1:])
out.mkdir(exist_ok=True)
source = root/'lib/serialize/src/json.c'
text = source.read_text()
entry = next(e for e in json.loads((build/'compile_commands.json').read_text())
             if e['file'] == str(source) and 'configforge_serialize.dir' in e['command'])
args = shlex.split(entry['command'])
opts = [x for x in args if x.startswith(('-D', '-I'))]
assert '-O3' in args
avx = r'''
#if (defined(__i386__) || defined(__x86_64__)) && (defined(__GNUC__) || defined(__clang__))
#define JS_LAB_AVX 1
#include <immintrin.h>
static __attribute__((target("avx2"), noinline)) size_t
js_raw_run(const char* p, size_t n) {
    size_t i = 0;
    __m256i q = _mm256_set1_epi8('"');
    __m256i b = _mm256_set1_epi8('\\');
    __m256i lo = _mm256_set1_epi8(31);
    while (n - i >= 32u) {
        __m256i v = _mm256_loadu_si256((const __m256i_u*)(const void*)(p + i));
        __m256i c = _mm256_cmpeq_epi8(_mm256_min_epu8(v, lo), v);
        unsigned mask = (unsigned)_mm256_movemask_epi8(
            _mm256_or_si256(c, _mm256_or_si256(_mm256_cmpeq_epi8(v,q),
                                               _mm256_cmpeq_epi8(v,b))));
        if (mask != 0u) return i + (size_t)__builtin_ctz(mask);
        i += 32u;
    }
    return i;
}
#else
#define JS_LAB_AVX 0
#endif
'''
loop = r'''
#if JS_LAB_AVX
        if (s->avx && c >= 32u && c != '"' && c != '\\' &&
            (size_t)(s->end - s->p) >= 96u && cap - n > 32u) {
            size_t available = (size_t)(s->end - s->p);
            size_t room = cap - n - 1u;
            size_t run = js_raw_run(s->p, available < room ? available : room);
            if (run != 0u) {
                if (dst != NULL) memcpy(dst + n, s->p, run);
                n += run;
                s->p += run;
                continue;
            }
        }
#endif
'''
old = """    /* Measuring counted the lines a continuation holds: count again. */
    s->p"""
new = """    /* In strict JSON every accepted escape shrinks. Equal lengths therefore
       prove that the validated bytes between the quotes are the decoded bytes. */
    if (!s->json5 && n == (size_t)(s->p - start) - 2u) {
        memcpy(text, start + 1, n);
        text[n] = '\\0';
    } else {
    /* Measuring counted the lines a continuation holds: count again. */
    s->p"""
for name in ('base', 'copy', 'avx', 'both'):
    t = text
    if name in ('avx', 'both'):
        t = t.replace('typedef struct js_scan {',avx+'\ntypedef struct js_scan {\n#if JS_LAB_AVX\n    int avx;\n#endif',1)
        t = t.replace("    quote = *s->p++;\n    while (s->p < s->end) {\n        unsigned char c = (unsigned char)*s->p;",
                      "    quote = *s->p++;\n    while (s->p < s->end) {\n        unsigned char c = (unsigned char)*s->p;\n"+loop,1)
        t = t.replace('    s.json5  = json5;', '''    s.json5  = json5;
#if JS_LAB_AVX
    s.avx = !json5 && in->n >= 96u && __builtin_cpu_supports("avx2");
#endif''',1)
    if name in ('copy', 'both'):
        assert t.count(old)==1
        t = t.replace(old,new,1).replace('    cf_value_text(&v, text, n);','    }\n    cf_value_text(&v, text, n);',1)
    src = out/(name+'.c')
    obj = out/(name+'.o')
    src.write_text(t)
    cmd = args.copy()
    cmd[cmd.index('-o')+1] = str(obj)
    cmd[cmd.index('-c')+1] = str(src)
    subprocess.run(cmd, check=True, cwd=entry['directory'])
    subprocess.run(['c++','-std=c++17','-O3','-DNDEBUG',*opts,*shlex.split(os.environ.get('LAB_LINK_FLAGS','')),
                    str(pathlib.Path(__file__).with_name('driver.cpp')),str(obj),
                    str(build/'libconfigforge_serialize.a'),'-lm','-o',str(out/name)],check=True)
