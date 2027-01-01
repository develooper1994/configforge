/*
 * numeric.c - locale-independent numeric conversion.
 *
 * C89. No <ctype.h>, no <locale.h>, no strtod, no printf.
 *
 * Floating point formatting is exact integer digit generation, the
 * Steele & White algorithm in the Burger & Dybvig formulation. It
 * emits the shortest decimal string that reads back as the same
 * double, and it produces identical bytes on every platform because
 * every step is integer arithmetic.
 */

#include "configforge/cf_numeric.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"
#include "../../port/src/eight_internal.h"

#include <string.h>
#include <stddef.h>

#if CF_WITH_REAL
#include <math.h> /* frexp, ldexp, fabs - none of them locale-sensitive */
#include <float.h>
#endif

/* ================================================================== *
 * Integers
 * ================================================================== */

cf_bool cf_text_to_u64(const char* s, size_t len, cf_u64* out, size_t* end) {
    cf_u64 acc = 0;
    size_t i   = 0;

    if ((s == NULL) || (out == NULL) || (len == 0u)) {
        return CF_FALSE;
    }
    if (!cf_is_digit((unsigned char)s[0])) {
        return CF_FALSE;
    }
    while ((i < len) && cf_is_digit((unsigned char)s[i])) {
        cf_u64 d = (cf_u64)(s[i] - '0');
        if (acc > ((CF_U64_MAX - d) / (cf_u64)10)) {
            return CF_FALSE;
        }
        acc = (acc * (cf_u64)10) + d;
        ++i;
    }
    if (end != NULL) {
        *end = i;
    } else if (i != len) {
        return CF_FALSE;
    } else {
        /* every other case needs nothing */
    }
    *out = acc;
    return CF_TRUE;
}

cf_bool cf_text_to_i64(const char* s, size_t len, cf_i64* out, size_t* end) {
    cf_u64 mag      = 0;
    size_t i        = 0;
    size_t consumed = 0;
    int    neg      = 0;

    if ((s == NULL) || (out == NULL) || (len == 0u)) {
        return CF_FALSE;
    }
    if ((s[0] == '+') || (s[0] == '-')) {
        neg = (s[0] == '-');
        i   = 1;
        if (i >= len) {
            return CF_FALSE;
        }
    }
    if (!cf_text_to_u64(s + i, len - i, &mag, &consumed)) {
        return CF_FALSE;
    }
    if (end != NULL) {
        *end = i + consumed;
    } else if ((i + consumed) != len) {
        return CF_FALSE;
    } else {
        /* every other case needs nothing */
    }

    if (neg) {
        if (mag > ((cf_u64)CF_I64_MAX + (cf_u64)1)) {
            return CF_FALSE;
        }
        if (mag == ((cf_u64)CF_I64_MAX + (cf_u64)1)) {
            *out = CF_I64_MIN;
        } else {
            *out = -(cf_i64)mag;
        }
    } else {
        if (mag > (cf_u64)CF_I64_MAX) {
            return CF_FALSE;
        }
        *out = (cf_i64)mag;
    }
    return CF_TRUE;
}

/* ================================================================== *
 * Floating point
 * ================================================================== */

#if CF_WITH_REAL

/* ------------------------------------------------------------------ *
 * Fixed-capacity big integer.
 *
 * The digit generator reaches about 2^1075 for subnormal inputs, which
 * is 34 limbs. The parser's widest is the fraction it compares a long
 * text with, and its own numerator of 290 digits times 5^309, 1681 bits;
 * 64 limbs keeps each value at 260 bytes.
 * ------------------------------------------------------------------ */

#define CF_BIG_LIMBS 64

typedef struct cf_big {
    int    n;               /* limbs in use; 0 means zero      */
    cf_u32 d[CF_BIG_LIMBS]; /* little-endian, base 2^32        */
} cf_big;

static void big_zero(cf_big* b) {
    b->n = 0;
}

/* The limb count is bounded by the format, not by luck: 2^1075 is the
   widest quantity the digit generator reaches, and the parser's bound is
   CF_PARSE_DIGITS, both inside the 64 limbs allocated. Enforcing it anyway costs one
   comparison per growth and turns "cannot happen" into "does not happen" - the
   difference the static analyser was pointing at when it could not prove the bound
   through big_add and big_shl. */
static void big_clamp(cf_big* b) {
    if (b->n > CF_BIG_LIMBS) {
        b->n = CF_BIG_LIMBS;
    } else if (b->n < 0) {
        b->n = 0;
    }
}

/* The count of one that is only read, held to the limbs the same way. */
static int big_count(const cf_big* b) {
    if (b->n > CF_BIG_LIMBS) {
        return CF_BIG_LIMBS;
    }
    return (b->n < 0) ? 0 : b->n;
}

static void big_set_u64(cf_big* b, cf_u64 v) {
    big_zero(b);
    if (v == 0) {
        return;
    }
    b->d[0] = (cf_u32)(v & (cf_u64)0xFFFFFFFF);
    b->d[1] = (cf_u32)(v >> 32);
    b->n    = (b->d[1] != 0) ? 2 : 1;
}

static void big_copy(cf_big* dst, const cf_big* src) {
    int n = big_count(src);
    int i;

    dst->n = n;
    for (i = 0; i < n; ++i) {
        dst->d[i] = src->d[i];
    }
}

static int big_is_zero(const cf_big* b) {
    return b->n == 0;
}

static void big_trim(cf_big* b) {
    big_clamp(b);
    while (b->n > 0 && b->d[b->n - 1] == 0) {
        b->n--;
    }
}

static int big_bitlen(const cf_big* b) {
    cf_u32 top;
    int    bits;
    int    n = b->n;

    /* Every writer keeps n within the limbs; holding it there here too
       is what lets a reader of this function alone see the index fits. */
    if (n <= 0) {
        return 0;
    }
    if (n > CF_BIG_LIMBS) {
        n = CF_BIG_LIMBS;
    }
    top  = b->d[n - 1];
    bits = 0;
    while (top != 0) {
        top >>= 1;
        ++bits;
    }
    return (n - 1) * 32 + bits;
}

static int big_cmp(const cf_big* a, const cf_big* b) {
    int i;
    if (a->n != b->n) {
        return (a->n < b->n) ? -1 : 1;
    }
    /* The limbs read are bounded by the array at both ends, as big_clamp
       bounds the ones written: "cannot exceed it" made "does not" - a
       negative count would make n - 1 overflow to the far end. */
    i = (a->n <= 0) ? 0 : (a->n < CF_BIG_LIMBS) ? a->n : CF_BIG_LIMBS;
    for (--i; i >= 0; --i) {
        if (a->d[i] != b->d[i]) {
            return (a->d[i] < b->d[i]) ? -1 : 1;
        }
    }
    return 0;
}

/* a += b */
static void big_add(cf_big* a, const cf_big* b) {
    cf_u64 carry = 0;
    int    bn    = big_count(b);
    int    n;
    int    i;

    big_clamp(a);
    n = (a->n > bn) ? a->n : bn;
    for (i = 0; i < n || carry != 0; ++i) {
        cf_u64 sum = carry;
        if (i >= CF_BIG_LIMBS) {
            break;
        }
        if (i < a->n) {
            sum += (cf_u64)a->d[i];
        }
        if (i < bn) {
            sum += (cf_u64)b->d[i];
        }
        a->d[i] = (cf_u32)(sum & (cf_u64)0xFFFFFFFF);
        carry   = sum >> 32;
        if (i >= a->n) {
            a->n = i + 1;
        }
    }
    if (i > a->n) {
        a->n = i;
    }
    big_clamp(a);
    big_trim(a);
}

/* a -= b, requires a >= b */
static void big_sub(cf_big* a, const cf_big* b) {
    cf_i64 borrow = 0;
    int    bn     = big_count(b);
    int    i;

    big_clamp(a);
    for (i = 0; i < a->n; ++i) {
        cf_i64 diff = (cf_i64)a->d[i] - borrow;
        if (i < bn) {
            diff -= (cf_i64)b->d[i];
        }
        if (diff < 0) {
            diff += ((cf_i64)1 << 32);
            borrow = 1;
        } else {
            borrow = 0;
        }
        a->d[i] = (cf_u32)diff;
    }
    big_trim(a);
}

/* a = a * m + add */
static void big_muladd_u32(cf_big* a, cf_u32 m, cf_u32 add) {
    cf_u64 carry = (cf_u64)add;
    int    i;

    big_clamp(a);
    for (i = 0; i < a->n; ++i) {
        cf_u64 prod = (cf_u64)a->d[i] * (cf_u64)m + carry;
        a->d[i]     = (cf_u32)(prod & (cf_u64)0xFFFFFFFF);
        carry       = prod >> 32;
    }
    while (carry != 0 && a->n < CF_BIG_LIMBS) {
        a->d[a->n++] = (cf_u32)(carry & (cf_u64)0xFFFFFFFF);
        carry >>= 32;
    }
    big_clamp(a);
    big_trim(a);
}

/* a *= m */
static void big_mul_u32(cf_big* a, cf_u32 m) {
    if (m != 1u) {
        big_muladd_u32(a, m, 0u);
    }
}

/* a <<= bits */
static void big_shl(cf_big* a, int bits) {
    int limbs = bits / 32;
    int rem   = bits % 32;
    int i;

    big_clamp(a);
    if (a->n == 0 || bits <= 0) {
        return;
    }
    if (rem != 0) {
        cf_u32 carry = 0;
        for (i = 0; i < a->n; ++i) {
            cf_u32 v = a->d[i];
            a->d[i]  = (cf_u32)((v << rem) | carry);
            carry    = (cf_u32)(v >> (32 - rem));
        }
        if (carry != 0 && a->n < CF_BIG_LIMBS) {
            a->d[a->n++] = carry;
        }
    }
    if (limbs > 0) {
        if (limbs >= CF_BIG_LIMBS) {
            /* Everything shifted past the end. Zero is the only answer
               the format can represent, and returning a partly-shifted
               value would be worse than losing it visibly. */
            big_zero(a);
            return;
        }
        if (a->n + limbs > CF_BIG_LIMBS) {
            a->n = CF_BIG_LIMBS - limbs;
        }
        for (i = a->n - 1; i >= 0; --i) {
            a->d[i + limbs] = a->d[i];
        }
        for (i = 0; i < limbs; ++i) {
            a->d[i] = 0;
        }
        a->n += limbs;
        big_clamp(a);
    }
    big_trim(a);
}

/* a *= m, a number of 64 bits */
static void big_mul_u64(cf_big* a, cf_u64 m) {
    cf_big high;

    big_copy(&high, a);
    big_mul_u32(&high, (cf_u32)(m >> 32));
    big_shl(&high, 32);
    big_mul_u32(a, (cf_u32)(m & (cf_u64)0xFFFFFFFF));
    big_add(a, &high);
}

/* a *= 10 */
static void big_mul10(cf_big* a) {
    big_mul_u32(a, 10);
}

/* a *= 5^k, thirteen a pass: 5^13 is the largest power of five in a limb.
   A power of ten is this and a shift, and the shift can wait: the two
   sides of a fraction then have half the limbs. */
static void big_mul_pow5(cf_big* a, int k) {
    cf_u32 p = 1;

    while (k >= 13) {
        big_mul_u32(a, (cf_u32)1220703125UL);
        k -= 13;
    }
    while (k > 0) {
        p *= 5u;
        --k;
    }
    if (p > 1u) {
        big_mul_u32(a, p);
    }
}

/* a *= 2^k */
static void big_mul_pow2(cf_big* a, int k) {
    big_shl(a, k);
}

/* a -= q * b, requires a >= q * b */
static void big_sub_mul(cf_big* a, const cf_big* b, cf_u32 q) {
    cf_u64 carry  = 0;
    cf_u64 borrow = 0;
    int    bn     = big_count(b);
    int    i;

    big_clamp(a);
    for (i = 0; i < a->n; ++i) {
        cf_u64 take = carry;
        cf_u64 left;

        if (i < bn) {
            take += (cf_u64)b->d[i] * (cf_u64)q;
        }
        carry = take >> 32;
        /* One more in the 33rd bit, so that nothing goes below zero. */
        left    = (((cf_u64)1 << 32) + (cf_u64)a->d[i]) - borrow;
        left    = left - (take & (cf_u64)0xFFFFFFFF);
        borrow  = (cf_u64)1 - (left >> 32);
        a->d[i] = (cf_u32)(left & (cf_u64)0xFFFFFFFF);
    }
    big_trim(a);
}

/* q = floor(a / b), a = a mod b. Requires b > 0 and a < 2^31 * b.
   The quotient of the top limbs, b's rounded up, is never too large. It is
   at most two short when b's top limb is full, and the rest is taken off
   one b at a time whatever that limb is. */
static cf_u32 big_div_small(cf_big* a, const cf_big* b) {
    int    bn = big_count(b);
    int    an = big_count(a);
    cf_u32 q  = 0;

    if (bn > 0 && an >= bn) {
        cf_u64 top = (cf_u64)a->d[bn - 1];

        if (an > bn) {
            top |= (cf_u64)a->d[bn] << 32;
        }
        q = (cf_u32)(top / ((cf_u64)b->d[bn - 1] + (cf_u64)1));
        if (q != 0u) {
            big_sub_mul(a, b, q);
        }
        while (big_cmp(a, b) >= 0) {
            big_sub(a, b);
            ++q;
        }
    }
    return q;
}

/* How far b's top limb is from full. */
static int big_slack(const cf_big* b) {
    int bits = big_bitlen(b) % 32;
    return (bits == 0) ? 0 : (32 - bits);
}

/* A store rounds an extended result to double, but cannot undo rounding
   already done in a wider register. Use the exact integer path when the
   evaluation format is wider than double or the compiler does not tell us.
   GCC exposes its evaluation method even in C89 mode. */
#if defined(FLT_EVAL_METHOD)
#define CF_F64_EVAL_METHOD FLT_EVAL_METHOD
#elif defined(__FLT_EVAL_METHOD__)
#define CF_F64_EVAL_METHOD __FLT_EVAL_METHOD__
#else
#define CF_F64_EVAL_METHOD (-1)
#endif
#define CF_F64_EVAL_ONCE ((CF_F64_EVAL_METHOD == 0) || (CF_F64_EVAL_METHOD == 1))

#if CF_F64_EVAL_ONCE
static const double cf_pow10_exact[23] = {
    1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
    1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
#endif

/* ------------------------------------------------------------------ *
 * Shortest round-trip digit generation.
 *
 * Produces digits d1..dn and an exponent k such that
 *     v = 0.d1d2...dn x 10^k
 * and no shorter string reads back as the same double.
 * ------------------------------------------------------------------ */

/* Seventeen digits at most, and room to copy seventeen from any of them on. */
#define DIGITS_MOST 17
#define DIGITS_ROOM 40

typedef struct cf_digits {
    char d[DIGITS_ROOM];
    int  n;
    int  k;
} cf_digits;

/* ------------------------------------------------------------------ *
 * A number of up to 19 digits times a power of ten, in one product.
 *
 * The method of Daniel Lemire, "Number Parsing at a Gigabyte per Second"
 * (Software: Practice and Experience 51(8), 2021), which is what fast_float,
 * Powers of ten, for reading a real and for writing one.
 *
 * simdjson and yyjson read reals with: 128 bits of the power settle the
 * rounding for all but a few numbers. Theirs is a table of 651 powers, 10 KiB.
 * Here a power is the product of two, one of 25 and one of 28, 624 bytes, and is
 * less than four units of its last bit below the true one; what that leaves
 * open, one number in 2^60, is read by the exact path below.
 * ------------------------------------------------------------------ */

#if (DBL_MANT_DIG == 53) && (DBL_MAX_EXP == 1024)
#define CF_F64_PRODUCT 1

#define F64_WORD(hi, lo) (((cf_u64)(hi) << 32) | (cf_u64)(lo))
#define F64_POW_STEP 28
#define F64_POW_LOW (-13 * F64_POW_STEP)
#define F64_POW_HIGH (12 * F64_POW_STEP)
#define F64_SLACK 10u

typedef struct f64_wide {
    cf_u64 hi;
    cf_u64 lo;
} f64_wide;

/* The first 128 bits of the powers of ten that are a multiple of 28, cut off. */
static const f64_wide f64_pow_far[25] = {
    {F64_WORD(0xE1AFA13Au, 0xFBD14D6Du),
     F64_WORD(0x82189C09u, 0xA3A1EC21u)}, /* 10^-364 */
    {F64_WORD(0xE3E27A44u, 0x4D8D98B7u),
     F64_WORD(0xFD1B1B23u, 0x08169B25u)}, /* 10^-336 */
    {F64_WORD(0xE61ACF03u, 0x3D1A45DFu),
     F64_WORD(0x6FB92487u, 0x298E33BDu)}, /* 10^-308 */
    {F64_WORD(0xE858AD24u, 0x8F5C22C9u),
     F64_WORD(0xD1B3400Fu, 0x8F9CFF68u)}, /* 10^-280 */
    {F64_WORD(0xEA9C2277u, 0x23EE8BCBu),
     F64_WORD(0x465E15A9u, 0x79C1CADCu)}, /* 10^-252 */
    {F64_WORD(0xECE53CECu, 0x4A314EBDu),
     F64_WORD(0xA4F8BF56u, 0x35246428u)}, /* 10^-224 */
    {F64_WORD(0xEF340A98u, 0x172AACE4u),
     F64_WORD(0x86FB8971u, 0x16C87C34u)}, /* 10^-196 */
    {F64_WORD(0xF18899B1u, 0xBC3F8CA1u),
     F64_WORD(0xDC44E6C3u, 0xCB279AC1u)}, /* 10^-168 */
    {F64_WORD(0xF3E2F893u, 0xDEC3F126u),
     F64_WORD(0x5A89DBA3u, 0xC3EFCCFAu)}, /* 10^-140 */
    {F64_WORD(0xF64335BCu, 0xF065D37Du),
     F64_WORD(0x4D4617B5u, 0xFF4A16D5u)}, /* 10^-112 */
    {F64_WORD(0xF8A95FCFu, 0x88747D94u),
     F64_WORD(0x75A44C63u, 0x97CE912Au)}, /* 10^-84 */
    {F64_WORD(0xFB158592u, 0xBE068D2Eu),
     F64_WORD(0xEED6E2F0u, 0xF0D56712u)}, /* 10^-56 */
    {F64_WORD(0xFD87B5F2u, 0x8300CA0Du),
     F64_WORD(0x8BCA9D6Eu, 0x188853FCu)}, /* 10^-28 */
    {F64_WORD(0x80000000u, 0x00000000u), F64_WORD(0x00000000u, 0x00000000u)}, /* 10^0 */
    {F64_WORD(0x813F3978u, 0xF8940984u),
     F64_WORD(0x40000000u, 0x00000000u)}, /* 10^28 */
    {F64_WORD(0x82818F12u, 0x81ED449Fu),
     F64_WORD(0xBFF8F10Eu, 0x7A8921A4u)}, /* 10^56 */
    {F64_WORD(0x83C7088Eu, 0x1AAB65DBu),
     F64_WORD(0x792667C6u, 0xDA79E0FAu)}, /* 10^84 */
    {F64_WORD(0x850FADC0u, 0x9923329Eu),
     F64_WORD(0x03E2CF6Bu, 0xC604DDB0u)}, /* 10^112 */
    {F64_WORD(0x865B8692u, 0x5B9BC5C2u),
     F64_WORD(0x0B8A2392u, 0xBA45A9B2u)}, /* 10^140 */
    {F64_WORD(0x87AA9AFFu, 0x79042286u),
     F64_WORD(0x90FB44D2u, 0xF05D0842u)}, /* 10^168 */
    {F64_WORD(0x88FCF317u, 0xF22241E2u),
     F64_WORD(0x441FECE3u, 0xBDF81F03u)}, /* 10^196 */
    {F64_WORD(0x8A5296FFu, 0xE33CC92Fu),
     F64_WORD(0x82BD6B70u, 0xD99AAA6Fu)}, /* 10^224 */
    {F64_WORD(0x8BAB8EEFu, 0xB6409C1Au),
     F64_WORD(0x1AD089B6u, 0xC2F7548Eu)}, /* 10^252 */
    {F64_WORD(0x8D07E334u, 0x55637EB2u),
     F64_WORD(0xDB0B487Bu, 0x6423E1E8u)}, /* 10^280 */
    {F64_WORD(0x8E679C2Fu, 0x5E44FF8Fu),
     F64_WORD(0x570F09EAu, 0xA7EA7648u)}, /* 10^308 */
};

/* 5^0 to 5^27, whole, each moved up until its first bit is set. */
static const cf_u64 f64_pow_near[F64_POW_STEP] = {
    F64_WORD(0x80000000u, 0x00000000u), F64_WORD(0xA0000000u, 0x00000000u),
    F64_WORD(0xC8000000u, 0x00000000u), F64_WORD(0xFA000000u, 0x00000000u),
    F64_WORD(0x9C400000u, 0x00000000u), F64_WORD(0xC3500000u, 0x00000000u),
    F64_WORD(0xF4240000u, 0x00000000u), F64_WORD(0x98968000u, 0x00000000u),
    F64_WORD(0xBEBC2000u, 0x00000000u), F64_WORD(0xEE6B2800u, 0x00000000u),
    F64_WORD(0x9502F900u, 0x00000000u), F64_WORD(0xBA43B740u, 0x00000000u),
    F64_WORD(0xE8D4A510u, 0x00000000u), F64_WORD(0x9184E72Au, 0x00000000u),
    F64_WORD(0xB5E620F4u, 0x80000000u), F64_WORD(0xE35FA931u, 0xA0000000u),
    F64_WORD(0x8E1BC9BFu, 0x04000000u), F64_WORD(0xB1A2BC2Eu, 0xC5000000u),
    F64_WORD(0xDE0B6B3Au, 0x76400000u), F64_WORD(0x8AC72304u, 0x89E80000u),
    F64_WORD(0xAD78EBC5u, 0xAC620000u), F64_WORD(0xD8D726B7u, 0x177A8000u),
    F64_WORD(0x87867832u, 0x6EAC9000u), F64_WORD(0xA968163Fu, 0x0A57B400u),
    F64_WORD(0xD3C21BCEu, 0xCCEDA100u), F64_WORD(0x84595161u, 0x401484A0u),
    F64_WORD(0xA56FA5B9u, 0x9019A5C8u), F64_WORD(0xCECB8F27u, 0xF4200F3Au),
};

/* a times b, and c: at most 2^128 less 2^64, so it always fits. */
static f64_wide f64_mul(cf_u64 a, cf_u64 b, cf_u64 c) {
    f64_wide r;
#if defined(__SIZEOF_INT128__)
    __extension__ typedef unsigned __int128 f64_u128;
    const f64_u128                          p = ((f64_u128)a * b) + c;

    r.hi = (cf_u64)(p >> 64);
    r.lo = (cf_u64)p;
#else
    const cf_u64 low = (cf_u64)0xFFFFFFFFu;
    const cf_u64 ll  = (a & low) * (b & low);
    const cf_u64 lh  = (a & low) * (b >> 32);
    const cf_u64 hl  = (a >> 32) * (b & low);
    const cf_u64 end = (ll & low) + (c & low);
    const cf_u64 mid = (ll >> 32) + (c >> 32) + (end >> 32) + (lh & low) + (hl & low);

    r.hi = ((a >> 32) * (b >> 32)) + (lh >> 32) + (hl >> 32) + (mid >> 32);
    r.lo = (mid << 32) | (end & low);
#endif
    return r;
}

/* The first 128 of the 192 bits of w times b, cut off. */
static f64_wide f64_mul_wide(f64_wide w, cf_u64 b) {
    const f64_wide low = f64_mul(w.lo, b, (cf_u64)0);

    return f64_mul(w.hi, b, low.hi);
}

/* How many zeros are above the first one of v, which is not 0. */
static int f64_zeros(cf_u64 v) {
#if CF_HAVE_CLZ64
    return __builtin_clzll(v);
#else
    int n = 0;
    int step;

    for (step = 32; step > 0; step /= 2) {
        if ((v >> (64 - step)) == (cf_u64)0) {
            v <<= step;
            n += step;
        }
    }
    return n;
#endif
}

static f64_wide f64_normal(f64_wide w) {
    if ((w.hi >> 63) == (cf_u64)0) {
        w.hi = (w.hi << 1) | (w.lo >> 63);
        w.lo <<= 1;
    }
    return w;
}

/* 10^q cut off to 128 bits whose first is set, for q from F64_POW_LOW to below
   F64_POW_HIGH; whole for 0 to 27. */
CF_INLINE f64_wide f64_power(int q) {
    const int at = q - F64_POW_LOW;

    return f64_normal(
        f64_mul_wide(f64_pow_far[at / F64_POW_STEP], f64_pow_near[at % F64_POW_STEP]));
}
#else
#define CF_F64_PRODUCT 0
#endif

/* m, which is not 0 and has at most 17 digits, without its zeros at the end; `d` of its
   digits are behind the point. */
static void gen_digits_whole(cf_u64 m, int d, cf_digits* out) {
    size_t n;

    /* A few digits, as most have, come with eight zeros or more. */
    if ((m % (cf_u64)100000000u) == (cf_u64)0) {
        m /= (cf_u64)100000000u;
        d -= 8;
    }
    n      = cf_u64_to_text(m, out->d, sizeof out->d);
    out->k = (int)n - d;
    while (out->d[n - 1u] == '0') {
        --n;
    }
    out->n = (int)n;
}

#if CF_F64_PRODUCT && CF_WORD_LITTLE && CF_HAVE_CLZ64
#define DIGITS_LOW ((cf_u64)1000000u * (cf_u64)100000000u) /* 10^14 */

/* The same for m from DIGITS_LOW on, which every double but a subnormal one gives: all
   seventeen digits are made, and the zeros at both ends are counted in the words, so
   that no step asks how many digits there are. */
CF_INLINE void gen_digits_full(cf_u64 m, int d, cf_digits* out) {
    const cf_u32 part  = 100000000u;
    const cf_u32 up    = (cf_u32)(m / part);
    const cf_u32 first = up / part;
    const cf_u64 high  = u64_eight(up - (first * part));
    const cf_u64 low   = u64_eight((cf_u32)(m % part));
    const cf_u64 a     = high + EIGHT_ZEROS;
    const cf_u64 b     = low + EIGHT_ZEROS;
    const int    from  = (first != 0u) ? 0 : (1 + (__builtin_ctzll(high) / 8));
    int          end   = 1;
    char         made[17 + sizeof out->d];

    if (low != (cf_u64)0) {
        end = 17 - (__builtin_clzll(low) / 8);
    } else if (high != (cf_u64)0) {
        end = 9 - (__builtin_clzll(high) / 8);
    } else {
        /* the first alone */
    }
    made[0] = (char)('0' + (int)first);
    (void)memcpy(&made[1], &a, sizeof a);
    (void)memcpy(&made[9], &b, sizeof b);
    (void)memset(&made[17], '0', sizeof out->d);
    (void)memcpy(out->d, &made[from], sizeof out->d);
    out->n = end - from;
    out->k = (17 - from) - d;
}

CF_INLINE void gen_digits_of(cf_u64 m, int d, cf_digits* out) {
    if (m >= DIGITS_LOW) {
        gen_digits_full(m, d, out);
    } else {
        gen_digits_whole(m, d, out);
    }
}
#elif CF_F64_PRODUCT
#define gen_digits_of gen_digits_whole
#endif

#if CF_F64_PRODUCT
/* The shortest text of v by one product, as Schubfach has it (Giulietti): with q such
   that v's gap times 10^q, `gap`, is 1 or more and below 10, the numbers that read back
   as v are half a gap to each side of v x 10^q. One of them at most is a multiple of
   ten, and any shorter text is that one; else it is the nearest whole number, of two as
   near the even one. A power of two has half that gap below it: there q is such that
   the three quarters of a gap between its ends are 1 or more and below 10. The product
   is less than 3 of its last bits below the true one: CF_FALSE where that leaves an
   answer open. */
static cf_bool gen_digits_product(double v, cf_digits* out) {
    const cf_u64 bits = cf_f64_bits(v);
    const int    top  = (int)(bits >> 52) & 0x7FF;
    cf_u64       f    = bits & (((cf_u64)1 << 52) - (cf_u64)1);
    const int    e    = ((top == 0) ? 1 : top) - 1075;
    const cf_u64 odd  = f & (cf_u64)1;
    const cf_u64 one  = (cf_u64)1 << 60; /* a and b, below, are in 2^-60 */
    f64_wide     w;
    f64_wide     r;
    cf_u64       tens;
    cf_u64       a;
    cf_u64       b;
    cf_u64       half;
    cf_u64       under;
    int          q;
    int          h;
    const int    narrow = ((f == (cf_u64)0) && (top > 1)) ? 1 : 0;

    if (v > DBL_MAX) {
        return CF_FALSE;
    }
    f |= (top == 0) ? (cf_u64)0 : ((cf_u64)1 << 52);
    /* floor(e x log10 2) and floor(q x log2 10), each turned about 0 by a bias; and
       log10(4/3) less for the narrow. */
    q     = 400 - (int)((((cf_i64)e * 1262611) + ((cf_i64)400 << 22) -
                         ((narrow != 0) ? (cf_i64)524031 : (cf_i64)0)) >>
                        22);
    h     = e + (int)((((cf_i64)q * 1741647) + ((cf_i64)1400 << 19)) >> 19) - 1400 + 1;
    w     = f64_power(q);
    r     = f64_mul_wide(w, f << h);
    tens  = r.hi / (cf_u64)10;
    a     = ((r.hi - (tens * (cf_u64)10)) << 60) | (r.lo >> 4);
    b     = ((cf_u64)10 * one) - a;
    half  = w.hi >> (5 - h);
    under = half >> narrow;
    if ((q != 0) && ((((a > under) ? (a - under) : (under - a)) <= (cf_u64)3) ||
                     (((b > half) ? (b - half) : (half - b)) <= (cf_u64)3))) {
        return CF_FALSE;
    }
    if ((a + odd) <= under) {
        gen_digits_of(tens, q - 1, out);
    } else if ((b + odd) <= half) {
        gen_digits_of(tens + (cf_u64)1, q - 1, out);
    } else {
        const cf_u64 middle = (cf_u64)1 << 63;

        if (((q < 0) || (q >= F64_POW_STEP)) &&
            (((r.lo > middle) ? (r.lo - middle) : (middle - r.lo)) <= (cf_u64)4)) {
            return CF_FALSE;
        }
        if (narrow != 0) {
            /* The one below may lie outside where it is the nearer: then the next. */
            const cf_u64 part = r.lo >> 4;

            if ((q != 0) &&
                (((part > under) ? (part - under) : (under - part)) <= (cf_u64)3)) {
                return CF_FALSE;
            }
            if (part > under) {
                gen_digits_of(r.hi + (cf_u64)1, q, out);
                return CF_TRUE;
            }
        }
        gen_digits_of(r.hi + (((r.lo > middle) ||
                               ((r.lo == middle) && ((r.hi & (cf_u64)1) != (cf_u64)0)))
                                  ? (cf_u64)1
                                  : (cf_u64)0),
                      q, out);
    }
    return CF_TRUE;
}
#endif

#if CF_F64_EVAL_ONCE
/* Whether what is added to v, or taken from it, far below its last bit is
   rounded off: so it is to the nearest and in no other mode a program may
   have set (fesetround). One operation proves what the text reads as, or
   reads it, only then. */
static cf_bool rounds_to_nearest(double v) {
    const double tiny = v * 8.6736173798840355e-19; /* 2^-60 */
    const double up   = v + tiny;
    const double down = v - tiny;

    return (up > v || down < v) ? CF_FALSE : CF_TRUE;
}

/* Most reals of a configuration are a few digits. The one text of at most
   15 digits that can read back as v is v * 10^d rounded to a whole number,
   and whether it does is one division, which is how it is read. Any
   shorter text is the same one with its zeros off. */
static cf_bool gen_digits_short(double v, cf_digits* out) {
    cf_u64 m;
    double whole;
    int    d = 15;

    if (v < 1e-7 || v >= 1e15 || !rounds_to_nearest(v)) {
        return CF_FALSE;
    }
    if (v >= 1.0) {
        while (d > 0 && v >= cf_pow10_exact[15 - d]) {
            --d;
        }
    } else {
        while (d < 22 && (v * cf_pow10_exact[d - 14]) < 1.0) {
            ++d;
        }
    }
    whole = (v * cf_pow10_exact[d]) + 0.5;
    if (whole >= 1e15) {
        return CF_FALSE;
    }
    m     = (cf_u64)whole;
    whole = (double)m / cf_pow10_exact[d];
    if (m == (cf_u64)0 || whole < v || whole > v) {
        return CF_FALSE;
    }
    gen_digits_whole(m, d, out);
    return CF_TRUE;
}
#endif

/* Eight digits at a time, for as long as the number does not end inside
   them, and how many that made. Once the digits so far read back as v, so
   do more of them: when neither edge is reached after eight, neither was
   on the way. For a v whose two gaps are one; next and gap are the
   caller's to spare, its stack being bounded. */
static int gen_digits_eight(cf_big* R, cf_big* mp, const cf_big* S, int even, char* out,
                            cf_big* next, cf_big* gap) {
    int n = 0;

    while (n < 16) {
        cf_u32 d;
        int    i;

        big_copy(next, R);
        big_mul_u32(next, (cf_u32)100000000UL);
        d = big_div_small(next, S);
        big_copy(gap, mp);
        big_mul_u32(gap, (cf_u32)100000000UL);
        if (big_cmp(next, gap) < even) {
            break;
        }
        big_add(next, gap);
        if (big_cmp(next, S) > -even) {
            break;
        }
        big_sub(next, gap);
        big_copy(R, next);
        big_copy(mp, gap);
        for (i = 7; i >= 0; --i) {
            out[n + i] = (char)('0' + (int)(d % 10u));
            d /= 10u;
        }
        n += 8;
    }
    return n;
}

/* v = R / S, and half the gaps to v's neighbours are mp / S above and
   mm / S below. */
static CF_NOINLINE void gen_digits_exact(double v, cf_digits* out) {
    cf_big        R, S, mp, mm, t;
    const cf_big* below; /* mm, or mp when the two gaps are one */
    cf_u64        f;
    int           e, is_boundary, k, n, low, high, d, even;
    int           e2, up, down, r5;

    out->n = 0;
    out->k = 0;

    if (v < DBL_MIN) {
        /* Subnormal: v = f * 2^-1074 exactly, and neighbours are
           evenly spaced, so the gap is symmetric. */
        double scaled = ldexp(v, 1074);
        f             = (cf_u64)scaled;
        e             = -1074;
        is_boundary   = 0;
        (void)frexp(v, &e2);
    } else {
        double scaled;
        double m;
        m      = frexp(v, &e2); /* v = m * 2^e2, 0.5 <= m < 1 */
        scaled = ldexp(m, 53);  /* 2^52 <= scaled < 2^53      */
        f      = (cf_u64)scaled;
        e      = e2 - 53;
        /* The gap below is half the gap above only at a power of two,
           and not at the smallest normal. */
        is_boundary = (f == ((cf_u64)1 << 52)) && (e2 > -1021);
    }

    /* Text on the edge of v's interval, halfway to a neighbour, reads back
       as v when v's last bit is even: such an edge is inside. */
    even = (f & (cf_u64)1) == 0;

    /* The power of ten is guessed from the binary one (log10 of 2 is
       0.30103) and put right below. Ten is five and two, and the twos of
       the two sides cancel: up is what the numerators keep, down what S
       does. */
    k    = ((e2 - 1) * 30103) / 100000;
    r5   = (k < 0) ? -k : 0;
    up   = e - k;
    down = 0;
    if (up < 0) {
        down = -up;
        up   = 0;
    }
    big_set_u64(&mm, (cf_u64)1);
    big_mul_pow5(&mm, r5);
    big_copy(&R, &mm);
    big_mul_u64(&R, f);
    big_mul_pow2(&R, up + (is_boundary ? 2 : 1));
    big_mul_pow2(&mm, up);
    big_copy(&mp, &mm);
    big_mul_pow2(&mp, is_boundary ? 1 : 0);
    big_set_u64(&S, (cf_u64)1);
    big_mul_pow5(&S, (k > 0) ? k : 0);
    big_mul_pow2(&S, down + (is_boundary ? 2 : 1));

    /* Scale so that 1/10 < (R + mp) / S <= 1, or 1/10 <= and < 1 when that
       edge is inside. */
    for (;;) {
        big_copy(&t, &R);
        big_add(&t, &mp);
        if (big_cmp(&t, &S) > -even) {
            big_mul10(&S);
            ++k;
            continue;
        }
        big_mul10(&t);
        if (big_cmp(&t, &S) <= -even) {
            big_mul10(&R);
            big_mul10(&mp);
            big_mul10(&mm);
            --k;
            continue;
        }
        break;
    }
    e = big_slack(&S);
    big_mul_pow2(&S, e);
    big_mul_pow2(&R, e);
    big_mul_pow2(&mp, e);
    big_mul_pow2(&mm, e);
    below = is_boundary ? &mm : &mp;

    n = is_boundary ? 0 : gen_digits_eight(&R, &mp, &S, even, out->d, &mm, &t);
    for (;;) {
        big_mul10(&R);
        big_mul10(&mp);
        if (is_boundary) {
            big_mul10(&mm);
        }

        d = (int)big_div_small(&R, &S);

        low = (big_cmp(&R, below) < even);
        big_copy(&t, &R);
        big_add(&t, &mp);
        high = (big_cmp(&t, &S) > -even);

        if (low || high) {
            break;
        }
        if (n < (int)sizeof out->d - 1) {
            out->d[n++] = (char)('0' + d);
        }
    }

    if (low && !high) {
        /* keep d */
    } else if (high && !low) {
        ++d;
    } else {
        /* Both read back: the nearer, and of two as near, the even one. */
        cf_big r2;
        int    half;

        big_copy(&r2, &R);
        big_mul_u32(&r2, 2);
        half = big_cmp(&r2, &S);
        if (half > 0 || (half == 0 && (d & 1) != 0)) {
            ++d;
        }
    }
    if (n < (int)sizeof out->d - 1) {
        out->d[n++] = (char)('0' + d);
    }

    /* The final digit may have been rounded past nine, and the carry
       has to travel. The first version only looked at the leading
       digit, which is correct for a one-digit result and silently
       wrong for "1:" - clang-tidy noticed the dead store that was the
       symptom of it. */
    {
        int j;
        for (j = n - 1; j > 0; --j) {
            if (out->d[j] != ':') {
                break;
            }
            out->d[j] = '0';
            ++out->d[j - 1];
        }
        if (out->d[0] == ':') {
            /* 0.99..9 rounded up: one digit, one larger exponent. */
            out->d[0] = '1';
            n         = 1;
            ++k;
        }
        /* A carry can leave a trailing zero behind, and the algorithm
           promises the shortest string that round-trips. */
        while (n > 1 && out->d[n - 1] == '0') {
            --n;
        }
    }

    out->n = n;
    out->k = k;
}

/* The digits of v, which is above 0: by the short ways, or the exact one, whose numbers
   take a kilobyte of stack that the others do not. */
static void cf_gen_digits(double v, cf_digits* out) {
#if CF_F64_EVAL_ONCE
    if (gen_digits_short(v, out)) {
        return;
    }
#endif
#if CF_F64_PRODUCT
    if (gen_digits_product(v, out)) {
        return;
    }
#endif
    gen_digits_exact(v, out);
}

/* ------------------------------------------------------------------ *
 * Formatting
 *
 * Fixed notation when the decimal exponent is in [-4, 16), scientific
 * otherwise. The boundary is a readability choice, not a numeric one,
 * and it is fixed here so that output is identical everywhere. A decimal point or an
 * exponent is always present so that the text is recognisably CF_REAL rather than
 * CF_INT.
 * ------------------------------------------------------------------ */

/* The longest: a sign, seventeen digits, a point and an exponent of three; and what a
   copy of all seventeen writes past it. */
#define F64_TEXT_ROOM 48

/* The digits of g as text at `to`, which has F64_TEXT_ROOM less a sign. */
static size_t f64_layout(const cf_digits* g, char* to) {
    const int exp10 = g->k - 1;
    size_t    at;

    if ((exp10 >= -4) && (exp10 < 16)) {
        if (g->k <= 0) {
            (void)memcpy(to, "0.000", 5);
            at = 2u + (size_t)(-g->k);
            (void)memcpy(&to[at], g->d, DIGITS_MOST);
            at += (size_t)g->n;
        } else if (g->k >= g->n) {
            (void)memcpy(to, g->d, DIGITS_MOST);
            at = (size_t)g->n;
            (void)memset(&to[at], '0', DIGITS_MOST);
            at     = (size_t)g->k;
            to[at] = '.';
            at += 2u;
        } else {
            at = (size_t)g->k;
            (void)memcpy(to, g->d, DIGITS_MOST);
            to[at] = '.';
            (void)memcpy(&to[at + 1u], &g->d[at], DIGITS_MOST);
            at = (size_t)g->n + 1u;
        }
    } else {
        const int away = (exp10 < 0) ? -exp10 : exp10;

        to[0] = g->d[0];
        to[1] = '.';
        to[2] = '0';
        at    = 3u;
        if (g->n > 1) {
            (void)memcpy(&to[2], &g->d[1], DIGITS_MOST);
            at = (size_t)g->n + 1u;
        }
        to[at] = 'e';
        ++at;
        to[at] = (exp10 < 0) ? '-' : '+';
        ++at;
        if (away < 10) {
            to[at] = '0';
            ++at;
        }
        at += cf_u64_to_text((cf_u64)away, &to[at], 8u);
    }
    to[at] = '\0';
    return at;
}

size_t cf_f64_to_text(double v, char* buf, size_t cap) {
    cf_digits g;
    char      room[F64_TEXT_ROOM];
    char*     to;
    size_t    at = 0;

    if (buf == NULL || cap == 0) {
        return 0;
    }
    /* Reject NaN and infinity: a configuration value cannot be either,
       and no data format this library writes has a spelling for them. */
    if (!(v == v) || v > DBL_MAX || v < -DBL_MAX) {
        buf[0] = '\0';
        return 0;
    }
    if (v == 0.0) {
        /* The sign of a zero is part of the value: -0.0 reads back as it. */
        const char*  zero = ((cf_f64_bits(v) >> 63) != 0) ? "-0.0" : "0.0";
        const size_t len  = strlen(zero);

        if (cap <= len) {
            buf[0] = '\0';
            return 0;
        }
        memcpy(buf, zero, len + 1);
        return len;
    }
    to = (cap >= sizeof room) ? buf : room;
    if (v < 0.0) {
        to[0] = '-';
        at    = 1u;
        v     = -v;
    }
    (void)memset(&g, 0, sizeof g);
    cf_gen_digits(v, &g);
    at += f64_layout(&g, &to[at]);
    if (at >= cap) {
        buf[0] = '\0';
        return 0;
    }
    if (to != buf) {
        (void)memcpy(buf, to, at + 1u);
    }
    return at;
}

/* ------------------------------------------------------------------ *
 * Parsing
 *
 * Fast path: when the significand fits in 53 bits and the power of ten
 * is exactly representable, one multiply or divide is correctly
 * rounded (Clinger). Slow path: exact big-integer long division.
 * ------------------------------------------------------------------ */

/* At most this many significant digits go into the big integer; the rest
   only move the exponent and, when any is not zero, set a sticky flag.
   The bound is the big integer's width, not the 767 digits a double's
   halfway points can need: a value cf_text_to_f64 lets through is under
   10^309, so its numerator is at most 10^290 * 5^309, 1681 bits, and its
   denominator 5^613, 1424. The digits left out matter only
   when the ones kept end just below a halfway point, and then the text is
   compared with that point digit by digit (cf_text_reaches). */
#define CF_PARSE_DIGITS 290

/* Where the text of a number is compared with (2q + 1) x 2^e, a halfway
   point: -1 below it, 0 on it, 1 above. The text is 0.d1d2... x 10^mag,
   its sign gone and its exponent part in `mag`; no digit is left out. The
   point has at most 54 bits, e is at least -1075 and mag from -323 to
   309, so both sides of the fraction stay under 1200 bits. */
static int cf_text_reaches(const char* s, size_t len, int mag, cf_u64 q, int e) {
    cf_big R, S;
    size_t i;
    int    begun = 0;

    big_set_u64(&R, (q << 1) | (cf_u64)1);
    big_set_u64(&S, (cf_u64)1);
    big_mul_pow5((mag >= 0) ? &S : &R, (mag >= 0) ? mag : -mag);
    e -= mag; /* the twos of 10^mag */
    big_mul_pow2((e >= 0) ? &R : &S, (e >= 0) ? e : -e);
    if (big_cmp(&R, &S) >= 0) {
        return -1; /* 10^mag or more, which the text is below */
    }
    for (i = 0; i < len; ++i) {
        int have, want;

        if (s[i] == '.' || (s[i] == '0' && !begun)) {
            continue;
        }
        if (!cf_is_digit((unsigned char)s[i])) {
            break;
        }
        begun = 1;
        have  = s[i] - '0';
        want  = 0;
        if (!big_is_zero(&R)) {
            big_mul10(&R);
            want = (int)big_div_small(&R, &S);
        }
        if (have != want) {
            return (have < want) ? -1 : 1;
        }
    }
    return big_is_zero(&R) ? 0 : -1;
}

/* What cf_slow_path was given less than all of: the number's text, after
   its sign, and its power of ten. */
typedef struct cf_long_text {
    const char* s;
    size_t      len;
    int         mag;
} cf_long_text;

/* How many bits of the quotient one step of the division makes. */
#define CF_QUOTIENT_BITS 26

static double cf_slow_path(const cf_big* digits, int exp10, int neg,
                           const cf_long_text* lost) {
    cf_big N, D;
    cf_u64 q = 0;
    int    bn, bd, width, exponent, bits, left, guard;
    double r;

    big_copy(&N, digits);
    big_set_u64(&D, (cf_u64)1);

    if (exp10 > 0) {
        big_mul_pow5(&N, exp10);
    } else if (exp10 < 0) {
        big_mul_pow5(&D, -exp10);
    }

    if (big_is_zero(&N)) {
        return neg ? -0.0 : 0.0;
    }

    /* Align so that 1 <= N/D < 2, with D's top limb full, which
       big_div_small is quick with. The twos of 10^exp10 are only an
       exponent. */
    bn    = big_bitlen(&N);
    bd    = big_bitlen(&D);
    width = ((((bn > bd) ? bn : bd) + 31) / 32) * 32;
    big_shl(&N, width - bn);
    big_shl(&D, width - bd);
    exponent = exp10 + bn - bd;
    if (big_cmp(&N, &D) < 0) {
        big_shl(&N, 1);
        --exponent;
    }

    /* Round once at the destination precision. Subnormals have a fixed
       unit of 2^-1074; rounding to 53 bits first can manufacture a tie. */
    if (exponent < -1075) {
        /* Under half the smallest subnormal; the digits left out may still
           reach it. */
        exponent = -1075;
        big_zero(&N);
    }
    bits = exponent < -1022 ? exponent + 1075 : 53;
    /* The first bit is the one, and the rest come up to 26 at a time. */
    left = bits;
    if (left > 0) {
        q = (cf_u64)big_div_small(&N, &D);
        --left;
    }
    while (left > 0) {
        int step = (left < CF_QUOTIENT_BITS) ? left : CF_QUOTIENT_BITS;

        big_shl(&N, step);
        q = (q << step) | (cf_u64)big_div_small(&N, &D);
        left -= step;
    }
    if (bits > 0) {
        big_shl(&N, 1);
    }
    /* N/D is twice the remaining fraction: over one rounds up, and at
       exactly one the even neighbour is taken. Digits left out of N put
       the number above what N says, by less than its last digit. */
    guard = big_cmp(&N, &D);
    if (lost != NULL && guard <= 0) {
        guard = (guard == 0) ? 1
                             : cf_text_reaches(lost->s, lost->len, lost->mag, q,
                                               exponent - bits);
    }
    if (guard > 0 || (guard == 0 && (q & (cf_u64)1) != 0)) {
        ++q;
    }

    r = ldexp((double)q, exponent - bits + 1);
    return neg ? -r : r;
}

#if CF_F64_PRODUCT
/* The bits of the double nearest to digits x 10^exp10, or CF_FALSE where the product
   does not say, or it is past the largest. */
CF_IN_PLACE cf_bool f64_product(cf_u64 digits, int exp10, cf_u64* out) {
    const cf_bool exact = ((exp10 >= 0) && (exp10 < F64_POW_STEP)) ? CF_TRUE : CF_FALSE;
    f64_wide      w;
    cf_u64        rest;
    cf_u64        half;
    cf_u64        q;
    int           zeros;
    int           e;
    int           bits = 53;

    if ((exp10 < F64_POW_LOW) || (exp10 >= F64_POW_HIGH) || (digits == (cf_u64)0)) {
        return CF_FALSE;
    }
    zeros = f64_zeros(digits);
    digits <<= zeros;
    w = f64_mul_wide(f64_power(exp10), digits);
    /* The value is w / 2^127 x 2^e: floor(log2(10^exp10)) by 217706 / 2^16, which
       is right for every power of a double. */
    e = (((exp10 * 217706) + (2048 * 65536)) / 65536) - 2048 + 63 - zeros;
    if ((w.hi >> 63) != (cf_u64)0) {
        ++e;
    }
    w = f64_normal(w);
    /* Nearly every number: all 53 bits, and neither near a half nor past the largest.
       Its shifts are known, and nothing of the rest is asked. */
    if ((e >= -1022) && (e < 1023)) {
        rest = w.hi & (cf_u64)0x7FFu;
        if ((rest != (cf_u64)0x3FFu) && (rest != (cf_u64)0x400u)) {
            *out = ((cf_u64)(e + 1022) << 52) + (w.hi >> 11) + (rest >> 10);
            return CF_TRUE;
        }
    }
    if (e < -1022) {
        bits = e + 1075; /* a subnormal has its own unit, 2^-1074 */
    }
    if ((bits < 0) || (e > 1023)) {
        return CF_FALSE;
    }
    q    = (bits > 0) ? (w.hi >> (64 - bits)) : (cf_u64)0;
    half = (cf_u64)1 << (63 - bits);
    rest = w.hi & (half | (half - (cf_u64)1));
    /* The true product is w or above it by less than 10 of its last unit. */
    if (rest >= half) {
        if ((rest == half) && (w.lo == (cf_u64)0)) {
            if (!exact) {
                return CF_FALSE;
            }
            q += q & (cf_u64)1;
        } else {
            ++q;
        }
    } else if (!exact && (rest == (half - (cf_u64)1)) &&
               (w.lo > (~(cf_u64)0 - (cf_u64)F64_SLACK))) {
        return CF_FALSE;
    } else {
        /* under a half: down */
    }
    /* A carry out of the fraction is one more in the exponent, as it should be. */
    *out = (bits == 53) ? (((cf_u64)(e + 1022) << 52) + q) : q;
    return (*out < ((cf_u64)2047 << 52)) ? CF_TRUE : CF_FALSE;
}
#endif

/* The first CF_PARSE_DIGITS significant digits of a number's text from `i`,
   past its sign, nine at a time. */
static void big_read(cf_big* b, const char* s, size_t i, size_t len) {
    cf_u32 part  = 0;
    cf_u32 scale = 1;
    int    n     = 0;

    big_zero(b);
    for (; i < len && n < CF_PARSE_DIGITS; ++i) {
        if (s[i] == '.' || (s[i] == '0' && n == 0)) {
            continue;
        }
        if (!cf_is_digit((unsigned char)s[i])) {
            break;
        }
        part = (part * 10u) + (cf_u32)(s[i] - '0');
        scale *= 10u;
        ++n;
        if (scale == (cf_u32)1000000000UL) {
            big_muladd_u32(b, scale, part);
            part  = 0;
            scale = 1;
        }
    }
    if (scale > 1u) {
        big_muladd_u32(b, scale, part);
    }
}

/* Where the digit count and the power of ten stop counting. Each moves
   by one a digit, and text of more than 2^31 digits would overflow an
   int. Past these the answer is already decided: a digit count beyond
   CF_PARSE_DIGITS and 19 is read only as "more than both". The power of
   ten and the exponent part each stop at a thousand million, so that
   their sum fits an int: a long run of zeros and an exponent as large
   undo each other (0.00..01e1000001), and either one cut short before
   that is another number. Only text of a thousand million digits meets
   the bound. */
#define NUMERIC_NDIG_CLAMP (CF_PARSE_DIGITS + 20)
#define NUMERIC_EXP10_CLAMP 1000000000

/* Written to where a double is IEEE's and is evaluated as one: not in every build. */
/* cppcheck-suppress constParameterPointer */
cf_bool cf_f64_from_decimal(cf_u64 digits, int exp10, double* out) {
    cf_bool done = CF_FALSE;

#if CF_F64_EVAL_ONCE
    if ((digits <= ((cf_u64)1 << 53)) && (exp10 >= -22) && (exp10 <= 22) &&
        rounds_to_nearest((double)digits)) {
        *out = (exp10 < 0) ? ((double)digits / cf_pow10_exact[-exp10])
                           : ((double)digits * cf_pow10_exact[exp10]);
        done = CF_TRUE;
    }
#endif
#if CF_F64_PRODUCT
    if (done == CF_FALSE) {
        cf_u64 bits = (cf_u64)0;

        done = f64_product(digits, exp10, &bits);
        if (done != CF_FALSE) {
            *out = cf_f64_from_bits(bits);
        }
    }
#endif
    return done;
}

cf_bool cf_text_to_f64(const char* s, size_t len, double* out, size_t* end) {
    return cf_text_to_f64_flags(s, len, out, end, NULL);
}

cf_bool cf_text_to_f64_flags(const char* s, size_t len, double* out, size_t* end,
                             unsigned* flags) {
    cf_u64 fast = 0;
    size_t i = 0, signs = 0;
    int    neg = 0, any = 0, ndig = 0, dropped = 0;
    int    exp10   = 0;
    int    mag     = 0;
    long   exppart = 0;

    if (flags != NULL) {
        *flags = 0u;
    }
    if (s == NULL || out == NULL || len == 0) {
        return CF_FALSE;
    }
    if (s[0] == '+' || s[0] == '-') {
        neg   = (s[0] == '-');
        signs = 1;
        i     = signs;
    }

    while (i < len && cf_is_digit((unsigned char)s[i])) {
        cf_u32 dv = (cf_u32)(s[i] - '0');
        any       = 1;
        if (ndig >= CF_PARSE_DIGITS) {
            /* Past the digits kept: it still counts ten times over. */
            if (exp10 < NUMERIC_EXP10_CLAMP) {
                ++exp10;
            }
            dropped |= (dv != 0);
        }
        if (ndig < 19) {
            fast = fast * (cf_u64)10 + (cf_u64)dv;
        }
        if ((ndig > 0 || dv != 0) && ndig < NUMERIC_NDIG_CLAMP) {
            ++ndig;
        }
        ++i;
    }

    if (i < len && s[i] == '.') {
        ++i;
        while (i < len && cf_is_digit((unsigned char)s[i])) {
            cf_u32 dv = (cf_u32)(s[i] - '0');
            any       = 1;
            if (ndig >= CF_PARSE_DIGITS) {
                /* Past the digits kept: below them, so only sticky. */
                dropped |= (dv != 0);
                ++i;
                continue;
            }
            if (ndig < 19) {
                fast = fast * (cf_u64)10 + (cf_u64)dv;
            }
            if (ndig > 0 || dv != 0) {
                ++ndig;
            }
            if (exp10 > -NUMERIC_EXP10_CLAMP) {
                --exp10;
            }
            ++i;
        }
    }
    if (!any) {
        return CF_FALSE;
    }

    if (i < len && (s[i] == 'e' || s[i] == 'E')) {
        int    esign  = 0;
        size_t before = i;
        int    edig   = 0; /* whether there was a digit */
        ++i;
        if (i < len && (s[i] == '+' || s[i] == '-')) {
            esign = (s[i] == '-');
            ++i;
        }
        while (i < len && cf_is_digit((unsigned char)s[i])) {
            if (exppart < NUMERIC_EXP10_CLAMP / 10) {
                exppart = exppart * 10 + (long)(s[i] - '0');
            }
            edig = 1;
            ++i;
        }
        if (edig == 0) {
            i = before; /* not an exponent after all */
        } else {
            exp10 += (int)(esign ? -exppart : exppart);
        }
    }

    if (end != NULL) {
        *end = i;
    } else if (i != len) {
        return CF_FALSE;
    }

    if (ndig <= 19 && fast <= ((cf_u64)1 << 53)) {
        if (exp10 == 0) {
            *out = neg ? -(double)fast : (double)fast;
            return CF_TRUE;
        }
#if CF_F64_EVAL_ONCE
        if (exp10 > 0 && exp10 <= 22 && rounds_to_nearest((double)fast)) {
            double r = (double)fast * cf_pow10_exact[exp10];
            *out     = neg ? -r : r;
            return CF_TRUE;
        }
        if (exp10 < 0 && exp10 >= -22 && rounds_to_nearest((double)fast)) {
            double r = (double)fast / cf_pow10_exact[-exp10];
            *out     = neg ? -r : r;
            return CF_TRUE;
        }
#endif
    }

    if (ndig == 0) {
        /* Zero is zero at any scale, and 10^exp10 need not be built. */
        *out = neg ? -0.0 : 0.0;
        return CF_TRUE;
    }

    /* The value is in [10^(mag-1), 10^mag). From 10^309 up it is past
       the largest double. Below 10^-324 it is under half the smallest
       subnormal and rounds to zero, which is the answer down to 10^-400
       (the bound this function has always had); further down the text
       is refused as no number anyone meant. */
    mag = exp10 + ((ndig < CF_PARSE_DIGITS) ? ndig : CF_PARSE_DIGITS);
    if (flags != NULL) {
        *flags = (mag > 309) ? CF_F64_OVERFLOW : ((mag < -323) ? CF_F64_UNDERFLOW : 0u);
    }
    if (mag > 309 || mag < -400) {
        return CF_FALSE;
    }
    if (mag < -323) {
        *out = neg ? -0.0 : 0.0;
        return CF_TRUE;
    }

#if CF_F64_PRODUCT
    {
        const int kept = (ndig <= 19) ? ndig : 19;
        cf_u64    bits;
        cf_u64    above;

        /* Of more digits the first 19 and one more bracket the number: where both
           round to one double, so does it. */
        if (f64_product(fast, mag - kept, &bits) &&
            ((ndig <= 19) ||
             (f64_product(fast + (cf_u64)1, mag - kept, &above) && (above == bits)))) {
            *out = cf_f64_from_bits(neg ? (bits | ((cf_u64)1 << 63)) : bits);
            return CF_TRUE;
        }
    }
#endif

    /* Between DBL_MAX and 10^309 the rounding can still reach 2^1024,
       which is infinity: refuse it rather than put a non-finite real
       into the key space, where nothing could write it back. */
    {
        cf_long_text whole;
        cf_big       digits;
        double       r;

        whole.s   = s + signs;
        whole.len = i - signs; /* what was read as the number, not all there is */
        whole.mag = mag;
        if (ndig <= 19) {
            big_set_u64(&digits, fast);
        } else {
            big_read(&digits, s, signs, i);
        }
        r = cf_slow_path(&digits, exp10, neg, dropped ? &whole : NULL);
        if (!(r <= DBL_MAX && r >= -DBL_MAX)) {
            if (flags != NULL) {
                *flags = CF_F64_OVERFLOW;
            }
            return CF_FALSE;
        }
        if (flags != NULL && !(r > 0.0) && !(r < 0.0)) {
            *flags = CF_F64_UNDERFLOW;
        }
        *out = r;
    }
    return CF_TRUE;
}

/* A double travels as its bit pattern. memcpy rather than a union or a
   cast: it is the one spelling that is defined on every compiler and
   optimises to the same instruction on all of them. */
cf_u64 cf_f64_bits(double d) {
    cf_u64 v = 0;
    memcpy(&v, &d, (sizeof d < sizeof v) ? sizeof d : sizeof v);
    return v;
}

double cf_f64_from_bits(cf_u64 bits) {
    double d = 0.0;
    memcpy(&d, &bits, (sizeof d < sizeof bits) ? sizeof d : sizeof bits);
    return d;
}

/* Half and single precision as RFC 8949 Appendix D reads them: the
   exponent 0 is subnormal, the all-ones one infinity or NaN. The sign
   is applied last, so -0 and -infinity come out as themselves. */
double cf_f64_from_f16_bits(cf_u32 bits) {
    cf_u32 exp  = (bits >> 10) & 0x1Fu;
    cf_u32 mant = bits & 0x3FFu;
    double val;

    if (exp == 0) {
        val = ldexp((double)mant, -24);
    } else if (exp != 31) {
        val = ldexp((double)(mant + 1024u), (int)exp - 25);
    } else if (mant == 0) {
        val = HUGE_VAL;
    } else {
        val = cf_f64_from_bits((cf_u64)0x7FF80000u << 32);
    }
    return ((bits & 0x8000u) != 0) ? -val : val;
}

double cf_f64_from_f32_bits(cf_u32 bits) {
    cf_u32 exp  = (bits >> 23) & 0xFFu;
    cf_u32 mant = bits & 0x7FFFFFu;
    double val;

    if (exp == 0) {
        val = ldexp((double)mant, -149);
    } else if (exp != 255) {
        val = ldexp((double)(mant | 0x800000u), (int)exp - 150);
    } else if (mant == 0) {
        val = HUGE_VAL;
    } else {
        val = cf_f64_from_bits((cf_u64)0x7FF80000u << 32);
    }
    return ((bits & 0x80000000u) != 0) ? -val : val;
}

#endif /* CF_WITH_REAL */

/* ================================================================== *
 * Tier 0 type inference
 *
 * Deliberately timid. "yes", "no", "on", "off" stay text: YAML 1.1
 * reads NO as boolean false, which turns Norway's country code into
 * false. Leading zeros stay text, so 08 is not an octal accident;
 * 0.25 is a real, and so is 1.10, a version's text without a definition.
 * ================================================================== */

static cf_bool cf_looks_real(const char* s, size_t len) {
    size_t i             = 0;
    int    digits_before = 0;
    int    digits_after  = 0;
    int    seen_dot      = 0;
    int    seen_exp      = 0;

    if (len == 0u) {
        return CF_FALSE;
    }
    if ((s[0] == '+') || (s[0] == '-')) {
        i = 1;
    }
    while ((i < len) && cf_is_digit((unsigned char)s[i])) {
        ++i;
        ++digits_before;
    }

    if ((i < len) && (s[i] == '.')) {
        seen_dot = 1;
        ++i;
        while ((i < len) && cf_is_digit((unsigned char)s[i])) {
            ++i;
            ++digits_after;
        }
    }
    if ((digits_before == 0) && (digits_after == 0)) {
        return CF_FALSE;
    }
    if ((i < len) && ((s[i] == 'e') || (s[i] == 'E'))) {
        int expd = 0;
        seen_exp = 1;
        ++i;
        if ((i < len) && ((s[i] == '+') || (s[i] == '-'))) {
            ++i;
        }
        while ((i < len) && cf_is_digit((unsigned char)s[i])) {
            ++i;
            ++expd;
        }
        if (expd == 0) {
            return CF_FALSE;
        }
    }
    if (i != len) {
        return CF_FALSE;
    }
    return (seen_dot || seen_exp) ? CF_TRUE : CF_FALSE;
}

/* A zero before anything but a point or an exponent: 08 and 0x1F, and not
   0.25 or 0e1, which are reals written the only way there is. */
static cf_bool cf_has_leading_zero(const char* s, size_t len) {
    size_t i = 0;

    if (len == 0u) {
        return CF_FALSE;
    }
    if ((s[0] == '+') || (s[0] == '-')) {
        i = 1;
    }
    if ((len - i) < 2u) {
        return CF_FALSE;
    }
    if (s[i] != '0') {
        return CF_FALSE;
    }
    switch (s[i + 1u]) {
    case '.':
    case 'e':
    case 'E':
        return CF_FALSE;
    default:
        return CF_TRUE;
    }
}

cf_scalar_kind cf_infer_scalar(const char* s, size_t len) {
    cf_i64 iv;

    if ((s == NULL) || (len == 0u)) {
        return CF_SCALAR_TEXT;
    }
    if ((len == 4u) && (memcmp(s, "true", 4) == 0)) {
        return CF_SCALAR_BOOL;
    }
    if ((len == 5u) && (memcmp(s, "false", 5) == 0)) {
        return CF_SCALAR_BOOL;
    }
    if (cf_has_leading_zero(s, len) != CF_FALSE) {
        return CF_SCALAR_TEXT;
    }
    if (cf_text_to_i64(s, len, &iv, NULL) != CF_FALSE) {
        return CF_SCALAR_INT;
    }
    if (cf_looks_real(s, len) != CF_FALSE) {
        return CF_SCALAR_REAL;
    }
    return CF_SCALAR_TEXT;
}

/* ================================================================== *
 * Units: durations and sizes (D-113, D-222)
 *
 * Everything below is integer arithmetic, so a fraction ("1.5h") is read
 * exactly, with CF_WITH_REAL off as with it on, and the same on every
 * platform. A term is a decimal number, kept as its digits and the count
 * of those after the point, times its factor in the table's finest unit,
 * in a number of 192 bits: 38 digits and a factor of 2^50 are below that,
 * so no step of the sum overflows unnoticed. What does not fit a cf_i64
 * at the end is refused.
 * ================================================================== */

#define UBIG_LIMBS 6
#define UNIT_DIGITS 38

typedef struct ubig {
    cf_u32 w[UBIG_LIMBS]; /* least significant limb first */
} ubig;

static void ubig_zero(ubig* a) {
    int i;

    for (i = 0; i < UBIG_LIMBS; ++i) {
        a->w[i] = 0;
    }
}

/* a = a * m + add, CF_FALSE when the result does not fit. */
static cf_bool ubig_muladd(ubig* a, cf_u32 m, cf_u32 add) {
    cf_u64 carry = add;
    int    i;

    for (i = 0; i < UBIG_LIMBS; ++i) {
        cf_u64 t = ((cf_u64)a->w[i] * m) + carry;

        a->w[i] = (cf_u32)(t & 0xFFFFFFFFu);
        carry   = t >> 32;
    }
    return (carry == 0u) ? CF_TRUE : CF_FALSE;
}

static cf_bool ubig_add(ubig* a, const ubig* b) {
    cf_u64 carry = 0;
    int    i;

    for (i = 0; i < UBIG_LIMBS; ++i) {
        cf_u64 t = (cf_u64)a->w[i] + b->w[i] + carry;

        a->w[i] = (cf_u32)(t & 0xFFFFFFFFu);
        carry   = t >> 32;
    }
    return (carry == 0u) ? CF_TRUE : CF_FALSE;
}

/* a = a * m. */
static cf_bool ubig_mul64(ubig* a, cf_u64 m) {
    ubig high = *a;
    int  i;

    if (!ubig_muladd(&high, (cf_u32)(m >> 32), 0) || (high.w[UBIG_LIMBS - 1] != 0u)) {
        return CF_FALSE;
    }
    for (i = UBIG_LIMBS - 1; i > 0; --i) {
        high.w[i] = high.w[i - 1];
    }
    high.w[0] = 0;
    return (ubig_muladd(a, (cf_u32)(m & 0xFFFFFFFFu), 0) && ubig_add(a, &high))
               ? CF_TRUE
               : CF_FALSE;
}

/* a = a / d, and the remainder. */
static cf_u32 ubig_divmod(ubig* a, cf_u32 d) {
    cf_u64 rem = 0;
    int    i;

    for (i = UBIG_LIMBS - 1; i >= 0; --i) {
        cf_u64 t = (rem << 32) | a->w[i];

        a->w[i] = (cf_u32)(t / d);
        rem     = t % d;
    }
    return (cf_u32)rem;
}

static cf_bool ubig_to_i64(const ubig* a, cf_i64* out) {
    cf_u64 v;
    int    i;

    for (i = 2; i < UBIG_LIMBS; ++i) {
        if (a->w[i] != 0u) {
            return CF_FALSE;
        }
    }
    v = ((cf_u64)a->w[1] << 32) | a->w[0];
    if (v > (cf_u64)CF_I64_MAX) {
        return CF_FALSE;
    }
    *out = (cf_i64)v;
    return CF_TRUE;
}

/* The reasons a unit gives: static, so a caller may keep the pointer. */
static const char unit_why_overflow[]    = "overflows";
static const char unit_why_needs_unit[]  = "needs a unit";
static const char unit_why_ambiguous[]   = "is ambiguous: use days";
static const char unit_why_whole_ms[]    = "is not a whole number of ms";
static const char unit_why_whole_s[]     = "is not a whole number of s";
static const char unit_why_whole_us[]    = "is not a whole number of us";
static const char unit_why_whole_b[]     = "is not a whole number of B";
static const char unit_why_whole_plain[] = "is not a whole number";

#define UNIT_OK 0
#define UNIT_NOT_WHOLE 1
#define UNIT_OVERFLOW 2

typedef struct unit_num {
    ubig    n;     /* the digits, as an integer, leading zeros dropped */
    int     sig;   /* how many of them */
    int     scale; /* those after the point, trailing zeros dropped */
    cf_bool wide;  /* more digits than a ubig is asked to hold */
} unit_num;

static cf_bool unit_digit(const char* s, size_t n, size_t i) {
    return ((i < n) && cf_is_digit((unsigned char)s[i])) ? CF_TRUE : CF_FALSE;
}

static void unit_push(unit_num* x, char c) {
    cf_u32 digit = (cf_u32)(c - '0');

    if (x->wide || ((x->sig == 0) && (digit == 0u))) {
        return;
    }
    if (x->sig >= UNIT_DIGITS) {
        x->wide = CF_TRUE;
        return;
    }
    (void)ubig_muladd(&x->n, 10, digit);
    ++x->sig;
}

/* digits [ "." digits ], at *i; CF_FALSE when there is not one. */
static cf_bool unit_number(const char* s, size_t n, size_t* i, unit_num* x) {
    size_t a = *i;
    size_t b = a;
    size_t f0;
    size_t f1;
    size_t k;

    while (unit_digit(s, n, b) != CF_FALSE) {
        ++b;
    }
    if (b == a) {
        return CF_FALSE;
    }
    f0 = b;
    f1 = b;
    if ((b < n) && (s[b] == '.')) {
        f0 = b + 1u;
        f1 = f0;
        while (unit_digit(s, n, f1) != CF_FALSE) {
            ++f1;
        }
        if (f1 == f0) {
            return CF_FALSE;
        }
        *i = f1;
        /* The zeros that end a fraction carry nothing. */
        while ((f1 > f0) && (s[f1 - 1u] == '0')) {
            --f1;
        }
    } else {
        *i = b;
    }
    ubig_zero(&x->n);
    x->sig   = 0;
    x->wide  = CF_FALSE;
    x->scale = ((f1 - f0) > (size_t)UNIT_DIGITS) ? (UNIT_DIGITS + 1) : (int)(f1 - f0);
    for (k = a; k < b; ++k) {
        unit_push(x, s[k]);
    }
    for (k = f0; k < f1; ++k) {
        unit_push(x, s[k]);
    }
    return CF_TRUE;
}

/* acc += x * factor, where `factor` is the number's unit in the table's
   finest unit; what the product makes of the fraction must be whole. */
static int unit_add(ubig* acc, const unit_num* x, cf_u64 factor) {
    ubig t = x->n;
    int  k;

    if (x->wide != CF_FALSE) {
        return (x->scale == 0) ? UNIT_OVERFLOW : UNIT_NOT_WHOLE;
    }
    if (x->scale > UNIT_DIGITS) {
        return UNIT_NOT_WHOLE;
    }
    if (!ubig_mul64(&t, factor)) {
        return UNIT_OVERFLOW;
    }
    for (k = 0; k < x->scale; ++k) {
        if (ubig_divmod(&t, 10) != 0u) {
            return UNIT_NOT_WHOLE;
        }
    }
    return ubig_add(acc, &t) ? UNIT_OK : UNIT_OVERFLOW;
}

/* The sum, in base units. */
static int unit_finish(ubig* acc, cf_u64 per_base, cf_i64* out) {
    if (ubig_divmod(acc, (cf_u32)per_base) != 0u) {
        return UNIT_NOT_WHOLE;
    }
    return ubig_to_i64(acc, out) ? UNIT_OK : UNIT_OVERFLOW;
}

static cf_bool unit_refuse(const char** reason, const char* why) {
    if (reason != NULL) {
        *reason = why;
    }
    return CF_FALSE;
}

static cf_bool unit_failed(int st, const char* not_whole, const char** reason) {
    if (st == UNIT_OVERFLOW) {
        return unit_refuse(reason, unit_why_overflow);
    }
    return unit_refuse(reason, (not_whole != NULL) ? not_whole : unit_why_whole_plain);
}

/* [+-] digits, and nothing else. */
static cf_bool unit_is_bare(const char* s, size_t n) {
    size_t i = 0;

    if ((n > 0u) && ((s[0] == '-') || (s[0] == '+'))) {
        i = 1;
    }
    if (i == n) {
        return CF_FALSE;
    }
    while ((i < n) && cf_is_digit((unsigned char)s[i])) {
        ++i;
    }
    return (i == n) ? CF_TRUE : CF_FALSE;
}

static const cf_unit_term* unit_find(const cf_unit_table* t, const char* name,
                                     size_t len) {
    size_t i;

    for (i = 0; i < t->count; ++i) {
        if ((t->terms[i].name != NULL) && (strlen(t->terms[i].name) == len) &&
            (memcmp(t->terms[i].name, name, len) == 0)) {
            return &t->terms[i];
        }
    }
    return NULL;
}

/* The members of 2.2's table, the first promised shape (D-252): a later
   member is read only where the caller's `size` reaches it. */
#define UNIT_TABLE_SIZE_2_2 (offsetof(cf_unit_table, refused) + sizeof(const char*))

cf_bool cf_unit_table_read(const cf_unit_table* t, const char* s, size_t n, cf_i64* out,
                           const char** reason) {
    ubig   acc;
    size_t i     = 0;
    cf_u64 prev  = 0;
    int    terms = 0;
    int    st;

    if (reason != NULL) {
        *reason = NULL;
    }
    if ((t == NULL) || (t->size < UNIT_TABLE_SIZE_2_2) || (t->terms == NULL) ||
        (s == NULL) || (out == NULL) || (n == 0u) || (t->per_base < 1) ||
        ((cf_u64)t->per_base > (cf_u64)0xFFFFFFFFu)) {
        return CF_FALSE;
    }
    if (unit_is_bare(s, n) != CF_FALSE) {
        if (!t->allow_bare) {
            return unit_refuse(reason, unit_why_needs_unit);
        }
        return cf_text_to_i64(s, n, out, NULL) ? CF_TRUE
                                               : unit_refuse(reason, unit_why_overflow);
    }
    ubig_zero(&acc);
    while (i < n) {
        unit_num            x;
        const cf_unit_term* term;
        size_t              from;
        cf_u64              f;

        if (!unit_number(s, n, &i, &x)) {
            return CF_FALSE;
        }
        from = i;
        while ((i < n) && !cf_is_digit((unsigned char)s[i]) && (s[i] != '.')) {
            ++i;
        }
        term = (i > from) ? unit_find(t, s + from, i - from) : NULL;
        if ((term == NULL) || (term->factor < 0)) {
            return CF_FALSE;
        }
        if (term->factor == 0) {
            return unit_refuse(reason, t->refused);
        }
        f = (cf_u64)term->factor;
        if ((terms > 0) && (!t->sum || (f >= prev))) {
            return CF_FALSE;
        }
        st = unit_add(&acc, &x, f);
        if (st != UNIT_OK) {
            return unit_failed(st, t->not_whole, reason);
        }
        prev = f;
        ++terms;
    }
    st = unit_finish(&acc, (cf_u64)t->per_base, out);
    return (st == UNIT_OK) ? CF_TRUE : unit_failed(st, t->not_whole, reason);
}

/* ------------------------------------------------------------------ *
 * The options, and the front door
 * ------------------------------------------------------------------ */

void cf_unit_options_init(cf_unit_options* o) {
    if (o == NULL) {
        return;
    }
    o->size       = sizeof *o;
    o->base       = CF_UNIT_BASE_DEFAULT;
    o->allow_bare = CF_TRUE;
    o->calendar   = CF_FALSE;
    o->bare_si    = CF_FALSE;
}

cf_bool cf_unit_parse(const cf_unit* u, const char* s, size_t n, cf_i64* out,
                      const char** reason) {
    if (reason != NULL) {
        *reason = NULL;
    }
    if ((u == NULL) || (u->parse == NULL) || (s == NULL) || (out == NULL)) {
        return CF_FALSE;
    }
    return u->parse(u, s, n, out, reason);
}

size_t cf_unit_format(const cf_unit* u, cf_i64 v, char* buf, size_t cap) {
    if ((buf != NULL) && (cap > 0u)) {
        buf[0] = '\0';
    }
    if ((u == NULL) || (u->format == NULL)) {
        return 0;
    }
    return u->format(u, v, buf, cap);
}

/* A formatter writes into a local buffer and hands it over whole, so that a
   buffer too small gets nothing rather than the front of a number. */
#define UNIT_TEXT 64

static size_t unit_put_num(char* tmp, size_t at, cf_u64 v) {
    char   digits[24];
    size_t k = 0;

    if (v == 0u) {
        digits[k++] = '0';
    }
    while (v != 0u) {
        const cf_u64 d = v % 10u;

        digits[k++] = (char)('0' + (int)d);
        v /= 10u;
    }
    while (k > 0u) {
        tmp[at++] = digits[--k];
    }
    return at;
}

static size_t unit_put_str(char* tmp, size_t at, const char* s) {
    while (*s != '\0') {
        tmp[at++] = *s++;
    }
    return at;
}

static size_t unit_hand_over(const char* tmp, size_t len, char* buf, size_t cap) {
    if ((buf == NULL) || (cap == 0u) || ((len + 1u) > cap)) {
        return 0;
    }
    (void)memcpy(buf, tmp, len);
    buf[len] = '\0';
    return len;
}

/* A negative number is the bare number: a suffixed form has no sign. */
static size_t unit_put_negative(char* tmp, cf_i64 v) {
    tmp[0] = '-';
    /* -(v + 1) is representable for every negative v; the magnitude is one more. */
    return unit_put_num(tmp, 1, (cf_u64)(-(v + 1)) + 1u);
}

/* ------------------------------------------------------------------ *
 * Durations
 * ------------------------------------------------------------------ */

#define NS_S ((cf_u64)1000000000)
#define NS_M ((cf_u64)60 * NS_S)
#define NS_H ((cf_u64)3600 * NS_S)
#define NS_D ((cf_u64)86400 * NS_S)
#define NS_W ((cf_u64)7 * NS_D)
#define NS_MONTH ((cf_u64)30 * NS_D)
#define NS_YEAR ((cf_u64)365 * NS_D)

/* Go's time.ParseDuration spellings, C++ chrono's names, and d and w as
   Rust's humantime has them; both mu signs (U+00B5 and U+03BC), in UTF-8. */
#define DURATION_ROWS                                                                  \
    {"ns", 1}, {"us", 1000},                                                           \
        {"\xC2\xB5"                                                                    \
         "s",                                                                          \
         1000},                                                                        \
        {"\xCE\xBC"                                                                    \
         "s",                                                                          \
         1000},                                                                        \
        {"ms", 1000000}, {"s", (cf_i64)NS_S}, {"m", (cf_i64)NS_M},                     \
        {"min", (cf_i64)NS_M}, {"h", (cf_i64)NS_H}, {"d", (cf_i64)NS_D}, {             \
        "w", (cf_i64)NS_W                                                              \
    }

static const cf_unit_term duration_terms[] = {
    DURATION_ROWS, {"mo", (cf_i64)NS_MONTH}, {"y", (cf_i64)NS_YEAR}};
static const cf_unit_term duration_ambiguous[] = {DURATION_ROWS, {"mo", 0}, {"y", 0}};

/* The finest unit of a duration is the nanosecond. */
static cf_bool duration_base(int base, cf_i64* per_base, const char** whole) {
    switch (base) {
    case CF_UNIT_BASE_DEFAULT:
        *per_base = 1000000;
        *whole    = unit_why_whole_ms;
        return CF_TRUE;
    case CF_UNIT_BASE_S:
        *per_base = 1000000000;
        *whole    = unit_why_whole_s;
        return CF_TRUE;
    case CF_UNIT_BASE_US:
        *per_base = 1000;
        *whole    = unit_why_whole_us;
        return CF_TRUE;
    default:
        return CF_FALSE;
    }
}

/* ISO 8601: the designator after a number, in the date part (Y, M, W, D) or
   the time part (H, M, S). `idx` is its place in the order they come in. */
static cf_bool iso_designator(cf_bool in_time, char c, int* idx, cf_u64* factor,
                              cf_bool* calendar) {
    *calendar = CF_FALSE;
    if (!in_time) {
        switch (c) {
        case 'Y':
            *idx      = 0;
            *factor   = NS_YEAR;
            *calendar = CF_TRUE;
            return CF_TRUE;
        case 'M':
            *idx      = 1;
            *factor   = NS_MONTH;
            *calendar = CF_TRUE;
            return CF_TRUE;
        case 'W':
            *idx    = 2;
            *factor = NS_W;
            return CF_TRUE;
        case 'D':
            *idx    = 3;
            *factor = NS_D;
            return CF_TRUE;
        default:
            return CF_FALSE;
        }
    }
    switch (c) {
    case 'H':
        *idx    = 4;
        *factor = NS_H;
        return CF_TRUE;
    case 'M':
        *idx    = 5;
        *factor = NS_M;
        return CF_TRUE;
    case 'S':
        *idx    = 6;
        *factor = NS_S;
        return CF_TRUE;
    default:
        return CF_FALSE;
    }
}

/* P, then years, months, weeks and days in that order, then T and hours,
   minutes and seconds in that order, each at most once; a number may have
   a fraction. */
static cf_bool duration_iso(const cf_unit_options* o, cf_i64 per_base,
                            const char* whole, const char* s, size_t n, cf_i64* out,
                            const char** reason) {
    ubig    acc;
    size_t  i       = 1;
    int     last    = -1;
    int     parts   = 0;
    cf_bool in_time = CF_FALSE;
    int     st;

    if (n < 2u) {
        return CF_FALSE;
    }
    ubig_zero(&acc);
    while (i < n) {
        unit_num x;
        int      idx = 0;
        cf_u64   f   = 0;
        cf_bool  calendar;

        if (s[i] == 'T') {
            if (in_time || ((i + 1u) >= n)) {
                return CF_FALSE;
            }
            in_time = CF_TRUE;
            ++i;
            if (last < 3) {
                last = 3;
            }
            continue;
        }
        if (!unit_number(s, n, &i, &x) || (i >= n) ||
            !iso_designator(in_time, s[i], &idx, &f, &calendar) || (idx <= last)) {
            return CF_FALSE;
        }
        ++i;
        if (calendar && !o->calendar) {
            return unit_refuse(reason, unit_why_ambiguous);
        }
        st = unit_add(&acc, &x, f);
        if (st != UNIT_OK) {
            return unit_failed(st, whole, reason);
        }
        last = idx;
        ++parts;
    }
    if (parts == 0) {
        return CF_FALSE;
    }
    st = unit_finish(&acc, (cf_u64)per_base, out);
    return (st == UNIT_OK) ? CF_TRUE : unit_failed(st, whole, reason);
}

static cf_bool duration_parse(const cf_unit* u, const char* s, size_t n, cf_i64* out,
                              const char** reason) {
    cf_unit_table t;
    const char*   whole = unit_why_whole_ms;
    cf_i64        per_base;

    if (reason != NULL) {
        *reason = NULL;
    }
    if ((u == NULL) || (s == NULL) || (out == NULL) || (n == 0u) ||
        !duration_base(u->options.base, &per_base, &whole)) {
        return CF_FALSE;
    }
    if (s[0] == 'P') {
        return duration_iso(&u->options, per_base, whole, s, n, out, reason);
    }
    t.size       = sizeof t;
    t.terms      = u->options.calendar ? duration_terms : duration_ambiguous;
    t.count      = sizeof duration_terms / sizeof duration_terms[0];
    t.per_base   = per_base;
    t.sum        = CF_TRUE;
    t.allow_bare = u->options.allow_bare;
    t.not_whole  = whole;
    t.refused    = unit_why_ambiguous;
    return cf_unit_table_read(&t, s, n, out, reason);
}

/* The parts of a duration, largest first: how many base units make one, in
   each base, and 0 for a part finer than the base. */
static const struct {
    const char* name;
    cf_i64      per[3]; /* CF_UNIT_BASE_DEFAULT (ms), CF_UNIT_BASE_S, CF_UNIT_BASE_US */
} duration_parts[] = {{"d", {86400000, 86400, (cf_i64)86400 * 1000000}},
                      {"h", {3600000, 3600, (cf_i64)3600 * 1000000}},
                      {"m", {60000, 60, (cf_i64)60 * 1000000}},
                      {"s", {1000, 1, 1000000}},
                      {"ms", {1, 0, 1000}},
                      {"us", {0, 0, 1}}};

static const char* const duration_base_names[3] = {"ms", "s", "us"};

static size_t duration_format(const cf_unit* u, cf_i64 v, char* buf, size_t cap) {
    char   tmp[UNIT_TEXT];
    size_t at = 0;
    size_t k;
    cf_u64 left;
    int    base;

    if ((u == NULL) || (u->options.base < CF_UNIT_BASE_DEFAULT) ||
        (u->options.base > CF_UNIT_BASE_US)) {
        return 0;
    }
    base = u->options.base;
    if (v < 0) {
        at = unit_put_negative(tmp, v);
        return unit_hand_over(tmp, at, buf, cap);
    }
    if (v == 0) {
        at = unit_put_num(tmp, 0, 0);
        at = unit_put_str(tmp, at, duration_base_names[base]);
        return unit_hand_over(tmp, at, buf, cap);
    }
    left = (cf_u64)v;
    for (k = 0; k < (sizeof duration_parts / sizeof duration_parts[0]); ++k) {
        cf_u64 per = (cf_u64)duration_parts[k].per[base];

        if ((per == 0u) || (left < per)) {
            continue;
        }
        at = unit_put_num(tmp, at, left / per);
        at = unit_put_str(tmp, at, duration_parts[k].name);
        left %= per;
    }
    return unit_hand_over(tmp, at, buf, cap);
}

/* ------------------------------------------------------------------ *
 * Sizes
 * ------------------------------------------------------------------ */

#define SZ_KB ((cf_i64)1000)
#define SZ_MB ((cf_i64)1000000)
#define SZ_GB ((cf_i64)1000000000)
#define SZ_TB (SZ_MB * SZ_MB)
#define SZ_PB (SZ_TB * SZ_KB)
#define SZ_KIB ((cf_i64)1024)
#define SZ_MIB (SZ_KIB * SZ_KIB)
#define SZ_GIB (SZ_MIB * SZ_KIB)
#define SZ_TIB (SZ_MIB * SZ_MIB)
#define SZ_PIB (SZ_TIB * SZ_KIB)

/* IEC 80000-13 (1024^n) and SI (1000^n); kB is the SI spelling and KB is
   read as it too. */
#define SIZE_ROWS                                                                      \
    {"B", 1}, {"kB", SZ_KB}, {"KB", SZ_KB}, {"MB", SZ_MB}, {"GB", SZ_GB},              \
        {"TB", SZ_TB}, {"PB", SZ_PB}, {"KiB", SZ_KIB}, {"MiB", SZ_MIB},                \
        {"GiB", SZ_GIB}, {"TiB", SZ_TIB}, {                                            \
        "PiB", SZ_PIB                                                                  \
    }

/* The bare K, M, G and T of Kubernetes and the JVM: IEC unless told. */
static const cf_unit_term size_terms_iec[] = {
    SIZE_ROWS, {"K", SZ_KIB}, {"M", SZ_MIB}, {"G", SZ_GIB}, {"T", SZ_TIB}};
static const cf_unit_term size_terms_si[] = {
    SIZE_ROWS, {"K", SZ_KB}, {"M", SZ_MB}, {"G", SZ_GB}, {"T", SZ_TB}};

static cf_bool size_parse(const cf_unit* u, const char* s, size_t n, cf_i64* out,
                          const char** reason) {
    cf_unit_table t;

    if (reason != NULL) {
        *reason = NULL;
    }
    if ((u == NULL) || (s == NULL) || (out == NULL) || (n == 0u)) {
        return CF_FALSE;
    }
    t.size       = sizeof t;
    t.terms      = u->options.bare_si ? size_terms_si : size_terms_iec;
    t.count      = sizeof size_terms_iec / sizeof size_terms_iec[0];
    t.per_base   = 1;
    t.sum        = CF_FALSE;
    t.allow_bare = u->options.allow_bare;
    t.not_whole  = unit_why_whole_b;
    t.refused    = NULL;
    return cf_unit_table_read(&t, s, n, out, reason);
}

/* The largest suffix that divides the size exactly, IEC or SI. */
static const struct {
    const char* name;
    cf_i64      factor;
} size_parts[] = {{"PiB", SZ_PIB}, {"PB", SZ_PB}, {"TiB", SZ_TIB}, {"TB", SZ_TB},
                  {"GiB", SZ_GIB}, {"GB", SZ_GB}, {"MiB", SZ_MIB}, {"MB", SZ_MB},
                  {"KiB", SZ_KIB}, {"kB", SZ_KB}};

static size_t size_format(const cf_unit* u, cf_i64 v, char* buf, size_t cap) {
    char   tmp[UNIT_TEXT];
    size_t at;
    size_t k;

    (void)u;
    if (v < 0) {
        at = unit_put_negative(tmp, v);
        return unit_hand_over(tmp, at, buf, cap);
    }
    for (k = 0; (v > 0) && (k < (sizeof size_parts / sizeof size_parts[0])); ++k) {
        if ((v % size_parts[k].factor) == 0) {
            at = unit_put_num(tmp, 0, (cf_u64)(v / size_parts[k].factor));
            at = unit_put_str(tmp, at, size_parts[k].name);
            return unit_hand_over(tmp, at, buf, cap);
        }
    }
    at = unit_put_num(tmp, 0, (cf_u64)v);
    at = unit_put_str(tmp, at, "B");
    return unit_hand_over(tmp, at, buf, cap);
}

/* ------------------------------------------------------------------ *
 * The built-in units
 * ------------------------------------------------------------------ */

static const cf_unit unit_duration = {
    sizeof(cf_unit),
    "duration",
    duration_parse,
    duration_format,
    {sizeof(cf_unit_options), CF_UNIT_BASE_DEFAULT, CF_TRUE, CF_FALSE, CF_FALSE}};

static const cf_unit unit_size = {
    sizeof(cf_unit),
    "size",
    size_parse,
    size_format,
    {sizeof(cf_unit_options), CF_UNIT_BASE_DEFAULT, CF_TRUE, CF_FALSE, CF_FALSE}};

const cf_unit* cf_unit_duration_get(void) {
    return &unit_duration;
}

const cf_unit* cf_unit_size_get(void) {
    return &unit_size;
}
