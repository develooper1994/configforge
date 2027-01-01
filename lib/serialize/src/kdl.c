/*
 * kdl.c - KDL, version 2 (kdl.dev, draft-marchan-kdl2.md), as a configuration's keys
 * and values (D-146). C89.
 *
 * A document is nodes: a name, then its arguments and its properties, then a block of
 * nodes of its own. The name is the key, and what the node has is its value:
 *
 *     verbose                      null
 *     port 8080                    the argument
 *     ports 80 443                 an array of them
 *     server host="a" { tls }      a table of its properties and the nodes in it
 *
 * Arguments together with properties or nodes have no place in a configuration and are
 * refused by name, and so is a type annotation. A node whose name was there already
 * takes its place, as a key does in every format.
 *
 * The document is read into a tree (treescan.c), because only the end of a node says
 * what it was. Nothing recurses: the block that is open is a node, and what was open
 * before it is its parent. What a slashdash comments out is read as strictly as the
 * rest, and hangs in the tree on nodes that are dead.
 */

#include "codecs_internal.h"
#include "kdl_internal.h"
#include "number_internal.h"
#include "treescan_internal.h"
#include "window_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_KDL

/* Flags of a node. */
#define KD_ARG 1u   /* it has one argument, which is its value */
#define KD_PROP 2u  /* not a node, but a property of one */
#define KD_QUIET 4u /* commented out, or in what is */
#define KD_BLOCK 8u /* commented out, and not a node but the block of one */
#define KD_LATE 16u /* a block that is commented out was read: no entry may follow */
#define KD_DONE 32u /* its block was read: only blocks commented out may follow */

typedef struct kd_scan {
    cfi_cur    c;
    cfi_tree   t;
    cfi_gather text;
    cf_u32     open;   /* the block whose nodes are read */
    cf_u32     node;   /* the node whose entries are read, or 0 */
    cf_bool    spaced; /* the blanks before the next entry were read already */
} kd_scan;

/* A value that was read. */
typedef struct kd_item {
    cf_value v;
    cf_bool  textual;
    cf_bool  number; /* `at` is where its literal is */
    cfi_spot at;
} kd_item;

static const char kd_no_space[] = "no blank before the next of a node's entries";

/* ---- characters ---------------------------------------------------------------- */

/* The length of the line's end at `p`, 0 when there is none: CR LF, CR, LF, VT, FF,
   NEL, and Unicode's two separators. */
static size_t kd_newline(const char* p, const char* end) {
    const size_t        left = (size_t)(end - p);
    const unsigned char b    = (left != 0u) ? (unsigned char)*p : 0u;

    if ((b == 0x0Du) && (left > 1u) && (p[1] == '\n')) {
        return 2u;
    }
    if ((b >= 0x0Au) && (b <= 0x0Du)) {
        return 1u;
    }
    if ((b == 0xC2u) && (left > 1u) && ((unsigned char)p[1] == 0x85u)) {
        return 2u;
    }
    return ((b == 0xE2u) && (left > 2u) && ((unsigned char)p[1] == 0x80u) &&
            (((unsigned char)p[2] == 0xA8u) || ((unsigned char)p[2] == 0xA9u)))
               ? 3u
               : 0u;
}

/* The length of the blank at `p` that is no line's end, 0 when there is none. */
static size_t kd_blank(const char* p, const char* end) {
    cf_u32 cp = 0u;
    size_t n;

    if (p >= end) {
        return 0u;
    }
    if ((unsigned char)*p < 0x80u) {
        return ((*p == ' ') || (*p == '\t')) ? 1u : 0u;
    }
    n = cf_text_utf8_decode(p, end, &cp);
    return (cf_text_is_ecma_space(cp) && (kd_newline(p, end) == 0u)) ? n : 0u;
}

/* Whether the character is one that a document may only have as an escape: controls,
   the marks that turn a text's direction, and a byte order mark not at the start. */
static cf_bool kd_is_forbidden(const char* p, const char* end) {
    const unsigned char b  = (unsigned char)*p;
    cf_u32              cp = 0u;

    if (b < 0x80u) {
        return ((b < 0x09u) || ((b > 0x0Du) && (b < 0x20u)) || (b == 0x7Fu)) ? CF_TRUE
                                                                             : CF_FALSE;
    }
    if ((b != 0xE2u) && (b != 0xEFu)) {
        return CF_FALSE;
    }
    (void)cf_text_utf8_decode(p, end, &cp);
    return ((cp == 0x200Eu) || (cp == 0x200Fu) ||
            ((cp >= 0x202Au) && (cp <= 0x202Eu)) ||
            ((cp >= 0x2066u) && (cp <= 0x2069u)) || (cp == 0xFEFFu))
               ? CF_TRUE
               : CF_FALSE;
}

/* The length of the word without quotes at `p`, whatever it begins with. */
static size_t kd_word(const char* p, const char* end) {
    size_t n = 0u;

    while (&p[n] < end) {
        const char b = p[n];

        if ((unsigned char)b >= 0x80u) {
            if ((kd_blank(&p[n], end) != 0u) || (kd_newline(&p[n], end) != 0u)) {
                break;
            }
        } else if ((b == ' ') || ((b >= '\t') && (b <= '\r')) ||
                   ((b != '\0') && (strchr("\\/(){};[]\"#=", (int)b) != NULL))) {
            break;
        } else {
            /* of the word */
        }
        ++n;
    }
    return n;
}

/* The document has none of the characters that may not stand in it. */
static cf_bool kd_checked(kd_scan* s) {
    cfi_cur*    c = &s->c;
    const char* p = c->p;

    p = &p[cf_text_plain_ascii(p, (size_t)(c->end - p), '"')];
    while ((p < c->end) && !kd_is_forbidden(p, c->end)) {
        ++p;
        p = &p[cf_text_plain_ascii(p, (size_t)(c->end - p), '"')];
    }
    if (p == c->end) {
        return CF_TRUE;
    }
    cfi_cur_steps(c, (size_t)(p - c->p));
    return cfi_cur_fail(c, CF_REASON_SYNTAX,
                        "a character that may only stand in a document as an escape");
}

/* ---- blanks and comments ------------------------------------------------------- */

/* Past a comment that begins at the cursor and may have others in it. */
static cf_bool kd_comment(kd_scan* s) {
    cfi_cur* c     = &s->c;
    size_t   depth = 0u;
    cfi_spot w;

    cfi_cur_here(c, &w);
    while (c->p < c->end) {
        if (cfi_cur_sees(c, "/*") != CF_FALSE) {
            ++depth;
            cfi_cur_steps(c, 2u);
        } else if (cfi_cur_sees(c, "*/") != CF_FALSE) {
            cfi_cur_steps(c, 2u);
            --depth;
            if (depth == 0u) {
                return CF_TRUE;
            }
        } else {
            cfi_cur_step(c);
        }
    }
    return cfi_cur_fail_at(c, &w, CF_REASON_TRUNCATED, "a comment that does not end");
}

/* Past blanks and the comments between two stars; whether there was one. */
static cf_bool kd_blanks(kd_scan* s, cf_bool* some) {
    cfi_cur* c = &s->c;

    for (;;) {
        const size_t n = kd_blank(c->p, c->end);

        if (n != 0u) {
            cfi_cur_steps(c, n);
        } else if (!cfi_cur_sees(c, "/*")) {
            return CF_TRUE;
        } else if (!kd_comment(s)) {
            return CF_FALSE;
        } else {
            /* a comment is a blank */
        }
        *some = CF_TRUE;
    }
}

/* Past a comment to the line's end, the end not included. */
static void kd_line_comment(kd_scan* s) {
    while ((s->c.p < s->c.end) && (kd_newline(s->c.p, s->c.end) == 0u)) {
        cfi_cur_step(&s->c);
    }
}

/* Past what may stand between the parts of a node: blanks, and a line's end after a
   backslash. */
static cf_bool kd_within(kd_scan* s, cf_bool* some) {
    cfi_cur* c = &s->c;

    *some = CF_FALSE;
    for (;;) {
        cfi_spot w;

        if (!kd_blanks(s, some)) {
            return CF_FALSE;
        }
        if (!cfi_cur_sees(c, "\\")) {
            return CF_TRUE;
        }
        cfi_cur_here(c, &w);
        cfi_cur_step(c);
        if (!kd_blanks(s, some)) {
            return CF_FALSE;
        }
        if (cfi_cur_sees(c, "//") != CF_FALSE) {
            kd_line_comment(s);
        } else if ((c->p < c->end) && (kd_newline(c->p, c->end) == 0u)) {
            return cfi_cur_fail_at(c, &w, CF_REASON_SYNTAX,
                                   "a backslash that is not the last of its line");
        } else {
            /* the line's end */
        }
        cfi_cur_steps(c, kd_newline(c->p, c->end));
        *some = CF_TRUE;
    }
}

/* Past what may stand between two nodes, and after a slashdash. */
static cf_bool kd_between(kd_scan* s) {
    cfi_cur* c = &s->c;

    for (;;) {
        cf_bool some = CF_FALSE;
        size_t  n;

        if (!kd_within(s, &some)) {
            return CF_FALSE;
        }
        n = kd_newline(c->p, c->end);
        if (n != 0u) {
            cfi_cur_steps(c, n);
        } else if (cfi_cur_sees(c, "//") != CF_FALSE) {
            kd_line_comment(s);
        } else {
            return CF_TRUE;
        }
    }
}

/* ---- strings ------------------------------------------------------------------- */

/* The escape at `p`, which is on the letter after the backslash: its length, its
   character in utf8[] of *n bytes, and 0 when it is none. */
static size_t kd_escape(const char* p, const char* end, char* utf8, size_t* n) {
    static const char letters[] = "nrt\\\"bfs";
    static const char bytes[]   = "\n\r\t\\\"\b\f ";
    const char* const at =
        ((p < end) && (*p != '\0')) ? strchr(letters, (int)*p) : NULL;
    cf_u32 cp = 0u;
    size_t i;

    if (at != NULL) {
        utf8[0] = bytes[at - letters];
        *n      = 1u;
        return 1u;
    }
    if (((size_t)(end - p) < 4u) || (p[0] != 'u') || (p[1] != '{')) {
        return 0u;
    }
    for (i = 2u; (i < 8u) && (&p[i] < end); ++i) {
        const int d = cf_text_hex_value((unsigned char)p[i]);

        if (d < 0) {
            break;
        }
        cp = (cp << 4) | (cf_u32)d;
    }
    if ((i == 2u) || (&p[i] >= end) || (p[i] != '}') || (cp > 0x10FFFFu) ||
        ((cp >= 0xD800u) && (cp <= 0xDFFFu))) {
        return 0u;
    }
    *n = cf_text_utf8_encode(cp, utf8);
    return i + 1u;
}

/* The length of the blanks and line's ends at `p`, which a backslash before them takes
   out of a string. */
static size_t kd_escaped_space(const char* p, const char* end) {
    size_t n = 0u;

    for (;;) {
        const size_t one = kd_blank(&p[n], end) + kd_newline(&p[n], end);

        if (one == 0u) {
            return n;
        }
        n += one;
    }
}

static cf_bool kd_bad_escape(kd_scan* s, const cfi_spot* w) {
    return cfi_cur_fail_at(&s->c, w, CF_REASON_ESCAPE,
                           "a backslash before what it does not escape");
}

/* The string of one line at the cursor, past its quote; with a raw one's `hashes`. */
static cf_bool kd_line(kd_scan* s, const cfi_spot* w, size_t hashes, const char** p,
                       size_t* len) {
    cfi_cur*          c    = &s->c;
    const char* const from = c->p;
    size_t            have = 0u;
    const char*       run  = c->p;

    for (;;) {
        cfi_spot at;
        char     utf8[4] = {0, 0, 0, 0};
        size_t   n       = 0u;
        size_t   used;

        cfi_cur_past(c, cf_text_plain_ascii(c->p, (size_t)(c->end - c->p), '"'));
        while ((c->p < c->end) && ((unsigned char)*c->p >= 0x80u) &&
               (kd_newline(c->p, c->end) == 0u)) {
            cfi_cur_past(c, 1u);
        }
        if (c->p >= c->end) {
            return cfi_cur_fail_at(c, w, CF_REASON_TRUNCATED,
                                   "a string that does not end");
        }
        if (kd_newline(c->p, c->end) != 0u) {
            return cfi_cur_fail_at(c, w, CF_REASON_SYNTAX,
                                   "a string that does not end on its line");
        }
        if (*c->p == '"') {
            size_t k = 0u;

            while ((k < hashes) && (&c->p[k + 1u] < c->end) && (c->p[k + 1u] == '#')) {
                ++k;
            }
            if (k == hashes) {
                break;
            }
        }
        if ((*c->p != '\\') || (hashes != 0u)) {
            cfi_cur_step(c);
            continue;
        }
        if (!cfi_cur_put(c, &s->text, &have, run, (size_t)(c->p - run))) {
            return CF_FALSE;
        }
        cfi_cur_here(c, &at);
        cfi_cur_step(c);
        used = kd_escaped_space(c->p, c->end);
        if (used == 0u) {
            used = kd_escape(c->p, c->end, utf8, &n);
        }
        if (used == 0u) {
            return kd_bad_escape(s, &at);
        }
        cfi_cur_steps(c, used);
        if (!cfi_cur_put(c, &s->text, &have, utf8, n)) {
            return CF_FALSE;
        }
        run = c->p;
    }
    *p   = from;
    *len = (size_t)(c->p - from);
    if (run != from) {
        if (!cfi_cur_put(c, &s->text, &have, run, (size_t)(c->p - run)) ||
            !cfi_tree_keep(c, s->text.p, have, p)) {
            return CF_FALSE;
        }
        *len = have;
    }
    cfi_cur_steps(c, hashes + 1u);
    return CF_TRUE;
}

/* The lines of a string of several to `text`: each break a line feed, and what a
   backslash takes out left out; other escapes stay. The cursor goes past the end. */
static cf_bool kd_gather_lines(kd_scan* s, const cfi_spot* w, size_t hashes,
                               size_t* have) {
    cfi_cur*    c   = &s->c;
    const char* run = c->p;

    for (;;) {
        size_t      n     = 0u;
        size_t      put   = 0u;
        const char* bytes = "\n";

        if (c->p >= c->end) {
            return cfi_cur_fail_at(c, w, CF_REASON_TRUNCATED,
                                   "a string that does not end");
        }
        if (cfi_cur_sees(c, "\"\"\"") != CF_FALSE) {
            size_t k = 0u;

            while ((k < hashes) && (&c->p[k + 3u] < c->end) && (c->p[k + 3u] == '#')) {
                ++k;
            }
            if (k == hashes) {
                break;
            }
        }
        if (*c->p == '\n') {
            cfi_cur_step(c);
            continue;
        }
        n = kd_newline(c->p, c->end);
        if (n != 0u) {
            put = 1u;
        } else if ((*c->p == '\\') && (hashes == 0u)) {
            n = kd_escaped_space(&c->p[1], c->end);
            if (n == 0u) {
                /* Of another escape its letter goes with it, which may be a quote. */
                cfi_cur_step(c);
                if (c->p < c->end) {
                    cfi_cur_step(c);
                }
                continue;
            }
            ++n;
        } else {
            cfi_cur_step(c);
            continue;
        }
        if (!cfi_cur_put(c, &s->text, have, run, (size_t)(c->p - run)) ||
            !cfi_cur_put(c, &s->text, have, bytes, put)) {
            return CF_FALSE;
        }
        cfi_cur_steps(c, n);
        run = c->p;
    }
    if (!cfi_cur_put(c, &s->text, have, run, (size_t)(c->p - run))) {
        return CF_FALSE;
    }
    cfi_cur_steps(c, hashes + 3u);
    return CF_TRUE;
}

/* The length of the blanks at `p`. */
static size_t kd_indent(const char* p, const char* end) {
    size_t n = 0u;
    size_t one;

    for (one = kd_blank(p, end); one != 0u; one = kd_blank(&p[n], end)) {
        n += one;
    }
    return n;
}

/* The string of several lines at the cursor, past its quotes. The blanks before the
   quotes that end it are what each of its lines begins with, and are left out. */
static cf_bool kd_lines(kd_scan* s, const cfi_spot* w, size_t hashes, const char** p,
                        size_t* len) {
    cfi_cur*     c     = &s->c;
    const size_t first = kd_newline(c->p, c->end);
    size_t       have  = 0u;
    size_t       out   = 0u;
    size_t       in    = 0u;
    size_t       last;
    size_t       indent;
    char*        text;

    if (first == 0u) {
        return cfi_cur_fail_at(c, w, CF_REASON_SYNTAX,
                               "a string in three quotes that does not begin on the "
                               "line after them");
    }
    cfi_cur_steps(c, first);
    if (!kd_gather_lines(s, w, hashes, &have)) {
        return CF_FALSE;
    }
    text = s->text.p;
    last = have;
    while ((last > 0u) && (text[last - 1u] != '\n')) {
        --last;
    }
    indent = have - last;
    if (kd_indent(&text[last], &text[have]) != indent) {
        return cfi_cur_fail_at(c, w, CF_REASON_SYNTAX,
                               "a string in three quotes that ends on a line with "
                               "something else");
    }
    /* In its place, for no line gets longer, and what the last one begins with is
       behind all that is written. */
    while (in < last) {
        const char* const nl = (const char*)memchr(&text[in], '\n', last - in);
        const size_t      to = (size_t)(nl - text);
        const cf_bool     empty =
            (kd_indent(&text[in], &text[to]) == (to - in)) ? CF_TRUE : CF_FALSE;

        if (empty != CF_FALSE) {
            in = to;
        } else if (((to - in) < indent) ||
                   (memcmp(&text[in], &text[last], indent) != 0)) {
            return cfi_cur_fail_at(c, w, CF_REASON_SYNTAX,
                                   "a line in three quotes that does not begin with "
                                   "the blanks of the last");
        } else {
            in += indent;
        }
        while (in < to) {
            char   utf8[4] = {0, 0, 0, 0};
            size_t n       = 1u;
            size_t used    = 1u;

            utf8[0] = text[in];
            if ((text[in] == '\\') && (hashes == 0u)) {
                used = kd_escape(&text[in + 1u], &text[to], utf8, &n);
                if (used == 0u) {
                    return kd_bad_escape(s, w);
                }
                ++used;
            }
            (void)memcpy(&text[out], utf8, n);
            out += n;
            in += used;
        }
        ++in;
        if (in < last) {
            text[out] = '\n';
            ++out;
        }
    }
    *len = out;
    return cfi_tree_keep(c, text, out, p);
}

/* The string with quotes at the cursor, or with hashes before them. */
static cf_bool kd_quoted(kd_scan* s, const char** p, size_t* len) {
    cfi_cur* c      = &s->c;
    size_t   hashes = 0u;
    cfi_spot w;

    cfi_cur_here(c, &w);
    while (cfi_cur_sees(c, "#") != CF_FALSE) {
        cfi_cur_step(c);
        ++hashes;
    }
    if (cfi_cur_sees(c, "\"\"\"") != CF_FALSE) {
        cfi_cur_steps(c, 3u);
        return kd_lines(s, &w, hashes, p, len);
    }
    cfi_cur_step(c);
    return kd_line(s, &w, hashes, p, len);
}

/* Whether hashes and a quote are at the cursor, and not a keyword. */
static cf_bool kd_is_raw(const kd_scan* s) {
    const char* p = s->c.p;

    while ((p < s->c.end) && (*p == '#')) {
        ++p;
    }
    return ((p != s->c.p) && (p < s->c.end) && (*p == '"')) ? CF_TRUE : CF_FALSE;
}

static cf_bool kd_is_digit(const char* p, const char* end) {
    return ((p < end) && (*p >= '0') && (*p <= '9')) ? CF_TRUE : CF_FALSE;
}

/* The byte at the cursor begins nothing that may stand there. */
static cf_bool kd_unexpected(kd_scan* s, const char* what) {
    cfi_cur* c = &s->c;
    cfi_spot w;
    cf_u32   cp = 0u;

    cfi_cur_here(c, &w);
    if ((c->p >= c->end) || (kd_newline(c->p, c->end) != 0u)) {
        return cfi_cur_fail(
            c, (c->p >= c->end) ? CF_REASON_TRUNCATED : CF_REASON_SYNTAX, what);
    }
    return cfi_cur_fail_text(c, &w, CF_REASON_SYNTAX, what, c->p,
                             cf_text_utf8_decode(c->p, c->end, &cp));
}

/* The string at the cursor, with quotes or without: a name, a key, or a text. */
static cf_bool kd_string(kd_scan* s, const char* what, const char** p, size_t* len) {
    static const char* const keywords[] = {"true", "false", "null",
                                           "inf",  "-inf",  "nan"};
    cfi_cur*                 c          = &s->c;
    const char*              q          = c->p;
    size_t                   i;
    cfi_spot                 w;

    if (cfi_cur_sees(c, "\"") || kd_is_raw(s)) {
        return kd_quoted(s, p, len);
    }
    *p   = c->p;
    *len = kd_word(c->p, c->end);
    if (*len == 0u) {
        return kd_unexpected(s, what);
    }
    cfi_cur_here(c, &w);
    if ((*q == '+') || (*q == '-')) {
        ++q;
    }
    if ((q < c->end) && (*q == '.')) {
        ++q;
    }
    if (kd_is_digit(q, c->end) != CF_FALSE) {
        return cfi_cur_fail_text(c, &w, CF_REASON_SYNTAX,
                                 "a word that begins like a number, and has no quotes,",
                                 *p, *len);
    }
    for (i = 0u; i < (sizeof(keywords) / sizeof(keywords[0])); ++i) {
        if ((*len == strlen(keywords[i])) && (memcmp(*p, keywords[i], *len) == 0)) {
            return cfi_cur_fail_text(c, &w, CF_REASON_UNSUPPORTED,
                                     "a keyword without its #, which is KDL version 1 "
                                     "and is not read,",
                                     *p, *len);
        }
    }
    cfi_cur_steps(c, *len);
    return CF_TRUE;
}

/* ---- values -------------------------------------------------------------------- */

/* The digits of `base` at p[*n], a '_' between or after them, *n past them. */
static cf_bool kd_digits(const char* p, size_t len, int base, size_t* n) {
    const size_t from = *n;

    while ((*n < len) && (((p[*n] == '_') && (*n != from)) ||
                          ((cf_text_hex_value((unsigned char)p[*n]) >= 0) &&
                           (cf_text_hex_value((unsigned char)p[*n]) < base)))) {
        ++*n;
    }
    return (*n != from) ? CF_TRUE : CF_FALSE;
}

/* The value of `n` digits of `base`, 2, 8 or 16, after a sign or none. */
static cf_bool kd_radix(kd_scan* s, const cfi_spot* w, const char* p, size_t n,
                        int base, cf_value* v) {
    const char* const whole = w->at;
    const unsigned    shift = (base == 16) ? 4u : ((base == 8) ? 3u : 1u);
    const cf_bool     minus = (*whole == '-') ? CF_TRUE : CF_FALSE;
    const cf_u64      most  = (cf_u64)CF_I64_MAX + ((minus != CF_FALSE) ? 1u : 0u);
    cf_u64            acc   = 0u;
    cf_bool           over  = CF_FALSE;
    size_t            i;

    for (i = 0u; i < n; ++i) {
        const int d = cf_text_hex_value((unsigned char)p[i]);

        if (d < 0) {
            continue; /* a '_' */
        }
        if (acc > (CF_U64_MAX >> shift)) {
            over = CF_TRUE;
            break;
        }
        acc = (acc << shift) | (cf_u64)d;
    }
    if ((over == CF_FALSE) && (acc <= most)) {
        if (minus == CF_FALSE) {
            cf_value_int(v, (cf_i64)acc);
        } else {
            cf_value_int(v, (acc > (cf_u64)CF_I64_MAX) ? CF_I64_MIN : -(cf_i64)acc);
        }
        return CF_TRUE;
    }
    if ((s->c.numbers & CF_NUMBERS_TEXT) != 0u) {
        cf_value_text(v, whole, (size_t)(&p[n] - whole));
        return CF_TRUE;
    }
    return cfi_cur_fail_at(&s->c, w, CF_REASON_NUMBER_RANGE,
                           "an integer past 64 bits signed, which a configuration does "
                           "not hold");
}

/* The number at the cursor; of a quiet one only what is written is looked at. */
static cf_bool kd_number(kd_scan* s, cf_bool quiet, kd_item* it) {
    cfi_cur* const c    = &s->c;
    const char*    p    = c->p;
    const size_t   len  = kd_word(p, c->end);
    const size_t   sign = ((*p == '+') || (*p == '-')) ? 1u : 0u;
    size_t         n    = sign;
    size_t         i    = 0u;
    size_t         have = 0u;
    int            base = 10;
    cf_bool        real = CF_FALSE;
    cf_bool        ok;

    if (((n + 1u) < len) && (p[n] == '0')) {
        base = (p[n + 1u] == 'x')
                   ? 16
                   : ((p[n + 1u] == 'o') ? 8 : ((p[n + 1u] == 'b') ? 2 : 10));
    }
    if (base != 10) {
        n += 2u;
        i  = n;
        ok = kd_digits(p, len, base, &n);
    } else {
        ok = kd_digits(p, len, 10, &n);
        if (ok && (n < len) && (p[n] == '.')) {
            real = CF_TRUE;
            ++n;
            ok = kd_digits(p, len, 10, &n);
        }
        if (ok && (n < len) && ((p[n] == 'e') || (p[n] == 'E'))) {
            real = CF_TRUE;
            ++n;
            if ((n < len) && ((p[n] == '+') || (p[n] == '-'))) {
                ++n;
            }
            ok = kd_digits(p, len, 10, &n);
        }
    }
    if (!ok || (n != len)) {
        return cfi_cur_fail_text(c, &it->at, CF_REASON_NUMBER,
                                 "neither a number nor, without quotes, a text,", p,
                                 len);
    }
    cfi_cur_steps(c, len);
    if (quiet != CF_FALSE) {
        return CF_TRUE;
    }
    it->number = CF_TRUE;
    if (base != 10) {
        return kd_radix(s, &it->at, &p[i], n - i, base, &it->v);
    }
    /* Without its '_', and without a '+' before it. */
    i = (*p == '+') ? 1u : 0u;
    if (memchr(p, '_', len) != NULL) {
        for (; i < len; ++i) {
            if ((p[i] != '_') && !cfi_cur_put(c, &s->text, &have, &p[i], 1u)) {
                return CF_FALSE;
            }
        }
        if (!cfi_tree_keep(c, s->text.p, have, &p)) {
            return CF_FALSE;
        }
        return cfi_cur_number(c, &it->at, p, have, real, &it->v);
    }
    return cfi_cur_number(c, &it->at, &p[i], len - i, real, &it->v);
}

/* The keyword at the cursor, on its '#'. */
static cf_bool kd_keyword(kd_scan* s, kd_item* it) {
    cfi_cur* const    c    = &s->c;
    const char* const word = &c->p[1];
    const size_t      n    = kd_word(word, c->end);

    if ((n == 4u) && (memcmp(word, "true", n) == 0)) {
        cf_value_bool(&it->v, CF_TRUE);
    } else if ((n == 5u) && (memcmp(word, "false", n) == 0)) {
        cf_value_bool(&it->v, CF_FALSE);
    } else if ((n == 4u) && (memcmp(word, "null", n) == 0)) {
        cf_value_null(&it->v);
    } else if (((n == 3u) &&
                ((memcmp(word, "inf", n) == 0) || (memcmp(word, "nan", n) == 0))) ||
               ((n == 4u) && (memcmp(word, "-inf", n) == 0))) {
#if CF_WITH_REAL
        if ((c->numbers & CF_NUMBERS_NONFINITE) != 0u) {
            cf_value_real(&it->v, cfi_f64_nonfinite(*word == 'n', *word == '-'));
        } else
#endif
        {
            /* A real of the library is finite, so these are their text (D-62). */
            cf_value_text(&it->v, word, n);
            it->textual = CF_TRUE;
        }
    } else {
        /* Not shown: it may be a secret that lacks its quotes. */
        return cfi_cur_fail_at(c, &it->at, CF_REASON_SYNTAX,
                               "a keyword that KDL does not have");
    }
    cfi_cur_steps(c, n + 1u);
    return CF_TRUE;
}

/* The type annotation at the cursor: read past where it is quiet, for the document may
   say there what it likes, and refused elsewhere. */
static cf_bool kd_type(kd_scan* s, cf_bool quiet) {
    cfi_cur*    c    = &s->c;
    const char* p    = NULL;
    size_t      n    = 0u;
    cf_bool     some = CF_FALSE;
    cfi_spot    w;

    if (!cfi_cur_sees(c, "(")) {
        return CF_TRUE;
    }
    cfi_cur_here(c, &w);
    cfi_cur_step(c);
    if (!kd_within(s, &some) || !kd_string(s, "no name of a type after (", &p, &n) ||
        !kd_within(s, &some)) {
        return CF_FALSE;
    }
    if (!cfi_cur_sees(c, ")")) {
        return kd_unexpected(s, "no ) after the name of a type");
    }
    cfi_cur_step(c);
    if (quiet == CF_FALSE) {
        return cfi_cur_fail_at(
            c, &w, CF_REASON_UNSUPPORTED,
            "a type annotation, which a configuration has no place for");
    }
    return kd_within(s, &some);
}

static void kd_item_start(kd_scan* s, kd_item* it) {
    cf_value_null(&it->v);
    it->textual = CF_FALSE;
    it->number  = CF_FALSE;
    cfi_cur_here(&s->c, &it->at);
}

/* Whether a number is at the cursor, or what has to be one. */
static cf_bool kd_is_number(const kd_scan* s) {
    const char* p = s->c.p;

    if ((p < s->c.end) && ((*p == '+') || (*p == '-'))) {
        ++p;
    }
    return kd_is_digit(p, s->c.end);
}

/* The value at the cursor, a type annotation before it. */
static cf_bool kd_value(kd_scan* s, cf_bool quiet, kd_item* it) {
    const char* p = NULL;
    size_t      n = 0u;

    if (!kd_type(s, quiet)) {
        return CF_FALSE;
    }
    kd_item_start(s, it);
    if (kd_is_number(s) != CF_FALSE) {
        return kd_number(s, quiet, it);
    }
    if (cfi_cur_sees(&s->c, "#") && !kd_is_raw(s)) {
        return kd_keyword(s, it);
    }
    if (!kd_string(s, "no value where one belongs", &p, &n)) {
        return CF_FALSE;
    }
    cf_value_text(&it->v, p, n);
    return CF_TRUE;
}

/* ---- nodes --------------------------------------------------------------------- */

static cf_bool kd_is_quiet(const kd_scan* s, cf_u32 id) {
    return ((s->t.is[id].flags & KD_QUIET) != 0u) ? CF_TRUE : CF_FALSE;
}

static void kd_flag(kd_scan* s, cf_u32 id, unsigned flag) {
    s->t.is[id].flags = (unsigned char)(s->t.is[id].flags | flag);
}

/* A node has arguments and something else. */
static cf_bool kd_both(kd_scan* s, const cfi_spot* w) {
    return cfi_cur_fail_at(&s->c, w, CF_REASON_UNSUPPORTED,
                           "a node with arguments and properties or children, which a "
                           "configuration has no place for");
}

/* The node becomes a table, if it is none, for a property or a node in it. */
static cf_bool kd_table(kd_scan* s, cf_u32 id, const cfi_spot* w) {
    if (s->t.is[id].kind == (unsigned char)CFI_TABLE) {
        return CF_TRUE;
    }
    if (((s->t.is[id].flags & KD_ARG) != 0u) ||
        (s->t.is[id].kind == (unsigned char)CFI_ARRAY)) {
        return kd_both(s, w);
    }
    return cfi_tree_turn(&s->t, id, CFI_TABLE);
}

/* An argument of the node: its value, or one more of an array. */
static cf_bool kd_argument(kd_scan* s, const kd_item* it) {
    cfi_node* x  = &s->t.is[s->node];
    cf_u32    id = 0u;

    if (x->kind == (unsigned char)CFI_TABLE) {
        return kd_both(s, &it->at);
    }
    if ((x->kind == (unsigned char)CFI_SCALAR) && ((x->flags & KD_ARG) == 0u)) {
        x->v       = it->v;
        x->textual = it->textual;
        x->number  = (it->number != CF_FALSE) ? 1u : 0u;
        x->at      = it->at;
        kd_flag(s, s->node, KD_ARG);
        return CF_TRUE;
    }
    if (x->kind == (unsigned char)CFI_SCALAR) {
        const cf_value v       = x->v;
        const cf_bool  textual = x->textual;
        const cf_bool  number  = (x->number != 0u) ? CF_TRUE : CF_FALSE;
        const cfi_spot at      = x->at;

        if (!cfi_tree_turn(&s->t, s->node, CFI_ARRAY) ||
            !cfi_tree_add(&s->t, s->node, CFI_SCALAR, NULL, 0u, &at, &id)) {
            return CF_FALSE;
        }
        s->t.is[id].v       = v;
        s->t.is[id].textual = textual;
        s->t.is[id].number  = (number != CF_FALSE) ? 1u : 0u;
    }
    if (!cfi_tree_add(&s->t, s->node, CFI_SCALAR, NULL, 0u, &it->at, &id)) {
        return CF_FALSE;
    }
    s->t.is[id].v       = it->v;
    s->t.is[id].textual = it->textual;
    s->t.is[id].number  = (it->number != CF_FALSE) ? 1u : 0u;
    return CF_TRUE;
}

/* A property of the node; of two with one name the later stands. */
static cf_bool kd_property(kd_scan* s, const cfi_spot* w, const char* name, size_t nlen,
                           const kd_item* it) {
    cf_u32 id = 0u;

    if (!kd_table(s, s->node, w) ||
        !cfi_tree_add(&s->t, s->node, CFI_SCALAR, name, nlen, &it->at, &id)) {
        return CF_FALSE;
    }
    s->t.is[id].v       = it->v;
    s->t.is[id].textual = it->textual;
    s->t.is[id].number  = (it->number != CF_FALSE) ? 1u : 0u;
    kd_flag(s, id, KD_PROP);
    return CF_TRUE;
}

/* The argument or the property at the cursor. */
static cf_bool kd_entry(kd_scan* s, cf_bool quiet) {
    cfi_cur*    c    = &s->c;
    const char* name = NULL;
    size_t      nlen = 0u;
    kd_item     it;
    cfi_spot    w;

    kd_item_start(s, &it);
    w = it.at;
    if (cfi_cur_sees(c, "(") || kd_is_number(s) ||
        (cfi_cur_sees(c, "#") && !kd_is_raw(s))) {
        return (kd_value(s, quiet, &it) && ((quiet != CF_FALSE) || kd_argument(s, &it)))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    if (!kd_string(s, "neither an argument, a property nor a block,", &name, &nlen) ||
        !kd_within(s, &s->spaced)) {
        return CF_FALSE;
    }
    if (!cfi_cur_sees(c, "=")) {
        cf_value_text(&it.v, name, nlen);
        return ((quiet != CF_FALSE) || kd_argument(s, &it)) ? CF_TRUE : CF_FALSE;
    }
    cfi_cur_step(c);
    if (!kd_within(s, &s->spaced)) {
        return CF_FALSE;
    }
    s->spaced = CF_FALSE;
    return (kd_value(s, quiet, &it) &&
            ((quiet != CF_FALSE) || kd_property(s, &w, name, nlen, &it)))
               ? CF_TRUE
               : CF_FALSE;
}

/* A block that is commented out, its brace at the cursor. */
static cf_bool kd_quiet_block(kd_scan* s) {
    cf_u32   id = 0u;
    cfi_spot w;

    cfi_cur_here(&s->c, &w);
    if (!cfi_tree_add(&s->t, s->node, CFI_TABLE, NULL, 0u, &w, &id)) {
        return CF_FALSE;
    }
    s->t.is[id].dead  = CF_TRUE;
    s->t.is[id].flags = (unsigned char)(KD_QUIET | KD_BLOCK);
    kd_flag(s, s->node, KD_LATE);
    s->open = id;
    s->node = 0u;
    cfi_cur_step(&s->c);
    return CF_TRUE;
}

/* What follows a node's name, its entries and its block: the next of them, or its
   end. */
static cf_bool kd_rest(kd_scan* s) {
    cfi_cur*       c     = &s->c;
    const unsigned flags = s->t.is[s->node].flags;
    cf_bool        quiet = kd_is_quiet(s, s->node);
    cf_bool        some  = CF_FALSE;
    size_t         n;

    if (!kd_within(s, &some)) {
        return CF_FALSE;
    }
    some      = ((some != CF_FALSE) || (s->spaced != CF_FALSE)) ? CF_TRUE : CF_FALSE;
    s->spaced = CF_FALSE;
    n         = kd_newline(c->p, c->end);
    if ((c->p >= c->end) || (n != 0u) || cfi_cur_sees(c, ";") || cfi_cur_sees(c, "}") ||
        cfi_cur_sees(c, "//")) {
        if (cfi_cur_sees(c, "//") != CF_FALSE) {
            kd_line_comment(s);
            n = kd_newline(c->p, c->end);
        } else if (cfi_cur_sees(c, ";") != CF_FALSE) {
            n = 1u;
        } else {
            /* the brace is the block's that the node is in */
        }
        cfi_cur_steps(c, n);
        s->node = 0u;
        return CF_TRUE;
    }
    if (cfi_cur_sees(c, "/-") != CF_FALSE) {
        cfi_cur_steps(c, 2u);
        if (!kd_between(s)) {
            return CF_FALSE;
        }
        if (cfi_cur_sees(c, "{") != CF_FALSE) {
            return kd_quiet_block(s);
        }
        quiet = CF_TRUE;
        some  = CF_TRUE;
    }
    if ((flags & KD_DONE) != 0u) {
        return kd_unexpected(s, "something after a node's block,");
    }
    if (cfi_cur_sees(c, "{") != CF_FALSE) {
        cfi_cur_step(c);
        s->open = s->node;
        s->node = 0u;
        return CF_TRUE;
    }
    if ((flags & KD_LATE) != 0u) {
        return kd_unexpected(s, "an entry after a block that is commented out,");
    }
    return (some != CF_FALSE) ? kd_entry(s, quiet)
                              : cfi_cur_fail(c, CF_REASON_SYNTAX, kd_no_space);
}

/* The block that is open ends, its brace read: the node that it is of goes on. */
static void kd_close(kd_scan* s) {
    const cf_u32 id = s->open;

    s->node = id;
    if ((s->t.is[id].flags & KD_BLOCK) != 0u) {
        s->node = s->t.is[id].parent;
    } else {
        kd_flag(s, id, KD_DONE);
    }
    s->open = s->t.is[s->node].parent;
}

/* The node that is named, in the block that is open; the block's own node becomes a
   table with it. */
static cf_bool kd_named(kd_scan* s, const char* name, size_t nlen, cf_bool quiet,
                        const cfi_spot* w) {
    cf_u32 old = 0u;
    cf_u32 id  = 0u;

    if (quiet == CF_FALSE) {
        if ((s->open != 0u) && !kd_table(s, s->open, w)) {
            return CF_FALSE;
        }
        old = cfi_tree_find(&s->t, s->open, name, nlen);
    } else if (kd_is_quiet(s, s->open) &&
               (s->t.is[s->open].kind != (unsigned char)CFI_TABLE)) {
        /* So that the depth of what is commented out has its bound as well. */
        if (!cfi_tree_turn(&s->t, s->open, CFI_TABLE)) {
            return CF_FALSE;
        }
    } else {
        /* commented out in a block that is not */
    }
    if ((old != 0u) && ((s->t.is[old].flags & KD_PROP) != 0u)) {
        return cfi_cur_fail_text(&s->c, w, CF_REASON_DUPLICATE_KEY,
                                 "a property and a child of one name,", name, nlen);
    }
    if (old != 0u) {
        cfi_tree_replace(&s->t, old, CFI_SCALAR);
    }
    if (!cfi_tree_add(&s->t, s->open, CFI_SCALAR, (quiet != CF_FALSE) ? NULL : name,
                      (quiet != CF_FALSE) ? 0u : nlen, w, &id)) {
        return CF_FALSE;
    }
    cf_value_null(&s->t.is[id].v);
    if (quiet != CF_FALSE) {
        s->t.is[id].dead = CF_TRUE;
        kd_flag(s, id, KD_QUIET);
    }
    s->node   = id;
    s->spaced = CF_FALSE;
    return CF_TRUE;
}

/* The next node of the block that is open, or the block's end. */
static cf_bool kd_node(kd_scan* s, cf_bool* done) {
    cfi_cur*    c     = &s->c;
    cf_bool     quiet = kd_is_quiet(s, s->open);
    const char* name  = NULL;
    size_t      nlen  = 0u;
    cfi_spot    w;

    if (!kd_between(s)) {
        return CF_FALSE;
    }
    if (c->p >= c->end) {
        *done = CF_TRUE;
        return (s->open == 0u)
                   ? CF_TRUE
                   : cfi_cur_fail_at(c, &s->t.is[s->open].at, CF_REASON_TRUNCATED,
                                     "a node whose block does not end");
    }
    if (cfi_cur_sees(c, "}") != CF_FALSE) {
        if (s->open == 0u) {
            return cfi_cur_fail(c, CF_REASON_SYNTAX, "a } that closes nothing");
        }
        cfi_cur_step(c);
        kd_close(s);
        return CF_TRUE;
    }
    if (cfi_cur_sees(c, "/-") != CF_FALSE) {
        cfi_cur_steps(c, 2u);
        quiet = CF_TRUE;
        if (!kd_between(s)) {
            return CF_FALSE;
        }
    }
    if (!kd_type(s, quiet)) {
        return CF_FALSE;
    }
    cfi_cur_here(c, &w);
    return (kd_string(s, "no name of a node where one belongs,", &name, &nlen) &&
            kd_named(s, name, nlen, quiet, &w))
               ? CF_TRUE
               : CF_FALSE;
}

/* The document says at its start that it is of version 1. */
static cf_bool kd_is_version_1(const kd_scan* s) {
    const char* const end = s->c.end;
    const char*       p   = s->c.p;
    size_t            gap;

    if (!cfi_cur_sees(&s->c, "/-")) {
        return CF_FALSE;
    }
    p = &p[2];
    p = &p[kd_indent(p, end)];
    if (((size_t)(end - p) < 13u) || (memcmp(p, "kdl-version", 11u) != 0)) {
        return CF_FALSE;
    }
    p   = &p[11];
    gap = kd_indent(p, end);
    p   = &p[gap];
    if ((gap == 0u) || (p >= end) || (*p != '1')) {
        return CF_FALSE;
    }
    p = &p[1];
    p = &p[kd_indent(p, end)];
    return ((p >= end) || (kd_newline(p, end) != 0u)) ? CF_TRUE : CF_FALSE;
}

static cf_bool kd_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    kd_scan  s;
    cfi_spot w;
    cf_bool  done = CF_FALSE;

    (void)memset(&s, 0, sizeof s);
    cfi_cur_open(&s.c, in, out, "<kdl>", err);
    cfi_cur_here(&s.c, &w);
    if (kd_is_version_1(&s) != CF_FALSE) {
        return cfi_cur_fail(&s.c, CF_REASON_UNSUPPORTED, "KDL version 1 is not read");
    }
    if (!kd_checked(&s) || !cfi_tree_open(&s.t, &s.c, &w)) {
        return CF_FALSE;
    }
    while (done == CF_FALSE) {
        if ((s.node != 0u) ? !kd_rest(&s) : !kd_node(&s, &done)) {
            return CF_FALSE;
        }
    }
    return cfi_tree_emit(&s.t);
}

#if CF_WITH_EMIT
const cf_codec cf_codec_kdl = {sizeof(cf_codec),
                               "kdl",
                               ".kdl",
                               CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_TYPED |
                                   CF_CODEC_ARRAYS,
                               kd_decode,
                               cfi_kdl_encoder,
                               sizeof(kdl_enc),
                               NULL,
                               NULL,
                               NULL,
                               NULL};
#else
const cf_codec cf_codec_kdl = {sizeof(cf_codec),
                               "kdl",
                               ".kdl",
                               CF_CODEC_READ | CF_CODEC_TYPED | CF_CODEC_ARRAYS,
                               kd_decode,
                               NULL,
                               0,
                               NULL,
                               NULL,
                               NULL,
                               NULL};
#endif

#endif /* CF_WITH_KDL */
