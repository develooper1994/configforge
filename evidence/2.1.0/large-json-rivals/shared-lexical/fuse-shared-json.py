"""Exact shared lexing/magnitude pilot. Writes separate scratch translation units."""
from pathlib import Path

numeric=Path('numeric-hybrid.c').read_text()
mark='/* A double travels as its bit pattern.'
assert numeric.count(mark)==1
helper=r'''
/* A strict validating lexer has provided the compact decimal facts.
   The caller owns spellings, limits and errors. Uncertain results use
   the original converter with the original byte span. */
cf_bool cfi_number_f64_parts(cf_u64 mag, size_t ndigit, size_t kept,
                              size_t frac, int exp10, int neg, double* out);
cf_bool cfi_number_f64_parts(cf_u64 mag, size_t ndigit, size_t kept,
                              size_t frac, int exp10, int neg, double* out) {
    if (ndigit > CF_PARSE_DIGITS || (mag == 0 && ndigit != kept)) {
        return CF_FALSE;
    }
    if (mag == 0) {
        *out = neg ? -0.0 : 0.0;
        return CF_TRUE;
    }
    exp10 += (int)(ndigit - kept) - (int)frac;
#if CF_F64_EVAL_ONCE
    if (ndigit == kept && mag <= ((cf_u64)1 << 53) &&
        exp10 >= -22 && exp10 <= 22) {
        double d = (double)mag;
        if (exp10 > 0) {
            d *= cf_pow10_exact[exp10];
        } else if (exp10 < 0) {
            d /= cf_pow10_exact[-exp10];
        }
        *out = neg ? -d : d;
        return CF_TRUE;
    }
#endif
#if defined(CF_INTERVAL_F64)
    if (ndigit == kept) {
        return cf_interval_try(mag, exp10, neg, out);
    } else {
        double a, b;
        if (cf_interval_try(mag, exp10, neg, &a) &&
            cf_interval_try(mag + (cf_u64)1, exp10, neg, &b) && a == b) {
            *out = a;
            return CF_TRUE;
        }
    }
#else
    (void)exp10;
#endif
    return CF_FALSE;
}

'''
Path('numeric-shared.c').write_text(numeric.replace(mark,helper+mark))
src=Path('src/lib/serialize/src/json.c').read_text()
start=src.index('static cf_bool js_number(js_scan* s, cf_value* v) {')
end=src.index('/* A hexadecimal integer,',start)
old=src[start:end]
shared=r'''
#if CF_WITH_REAL
cf_bool cfi_number_f64_parts(cf_u64 mag, size_t ndigit, size_t kept,
                              size_t frac, int exp10, int neg, double* out);

/* Lex a contiguous decimal-digit run. Retain at most 19 digits (the
   largest decimal prefix below 2^64), then just find the boundary. */
static size_t js_decimal_run(js_scan* s, cf_u64* mag, size_t* kept) {
    const char* start = s->p;
    size_t room = 19u - *kept;
    size_t left = (size_t)(s->end - start);
    const char* stop = start + (left < room ? left : room);
    const char* p = start;
    cf_u64 w = *mag;

    while (p < stop && cf_is_digit((unsigned char)*p)) {
        w = w * (cf_u64)10u + (cf_u64)(*p - '0');
        ++p;
    }
    *kept += (size_t)(p - start);
    *mag = w;
    while (p < s->end && cf_is_digit((unsigned char)*p)) {
        ++p;
    }
    s->p = p;
    return (size_t)(p - start);
}

static cf_bool js_number(js_scan* s, cf_value* v) {
    const char* start = s->p;
    cf_bool is_real = CF_FALSE;
    cf_bool exp_ok = CF_TRUE;
    cf_u64 mag = 0u;
    size_t kept = 0u, digits, frac = 0u;
    int neg = 0, exponent = 0;

    /* Strict RFC 8259 error paths, while retaining decimal facts only
       after the same token rules have accepted the component. */
    if (s->p < s->end && *s->p == '-') {
        neg = 1;
        ++s->p;
    }
    if (s->p >= s->end || !cf_is_digit((unsigned char)*s->p)) {
        return js_fail(s, start, (s->p == start) ? CF_REASON_SYNTAX : CF_REASON_NUMBER,
                       (s->p == start) ? "expected a value" : "malformed number");
    }
    if (*s->p == '0') {
        ++s->p;
        if (s->p < s->end && cf_is_digit((unsigned char)*s->p)) {
            return js_fail(s, start, CF_REASON_NUMBER, "malformed number: a leading zero");
        }
        digits = kept = 1u;
    } else {
        digits = js_decimal_run(s, &mag, &kept);
    }
    if (s->p < s->end && *s->p == '.') {
        is_real = CF_TRUE;
        ++s->p;
        if (s->p >= s->end || !cf_is_digit((unsigned char)*s->p)) {
            return js_fail(s, start, CF_REASON_NUMBER,
                           "malformed number: no digit after the point");
        }
        frac = js_decimal_run(s, &mag, &kept);
        digits += frac;
    }
    if (s->p < s->end && (*s->p == 'e' || *s->p == 'E')) {
        int eneg = 0;
        const char* a;
        is_real = CF_TRUE;
        ++s->p;
        if (s->p < s->end && (*s->p == '+' || *s->p == '-')) {
            eneg = *s->p == '-';
            ++s->p;
        }
        if (s->p >= s->end || !cf_is_digit((unsigned char)*s->p)) {
            return js_fail(s, start, CF_REASON_NUMBER,
                           "malformed number: no digit in the exponent");
        }
        a = s->p;
        while (s->p < s->end && cf_is_digit((unsigned char)*s->p)) {
            ++s->p;
        }
        if ((size_t)(s->p - a) > 3u) {
            exp_ok = CF_FALSE;
        } else {
            while (a < s->p) {
                exponent = exponent * 10 + (*a++ - '0');
            }
            if (eneg) {
                exponent = -exponent;
            }
        }
    }
    if (!is_real) {
        const cf_u64 hi = ((cf_u64)1u << 63) - (cf_u64)1u;
        if (digits == kept && mag <= hi) {
            cf_value_int(v, neg ? -(cf_i64)mag : (cf_i64)mag);
            return CF_TRUE;
        }
        if (neg && digits == kept && mag == hi + (cf_u64)1u) {
            cf_value_int(v, -(cf_i64)hi - (cf_i64)1);
            return CF_TRUE;
        }
    }
    if (exp_ok) {
        double d;
        if (cfi_number_f64_parts(mag, digits, kept, frac, exponent, neg, &d)) {
            cf_value_real(v, d);
            return CF_TRUE;
        }
    }
    return js_number_value(s, start, is_real, v);
}
#else
'''
Path('json-shared.c').write_text(src[:start]+shared+old+'#endif\n\n'+src[end:])
