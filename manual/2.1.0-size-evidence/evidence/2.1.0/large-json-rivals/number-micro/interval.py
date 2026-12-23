"""Generate and insert the bounded fixed-point interval experiment (Python 3)."""
from pathlib import Path

path = Path('src/lib/numeric/src/numeric.c')
s = path.read_text()
out = []
for e in range(-48, 49):
    n, d = (10**e, 1) if e >= 0 else (1, 10**(-e))
    b = n.bit_length() - d.bit_length()
    if (n < d << b) if b >= 0 else (n << -b < d):
        b -= 1
    k = 63 - b
    lo = ((n << k) // d) if k >= 0 else n // (d << -k)
    assert 1 << 63 <= lo < 1 << 64
    a, z = (n << k, d) if k >= 0 else (n, d << -k)
    assert lo*z <= a < (lo+1)*z
    out.append(f'    {{((cf_u64)0x{lo >> 32:08X}UL << 32) | 0x{lo & 0xffffffff:08X}UL, {b-63}}},')
code = '''
/* Scratch prototype: compile only with 128-bit unsigned integer support
   and binary64. No floating point approximation is used to choose a result. */
#if defined(__SIZEOF_INT128__) && (defined(__GNUC__) || defined(__clang__)) && \\
    __SIZEOF_LONG_LONG__ == 8 && FLT_RADIX == 2 && DBL_MANT_DIG == 53 && DBL_MAX_EXP == 1024
#define CF_INTERVAL_F64 1
__extension__ typedef unsigned __int128 cf_interval_u128;
__extension__ typedef unsigned long long cf_interval_ull;
typedef struct {
    cf_u64 low;
    int scale;
} cf_interval_cached_power;

static const cf_interval_cached_power cf_interval_powers[97] = {
''' + '\n'.join(out) + '''
};

/* Distance to a boundary is in fixed-point product units. When both
   enclosing products round to the same multiple of unit, so does the
   true positive input. The endpoints include exact half/even ties. */
static cf_u64 cf_interval_round(cf_interval_u128 product, unsigned shift) {
    cf_interval_u128 half = (cf_interval_u128)1 << (shift - 1);
    cf_interval_u128 rem = product & ((half << 1) - 1);
    cf_u64 q = (cf_u64)(product >> shift);
    return q + (cf_u64)(rem > half || (rem == half && (q & (cf_u64)1) != 0));
}

static cf_bool cf_interval_try(cf_u64 value, int exponent, int negative, double* out) {
    const cf_interval_cached_power* power;
    cf_interval_u128 lo;
    cf_u64 q, high;
    unsigned shift;
    double magnitude;

    if (value == 0 || exponent < -48 || exponent > 48) {
        return CF_FALSE;
    }
    power = &cf_interval_powers[exponent + 48];
    lo = (cf_interval_u128)value * power->low;
    high = (cf_u64)(lo >> 64);
    /* The interval must not cross a power of two: below that boundary,
       the rounding grid is finer. A crossing at the upper endpoint
       also falls back, even where returning the boundary is safe. */
    shift = high != 0 ? 75u - (unsigned)__builtin_clzll((cf_interval_ull)high)
                      : 11u - (unsigned)__builtin_clzll((cf_interval_ull)lo);
    if (shift < 75u && (lo >> (shift + 53u)) != ((lo + value) >> (shift + 53u))) {
        return CF_FALSE;
    }
    q = cf_interval_round(lo, shift);
    if (q != cf_interval_round(lo + value, shift)) {
        return CF_FALSE;
    }
    magnitude = ldexp((double)q, power->scale + (int)shift);
    *out = negative ? -magnitude : magnitude;
    return CF_TRUE;
}
#endif

'''
mark = '/* Where the digit count and the power of ten stop counting.'
assert s.count(mark) == 1
s = s.replace(mark, code + mark)
mark = '    /* Up to 19 significant digits already fit in fast.'
assert s.count(mark) == 1
path.write_text(s.replace(mark, '''#if defined(CF_INTERVAL_F64)
    if (fast_ok && cf_interval_try(fast, exp10, neg, out)) {
        return CF_TRUE;
    }
#endif

''' + mark))
