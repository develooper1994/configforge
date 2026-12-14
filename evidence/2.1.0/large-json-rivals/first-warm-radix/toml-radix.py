from pathlib import Path
s=Path('src/lib/serialize/src/toml.c').read_text()
conv='''        for (i = (buf[0] == '+' || buf[0] == '-') ? 1u : 0u; i < n; ++i) {
            cf_u64 d = (cf_u64)cf_text_hex_value((unsigned char)buf[i]);
            if (acc > (CF_U64_MAX - d) / (cf_u64)base) {
                return toml_fail(s, start, CF_REASON_NUMBER_RANGE,
                                 "the integer does not fit in 64 bits");
            }
            acc = acc * (cf_u64)base + d;
        }'''
assert s.count(conv)==1
shift='''        unsigned int shift = (base == 16) ? 4u : (base == 8) ? 3u : 1u;
        for (i = (buf[0] == '+' || buf[0] == '-') ? 1u : 0u; i < n; ++i) {
            cf_u64 d = (cf_u64)cf_text_hex_value((unsigned char)buf[i]);
            if (acc > (CF_U64_MAX >> shift)) {
                return toml_fail(s, start, CF_REASON_NUMBER_RANGE,
                                 "the integer does not fit in 64 bits");
            }
            acc = (acc << shift) | d;
        }'''
Path('toml-shift.c').write_text(s.replace(conv,shift))
helper=r'''/* Known power-of-two radix: retain the legacy digit cap, syntax and
   error order. Report overflow only after syntax, even for long tails. */
static cf_bool toml_radix_int(toml_scan* s, const char* start, cf_value* v,
                             int base, size_t cap) {
    unsigned int shift = (base == 16) ? 4u : (base == 8) ? 3u : 1u;
    cf_bool overflow = CF_FALSE;
    cf_u64 acc = 0u;
    size_t n = 0u;
    for (;;) {
        int d = (s->p < s->end) ? cf_text_hex_value((unsigned char)*s->p) : -1;
        if (d >= 0 && d < base) {
            if (n + 1u >= cap) {
                return toml_fail(s, start, CF_REASON_NUMBER, "malformed integer");
            }
            ++n;
            ++s->p;
            if (acc > (CF_U64_MAX >> shift)) {
                overflow = CF_TRUE;
            }
            acc = (acc << shift) | (cf_u64)d;
            continue;
        }
        if (n != 0u && (size_t)(s->end - s->p) > 1u && *s->p == '_') {
            int next = cf_text_hex_value((unsigned char)s->p[1]);
            if (next >= 0 && next < base) {
                ++s->p;
                continue;
            }
        }
        break;
    }
    if (n == 0u) {
        return toml_fail(s, start, CF_REASON_NUMBER, "malformed integer");
    }
    if (s->p < s->end && (cf_is_alpha((unsigned char)*s->p) || *s->p == '_' ||
                          *s->p == '.' || cf_is_digit((unsigned char)*s->p))) {
        return toml_fail(s, start, CF_REASON_NUMBER, "malformed number");
    }
    if (overflow) {
        return toml_fail(s, start, CF_REASON_NUMBER_RANGE,
                         "the integer does not fit in 64 bits");
    }
    if (acc > (cf_u64)CF_I64_MAX) {
        return toml_fail(s, start, CF_REASON_NUMBER_RANGE,
                         "a hexadecimal, octal or binary integer is unsigned and "
                         "must fit in 63 bits");
    }
    cf_value_int(v, (cf_i64)acc);
    return CF_TRUE;
}

'''
mark='static cf_bool toml_number(toml_scan* s, cf_value* v, cf_bool* textual) {'
assert s.count(mark)==1
s=s.replace(mark,helper+mark)
old='''        if (!toml_digits(s, base, buf, sizeof buf, &n)) {
            return toml_fail(s, start, CF_REASON_NUMBER, "malformed integer");
        }'''
assert s.count(old)==1
s=s.replace(old,'        return toml_radix_int(s, start, v, base, sizeof buf);')
f=s.index('    if (base != 10) {',s.index(mark))
g=s.index('    if (!is_real) {',f);s=s[:f]+s[g:]
Path('toml-radix.c').write_text(s)
