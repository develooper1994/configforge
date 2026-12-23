from pathlib import Path
p=Path('src/lib/numeric/src/numeric.c')
a,b=p.read_text().split('cf_bool cf_text_to_f64(',1)
a=a.replace("#include <string.h>", "#include <string.h>\n#include <limits.h>")
a+='''
/* Fixed ASCII-byte classification. memcpy avoids alignment and
   alias constraints; all constants repeat in every byte (any endian).
   Reject high-bit bytes before lane subtraction/addition. On all-ASCII
   input, +0x46 cannot carry; a -0x30 borrow can only come from a lane
   that already fails. */
#if defined(CF_INTERVAL_F64) && CHAR_BIT == 8
static cf_bool cf_ascii_digit_word(const char* s) {
    cf_u64 w;
    const cf_u64 high = ((cf_u64)0x80808080UL << 32) | 0x80808080UL;
    const cf_u64 add  = ((cf_u64)0x46464646UL << 32) | 0x46464646UL;
    const cf_u64 sub  = ((cf_u64)0x30303030UL << 32) | 0x30303030UL;
    memcpy(&w, s, sizeof(w));
    return (w & high) == 0 && (((w + add) | (w - sub)) & high) == 0;
}
#endif

'''
old='''        cf_u32 dv = (cf_u32)(s[i] - '0');
        any       = 1;'''
new='''        cf_u32 dv = (cf_u32)(s[i] - '0');
#if defined(CF_INTERVAL_F64) && CHAR_BIT == 8
        if (ndig >= 19 && ndig <= CF_PARSE_DIGITS - 8 && len - i >= 8u &&
            cf_ascii_digit_word(s+i)) {
            fast_ok = 0;
            ndig += 8;
            i += 8;
            continue;
        }
#endif
        any       = 1;'''
assert b.count(old)==1
b=b.replace(old,new)
old='''            any = 1;
            if (ndig >= CF_PARSE_DIGITS)'''
new='''#if defined(CF_INTERVAL_F64) && CHAR_BIT == 8
            if (ndig >= 19 && ndig <= CF_PARSE_DIGITS - 8 && len - i >= 8u &&
                exp10 >= -NUMERIC_EXP10_CLAMP + 8 && cf_ascii_digit_word(s+i)) {
                fast_ok = 0;
            ndig += 8;
                i += 8;
                exp10 -= 8;
                continue;
            }
#endif
            any = 1;
            if (ndig >= CF_PARSE_DIGITS)'''
assert b.count(old)==1
b=b.replace(old,new)
p.write_text(a+'cf_bool cf_text_to_f64('+b)
