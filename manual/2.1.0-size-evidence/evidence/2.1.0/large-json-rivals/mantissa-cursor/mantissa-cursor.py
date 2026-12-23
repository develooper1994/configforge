"""A single local bounded prefix cursor across whole/fraction decimal digits."""
from pathlib import Path
for parent,child in [('shared','mantissa'),('cursor','both')]:
    s=Path(f'json-{parent}.c').read_text()
    a=s.index('/* Lex a contiguous decimal-digit run.')
    b=s.index('static cf_bool js_number(js_scan* s, cf_value* v) {',a)
    s=s[:a]+s[b:]
    a=s.index("    if (*s->p == '0') {",a)
    b=s.index("    if (s->p < s->end && (*s->p == 'e'",a)
    new=r'''    {
        const char* first = s->p;
        const char* end = s->end;
        const char* point = NULL;
        const char* p = first + 1;
        size_t room = (size_t)(end - first);
        const char* stop = first + (room < 19u ? room : 19u);

        mag = (cf_u64)(*first - '0');
        if (mag == 0u && p < end && cf_is_digit((unsigned char)*p)) {
            return js_fail(s, start, CF_REASON_NUMBER, "malformed number: a leading zero");
        }

        /* One bounded prefix: the point consumes one byte, not a digit.
           A classified non-digit transfers directly to the exponent step. */
        while (p < stop) {
            unsigned int d = (unsigned int)(unsigned char)*p - (unsigned int)'0';
            if (d <= 9u) {
                mag = mag * (cf_u64)10u + (cf_u64)d;
                ++p;
            } else if (*p == '.' && point == NULL) {
                point = p++;
                if (p >= end || !cf_is_digit((unsigned char)*p)) {
                    return js_fail(s, start, CF_REASON_NUMBER,
                                   "malformed number: no digit after the point");
                }
                if (stop < end) {
                    ++stop;
                }
            } else {
                break;
            }
        }
        if (p == stop && p < end) {
            /* The u64 prefix is full: find the extent without accumulating. */
            while (p < end && cf_is_digit((unsigned char)*p)) {
                ++p;
            }
            if (point == NULL && p < end && *p == '.') {
                point = p++;
                if (p >= end || !cf_is_digit((unsigned char)*p)) {
                    return js_fail(s, start, CF_REASON_NUMBER,
                                   "malformed number: no digit after the point");
                }
                do {
                    ++p;
                } while (p < end && cf_is_digit((unsigned char)*p));
            }
        }
        digits = (size_t)(p - first);
        if (point != NULL) {
            --digits;
            frac = (size_t)(p - point) - 1u;
            is_real = CF_TRUE;
        }
        kept = digits < 19u ? digits : 19u;
        s->p = p;
    }
'''
    Path(f'json-{child}.c').write_text(s[:a]+new+s[b:])
