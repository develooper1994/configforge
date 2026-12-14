from pathlib import Path
src=Path('numeric-prefix.c').read_text()
with_swar=Path('numeric-digits.c').read_text()
start=with_swar.index('/* Fixed ASCII-byte classification.')
end=with_swar.index('cf_bool cf_text_to_f64(',start)
helper=with_swar[start:end]
helper+='''
#if defined(CF_INTERVAL_F64) && CHAR_BIT == 8
/* Enter at most once for each digit run. Only the suffix after the
   19-digit exact prefix can bypass byte-by-byte accumulation. */
static size_t cf_skip_ascii_words(const char* p, size_t left, size_t room) {
    size_t k = 0;
    if (left > room) {
        left = room;
    }
    while (left - k >= 8u && cf_ascii_digit_word(p + k)) {
        k += 8u;
    }
    return k;
}
#endif

'''
src=src.replace('#include <string.h>','#include <string.h>\n#include <limits.h>')
a,b=src.split('cf_bool cf_text_to_f64(',1)
b,rest=b.split('/* A double travels',1)
i='''        ++i;
    }

    if (i < len && s[i] == '.') {'''
j='''        ++i;
#if defined(CF_INTERVAL_F64) && CHAR_BIT == 8
        if (ndig == 19 && len - i >= 24u) {
            size_t k = cf_skip_ascii_words(s+i, len-i, (size_t)(CF_PARSE_DIGITS-ndig));
            if (k != 0) {
                fast_ok = 0;
                ndig += (int)k;
                i += k;
            }
        }
#endif
    }

    if (i < len && s[i] == '.') {'''
assert b.count(i)==1
b=b.replace(i,j)
i='''        ++i;
        while (i < len && cf_is_digit((unsigned char)s[i])) {'''
j='''        ++i;
#if defined(CF_INTERVAL_F64) && CHAR_BIT == 8
        if (ndig >= 19 && ndig < CF_PARSE_DIGITS && len-i >= 24u &&
            exp10 >= -NUMERIC_EXP10_CLAMP + CF_PARSE_DIGITS) {
            size_t k = cf_skip_ascii_words(s+i, len-i, (size_t)(CF_PARSE_DIGITS-ndig));
            if (k != 0) {
                fast_ok = 0;
                ndig += (int)k;
                exp10 -= (int)k;
                i += k;
            }
        }
#endif
        while (i < len && cf_is_digit((unsigned char)s[i])) {'''
assert b.count(i)==1
b=b.replace(i,j)
i='''            --exp10;
            }
            ++i;
        }'''
# Match the complete update; word scanning can enter only once after
# the 19th significant digit within the fractional run.
i='''            if (exp10 > -NUMERIC_EXP10_CLAMP) {
                --exp10;
            }
            ++i;
        }'''
j='''            if (exp10 > -NUMERIC_EXP10_CLAMP) {
                --exp10;
            }
            ++i;
#if defined(CF_INTERVAL_F64) && CHAR_BIT == 8
            if (ndig == 19 && len-i >= 24u &&
                exp10 >= -NUMERIC_EXP10_CLAMP + CF_PARSE_DIGITS) {
                size_t k = cf_skip_ascii_words(s+i, len-i, (size_t)(CF_PARSE_DIGITS-ndig));
                if (k != 0) {
                    fast_ok = 0;
                    ndig += (int)k;
                    exp10 -= (int)k;
                    i += k;
                }
            }
#endif
        }'''
assert b.count(i)==1
b=b.replace(i,j)
Path('numeric-adaptive.c').write_text(a+helper+'cf_bool cf_text_to_f64('+b+'/* A double travels'+rest)
