from pathlib import Path
s=Path('json-shared.c').read_text()
if '#include <limits.h>' not in s:
    a='#include <string.h>'
    assert a in s
    s=s.replace(a,a+'\n#include <limits.h>',1)
mark='/* Lex a contiguous decimal-digit run.'
assert s.count(mark)==1
h=r'''#if defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) && \
    __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ && CHAR_BIT == 8
#define CF_JSON_DIGIT_WORD 1
static cf_bool js_word_digits(const char* p, cf_u64* out) {
    const cf_u64 hi = ((cf_u64)0x80808080UL << 32) | 0x80808080UL;
    const cf_u64 plus = ((cf_u64)0x46464646UL << 32) | 0x46464646UL;
    const cf_u64 minus = ((cf_u64)0x30303030UL << 32) | 0x30303030UL;
    cf_u64 u;

    memcpy(&u, p, sizeof u);
    if ((u & hi) != 0 || (((u + plus) | (u - minus)) & hi) != 0) {
        return CF_FALSE;
    }
    *out = u;
    return CF_TRUE;
}

static cf_u64 js_word_mag(cf_u64 u) {
    const cf_u64 nibbles = ((cf_u64)0x0F0F0F0FUL << 32) | 0x0F0F0F0FUL;
    const cf_u64 pairs = ((cf_u64)0x00FF00FFUL << 32) | 0x00FF00FFUL;
    cf_u64 k = ((u & nibbles) * (cf_u64)2561u) >> 8;
    k = ((k & pairs) * (cf_u64)6553601u) >> 16;
    return (k & (cf_u64)0xFFFFu) * (cf_u64)10000u + ((k >> 32) & (cf_u64)0xFFFFu);
}
#endif

'''
s=s.replace(mark,h+mark)
a='''    cf_u64 w = *mag;

    while (p < stop'''
b='''    cf_u64 w = *mag;
#if defined(CF_JSON_DIGIT_WORD)
    cf_u64 word;
    while ((size_t)(stop - p) >= 8u && js_word_digits(p, &word)) {
        w = w * (cf_u64)100000000UL + js_word_mag(word);
        p += 8u;
    }
#endif

    while (p < stop'''
assert s.count(a)==1
s=s.replace(a,b)
a='''    *mag = w;
    while (p < s->end && cf_is_digit((unsigned char)*p))'''
b='''    *mag = w;
#if defined(CF_JSON_DIGIT_WORD)
    while ((size_t)(s->end - p) >= 8u && js_word_digits(p, &word)) {
        p += 8u;
    }
#endif
    while (p < s->end && cf_is_digit((unsigned char)*p))'''
assert s.count(a)==1
s=s.replace(a,b)
Path('json-shared-swar8.c').write_text(s)
