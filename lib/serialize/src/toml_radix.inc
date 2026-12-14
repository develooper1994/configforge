/* Known power-of-two radix: preserve syntax and
   error order. Report overflow only after syntax, even for long tails. */
static cf_bool CF_TOML_RADIX_FUNCTION(toml_scan* s, const char* start, cf_value* v,
                             int base) {
    unsigned int shift = (base == 16) ? 4u : (base == 8) ? 3u : 1u;
    cf_bool overflow = CF_FALSE;
#if CF_TOML_RADIX_WORD32
    unsigned int carry_shift = 32u - shift;
    cf_u32 limit = ((cf_u32)~(cf_u32)0) >> shift;
    cf_u32 lo = 0u;
    cf_u32 hi = 0u;
    cf_u64 acc;
#else
    cf_u64 acc = 0u;
#endif
    cf_bool any = CF_FALSE;
    for (;;) {
        int d = (s->p < s->end) ? cf_text_hex_value((unsigned char)*s->p) : -1;
        if (d >= 0 && d < base) {
            any = CF_TRUE;
            ++s->p;
#if CF_TOML_RADIX_WORD32
            /* Word significance is defined by shifts, not memory layout. */
            if (hi > limit) {
                overflow = CF_TRUE;
            }
            hi = (hi << shift) | (lo >> carry_shift);
            lo = (lo << shift) | (cf_u32)d;
#else
            if (acc > (CF_U64_MAX >> shift)) {
                overflow = CF_TRUE;
            }
            acc = (acc << shift) | (cf_u64)d;
#endif
            continue;
        }
        if (any && (size_t)(s->end - s->p) > 1u && *s->p == '_') {
            int next = cf_text_hex_value((unsigned char)s->p[1]);
            if (next >= 0 && next < base) {
                ++s->p;
                continue;
            }
        }
        break;
    }
    if (!any) {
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
#if CF_TOML_RADIX_WORD32
    acc = ((cf_u64)hi << 32u) | (cf_u64)lo;
#endif
    if (acc > (cf_u64)CF_I64_MAX) {
        return toml_fail(s, start, CF_REASON_NUMBER_RANGE,
                         "a hexadecimal, octal or binary integer is unsigned and "
                         "must fit in 63 bits");
    }
    cf_value_int(v, (cf_i64)acc);
    return CF_TRUE;
}

