/*
 * test_numeric.c - numeric conversion conformance.
 *
 * Run with a locale name as argv[1]. The suite must produce identical
 * results under "C", a comma-decimal locale such as de_DE.UTF-8, and a
 * Turkish locale. The Turkish case is the standard test for the
 * tolower hazard; the comma-decimal case is the standard test for the
 * decimal-separator hazard.
 */

#include "configforge/cf_numeric.h"

#include <float.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <locale.h>
#include <math.h>
/* C99; every C library with one of these has it, whatever -std says. */
#if defined(__GLIBC__) || defined(__APPLE__) || defined(_WIN32)
#include <fenv.h>
#define HAS_ROUNDING_MODES 1
#else
#define HAS_ROUNDING_MODES 0
#endif

#include "cf_test.h"

/* ---------------------------------------------------------------- */

static void test_i64(void) {
    char   buf[CF_I64_DIGITS];
    cf_i64 v;

    cf_i64_to_text(0, buf, sizeof buf);
    check_text(buf, "0", "i64 zero");
    cf_i64_to_text(-1, buf, sizeof buf);
    check_text(buf, "-1", "i64 minus one");
    cf_i64_to_text(CF_I64_MAX, buf, sizeof buf);
    check_text(buf, "9223372036854775807", "i64 max");
    cf_i64_to_text(CF_I64_MIN, buf, sizeof buf);
    check_text(buf, "-9223372036854775808", "i64 min");
    {
        /* Room for a word behind the digits: another way than the one above. */
        static const struct {
            cf_i64      v;
            const char* text;
        } all[] = {{0, "0"},
                   {9, "9"},
                   {-9, "-9"},
                   {10, "10"},
                   {-10, "-10"},
                   {99999999, "99999999"},
                   {-100000000, "-100000000"},
                   {CF_I64_MAX, "9223372036854775807"},
                   {CF_I64_MIN, "-9223372036854775808"}};
        char   wide[64];
        size_t k;

        for (k = 0; k < (sizeof all / sizeof all[0]); ++k) {
            check(cf_i64_to_text(all[k].v, wide, sizeof wide) == strlen(all[k].text),
                  "how long an integer's text is");
            check_text(wide, all[k].text, "an integer with room behind it");
        }
    }

    check(cf_text_to_i64("9223372036854775807", 19, &v, NULL) && v == CF_I64_MAX,
          "parse i64 max");
    check(cf_text_to_i64("-9223372036854775808", 20, &v, NULL) && v == CF_I64_MIN,
          "parse i64 min");
    check(!cf_text_to_i64("9223372036854775808", 19, &v, NULL), "reject max+1");
    check(!cf_text_to_i64("-9223372036854775809", 20, &v, NULL), "reject min-1");
    check(!cf_text_to_i64("", 0, &v, NULL), "reject empty");
    check(!cf_text_to_i64("12a", 3, &v, NULL), "reject trailing");
    check(!cf_text_to_i64(" 12", 3, &v, NULL), "reject leading space");
    check(!cf_text_to_i64("-", 1, &v, NULL), "reject lone sign");
    check(cf_text_to_i64("+42", 3, &v, NULL) && v == 42, "accept plus");
}

static void test_u64(void) {
    char   buf[CF_I64_DIGITS];
    cf_u64 v;

    cf_u64_to_text(CF_U64_MAX, buf, sizeof buf);
    check_text(buf, "18446744073709551615", "u64 max");
    check(cf_text_to_u64("18446744073709551615", 20, &v, NULL) && v == CF_U64_MAX,
          "parse u64 max");
    check(!cf_text_to_u64("18446744073709551616", 20, &v, NULL), "reject u64 max+1");
    {
        size_t end = 99;

        v = 7;
        check(!cf_text_to_u64("12a", 3, &v, NULL) && v == 7, "all of it is digits");
        check(cf_text_to_u64("12]", 3, &v, &end) && v == 12 && end == 2,
              "or as many as there are");
        end = 99;
        check(
            !cf_text_to_u64("-1", 2, &v, &end) && !cf_text_to_u64("+1", 2, &v, &end) &&
                !cf_text_to_u64(" 1", 2, &v, &end) &&
                !cf_text_to_u64("", 0, &v, &end) && !cf_text_to_u64(NULL, 1, &v, &end),
            "no sign, no space, not nothing");
        check(v == 12 && end == 99, "and a refusal writes nothing");
    }
}

static void test_small_buffer(void) {
    char buf[3];
    check(cf_i64_to_text(12345, buf, sizeof buf) == 0, "too-small returns 0");
    check(buf[0] == '\0', "too-small terminates");
}

#if CF_WITH_REAL

static void fmt_is(double v, const char* want, const char* what) {
    char buf[CF_F64_DIGITS];
    cf_f64_to_text(v, buf, sizeof buf);
    check_text(buf, want, what);
}

static void test_f64_format(void) {
    fmt_is(0.0, "0.0", "zero");
    fmt_is(1.0, "1.0", "one");
    fmt_is(-1.0, "-1.0", "minus one");
    fmt_is(0.5, "0.5", "half");
    fmt_is(1.5, "1.5", "one and a half");
    fmt_is(100.0, "100.0", "hundred");

    /* The whole reason the conversion is ours: 0.1 is not 0.1, and a
       17-digit formatter would print 0.10000000000000001. Shortest
       round-trip prints what the author wrote. */
    fmt_is(0.1, "0.1", "one tenth");
    fmt_is(0.2, "0.2", "two tenths");
    fmt_is(0.3, "0.3", "three tenths");
    fmt_is(1.0 / 3.0, "0.3333333333333333", "one third");

    fmt_is(1e-5, "1.0e-05", "small exponential");
    fmt_is(1e20, "1.0e+20", "large exponential");
    fmt_is(1e15, "1000000000000000.0", "last fixed value");
    fmt_is(1e16, "1.0e+16", "first exponential value");
    fmt_is(1234.5678, "1234.5678", "mixed");
    fmt_is(-0.0625, "-0.0625", "negative fraction");
    /* Fifteen, sixteen and seventeen digits, made eight at a time: with a zero ahead of
       them, with zeros behind, and with the last eight all zeros. */
    fmt_is(8.56372293677427e+18, "8.56372293677427e+18", "fifteen digits");
    fmt_is(7.52316384526264e-37, "7.52316384526264e-37", "fifteen, and small");
    fmt_is(1.7976931348623157e308, "1.7976931348623157e+308", "seventeen digits");
    fmt_is(4.5e-200, "4.5e-200", "two digits, and fifteen zeros");
    fmt_is(9e99, "9.0e+99", "one digit alone");
    /* 56546073803800380 is halfway to the double below, and reads back as
       this one, whose last bit is even: 17 digits are one too many. */
    fmt_is(56546073803800384.0, "5.654607380380038e+16", "shortest at an edge");
    fmt_is(60057455496201584.0, "6.005745549620158e+16", "and at another");

    /* A zero keeps its sign (#337). */
    fmt_is(-0.0, "-0.0", "minus zero");
    /* Halfway between two shortest texts, the even digit, as Python's
       repr and other shortest printers write it (#337). */
    fmt_is(ldexp(1.0, -25), "2.9802322387695312e-08", "a tie at a power of two");
    fmt_is(1125899906842624.25, "1125899906842624.2", "a tie, down to even");
    fmt_is(1125899906842624.75, "1125899906842624.8", "a tie, up to even");
    {
        char buf[CF_F64_DIGITS];

        check(cf_f64_to_text(-0.0, buf, 4) == 0 && buf[0] == '\0',
              "minus zero needs five bytes");
        check(cf_f64_to_text(-0.0, buf, 5) == 4, "and has them");
    }
}

static void test_f64_parse(void) {
    double          d;
    volatile double tenth      = 0.1;
    volatile double thousandth = 0.001;
    /* This product rounds down with a 64-bit intermediate and up with
       a single binary64 rounding. The reference has an exact significand. */
    const double      once       = ldexp(6848000846785127.0, 73);
    const double      quotient   = ldexp(4768933587769379.0, -39);
    static const char sample[]   = "6467753934704206e22";
    static const char division[] = "8674639662366425e-12";

    check(cf_text_to_f64("0.1", 3, &d, NULL) && d == tenth, "parse 0.1");
    check(cf_text_to_f64("1.0", 3, &d, NULL) && d == 1.0, "parse 1.0");
    check(cf_text_to_f64("-2.5", 4, &d, NULL) && d == -2.5, "parse -2.5");
    check(cf_text_to_f64("1e3", 3, &d, NULL) && d == 1000.0, "parse 1e3");
    check(cf_text_to_f64("1E-3", 4, &d, NULL) && d == thousandth, "parse 1E-3");
    check(cf_text_to_f64(sample, sizeof sample - 1u, &d, NULL) && d == once,
          "round large decimal once");
    check(cf_text_to_f64(division, sizeof division - 1u, &d, NULL) && d == quotient,
          "round decimal quotient once");
    check(cf_text_to_f64(".5", 2, &d, NULL) && d == 0.5, "parse .5");
    check(cf_text_to_f64("5.", 2, &d, NULL) && d == 5.0, "parse 5.");
    check(!cf_text_to_f64("", 0, &d, NULL), "reject empty");
    check(!cf_text_to_f64("abc", 3, &d, NULL), "reject text");
    check(!cf_text_to_f64("1.2.3", 5, &d, NULL), "reject two points");

    /* A comma must never be accepted as a decimal separator, whatever
       the active locale says. */
    check(!cf_text_to_f64("1,5", 3, &d, NULL), "reject comma separator");
}

/* Exact binary64 results (P-7): the twelve
   real tokens of the benchmark's numbers-edge document (bench/bench.c,
   edge_tok), then mantissas of 17 digits at exponents from -330 to 307
   and values a half unit from a neighbour, so that a change to how the
   exact path builds its powers of ten cannot change a result unseen. The
   words are Python's float() of the same text, the high 32 bits first.
   As in the numeric implementation, binary64 and cf_u64 use the same
   byte order on supported targets. */
static void test_f64_exact_bits(void) {
    static const struct {
        const char*   text;
        unsigned long hi, lo;
    } cases[] = {
        {"1.2345678901234567", 0x3FF3C0CAUL, 0x428C59FBUL},
        {"3.1415926535897931", 0x400921FBUL, 0x54442D18UL},
        {"2.7182818284590451", 0x4005BF0AUL, 0x8B145769UL},
        {"1.7976931348623157e308", 0x7FEFFFFFUL, 0xFFFFFFFFUL},
        {"-1.7976931348623157e308", 0xFFEFFFFFUL, 0xFFFFFFFFUL},
        {"2.2250738585072014e-308", 0x00100000UL, 0x00000000UL},
        {"4.9406564584124654e-324", 0x00000000UL, 0x00000001UL},
        {"1e-320", 0x00000000UL, 0x000007E8UL},
        {"5e-324", 0x00000000UL, 0x00000001UL},
        {"1e22", 0x4480F0CFUL, 0x064DD592UL},
        {"1.0e-5", 0x3EE4F8B5UL, 0x88E368F1UL},
        {"0.1", 0x3FB99999UL, 0x9999999AUL},
        {"66900062392749367e-330", 0x00000003UL, 0x27170AAFUL},
        {"16958807592969296e-310", 0x02F15467UL, 0x44DB1063UL},
        {"23565570606665771e-300", 0x050C08AFUL, 0x1556F6A6UL},
        {"93988602439977464e-200", 0x19EFF30BUL, 0x0BB505F6UL},
        {"40941268702351093e-123", 0x29D809BFUL, 0x7EC64A5EUL},
        {"22386299295650008e-45", 0x39FC60C4UL, 0xFBEECA06UL},
        {"70264960030369626e-23", 0x3EA793B6UL, 0xCFC33130UL},
        {"44683192655088527e23", 0x482A432DUL, 0xF99362B7UL},
        {"89414276405131225e45", 0x4CCBD242UL, 0x0DDD0831UL},
        {"18518721562561062e123", 0x5CD8E19CUL, 0x93B6E8A1UL},
        {"91490466757711023e200", 0x6CFA8A35UL, 0x8C28A08CUL},
        {"94018706989938357e290", 0x7FAAC704UL, 0xC61AEF04UL},
        {"18915260960214441e280", 0x7D7282ABUL, 0xC2DE944FUL},
        {"94385411081503951e291", 0x7FE0CD18UL, 0xE0E53E52UL},
        {"2.4703282292062328e-324", 0x00000000UL, 0x00000001UL},
        {"7.4109846876186982e-324", 0x00000000UL, 0x00000002UL},
        {"1.0000000000000002e308", 0x7FE1CCF3UL, 0x85EBC8A1UL},
        {"9.9999999999999981e-303", 0x013B6E3DUL, 0x22865633UL},
        {"123456789012345678901234567890e-350", 0x00000000UL, 0x000000FAUL},
    };
    size_t i;

    if (sizeof(double) != sizeof(cf_u64)) {
        check(0, "binary64 bit comparison requires matching widths");
        return;
    }
    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        double d    = 0.0;
        cf_u64 bits = 0, want;

        want = ((cf_u64)cases[i].hi << 32) | (cf_u64)cases[i].lo;
        check(cf_text_to_f64(cases[i].text, strlen(cases[i].text), &d, NULL),
              cases[i].text);
        (void)memcpy(&bits, &d, sizeof bits);
        if (bits != want) {
            printf("  %s: got %08lx%08lx\n", cases[i].text, (unsigned long)(bits >> 32),
                   (unsigned long)(bits & 0xFFFFFFFFUL));
        }
        check(bits == want, cases[i].text);
    }
}

/* The rounding carry has to travel past the last digit, not just be
   handled at the first. The original code only fixed index zero, which
   is correct for a one-digit result and silently wrong for "1:" - found
   by clang-tidy noticing the dead store that was the symptom. */
static void test_f64_carry(void) {
    static const double vals[] = {
        0.9999999999999999, 1.9999999999999998, 9.999999999999998, 0.19999999999999998,
        99.99999999999999,  2.0000000000000004, 4.9999999999999996};
    char   buf[CF_F64_DIGITS];
    size_t i;

    for (i = 0; i < sizeof vals / sizeof vals[0]; ++i) {
        double back = 0.0;
        size_t n    = cf_f64_to_text(vals[i], buf, sizeof buf);
        ++g_run;
        if (n == 0 || strchr(buf, ':') != NULL) {
            ++g_fail;
            printf("FAIL: carry leaked a digit past nine: \"%s\"\n", buf);
            continue;
        }
        ++g_run;
        if (!cf_text_to_f64(buf, n, &back, NULL) || back != vals[i]) {
            ++g_fail;
            printf("FAIL: carry broke a round trip: \"%s\"\n", buf);
        }
    }
    /* 0.99..9 rounding up becomes one digit and a larger exponent
       rather than a string of zeros. */
    fmt_is(4.9999999999999996, "5.0", "rounds up to a single digit");
}

static void check_f64_roundtrip(double value, size_t element) {
    char   buf[CF_F64_DIGITS];
    double back = 0.0;
    size_t n    = cf_f64_to_text(value, buf, sizeof buf);

    ++g_run;
    if (n == 0) {
        ++g_fail;
        printf("FAIL: format failed for element %u\n", (unsigned)element);
    } else if (!cf_text_to_f64(buf, n, &back, NULL) ||
               memcmp(&back, &value, sizeof back) != 0) {
        ++g_fail;
        printf("FAIL: round-trip element %u text=\"%s\"\n", (unsigned)element, buf);
    }
}

/* The digits of a text, without its sign, point and exponent and the zeros at its ends.
 */
static size_t text_digits(const char* t, char* d) {
    size_t n = 0;

    for (; (*t != '\0') && (*t != 'e'); ++t) {
        if ((*t >= '0') && (*t <= '9') && ((n != 0u) || (*t != '0'))) {
            d[n++] = *t;
        }
    }
    while ((n != 0u) && (d[n - 1u] == '0')) {
        --n;
    }
    d[n] = '\0';
    return n;
}

/* Whether v's text reads back as v, and neither it cut one digit shorter nor that with
   its last digit one more does: the two that are nearest of all that are as short. */
static int is_shortest(double v) {
    char   t[CF_F64_DIGITS];
    char   d[CF_F64_DIGITS];
    double back = 0.0;
    cf_u64 m    = 0;
    size_t n;
    size_t i;
    int    e;
    int    up;

    if ((cf_f64_to_text(v, t, sizeof t) == 0u) ||
        !cf_text_to_f64(t, strlen(t), &back, NULL) ||
        (cf_f64_bits(back) != cf_f64_bits(v))) {
        return 0;
    }
    n = text_digits(t, d);
    for (i = 0; (i + 1u) < n; ++i) {
        m = (m * 10u) + (cf_u64)(d[i] - '0');
    }
    if (m == 0u) {
        return (n == 1u); /* there is no shorter one */
    }
    /* The power of ten of a text of n - 1 digits near v is one of these. */
    for (e = -345; e <= 310; ++e) {
        for (up = 0; up < 2; ++up) {
            if (cf_f64_from_decimal(m + (cf_u64)up, e, &back) &&
                (cf_f64_bits(back) == cf_f64_bits(v))) {
                return 0;
            }
        }
    }
    return 1;
}

/* The text is the shortest at every exponent, for the first and the last fractions,
   some between them, and the powers of two, whose gaps are two (D-25). */
static void test_f64_shortest(void) {
    cf_u64   seed = ((cf_u64)0x9E3779B9u << 32) | 0x7F4A7C15u;
    unsigned e;
    unsigned k;
    int      bad = 0;

    for (e = 0; e < 2047u; e += 3u) {
        for (k = 0; k < 6u; ++k) {
            const cf_u64 all = ((cf_u64)1 << 52) - 1u;
            cf_u64       f;

            seed ^= seed << 13;
            seed ^= seed >> 7;
            seed ^= seed << 17;
            f = (k < 2u) ? (cf_u64)k : ((k == 2u) ? all : (seed & all));
            if ((e != 0u) || (f != 0u)) {
                bad += !is_shortest(cf_f64_from_bits(((cf_u64)e << 52) | f));
            }
        }
    }
    check(bad == 0, "the shortest text at every exponent");
}

static void test_f64_roundtrip(void) {
    static const double vals[] = {
        0.1, 0.2, 0.3, 1.0 / 3.0, 2.0 / 3.0, 1.0, 2.0, 3.0, 10.0, 1e10, 1e-10, 1e100,
        1e-100, 3.141592653589793, 2.718281828459045, 1234.5678, 0.0001,
        123456789.123456, 1e300, 1e-300, 1.7976931348623157e308,
        /* The smallest two subnormals, followed by
           values around the chain-fuzzer cases. */
        4.9406564584124654e-324, 9.8813129168249309e-324, 2.781347213671473e-309,
        2.78134721367146e-309, 2.0191894549312623e-308, 2.019189454931258e-308,
        2.1758355328459157e-308,
        /* Neighbours across the normal boundary. */
        2.2250738585072004e-308, 2.2250738585072009e-308, DBL_MIN,
        2.2250738585072019e-308};
    /* Bit patterns for the short decimal spellings in the fuzzer report.
       The first is the binary64 payload from the saved CBOR input. */
    static const cf_u64 cbor[] = {((cf_u64)0x000e8500u << 32) | 0x0e00003du,
                                  ((cf_u64)0x000fa55cu << 32) | 0x380f000fu,
                                  ((cf_u64)0x00020000u << 32) | 0x3b00003bu};
    size_t              i;

    for (i = 0; i < sizeof vals / sizeof vals[0]; ++i) {
        check_f64_roundtrip(vals[i], i);
    }
    for (i = 0; i < sizeof cbor / sizeof cbor[0]; ++i) {
        double value;
        memcpy(&value, &cbor[i], sizeof value);
        check_f64_roundtrip(value, sizeof vals / sizeof vals[0] + i);
    }
}

/* m x 5^n in decimal, n far past any integer: a halfway point's digits. */
static size_t digits_of(char* out, int m, int n) {
    size_t len = 1, i;

    out[0] = (char)m; /* lowest digit first */
    while (n-- > 0) {
        int carry = 0;
        for (i = 0; i < len; ++i) {
            carry += out[i] * 5;
            out[i] = (char)(carry % 10);
            carry /= 10;
        }
        if (carry != 0) {
            out[len++] = (char)carry;
        }
    }
    for (i = 0; i < len / 2; ++i) {
        char c           = out[i];
        out[i]           = out[len - 1 - i];
        out[len - 1 - i] = c;
    }
    for (i = 0; i < len; ++i) {
        out[i] = (char)(out[i] + '0');
    }
    return len;
}

/* Text of 750 digits that ends on a halfway point, just under it and just
   over it: 2^-1074 times a half and one and a half. */
static void test_f64_halfway(void) {
    static char d[900];
    int         m;

    for (m = 1; m <= 3; m += 2) {
        size_t n    = digits_of(d, m, 1075);
        double r    = -1.0;
        double unit = ldexp(1.0, -1074);

        memcpy(d + n, "e-1075", 6);
        check(cf_text_to_f64(d, n + 6, &r, NULL) && r == (m == 1 ? 0.0 : 2.0 * unit),
              "on a halfway point the even double is taken");
        /* 5^1075 ends in 5, so one less only changes the last digit. */
        --d[n - 1];
        check(cf_text_to_f64(d, n + 6, &r, NULL) && r == (m == 1 ? 0.0 : unit),
              "under it, by the last of 750 digits, the lower one");
        ++d[n - 1];
        memcpy(d + n, ".0000001e-1075", 14);
        check(cf_text_to_f64(d, n + 14, &r, NULL) && r == (m == 1 ? unit : 2.0 * unit),
              "over it the higher one");
    }
    /* A million zeros and an exponent as long undo each other (#323). */
    {
        size_t n    = 1000000u;
        char*  text = (char*)malloc(n + 16u);
        double r    = 0.0;

        if (text == NULL) {
            return;
        }
        memset(text, '0', n);
        text[1] = '.';
        memcpy(text + n, "1e999999", 8); /* n - 2 zeros after the point */
        check(cf_text_to_f64(text, n + 8, &r, NULL) && r == 1.0,
              "0.00..01e999999 is one");
        memcpy(text + n, "1e9999990", 9);
        check(!cf_text_to_f64(text, n + 9, &r, NULL),
              "and ten times the exponent is not");
        free(text);
    }
}

/* With `end`, the value is that of the text up to it and nothing after. */
static void test_f64_prefix(void) {
    char   text[1200];
    double v = 0.0;
    double want;
    size_t end = 0;
    size_t n;

    strcpy(text, "12345678901234567890..5");
    check(cf_text_to_f64(text, strlen(text), &v, &end) && end == 21,
          "a number ends before a second point");
    /* As a double: the x87 compares a constant in its own precision. */
    want = 12345678901234567890.0;
    check(memcmp(&v, &want, sizeof v) == 0, "and what follows is no digit of it");

    /* 2^53 + 1, halfway between two doubles: one more digit rounds it up. */
    strcpy(text, "9007199254740993.");
    n = strlen(text);
    memset(text + n, '0', 1000);
    strcpy(text + n + 1000, ".1");
    check(cf_text_to_f64(text, strlen(text), &v, &end) && end == n + 1000,
          "a long number ends there, too");
    check(v == 9007199254740992.0, "and a tie stays a tie");
}

#if HAS_ROUNDING_MODES
/* A program's rounding mode changes neither the text nor the value. */
static void test_f64_rounding_modes(void) {
    static const int         modes[] = {FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO};
    static const char* const texts[] = {"0.2",    "0.19999999999999998",
                                        "0.1",    "0.30000000000000004",
                                        "123.45", "1.1e22",
                                        "3.3e-5", "1000000.0000000001"};
    size_t                   m;
    size_t                   i;

    for (m = 0; m < sizeof modes / sizeof modes[0]; ++m) {
        for (i = 0; i < sizeof texts / sizeof texts[0]; ++i) {
            char   near_to[CF_F64_DIGITS];
            char   other[CF_F64_DIGITS];
            double want = 0.0;
            double got  = 0.0;
            int    read;

            check(cf_text_to_f64(texts[i], strlen(texts[i]), &want, NULL), texts[i]);
            cf_f64_to_text(want, near_to, sizeof near_to);
            if (fesetround(modes[m]) != 0) {
                break; /* a machine without this mode */
            }
            read = cf_text_to_f64(texts[i], strlen(texts[i]), &got, NULL);
            cf_f64_to_text(want, other, sizeof other);
            (void)fesetround(FE_TONEAREST);
            check(read && memcmp(&want, &got, sizeof want) == 0,
                  "read the same in every rounding mode");
            check_text(other, near_to, "written the same in every rounding mode");
        }
    }
}
#endif

static void test_f64_rejects_nonfinite(void) {
    char   buf[CF_F64_DIGITS];
    double inf, nan;
    /* volatile so that no optimiser sees the division coming: MSVC's
       Release build calls a constant one "potential divide by 0"
       (C4723), which /WX makes an error. */
    volatile double zero = 0.0;
    double          one  = 1.0;

    /* Built without relying on INFINITY or NAN, which are C99. */
    inf = one / zero;
    nan = zero / zero;

    check(cf_f64_to_text(inf, buf, sizeof buf) == 0, "reject infinity");
    check(cf_f64_to_text(nan, buf, sizeof buf) == 0, "reject nan");
}

#endif /* CF_WITH_REAL */

static void test_inference(void) {
    check(cf_infer_scalar("true", 4) == CF_SCALAR_BOOL, "true is bool");
    check(cf_infer_scalar("false", 5) == CF_SCALAR_BOOL, "false is bool");

    /* The Norway problem: YAML 1.1 reads NO as boolean false. */
    check(cf_infer_scalar("NO", 2) == CF_SCALAR_TEXT, "NO stays text");
    check(cf_infer_scalar("no", 2) == CF_SCALAR_TEXT, "no stays text");
    check(cf_infer_scalar("yes", 3) == CF_SCALAR_TEXT, "yes stays text");
    check(cf_infer_scalar("on", 2) == CF_SCALAR_TEXT, "on stays text");
    check(cf_infer_scalar("off", 3) == CF_SCALAR_TEXT, "off stays text");
    check(cf_infer_scalar("True", 4) == CF_SCALAR_TEXT, "True stays text");

    check(cf_infer_scalar("8080", 4) == CF_SCALAR_INT, "8080 is int");
    check(cf_infer_scalar("-1", 2) == CF_SCALAR_INT, "-1 is int");
    check(cf_infer_scalar("0", 1) == CF_SCALAR_INT, "0 is int");

    /* Leading zeros stay text: 08 is not an octal accident. */
    check(cf_infer_scalar("08", 2) == CF_SCALAR_TEXT, "08 stays text");
    check(cf_infer_scalar("007", 3) == CF_SCALAR_TEXT, "007 stays text");

    /* Version strings must not become numbers. */
    check(cf_infer_scalar("1.10", 4) == CF_SCALAR_REAL, "1.10 is real");
    check(cf_infer_scalar("1.2.3", 5) == CF_SCALAR_TEXT, "1.2.3 stays text");

    check(cf_infer_scalar("1e5", 3) == CF_SCALAR_REAL, "1e5 is real");
    check(cf_infer_scalar("1e", 2) == CF_SCALAR_TEXT, "1e stays text");
    check(cf_infer_scalar("", 0) == CF_SCALAR_TEXT, "empty is text");
    check(cf_infer_scalar("hello", 5) == CF_SCALAR_TEXT, "hello is text");
}

/* ---------------------------------------------------------------- *
 * Durations and sizes (D-113, D-222)
 * ---------------------------------------------------------------- */

/* A text that must read as `want`; the text is what a failure shows. */
static void unit_ok(const cf_unit* u, const char* s, cf_i64 want) {
    cf_i64      v   = -12345;
    const char* why = NULL;
    cf_bool     ok  = cf_unit_parse(u, s, strlen(s), &v, &why);

    check(ok && v == want, s);
}

/* A text that must be refused, with `reason` when one is given. */
static void unit_bad(const cf_unit* u, const char* s, const char* reason) {
    cf_i64      v   = 7;
    const char* why = "unset";
    cf_bool     ok  = cf_unit_parse(u, s, strlen(s), &v, &why);

    check(!ok, s);
    if (reason != NULL) {
        check_text(why, reason, s);
    }
}

static void test_duration(void) {
    const cf_unit* d = cf_unit_duration_get();
    cf_unit        cal;
    cf_unit        bare;
    cf_unit        secs;
    cf_unit        micros;
    cf_i64         v = 0;
    char           buf[64];

    check(d != NULL && d->parse != NULL && d->format != NULL, "the duration unit");
    if (d == NULL) {
        return;
    }
    check_text(d->name, "duration", "the duration unit's name");
    check(d->options.allow_bare && !d->options.calendar && !d->options.bare_si &&
              d->options.base == CF_UNIT_BASE_DEFAULT,
          "the duration unit's own defaults");

    unit_ok(d, "30", 30);
    unit_ok(d, "-1", -1);
    unit_ok(d, "+30", 30);
    unit_ok(d, "30s", 30000);
    unit_ok(d, "1h30m", 5400000);
    unit_ok(d, "2d12h", 216000000);
    unit_ok(d, "250ms", 250);
    unit_ok(d, "1m", 60000);
    unit_ok(d, "1min", 60000);
    unit_ok(d, "1s500ms", 1500);
    unit_ok(d, "1.5h", 5400000);
    unit_ok(d, "PT1H30M", 5400000);
    unit_ok(d, "P1DT2H", 93600000);
    unit_ok(d, "PT1.5S", 1500);
    unit_ok(d, "P1W", 604800000);
    unit_ok(d, "1w", 604800000);
    unit_ok(d, "1d", 86400000);
    unit_ok(d, "0s", 0);
    unit_ok(d, "2000us", 2);
    unit_bad(d, "1500us", "is not a whole number of ms");
    unit_ok(d, "2000000ns", 2);
    unit_ok(d, "3000\xC2\xB5s", 3);
    unit_ok(d, "3000\xCE\xBCs", 3);

    unit_bad(d, "", NULL);
    unit_bad(d, "+1s", NULL);
    unit_bad(d, "1 h", NULL);
    unit_bad(d, "1H", NULL);
    unit_bad(d, "30m1h", NULL);
    unit_bad(d, "1h1h", NULL);
    unit_bad(d, "1m1min", NULL);
    unit_bad(d, "10x", NULL);
    unit_bad(d, "s", NULL);
    unit_bad(d, "1h30", NULL);
    unit_bad(d, "1.5", NULL);
    unit_bad(d, "P", NULL);
    unit_bad(d, "PT", NULL);
    unit_bad(d, "P1DT", NULL);
    unit_bad(d, "PT1M1H", NULL);
    unit_bad(d, "pt1h", NULL);
    unit_bad(d, "9223372036854775807s", "overflows");
    unit_bad(d, "9223372036854775808", "overflows");
    unit_bad(d, "-5s", NULL);
    unit_bad(d, "1.0005s", "is not a whole number of ms");
    unit_bad(d, "1y", "is ambiguous: use days");
    unit_bad(d, "P1M", "is ambiguous: use days");
    unit_bad(d, "P1Y", "is ambiguous: use days");
    unit_bad(d, "1mo", "is ambiguous: use days");

    /* A month is 30 days and a year 365 when the unit is told so. */
    cal                  = *d;
    cal.options.calendar = CF_TRUE;
    unit_ok(&cal, "1y", (cf_i64)31536000 * 1000);
    unit_ok(&cal, "1mo", (cf_i64)2592000 * 1000);
    unit_ok(&cal, "P1M", (cf_i64)2592000 * 1000);
    unit_ok(&cal, "P1Y2M", (cf_i64)31536000 * 1000 + (cf_i64)2 * 2592000 * 1000);
    unit_ok(&cal, "1y1mo1w",
            (cf_i64)31536000 * 1000 + (cf_i64)2592000 * 1000 + 604800000);

    /* A bare number is refused when the unit is told to. */
    bare                    = *d;
    bare.options.allow_bare = CF_FALSE;
    unit_bad(&bare, "30", NULL);
    unit_ok(&bare, "30s", 30000);

    /* The base: seconds or microseconds instead of milliseconds. */
    secs              = *d;
    secs.options.base = CF_UNIT_BASE_S;
    unit_ok(&secs, "1h30m", 5400);
    unit_ok(&secs, "30", 30);
    unit_bad(&secs, "1500ms", "is not a whole number of s");
    micros              = *d;
    micros.options.base = CF_UNIT_BASE_US;
    unit_ok(&micros, "1s", 1000000);
    unit_ok(&micros, "250ms", 250000);
    unit_ok(&micros, "5us", 5);
    unit_bad(&micros, "1500ns", "is not a whole number of us");

    check(cf_unit_format(d, 5400000, buf, sizeof buf) == 5, "1h30m is five bytes");
    check_text(buf, "1h30m", "5400000 ms written");
    check(cf_unit_format(d, 0, buf, sizeof buf) == 3, "zero ms is three bytes");
    check_text(buf, "0ms", "zero is written with its unit");
    cf_unit_format(d, 216000000, buf, sizeof buf);
    check_text(buf, "2d12h", "216000000 ms written");
    cf_unit_format(d, 1500, buf, sizeof buf);
    check_text(buf, "1s500ms", "1500 ms written");
    cf_unit_format(d, -7, buf, sizeof buf);
    check_text(buf, "-7", "a negative duration is the bare number");
    cf_unit_format(d, CF_I64_MIN, buf, sizeof buf);
    check_text(buf, "-9223372036854775808", "the smallest duration is the bare number");
    cf_unit_format(&secs, 5400, buf, sizeof buf);
    check_text(buf, "1h30m", "5400 s written");
    cf_unit_format(&micros, 1500, buf, sizeof buf);
    check_text(buf, "1ms500us", "1500 us written");
    check(cf_unit_format(d, 5400000, buf, 5) == 0 && buf[0] == '\0',
          "too small a buffer writes nothing");
    check(cf_unit_format(d, 5400000, NULL, 0) == 0, "no buffer, no text");
    cf_unit_format(d, 93784123, buf, sizeof buf);
    check(cf_unit_parse(d, buf, strlen(buf), &v, NULL) && v == 93784123,
          "what is written reads back");
    cf_unit_format(d, CF_I64_MAX, buf, sizeof buf);
    check(cf_unit_parse(d, buf, strlen(buf), &v, NULL) && v == CF_I64_MAX,
          "the largest duration reads back");
}

static void test_size(void) {
    const cf_unit* z = cf_unit_size_get();
    cf_unit        si;
    cf_unit        bare;
    cf_i64         v = 0;
    char           buf[64];

    check(z != NULL && z->parse != NULL && z->format != NULL, "the size unit");
    if (z == NULL) {
        return;
    }
    check_text(z->name, "size", "the size unit's name");

    unit_ok(z, "512", 512);
    unit_ok(z, "512B", 512);
    unit_ok(z, "1kB", 1000);
    unit_ok(z, "1KB", 1000);
    unit_ok(z, "1KiB", 1024);
    unit_ok(z, "512MiB", 536870912);
    unit_ok(z, "2GB", 2000000000);
    unit_ok(z, "8TiB", (cf_i64)8 << 40);
    unit_ok(z, "1PiB", (cf_i64)1 << 50);
    unit_ok(z, "1PB", (cf_i64)1000000 * 1000000000);
    unit_ok(z, "0B", 0);
    unit_ok(z, "1.5KiB", 1536);
    unit_ok(z, "0.5MB", 500000);
    unit_ok(z, "1K", 1024);
    unit_ok(z, "1M", 1048576);
    unit_ok(z, "1G", 1073741824);
    unit_ok(z, "1T", (cf_i64)1 << 40);
    unit_ok(z, "-1", -1);

    unit_bad(z, "", NULL);
    unit_bad(z, "1 KB", NULL);
    unit_bad(z, "1kb", NULL);
    unit_bad(z, "1KiB2B", NULL);
    unit_bad(z, "9223372036854775807KiB", "overflows");
    unit_bad(z, "-1KB", NULL);
    unit_bad(z, "+1KB", NULL);
    unit_bad(z, "KiB", NULL);
    unit_bad(z, "1.5B", "is not a whole number of B");
    unit_bad(z, "1.0001KB", "is not a whole number of B");

    /* A bare K is SI when the unit is told so, and bare numbers can go. */
    si                 = *z;
    si.options.bare_si = CF_TRUE;
    unit_ok(&si, "1K", 1000);
    unit_ok(&si, "2M", 2000000);
    unit_ok(&si, "1KiB", 1024);
    bare                    = *z;
    bare.options.allow_bare = CF_FALSE;
    unit_bad(&bare, "512", NULL);
    unit_ok(&bare, "512B", 512);

    cf_unit_format(z, 536870912, buf, sizeof buf);
    check_text(buf, "512MiB", "536870912 B written");
    cf_unit_format(z, 2000000000, buf, sizeof buf);
    check_text(buf, "2GB", "2000000000 B written");
    cf_unit_format(z, 1536, buf, sizeof buf);
    check_text(buf, "1536B", "1536 B has no exact larger suffix");
    cf_unit_format(z, 1024, buf, sizeof buf);
    check_text(buf, "1KiB", "1024 B written");
    cf_unit_format(z, 0, buf, sizeof buf);
    check_text(buf, "0B", "zero bytes written");
    cf_unit_format(z, CF_I64_MIN, buf, sizeof buf);
    check_text(buf, "-9223372036854775808", "the smallest size is the bare number");
    cf_unit_format(z, 7, buf, sizeof buf);
    check_text(buf, "7B", "seven bytes written");
    cf_unit_format(z, CF_I64_MAX, buf, sizeof buf);
    check(cf_unit_parse(z, buf, strlen(buf), &v, NULL) && v == CF_I64_MAX,
          "the largest size reads back");
}

/* A unit of a program's own: a table of two abbreviations. */
static cf_bool tick_parse(const cf_unit* u, const char* s, size_t n, cf_i64* out,
                          const char** reason) {
    static const cf_unit_term terms[] = {{"tk", 1}, {"ktk", 1000}};
    cf_unit_table             t;

    t.size       = sizeof t;
    t.terms      = terms;
    t.count      = 2;
    t.per_base   = 1;
    t.sum        = CF_TRUE;
    t.allow_bare = u->options.allow_bare;
    t.not_whole  = "is not a whole number of ticks";
    t.refused    = NULL;
    return cf_unit_table_read(&t, s, n, out, reason);
}

static size_t tick_format(const cf_unit* u, cf_i64 v, char* buf, size_t cap) {
    (void)u;
    (void)v;
    (void)buf;
    (void)cap;
    return 7;
}

static void test_own_unit(void) {
    cf_unit tick;

    memset(&tick, 0, sizeof tick);
    cf_unit_options_init(&tick.options);
    tick.size   = sizeof tick;
    tick.name   = "tick";
    tick.parse  = tick_parse;
    tick.format = tick_format;

    unit_ok(&tick, "5", 5);
    unit_ok(&tick, "5tk", 5);
    unit_ok(&tick, "2ktk", 2000);
    unit_ok(&tick, "2ktk5tk", 2005);
    unit_bad(&tick, "5tk2ktk", NULL);
    unit_bad(&tick, "5s", NULL);
    unit_bad(&tick, "0.5tk", "is not a whole number of ticks");
    unit_ok(&tick, "0.5ktk", 500);
    check(cf_unit_format(&tick, 5, NULL, 0) == 7, "its own formatter is called");
}

static void test_unit_misc(void) {
    cf_unit_options o;
    cf_i64          v = 0;

    memset(&o, 0xAB, sizeof o);
    cf_unit_options_init(&o);
    check(o.size == sizeof o && o.base == CF_UNIT_BASE_DEFAULT && o.allow_bare &&
              !o.calendar && !o.bare_si,
          "unit options start as the defaults");
    cf_unit_options_init(NULL);

    /* A table carries its size, as every other struct the library reads
       through a pointer (D-252): a member is read only where `size`
       reaches, and a size that does not reach the 2.2 members is refused. */
    {
        static const cf_unit_term terms[] = {{"tk", 1}};
        cf_unit_table             t;

        memset(&t, 0, sizeof t);
        t.size       = sizeof t;
        t.terms      = terms;
        t.count      = 1;
        t.per_base   = 1;
        t.allow_bare = CF_TRUE;
        check(cf_unit_table_read(&t, "3tk", 3, &v, NULL) && v == 3,
              "a table that gives its size reads");
        t.size = 0;
        check(!cf_unit_table_read(&t, "3tk", 3, &v, NULL),
              "a table whose size reaches none of its members is refused");
        t.size = sizeof t - 1u;
        check(!cf_unit_table_read(&t, "3tk", 3, &v, NULL),
              "a table cut short of its last member is refused");
    }

    check(!cf_unit_parse(NULL, "1s", 2, &v, NULL), "no unit, no parse");
    check(!cf_unit_parse(cf_unit_duration_get(), NULL, 0, &v, NULL), "no text");
    check(!cf_unit_parse(cf_unit_duration_get(), "1s", 2, NULL, NULL), "no result");
    check(cf_unit_parse(cf_unit_duration_get(), "1s", 2, &v, NULL) && v == 1000,
          "a refusal reason is optional");
    check(cf_unit_format(NULL, 1, NULL, 0) == 0, "no unit, no text");
}

#if CF_WITH_REAL
static cf_u64 g_seed = (cf_u64)88172645u;

static cf_u64 random64(void) {
    g_seed ^= g_seed << 13;
    g_seed ^= g_seed >> 7;
    g_seed ^= g_seed << 17;
    return g_seed;
}

/* digits x 10^exp10 in one step, against the C library's reading of the text. No
   decimal point is in it, so the locale has no say. */
static int one_step(cf_u64 digits, int exp10, int* open) {
    char   text[CF_I64_DIGITS + 16];
    char   num[CF_I64_DIGITS];
    double got  = -1.0;
    double read = -1.0;
    double want;

    cf_u64_to_text(digits, num, sizeof num);
    sprintf(text, "%se%d", num, exp10);
    want = strtod(text, NULL);
    if (!cf_f64_from_decimal(digits, exp10, &got)) {
        ++*open;
        got = want;
    }
    /* What the step leaves open is read as text, and comes out the same. */
    if (!cf_text_to_f64(text, strlen(text), &read, NULL)) {
        read = want; /* refused as past the range: test_f64_parse has those */
    }
    return ((memcmp(&got, &want, sizeof got) == 0) &&
            (memcmp(&read, &want, sizeof read) == 0))
               ? 0
               : 1;
}

static void test_f64_one_step(void) {
    /* Next to a half between two doubles, or at the edges of the range. */
    static const struct {
        unsigned long hi, lo; /* the digits: hi x 10^9 + lo */
        int           exp10;
    } hard[]          = {{9007199ul, 254740993ul, 0},
                         {9007199ul, 254740993ul, 22},
                         {9007199ul, 254740993ul, -22},
                         {179769313ul, 486231570ul, 291},
                         {179769313ul, 486231580ul, 291},
                         {22250738ul, 585072014ul, -324},
                         {22250738ul, 585072011ul, -324},
                         {0ul, 5ul, -324},
                         {0ul, 1ul, -320},
                         {0ul, 1ul, 308},
                         {0ul, 1ul, 23},
                         {0ul, 0ul, 300},
                         {892303ul, 137482413ul, -17},
                         {670390396ul, 497129854ul, -16},
                         {123456789ul, 12345678ul, 37},
                         {45035996ul, 273704975ul, -1},
                         {45035996ul, 273704995ul, -1},
                         {450359962ul, 737049750ul, -2}};
    const cf_u64 giga = (cf_u64)1000000000ul;
    int          bad  = 0;
    int          open = 0;
    double       past = 0.0;
    size_t       i;

    for (i = 0; i < sizeof hard / sizeof hard[0]; ++i) {
        bad += one_step((cf_u64)hard[i].hi * giga + (cf_u64)hard[i].lo, hard[i].exp10,
                        &open);
    }
    check(bad == 0, "the hard numbers in one step");
    check(!cf_f64_from_decimal(((cf_u64)17976931ul * giga) + 348623159ul, 292, &past),
          "past the largest is not a number of one step");

    bad = open = 0;
    for (i = 0; i < 60000u; ++i) {
        const cf_u64 r = random64();
        cf_u64       d = random64() >> (unsigned)(r % 64u);
        const int    e = (int)((r >> 8) % 600u) - 330;

        d %= giga * giga * (cf_u64)10; /* 19 digits */
        bad += one_step(d, e, &open);
    }
    check(bad == 0, "60000 numbers in one step");
    /* Under the least double, over the largest, and a few in between. */
    check(open < 9000, "and few are left to the text");
}
#endif

/* ---------------------------------------------------------------- */

#if CF_WITH_REAL
static size_t digits_in(const char* s) {
    size_t n     = 0;
    size_t zeros = 0;

    for (; *s != '\0' && *s != 'e'; ++s) {
        if (*s >= '0' && *s <= '9' && (n != 0 || *s != '0')) {
            ++n;
            zeros = (*s == '0') ? zeros + 1 : 0;
        }
    }
    return n - zeros;
}

/* The gap below a power of two is half the one above: its text reads back, and is no
   longer than the shortest that the C library's rounding gives. */
static void test_powers_of_two(void) {
    int      e;
    unsigned back = 0;
    unsigned more = 0;

    for (e = -1074; e < 1024; ++e) {
        const double v = ldexp(1.0, e);
        char         ours[64];
        char         theirs[64];
        double       d = 0.0;
        size_t       end;
        const size_t n = cf_f64_to_text(v, ours, sizeof ours);
        int          p = 0;

        back += (cf_text_to_f64(ours, n, &d, &end) && end == n && d == v) ? 0u : 1u;
        do {
            sprintf(theirs, "%.*e", p, v);
            ++p;
        } while (p < 17 && strtod(theirs, NULL) != v);
        more += (digits_in(ours) > (size_t)p) ? 1u : 0u;
    }
    check(back == 0u, "every power of two reads back");
    check(more == 0u, "and none has a digit too many");
}
#endif /* CF_WITH_REAL */

/* With room for a whole word a number is written by words, else digit by digit. */
static void test_whole_by_words(void) {
    cf_u64   p   = 1;
    unsigned bad = 0;
    int      i, j;

    for (i = 0; i < 20; ++i) {
        cf_u64 at[5];

        at[0] = p - 1;
        at[1] = p;
        at[2] = p + 1;
        at[3] = p * 9;
        at[4] = at[3] - 1;
        for (j = 0; j < 5; ++j) {
            char         wide[40];
            char         tight[40];
            const size_t n = cf_u64_to_text(at[j], wide, sizeof wide);

            bad += (n != 0 && cf_u64_to_text(at[j], tight, n + 1) == n &&
                    strcmp(wide, tight) == 0 && cf_u64_to_text(at[j], tight, n) == 0)
                       ? 0u
                       : 1u;
        }
        p *= 10;
    }
    check(bad == 0u, "the two ways of writing a whole number agree at every length");
}

int main(int argc, char** argv) {
    const char* want = (argc > 1) ? argv[1] : "C";
    const char* got  = setlocale(LC_ALL, want);

    printf("locale requested=%s active=%s\n", want, got ? got : "(unavailable)");
    if (got == NULL) {
        printf("NOTE: locale not present on this system; this run does not\n"
               "      exercise the decimal-separator or tolower hazards.\n");
    }

    test_i64();
    test_u64();
    test_small_buffer();
#if CF_WITH_REAL
    test_powers_of_two();
#endif
    test_whole_by_words();
    test_inference();
    test_duration();
    test_size();
    test_own_unit();
    test_unit_misc();
#if CF_WITH_REAL
    test_f64_format();
    test_f64_parse();
    test_f64_exact_bits();
    test_f64_carry();
    test_f64_one_step();
    test_f64_roundtrip();
    test_f64_shortest();
    test_f64_halfway();
    test_f64_rejects_nonfinite();
    test_f64_prefix();
#if HAS_ROUNDING_MODES
    test_f64_rounding_modes();
#endif
#endif

    return cf_test_done();
}
