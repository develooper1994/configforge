"""Generate a strict-JSON-only fast route; do not modify the repository checkout."""
from pathlib import Path

numeric=Path('numeric-hybrid.c').read_text()
mark='/* A double travels as its bit pattern.'
assert numeric.count(mark)==1
code=r'''
#if CF_F64_EVAL_ONCE
/* Fast recognition AND exact conversion of short STRICT JSON REAL tokens.
   This does not handle JSON5, integers, or diagnostics. Never publish
   the consumed length until the full bounded token is classified. */
cf_bool cfi_json_short_real(const char* s, size_t n, size_t* used, double* out);
cf_bool cfi_json_short_real(const char* s, size_t n, size_t* used, double* out) {
    size_t i = 0, limit = n < 18u ? n : 18u;
    cf_u64 w = 0;
    int neg = 0, exp = 0, real = 0;
    double d;

    if (limit < 3u) return CF_FALSE;
    if (s[0] == '-') {
        neg = 1;
        ++i;
    }
    if (!cf_is_digit((unsigned char)s[i])) return CF_FALSE;
    if (s[i] == '0') {
        ++i;
        if (i < limit && cf_is_digit((unsigned char)s[i])) return CF_FALSE;
    } else {
        do {
            w = w * (cf_u64)10u + (cf_u64)(s[i] - '0');
            ++i;
        } while (i < limit && cf_is_digit((unsigned char)s[i]));
    }
    if (i < limit && s[i] == '.') {
        ++i;
        if (i == limit || !cf_is_digit((unsigned char)s[i])) return CF_FALSE;
        real = 1;
        do {
            w = w * (cf_u64)10u + (cf_u64)(s[i] - '0');
            --exp;
            ++i;
        } while (i < limit && cf_is_digit((unsigned char)s[i]));
    }
    if (i < limit && (s[i] == 'e' || s[i] == 'E')) {
        int e = 0, es = 0;
        ++i;
        if (i < limit && (s[i] == '+' || s[i] == '-')) {
            es = s[i] == '-';
            ++i;
        }
        if (i == limit || !cf_is_digit((unsigned char)s[i])) return CF_FALSE;
        real = 1;
        do {
            e = e * 10 + (s[i] - '0');
            if (e > 40) return CF_FALSE;
            ++i;
        } while (i < limit && cf_is_digit((unsigned char)s[i]));
        exp += es ? -e : e;
    }
    if (!real || w > ((cf_u64)1 << 53) || exp < -22 || exp > 22) return CF_FALSE;
    if (i < n && s[i] != ',' && s[i] != ']' && s[i] != '}' &&
        s[i] != ' ' && s[i] != '\t' && s[i] != '\r' && s[i] != '\n') return CF_FALSE;
    d = (double)w;
    if (exp > 0) d *= cf_pow10_exact[exp];
    else if (exp < 0) d /= cf_pow10_exact[-exp];
    *out = neg ? -d : d;
    *used = i;
    return CF_TRUE;
}
#else
cf_bool cfi_json_short_real(const char* s, size_t n, size_t* used, double* out);
cf_bool cfi_json_short_real(const char* s, size_t n, size_t* used, double* out) {
    (void)s;
    (void)n;
    (void)used;
    (void)out;
    return CF_FALSE;
}
#endif

'''
# Python raw string above uses C escapes and is emitted unchanged.
Path('numeric-fused.c').write_text(numeric.replace(mark,code+mark))
j=Path('src/lib/serialize/src/json.c').read_text()
mark='static cf_bool js_number(js_scan* s, cf_value* v) {'
assert j.count(mark)==1
j=j.replace(mark,'''#if CF_WITH_REAL
cf_bool cfi_json_short_real(const char* s, size_t n, size_t* used, double* out);
#endif

'''+mark)
marker='''    cf_bool     is_real = CF_FALSE;

    /* RFC 8259'''
assert j.count(marker)==1
j=j.replace(marker,'''    cf_bool     is_real = CF_FALSE;

#if CF_WITH_REAL
    if (!s->json5) {
        size_t used;
        double value;
        if (cfi_json_short_real(start, (size_t)(s->end-start), &used, &value)) {
            s->p += used;
            cf_value_real(v, value);
            return CF_TRUE;
        }
    }
#endif
    /* RFC 8259''')
Path('json-fused.c').write_text(j)
