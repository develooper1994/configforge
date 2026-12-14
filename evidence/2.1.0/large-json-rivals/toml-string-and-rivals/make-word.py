"""Research probe. Layer a bounded portable word prefix over scalar copy."""
from pathlib import Path
import sys
s=Path(sys.argv[1]).read_text()
assert '#include <string.h>' in s
s=s.replace('#include <string.h>','#include <string.h>\n#include <limits.h>',1)
start='static size_t toml_string(toml_scan* s, char* dst, size_t cap, cf_bool multi) {'
fun='''/* Only skip an entirely plain ASCII word. On a possible stop, the
   original byte loop resumes at that word, preserving the first error. */
#if CHAR_BIT == 8 && (ULONG_MAX == 0xFFFFFFFFUL || \\
    (((ULONG_MAX >> 31) >> 1) == 0xFFFFFFFFUL))
#define TOML_LAB_WORD 1
static size_t toml_lab_plain(const char* p, size_t max, unsigned char q) {
    const unsigned long ones = ULONG_MAX / 255UL;
    const unsigned long high = ones * 128UL;
    const unsigned long cq = ones * (unsigned long)q;
    const unsigned long bs = ones * (unsigned long)'\\\\';
    const unsigned long del = ones * 127UL;
    size_t i = 0;
    for (; max - i >= sizeof(unsigned long); i += sizeof(unsigned long)) {
        unsigned long w;
        unsigned long x, y, z;
        memcpy(&w, p + i, sizeof w);
        x = w ^ cq;
        y = w ^ bs;
        z = w ^ del;
        if (((w | ((w - ones * 32UL) & ~w) |
               ((x - ones) & ~x) | ((z - ones) & ~z)) & high) != 0UL ||
            (q == '"' && (((y - ones) & ~y) & high) != 0UL)) {
            break;
        }
    }
    return i;
}
#else
#define TOML_LAB_WORD 0
#endif

'''
sub='''#if TOML_LAB_WORD
    if ((size_t)(s->end - s->p) >= 64u && cap > 1u) {
        size_t available = (size_t)(s->end - s->p);
        size_t room = cap - 1u;
        n = toml_lab_plain(s->p, available < room ? available : room,
                           (unsigned char)q);
        if (dst != NULL && n != 0u) {
            memmove(dst, s->p, n);
        }
        s->p += n;
    }
#endif
'''
assert s.count(start)==1
s=s.replace(start,fun+start)
i=s.index(start)
p=s.index('    while (s->p < s->end) {',i)
Path(sys.argv[2]).write_text(s[:p]+sub+s[p:])
