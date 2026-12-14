from pathlib import Path

src=Path('numeric-hybrid.c').read_text()
anchor='/* A bounded, complete short token'
assert src.count(anchor)==1
for variant in ['pair-arithmetic','pair-lut','swar4']:
    lut=''
    if variant=='pair-lut':
        vals=[str(i*10+j) if i<10 and j<10 else '0' for i in range(16) for j in range(16)]
        lut='static const unsigned char cf_pairs[256] = {\n'+''.join('    '+', '.join(vals[a:a+16])+',\n' for a in range(0,256,16))+'};\n'
    block=''
    if variant=='swar4':
        block=r'''
#if defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) && \
    __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ && CHAR_BIT == 8
    while (len - i >= 4u) {
        cf_u32 word, packed;
        memcpy(&word, s+i, 4u);
        if ((word & (cf_u32)0x80808080UL) != 0 ||
            (((word + (cf_u32)0x46464646UL) | (word - (cf_u32)0x30303030UL)) &
             (cf_u32)0x80808080UL) != 0) {
            break;
        }
        packed = ((word & (cf_u32)0x0f0f0f0fUL) * (cf_u32)2561u) >> 8u;
        packed = ((packed & (cf_u32)0x00ff00ffUL) * (cf_u32)6553601u) >> 16u;
        w = w * (cf_u64)10000u + packed;
        i += 4u;
    }
#endif
'''
    expr='cf_pairs[(a << 4u) | b]' if lut else 'a * 10u + b'
    helper=lut+'''
/* Process a full numeric run with bounds checks before every wide read.
   The caller limits the entire token to 18 bytes: w cannot overflow. */
static size_t cf_one_short_run(const char* s, size_t len, size_t i, cf_u64* value) {
    cf_u64 w = *value;
'''+block+'''    while (len - i >= 2u) {
        unsigned a = (unsigned char)s[i] - (unsigned)'0';
        unsigned b = (unsigned char)s[i+1u] - (unsigned)'0';
        if (a > 9u || b > 9u) {
            break;
        }
        w = w * (cf_u64)100u + ('''+expr+''');
        i += 2u;
    }
    if (i < len && cf_is_digit((unsigned char)s[i])) {
        w = w * (cf_u64)10u + (cf_u64)(s[i] - '0');
        ++i;
    }
    *value = w;
    return i;
}
'''
    src2=src.replace(anchor,helper+'\n'+anchor,1)
    old="""    do {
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
"""
    new="""    i = cf_one_short_run(s, len, i, &w);
    if (i < len && s[i] == '.') {
        size_t start;
        ++i;
        start = i;
        i = cf_one_short_run(s, len, i, &w);
        exp = -(int)(i - start);
    }
"""
    assert src2.count(old)==1
    Path(f'numeric-{variant}.c').write_text(src2.replace(old,new))
