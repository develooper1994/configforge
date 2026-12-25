/*
 * escape.c - the escapes of a family of formats, read and written once
 * (D-102). C89.
 *
 * Reading: the part every family shares (a letter that stands for one code
 * point, or opens 2, 4 or 8 hexadecimal digits, with UTF-16 pairs where the
 * family has them) is one function, and what differs is a table. Writing:
 * which code points are escaped, and how, is a set. What stays in each
 * reader is its messages, its limits and its own put.
 */

#include "configforge/cf_text.h"
#include "configforge/cf_port.h"

#include <stddef.h>

/* Whether c, never '\0' where it is asked, is one of the letters in the list:
   a list is empty or one letter long, and a call to strchr costs more. */
static int esc_in(const char* letters, char c) {
    const char* q = letters;

    while ((*q != '\0') && (*q != c)) {
        ++q;
    }
    return *q != '\0';
}

/* The value of n hexadecimal digits at p, *bad the index of the first byte that
   is none (n: every one is). */
static cf_u32 esc_hex(const char* p, const char* end, size_t n, size_t* bad) {
    const size_t room = (size_t)(end - p);
    const size_t want = (n < room) ? n : room;
    cf_u32       v    = 0;
    size_t       k;

    for (k = 0; k < want; ++k) {
        const unsigned c = (unsigned)(unsigned char)p[k];

        if ((c >= 0x30u) && (c <= 0x39u)) { /* 0 to 9 */
            v = (v << 4) | (c & 0x0Fu);
        } else if (((c | 0x20u) >= 0x61u) && ((c | 0x20u) <= 0x66u)) { /* a to f */
            v = (v << 4) | ((c & 0x0Fu) + 9u);
        } else {
            break;
        }
    }
    *bad = k;
    return v;
}

static void esc_fail(cf_text_esc* r, int kind, size_t at) {
    r->kind = kind;
    r->at   = at;
}

void cf_text_esc_decode(const cf_text_esc_family* f, const char* p, const char* end,
                        cf_text_esc* r) {
    const cf_text_esc_simple* s;
    char                      c;
    size_t                    n;
    size_t                    k;
    size_t                    brk;
    cf_u32                    v = 0;

    r->kind   = CF_ESC_OTHER;
    r->cp     = 0;
    r->used   = 0;
    r->at     = 0;
    r->letter = '\0';
    if (p >= end) {
        return;
    }
    c   = *p;
    brk = cf_text_break(f->breaks, p, end);
    if (brk != 0u) {
        r->kind = CF_ESC_BREAK;
        r->used = brk;
        return;
    }
    if ((f->flags & CF_ESC_NO_OCTAL) != 0u) {
        if ((c == '0') && ((p + 1) < end) && (p[1] >= '0') && (p[1] <= '9')) {
            esc_fail(r, CF_ESC_E_NUL_DIGIT, 0);
            return;
        }
        if ((c >= '1') && (c <= '9')) {
            esc_fail(r, CF_ESC_E_DIGIT, 0);
            return;
        }
    }
    for (s = f->simple; s->letter != '\0'; ++s) {
        if (s->letter == c) {
            r->kind = CF_ESC_CP;
            r->cp   = s->cp;
            r->used = 1;
            return;
        }
    }
    if (c == '\0') {
        return;
    }
    if (esc_in(f->hex2, c) != 0) {
        n = 2;
    } else if (esc_in(f->hex4, c) != 0) {
        n = 4;
    } else if (esc_in(f->hex8, c) != 0) {
        n = 8;
    } else {
        return;
    }
    v = esc_hex(p + 1, end, n, &k);
    if (k != n) {
        size_t at = 0;

        if (f->place == CF_ESC_AT_DIGITS) {
            at = 1;
        } else if (f->place == CF_ESC_AT_BAD) {
            at = 1u + k;
        } else {
            /* every other case needs nothing */
        }
        r->letter = c;
        esc_fail(r, CF_ESC_E_DIGITS, at);
        return;
    }
    if (((f->flags & CF_ESC_PAIRS) != 0u) && esc_in(f->hex4, c)) {
        if ((v >= 0xD800u) && (v <= 0xDBFFu)) {
            cf_u32 lo = 0;
            int    ok =
                (((end - (p + 5)) >= 6) && (p[5] == '\\') && (p[6] == 'u')) ? 1 : 0;

            if (ok != 0) {
                lo = esc_hex(p + 7, end, 4, &k);
                ok = (k == 4u) ? 1 : 0;
            }
            if (!ok || (lo < 0xDC00u) || (lo > 0xDFFFu)) {
                esc_fail(r, CF_ESC_E_HIGH, 5);
                return;
            }
            r->kind = CF_ESC_CP;
            r->cp   = 0x10000u + ((v - 0xD800u) << 10) + (lo - 0xDC00u);
            r->used = 11;
            return;
        }
        if ((v >= 0xDC00u) && (v <= 0xDFFFu)) {
            esc_fail(r, CF_ESC_E_LOW, 5);
            return;
        }
    }
    if ((v > 0x10FFFFu) || ((v >= 0xD800u) && (v <= 0xDFFFu))) {
        esc_fail(r, CF_ESC_E_SCALAR, 1u + n);
        return;
    }
    r->kind = CF_ESC_CP;
    r->cp   = v;
    r->used = 1u + n;
}

size_t cf_text_escape(const cf_text_escaper* e, cf_u32 cp, char out[8]) {
    static const char hex[] = "0123456789abcdef";
    const char*       q;
    size_t            i;
    int               must;

    for (q = e->named; q[0] != '\0'; q += 2) {
        if ((cf_u32)(unsigned char)q[0] == cp) {
            out[0] = '\\';
            out[1] = q[1];
            return 2;
        }
    }
    must = (cp < e->below) ||
           ((e->from <= e->to) && (cp >= e->from) && (cp <= e->to)) ||
           (((e->flags & CF_ESCAPER_NONCHARS) != 0u) &&
            ((cp == 0xFFFEu) || (cp == 0xFFFFu)));
    if (!must) {
        return 0;
    }
    out[0] = '\\';
    if ((cp < 0x100u) && ((e->flags & CF_ESCAPER_X) != 0u)) {
        out[1] = 'x';
        out[2] = hex[(cp >> 4) & 0xFu];
        out[3] = hex[cp & 0xFu];
        return 4;
    }
    out[1] = 'u';
    for (i = 0; i < 4u; ++i) {
        out[2u + i] = hex[(cp >> (12u - (4u * i))) & 0xFu];
    }
    return 6;
}
