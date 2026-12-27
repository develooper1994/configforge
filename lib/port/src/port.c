/*
 * port.c - ConfigForge portability layer implementation.
 *
 * C89. No <ctype.h>, no <locale.h>, no snprintf, no strtod.
 */

#include "configforge/cf_port.h"

#include <limits.h>
#include <stdarg.h>
#include <string.h>

/* ------------------------------------------------------------------ *
 * Atomic reference counting
 * ------------------------------------------------------------------ */

#if defined(CF_ATOMIC_WIN32)
#include <windows.h>
#endif
#if defined(CF_ATOMIC_C11)
#include <stdatomic.h>
#endif

void cf_ref_init(cf_refcount* rc, cf_i32 n) {
    rc->v = n;
}

cf_i32 cf_ref_inc(cf_refcount* rc) {
#if defined(CF_ATOMIC_GCC_ATOMIC)
    return __atomic_add_fetch(&rc->v, 1, __ATOMIC_ACQ_REL);
#elif defined(CF_ATOMIC_GCC_SYNC)
    return __sync_add_and_fetch(&rc->v, 1);
#elif defined(CF_ATOMIC_WIN32)
    return (cf_i32)InterlockedIncrement((LONG volatile*)&rc->v);
#elif defined(CF_ATOMIC_C11)
    return atomic_fetch_add_explicit((_Atomic cf_i32*)&rc->v, 1, memory_order_acq_rel) +
           1;
#else
    rc->v += 1;
    return rc->v;
#endif
}

cf_i32 cf_ref_dec(cf_refcount* rc) {
#if defined(CF_ATOMIC_GCC_ATOMIC)
    return __atomic_sub_fetch(&rc->v, 1, __ATOMIC_ACQ_REL);
#elif defined(CF_ATOMIC_GCC_SYNC)
    return __sync_sub_and_fetch(&rc->v, 1);
#elif defined(CF_ATOMIC_WIN32)
    return (cf_i32)InterlockedDecrement((LONG volatile*)&rc->v);
#elif defined(CF_ATOMIC_C11)
    return atomic_fetch_sub_explicit((_Atomic cf_i32*)&rc->v, 1, memory_order_acq_rel) -
           1;
#else
    rc->v -= 1;
    return rc->v;
#endif
}

/* A read the compiler cannot keep in a register or move: a loop that
   waits on it (cf_live's lock) must see another thread's write. */
cf_i32 cf_ref_get(const cf_refcount* rc) {
#if defined(CF_ATOMIC_GCC_ATOMIC)
    return __atomic_load_n(&rc->v, __ATOMIC_ACQUIRE);
#elif defined(CF_ATOMIC_GCC_SYNC)
    /* __sync has no load; a volatile read between two full barriers is
       one, without casting the const away. */
    cf_i32 v;
    __sync_synchronize();
    v = *(const volatile cf_i32*)&rc->v;
    __sync_synchronize();
    return v;
#elif defined(CF_ATOMIC_WIN32)
    return (cf_i32)InterlockedCompareExchange((LONG volatile*)&rc->v, 0, 0);
#elif defined(CF_ATOMIC_C11)
    return atomic_load_explicit((const _Atomic cf_i32*)&rc->v, memory_order_acquire);
#else
    return rc->v;
#endif
}

/* ------------------------------------------------------------------ *
 * Byte-wise comparison
 * ------------------------------------------------------------------ */

#if defined(__GNUC__) && defined(__BYTE_ORDER__) && defined(__OPTIMIZE__) &&           \
    !defined(__OPTIMIZE_SIZE__) && (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
#define CF_CMP_WORDS 1
#define CF_CMP_SHORT 64u
#else
#define CF_CMP_WORDS 0
#endif

int cf_cmp_bytes(const char* a, size_t alen, const char* b, size_t blen) {
    const size_t n = (alen < blen) ? alen : blen;
    int          c;

#if CF_CMP_WORDS
    /* Eight bytes as one number, the last ones with some seen before: a key ends
       before a call of memcmp has begun. */
    if ((n >= sizeof(cf_u64)) && (n <= CF_CMP_SHORT)) {
        const size_t last = n - sizeof(cf_u64);
        size_t       i    = 0;

        for (;;) {
            cf_u64 x;
            cf_u64 y;

            (void)memcpy(&x, &a[i], sizeof x);
            (void)memcpy(&y, &b[i], sizeof y);
            if (x != y) {
                return (__builtin_bswap64(x) < __builtin_bswap64(y)) ? -1 : 1;
            }
            if (i == last) {
                return (alen == blen) ? 0 : ((alen < blen) ? -1 : 1);
            }
            i = ((i + sizeof x) < last) ? (i + sizeof x) : last;
        }
    }
#endif
    c = (n != 0u) ? memcmp(a, b, n) : 0;

    if (c != 0) {
        return (c < 0) ? -1 : 1;
    }
    if (alen == blen) {
        return 0;
    }
    return (alen < blen) ? -1 : 1;
}

int cf_cmp_ascii_ci(const char* a, size_t alen, const char* b, size_t blen) {
    size_t n = (alen < blen) ? alen : blen;
    size_t i;

    for (i = 0; i < n; ++i) {
        int ca = cf_to_lower((unsigned char)a[i]);
        int cb = cf_to_lower((unsigned char)b[i]);
        if (ca != cb) {
            return (ca < cb) ? -1 : 1;
        }
    }
    if (alen == blen) {
        return 0;
    }
    return (alen < blen) ? -1 : 1;
}

/* ------------------------------------------------------------------ *
 * Integers
 * ------------------------------------------------------------------ */

/* How many digits v has: sums and no branches where it is of 32 bits, for a list of
   numbers of any lengths is what a processor cannot foresee. */
static size_t u64_digits(cf_u64 v) {
    size_t n    = 1u;
    cf_u64 left = v;
    cf_u32 low;

    while (left > (cf_u64)0xFFFFFFFFu) {
        left = left / (cf_u64)10000;
        n += 4u;
    }
    low = (cf_u32)left;
    n += (low >= 10u) ? 1u : 0u;
    n += (low >= 100u) ? 1u : 0u;
    n += (low >= 1000u) ? 1u : 0u;
    n += (low >= 10000u) ? 1u : 0u;
    if (low >= 100000u) {
        n += 1u;
        n += (low >= 1000000u) ? 1u : 0u;
        n += (low >= 10000000u) ? 1u : 0u;
        n += (low >= 100000000u) ? 1u : 0u;
        n += (low >= 1000000000u) ? 1u : 0u;
    }
    return n;
}

#if CF_WORD_LITTLE
/* Room for the twenty digits of 64 bits, and for a word written whole behind them. */
#define U64_TEXT_ROOM 24u
#define EIGHT_ZEROS (((cf_u64)0x30303030u << 32) | (cf_u64)0x30303030u)

/* The eight digits of v, which is below 10^8, one a byte and the first in the lowest:
   fours, then twos, then ones, each step on all parts of the word at once. */
CF_INLINE cf_u64 u64_eight(cf_u32 v) {
    cf_u64 all = (cf_u64)(v / 10000u) | ((cf_u64)(v % 10000u) << 32);
    cf_u64 up = ((all * (cf_u64)10486) >> 20) & (((cf_u64)0x7Fu << 32) | (cf_u64)0x7Fu);

    all = up | ((all - (up * (cf_u64)100)) << 16);
    up  = ((all * (cf_u64)103) >> 10) &
          (((cf_u64)0x000F000Fu << 32) | (cf_u64)0x000F000Fu);
    return up | ((all - (up * (cf_u64)10)) << 8);
}

/* v, which is below 10^8, without the zeros in front, and how many digits that is. */
CF_INLINE size_t u64_lead(char* to, cf_u32 v) {
    const cf_u64 word  = u64_eight(v);
    const int    zeros = __builtin_ctzll(word | ((cf_u64)1 << 56)) / 8;
    const cf_u64 text  = (word + EIGHT_ZEROS) >> (8 * zeros);

    (void)memcpy(to, &text, sizeof text);
    return 8u - (size_t)zeros;
}

CF_INLINE void u64_all_eight(char* to, cf_u32 v) {
    const cf_u64 text = u64_eight(v) + EIGHT_ZEROS;

    (void)memcpy(to, &text, sizeof text);
}

/* The digits of v into U64_TEXT_ROOM bytes: no step asks how many there are, which in a
   list of numbers of any lengths is what a processor cannot foresee. */
static size_t u64_words(cf_u64 v, char* to) {
    const cf_u64 part = (cf_u64)100000000u;
    size_t       n;

    if (v < (cf_u64)10) { /* the number met most, and lists hold nothing else */
        to[0] = (char)('0' + (int)v);
        n     = 1u;
    } else if (v < part) {
        n = u64_lead(to, (cf_u32)v);
    } else {
        const cf_u64 up = v / part;

        if (up < part) {
            n = u64_lead(to, (cf_u32)up);
        } else {
            n = u64_lead(to, (cf_u32)(up / part));
            u64_all_eight(&to[n], (cf_u32)(up % part));
            n += 8u;
        }
        u64_all_eight(&to[n], (cf_u32)(v % part));
        n += 8u;
    }
    to[n] = '\0';
    return n;
}
#endif

size_t cf_u64_to_text(cf_u64 v, char* buf, size_t cap) {
    cf_u32 low;
    size_t n;
    size_t at;

    if ((buf == NULL) || (cap == 0u)) {
        return 0;
    }
#if CF_WORD_LITTLE
    if (cap >= U64_TEXT_ROOM) {
        return u64_words(v, buf);
    }
#endif
    n = u64_digits(v);
    if (n >= cap) {
        buf[0] = '\0';
        return 0;
    }
    /* Two digits a division from the last on, and none wider than what is left
       needs. */
    at      = n;
    buf[at] = '\0';
    while (v > (cf_u64)0xFFFFFFFFu) {
        low       = (cf_u32)(v % (cf_u64)100);
        v         = v / (cf_u64)100;
        buf[--at] = (char)('0' + (int)(low % 10u));
        buf[--at] = (char)('0' + (int)(low / 10u));
    }
    low = (cf_u32)v;
    while (low >= 100u) {
        const cf_u32 pair = low % 100u;

        low       = low / 100u;
        buf[--at] = (char)('0' + (int)(pair % 10u));
        buf[--at] = (char)('0' + (int)(pair / 10u));
    }
    if (low >= 10u) {
        buf[--at] = (char)('0' + (int)(low % 10u));
        low       = low / 10u;
    }
    buf[at - 1u] = (char)('0' + (int)low);
    return n;
}

size_t cf_i64_to_text(cf_i64 v, char* buf, size_t cap) {
    cf_u64 mag;

    if ((buf == NULL) || (cap == 0u)) {
        return 0;
    }
#if CF_WORD_LITTLE
    if (cap > U64_TEXT_ROOM) {
        /* The sign without a question: signs come in no order that a processor could
           guess. The mark is written always and stands only under 0. */
        const size_t under = (size_t)((cf_u64)v >> 63);
        const cf_u64 all   = (cf_u64)0 - (cf_u64)under;

        buf[0] = '-';
        return under + u64_words(((cf_u64)v ^ all) + (cf_u64)under, &buf[under]);
    }
#endif
    if (v < 0) {
        size_t n;
        /* Negate through the unsigned domain: defined for CF_I64_MIN. */
        mag = (cf_u64)(-(v + 1)) + (cf_u64)1;
        if (cap < 2u) {
            buf[0] = '\0';
            return 0;
        }
        buf[0] = '-';
        n      = cf_u64_to_text(mag, buf + 1, cap - 1u);
        if (n == 0u) {
            buf[0] = '\0';
            return 0;
        }
        return n + 1u;
    }
    return cf_u64_to_text((cf_u64)v, buf, cap);
}

/* ------------------------------------------------------------------ *
 * Bounded formatting
 *
 * Used unconditionally in both portability modes so that output is
 * identical. Deliberately tiny: no width, no precision, no flags.
 * ------------------------------------------------------------------ */

typedef struct cf_fmt_out {
    char*  buf;
    size_t cap;
    size_t len; /* characters that would have been written */
} cf_fmt_out;

static void cf_put(cf_fmt_out* o, char c) {
    if ((o->buf != NULL) && (o->cap > 0u) && ((o->len + 1u) < o->cap)) {
        o->buf[o->len] = c;
    }
    o->len += 1u;
}

/* The bytes that fit before the terminator; all of them are counted. */
static void cf_puts_n(cf_fmt_out* o, const char* s, size_t n) {
    if ((o->buf != NULL) && (o->cap > 0u) && ((o->len + 1u) < o->cap)) {
        const size_t room = o->cap - 1u - o->len;

        (void)memmove(o->buf + o->len, s, (n < room) ? n : room);
    }
    o->len += n;
}

static void cf_put_hex(cf_fmt_out* o, unsigned int v) {
    static const char digits[] = "0123456789abcdef";
    char              tmp[(sizeof v * CHAR_BIT + 3) / 4];
    size_t            n = sizeof tmp;

    /* One shift consumes one digit. The full storage width bounds the
       shifts needed to zero v, including on targets with padding bits. */
    do {
        tmp[--n] = digits[(size_t)(v & 0xFu)];
        v >>= 4;
    } while (v != 0u);
    for (; n < sizeof tmp; ++n) {
        cf_put(o, tmp[n]);
    }
}

static size_t cf_vformat(cf_fmt_out* o, const char* fmt, va_list ap) {
    const char* p    = fmt;
    cf_bool     lost = CF_FALSE; /* what the arguments left are is not known */
    char        num[32]; /* more than a number has: with room it is written by words */
    size_t      n;

    while (*p != '\0') {
        if (lost || (*p != '%')) {
            const char* text = p;

            while ((*p != '\0') && (lost || (*p != '%'))) {
                ++p;
            }
            cf_puts_n(o, text, (size_t)(p - text));
            continue;
        }
        ++p;
        switch (*p) {
        case 's': {
            const char* s = va_arg(ap, const char*);
            if (s == NULL) {
                s = "(null)";
            }
            cf_puts_n(o, s, strlen(s));
            break;
        }
        case 'S': {
            /* A pointer and a length. printf spells this "%.*s", but
               precision is deliberately absent from this formatter, and
               a bounded string is common enough in a library that slices
               rather than copies to deserve its own conversion. */
            const char* s2 = va_arg(ap, const char*);
            size_t      n2 = va_arg(ap, size_t);
            if (s2 != NULL) {
                cf_puts_n(o, s2, n2);
            }
            break;
        }
        case 'c':
            cf_put(o, (char)va_arg(ap, int));
            break;
        case 'd':
        case 'i':
            n = cf_i64_to_text((cf_i64)va_arg(ap, int), num, sizeof num);
            cf_puts_n(o, num, n);
            break;
        case 'u':
            n = cf_u64_to_text((cf_u64)va_arg(ap, unsigned int), num, sizeof num);
            cf_puts_n(o, num, n);
            break;
        case 'z':
            /* %zu only */
            if (*(p + 1) == 'u') {
                ++p;
                n = cf_u64_to_text((cf_u64)va_arg(ap, size_t), num, sizeof num);
                cf_puts_n(o, num, n);
            } else {
                cf_put(o, '%');
                cf_put(o, 'z');
                lost = CF_TRUE;
            }
            break;
        case 'l':
            ++p;
            if ((*p == 'd') || (*p == 'i')) {
                n = cf_i64_to_text((cf_i64)va_arg(ap, long), num, sizeof num);
                cf_puts_n(o, num, n);
            } else if (*p == 'u') {
                n = cf_u64_to_text((cf_u64)va_arg(ap, unsigned long), num, sizeof num);
                cf_puts_n(o, num, n);
            } else {
                cf_put(o, '%');
                cf_put(o, 'l');
                lost = CF_TRUE;
                continue;
            }
            break;
        case 'I':
            n = cf_i64_to_text(va_arg(ap, cf_i64), num, sizeof num);
            cf_puts_n(o, num, n);
            break;
        case 'U':
            n = cf_u64_to_text(va_arg(ap, cf_u64), num, sizeof num);
            cf_puts_n(o, num, n);
            break;
        case 'x':
            cf_put_hex(o, va_arg(ap, unsigned int));
            break;
        case '%':
            cf_put(o, '%');
            break;
        case '\0':
            cf_put(o, '%');
            continue;
        default:
            /* Unknown conversion is emitted literally rather than
               silently swallowed: a format bug should be visible. So is
               the rest: its arguments are one out, and a %s would follow
               what is no pointer. */
            cf_put(o, '%');
            cf_put(o, *p);
            lost = CF_TRUE;
            break;
        }
        ++p;
    }

    if ((o->buf != NULL) && (o->cap > 0u)) {
        size_t at  = (o->len < o->cap) ? o->len : (o->cap - 1u);
        o->buf[at] = '\0';
    }
    return o->len;
}

size_t cf_vfmt(char* buf, size_t cap, const char* fmt, va_list ap) {
    cf_fmt_out o;

    o.buf = buf;
    o.cap = cap;
    o.len = 0;
    return cf_vformat(&o, fmt, ap);
}

size_t cf_fmt(char* buf, size_t cap, const char* fmt, ...) {
    cf_fmt_out o;
    va_list    ap;
    size_t     r;

    o.buf = buf;
    o.cap = cap;
    o.len = 0;

    va_start(ap, fmt);
    r = cf_vformat(&o, fmt, ap);
    va_end(ap);
    return r;
}

size_t cf_fmt_append(char* buf, size_t cap, size_t at, const char* fmt, ...) {
    cf_fmt_out o;
    va_list    ap;
    size_t     r;

    /* Past the end, or asked to measure rather than write: keep
       counting. A caller sizes a buffer by running the whole render
       with cap 0, so bailing out early here would report a length that
       is short by everything after the first overflow. */
    if ((buf == NULL) || (at >= cap)) {
        o.buf = NULL;
        o.cap = 0;
    } else {
        o.buf = buf + at;
        o.cap = cap - at;
    }
    o.len = 0;

    va_start(ap, fmt);
    r = cf_vformat(&o, fmt, ap);
    va_end(ap);
    return at + r;
}

/* How many bytes at p[0, left) are one character that a terminal acts on: 0, 1, or 2
   for one of C1. */
static size_t fmt_control(const char* p, size_t left) {
    const unsigned char c = (unsigned char)p[0];
    size_t              n = 0u;

    if ((c < 0x20u) || (c == 0x7Fu)) {
        n = 1u;
    } else if ((c == 0xC2u) && (left > 1u) && ((unsigned char)p[1] >= 0x80u) &&
               ((unsigned char)p[1] < 0xA0u)) {
        n = 2u;
    } else {
        /* a character to be read */
    }
    return n;
}

/* One such character, of `n` bytes at p. */
static void fmt_put_shown(cf_fmt_out* o, const char* p, size_t n) {
    static const char hex[] = "0123456789abcdef";
    const unsigned    c     = (unsigned)(unsigned char)p[n - 1u];

    if (p[0] == '\n') {
        cf_puts_n(o, "\\n", 2u);
    } else if (p[0] == '\r') {
        cf_puts_n(o, "\\r", 2u);
    } else if (p[0] == '\t') {
        cf_puts_n(o, "\\t", 2u);
    } else {
        cf_puts_n(o, (n == 1u) ? "\\x" : "\\u00", (n == 1u) ? 2u : 4u);
        cf_put(o, hex[c / 16u]);
        cf_put(o, hex[c % 16u]);
    }
}

size_t cfi_fmt_shown(char* buf, size_t cap, size_t at, const char* p, size_t n) {
    const cf_bool room = ((buf != NULL) && (at < cap)) ? CF_TRUE : CF_FALSE;
    cf_fmt_out    o;
    size_t        i = 0u;

    o.buf = (room != CF_FALSE) ? &buf[at] : NULL;
    o.cap = (room != CF_FALSE) ? (cap - at) : 0u;
    o.len = 0u;
    while (i < n) {
        size_t run = i;
        size_t len = 0u;

        while ((run < n) && (len == 0u)) {
            len = fmt_control(&p[run], n - run);
            run += (len == 0u) ? 1u : 0u;
        }
        if (run != i) {
            cf_puts_n(&o, &p[i], run - i);
        }
        if (len != 0u) {
            fmt_put_shown(&o, &p[run], len);
        }
        i = run + len;
    }
    if (o.buf != NULL) {
        o.buf[(o.len < o.cap) ? o.len : (o.cap - 1u)] = '\0';
    }
    return at + o.len;
}

cf_bool cfi_text_plain(const char* s, size_t n) {
    size_t i = 0u;

    while ((i < n) && (fmt_control(&s[i], n - i) == 0u)) {
        ++i;
    }
    return (i == n) ? CF_TRUE : CF_FALSE;
}

/* ------------------------------------------------------------------ *
 * Build description
 * ------------------------------------------------------------------ */

const char* cf_port_description(void) {
#if defined(CF_FORCE_PORTABLE)
    return "C89 baseline, forced portable, atomics: " CF_ATOMIC_KIND;
#elif CF_HAVE_C11
    return "C89 baseline, C11 detected, atomics: " CF_ATOMIC_KIND;
#elif CF_HAVE_C99
    return "C89 baseline, C99 detected, atomics: " CF_ATOMIC_KIND;
#else
    return "C89 baseline, atomics: " CF_ATOMIC_KIND;
#endif
}
