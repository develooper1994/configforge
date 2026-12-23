from pathlib import Path
s=Path('numeric-adaptive.c').read_text()
marker='cf_bool cf_text_to_f64(const char* s, size_t len, double* out, size_t* end) {'
assert s.count(marker)==1
fn='''
#if CF_F64_EVAL_ONCE
/* A bounded, complete short token in the ordinary exact Clinger domain.
   No repeated significant-digit or clamp accounting. Use the general
   parser for a longer, partially consumed or ambiguous token. */
static cf_bool cf_short_exact(const char* s, size_t len, double* out) {
    cf_u64 w = 0;
    size_t i = 0;
    int exp = 0, neg = 0;
    double d;

    if (s[0] == '+' || s[0] == '-') {
        neg = s[0] == '-';
        ++i;
    }
    if (i == len || !cf_is_digit((unsigned char)s[i])) {
        return CF_FALSE;
    }
    do {
        w = w * (cf_u64)10 + (cf_u64)(s[i] - '0');
        ++i;
    } while (i < len && cf_is_digit((unsigned char)s[i]));
    if (i < len && s[i] == '.') {
        ++i;
        while (i < len && cf_is_digit((unsigned char)s[i])) {
            w = w * (cf_u64)10 + (cf_u64)(s[i] - '0');
            --exp;
            ++i;
        }
    }
    if (i < len && (s[i] == 'e' || s[i] == 'E')) {
        int e = 0, sign = 0;
        ++i;
        if (i < len && (s[i] == '+' || s[i] == '-')) {
            sign = s[i] == '-';
            ++i;
        }
        if (i == len || !cf_is_digit((unsigned char)s[i])) {
            return CF_FALSE;
        }
        do {
            e = e * 10 + (s[i] - '0');
            if (e > 40) {
                return CF_FALSE;
            }
            ++i;
        } while (i < len && cf_is_digit((unsigned char)s[i]));
        exp += sign ? -e : e;
    }
    if (i != len || w > ((cf_u64)1 << 53) || exp < -22 || exp > 22) {
        return CF_FALSE;
    }
    d = (double)w;
    if (exp > 0) {
        d *= cf_pow10_exact[exp];
    } else if (exp < 0) {
        d /= cf_pow10_exact[-exp];
    }
    *out = neg ? -d : d;
    return CF_TRUE;
}
#endif

'''
s=s.replace(marker,fn+marker)
a,b=s.split(marker,1)
x='''    if (s == NULL || out == NULL || len == 0) {
        return CF_FALSE;
    }
'''
y=x+'''#if CF_F64_EVAL_ONCE
    if (len <= 18u && cf_short_exact(s, len, out)) {
        if (end != NULL) {
            *end = len;
        }
        return CF_TRUE;
    }
#endif
'''
assert x in b
Path('numeric-hybrid.c').write_text(a+marker+b.replace(x,y,1))
