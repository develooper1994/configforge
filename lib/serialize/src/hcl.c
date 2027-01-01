/*
 * hcl.c - HashiCorp's configuration language, HCL 2's native syntax
 * (hclsyntax/spec.md), read as far as it is values (D-144). C89.
 *
 * A body is attributes, `name = value`, and blocks, `type "label" { body }`. An
 * attribute is a member; a block is a table in the table of its label in the table of
 * its type. A value is a number, true, false, null, a string, a heredoc, a list or an
 * object. What would have to be computed - a variable, a call, an operator, a string
 * with a template in it - is refused by name at its place, for a configuration has
 * values and no code.
 *
 * HCL's own rule is that a body has an attribute once; it is kept. A block of the same
 * type and labels twice is a list to the programs that read it, and has no one shape
 * here, so it is refused as well.
 *
 * The document is read into a tree (treescan.c), because the blocks of one type may
 * stand apart from each other, and is given to the sink from there. Nothing recurses:
 * the container that is open is a node, and what was open before it is its parent.
 */

#include "braces_internal.h"
#include "codecs_internal.h"
#include "treescan_internal.h"
#include "window_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_HCL

/* Flags of a node. OPEN: its closing brace is still to come. */
#define HC_OPEN 1u
#define HC_BODY 2u  /* a block, not a value */
#define HC_LINE 4u  /* a block that is written on one line */
#define HC_VALUE 8u /* a value was read, and what may follow it did not */
#define HC_READ 16u /* a block whose own body was read, not only a label's table */

typedef struct hc_scan {
    cfi_cur    c;
    cfi_tree   t;
    cfi_gather text;
    cf_u32     open; /* the container that is read */
} hc_scan;

/* Letters after a backslash in a quoted string. */
static const cf_text_esc_simple hc_simple[] = {{'n', 10}, {'r', 13},  {'t', 9},
                                               {'"', 34}, {'\\', 92}, {0, 0}};
static const cf_text_esc_family hc_family = {hc_simple,        "",        "u", "U", 0u,
                                             CF_ESC_AT_LETTER, CF_NL_NONE};

static const char hc_expression[] =
    "an expression, which a configuration reads as its value and not as code; a "
    "text needs quotes";
static const char hc_template[] =
    "a template, which needs evaluating; $${ and %%{ write ${ and %{ as they are";

static cf_bool hc_is_digit(char c) {
    return ((c >= '0') && (c <= '9')) ? CF_TRUE : CF_FALSE;
}

static cf_bool hc_is_letter(char c) {
    return (((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z')) || (c == '_'))
               ? CF_TRUE
               : CF_FALSE;
}

/* The length of the name at the cursor, 0 when there is none. */
static size_t hc_name_len(const hc_scan* s) {
    const size_t left = (size_t)(s->c.end - s->c.p);
    size_t       n    = 0u;

    if ((left != 0u) && hc_is_letter(*s->c.p)) {
        n = 1u;
        while ((n < left) && (hc_is_letter(s->c.p[n]) || hc_is_digit(s->c.p[n]) ||
                              (s->c.p[n] == '-'))) {
            ++n;
        }
    }
    return n;
}

/* The expression at the cursor is code. It is not shown: it may be a secret that lacks
   its quotes. */
static cf_bool hc_code(hc_scan* s) {
    return cfi_cur_fail(&s->c, CF_REASON_UNSUPPORTED, hc_expression);
}

/* Past blanks and comments, and past line breaks where `lines` says that they mean
   nothing; *broke, whether there was one. */
static cf_bool hc_blanks(hc_scan* s, cf_bool lines, cf_bool* broke) {
    cfi_cur* c = &s->c;

    *broke = CF_FALSE;
    while (c->p < c->end) {
        if ((*c->p == '#') || cfi_cur_sees(c, "//")) {
            cfi_cur_line(c);
        } else if (cfi_cur_sees(c, "/*") != CF_FALSE) {
            cfi_spot w;

            cfi_cur_here(c, &w);
            cfi_cur_steps(c, 2u);
            while ((c->p < c->end) && !cfi_cur_sees(c, "*/")) {
                cfi_cur_step(c);
            }
            if (c->p >= c->end) {
                return cfi_cur_fail_at(c, &w, CF_REASON_TRUNCATED,
                                       "a comment that does not end");
            }
            cfi_cur_steps(c, 2u);
        } else if ((*c->p == ' ') || (*c->p == '\t') || cfi_cur_sees(c, "\r\n")) {
            cfi_cur_step(c);
        } else if (*c->p == '\n') {
            *broke = CF_TRUE;
            if (lines == CF_FALSE) {
                break;
            }
            cfi_cur_step(c);
        } else {
            break;
        }
    }
    return CF_TRUE;
}

/* What is written with a '$' or a '%' at the cursor in a string: itself, the two bytes
   of a template that is written as it is, or a template, which is refused. */
static cf_bool hc_dollar(hc_scan* s, size_t* have) {
    const char c = *s->c.p;

    if ((cfi_cur_sees(&s->c, "$${")) || (cfi_cur_sees(&s->c, "%%{"))) {
        cfi_cur_step(&s->c);
        cfi_cur_steps(&s->c, 2u);
        return cfi_cur_put(&s->c, &s->text, have, (c == '$') ? "${" : "%{", 2u);
    }
    if ((cfi_cur_sees(&s->c, "${")) || (cfi_cur_sees(&s->c, "%{"))) {
        return cfi_cur_fail(&s->c, CF_REASON_UNSUPPORTED, hc_template);
    }
    cfi_cur_step(&s->c);
    return cfi_cur_put(&s->c, &s->text, have, &c, 1u);
}

/* The first `b` of the `n` bytes at `p`, or n. */
static size_t hc_before(const char* p, size_t n, char b) {
    const char* const at = (n != 0u) ? (const char*)memchr(p, (int)b, n) : NULL;

    return (at != NULL) ? (size_t)(at - p) : n;
}

/* How many bytes at the cursor a string has as they are. A piece at a time, so that a
   string of nothing but dollars costs each of them no more than one. */
static size_t hc_plain(const cfi_cur* c) {
    const size_t left = (size_t)(c->end - c->p);
    size_t       n    = 0u;

    while (n < left) {
        const char* const p    = &c->p[n];
        const size_t      most = ((left - n) < 256u) ? (left - n) : 256u;
        const size_t      run =
            hc_before(p, hc_before(p, cf_text_plain(p, most, '"'), '$'), '%');

        n += run;
        if (run < most) {
            break;
        }
    }
    return n;
}

/* The quoted string at the cursor: a slice of the document where nothing in it stands
   for something else, and otherwise bytes that stay. */
static cf_bool hc_string(hc_scan* s, const char** p, size_t* len) {
    cfi_cur* c = &s->c;
    cfi_spot w;
    size_t   have = 0u;

    cfi_cur_here(c, &w);
    cfi_cur_step(c);
    for (;;) {
        const size_t left = (size_t)(c->end - c->p);
        const size_t n    = hc_plain(c);

        if ((have == 0u) && (n < left) && (c->p[n] == '"') && (c->p == &w.at[1])) {
            *p   = c->p;
            *len = n;
            cfi_cur_past(c, n + 1u);
            return CF_TRUE;
        }
        if (!cfi_cur_put(c, &s->text, &have, c->p, n)) {
            return CF_FALSE;
        }
        cfi_cur_past(c, n);
        if (c->p >= c->end) {
            return cfi_cur_fail_at(c, &w, CF_REASON_TRUNCATED,
                                   "a string that does not end");
        }
        if (*c->p == '"') {
            break;
        }
        if (*c->p == '\\') {
            cfi_cur_step(c);
            if (!cfi_cur_escape(c, &hc_family, &s->text, &have)) {
                return CF_FALSE;
            }
        } else if ((*c->p == '$') || (*c->p == '%')) {
            if (!hc_dollar(s, &have)) {
                return CF_FALSE;
            }
        } else if ((*c->p == '\n') || (*c->p == '\r')) {
            return cfi_cur_fail_at(c, &w, CF_REASON_SYNTAX,
                                   "a string that does not end on its line");
        } else {
            /* Another control stands for itself. */
            const char b = *c->p;

            cfi_cur_step(c);
            if (!cfi_cur_put(c, &s->text, &have, &b, 1u)) {
                return CF_FALSE;
            }
        }
    }
    cfi_cur_step(c);
    *len = have;
    return cfi_tree_keep(c, s->text.p, have, p);
}

/* How many blanks begin the line at `p`; CF_FALSE for a line of nothing else, which
   says nothing of how far the others are indented. */
static cf_bool hc_indent(const char* p, const char* end, size_t* blanks) {
    size_t n = 0u;

    while ((&p[n] < end) && ((p[n] == ' ') || (p[n] == '\t') || (p[n] == '\r'))) {
        ++n;
    }
    *blanks = n;
    return ((&p[n] < end) && (p[n] != '\n')) ? CF_TRUE : CF_FALSE;
}

/* Whether the line at `p` is the heredoc's last: blanks and its word alone, and a
   line's end, which HashiCorp's reader wants as well. */
static cf_bool hc_is_last(const char* p, const char* end, const char* word, size_t n,
                          size_t* blanks) {
    const size_t left = (size_t)(end - p);
    size_t       i;

    (void)hc_indent(p, end, blanks);
    i = *blanks;
    if (((left - i) < n) || (memcmp(&p[i], word, n) != 0)) {
        return CF_FALSE;
    }
    i += n;
    while ((i < left) && ((p[i] == ' ') || (p[i] == '\t') || (p[i] == '\r'))) {
        ++i;
    }
    return ((i < left) && (p[i] == '\n')) ? CF_TRUE : CF_FALSE;
}

/* Where the line after the one at `p` begins, or the end. */
static const char* hc_next_line(const char* p, const char* end) {
    const char* nl = (const char*)memchr(p, '\n', (size_t)(end - p));

    return (nl != NULL) ? &nl[1] : end;
}

/* The heredoc at the cursor, "<<": its lines, each with its break. Of "<<-", the blanks
   that all of them begin with are left out. */
static cf_bool hc_heredoc(hc_scan* s, const char** p, size_t* len) {
    cfi_cur*    c      = &s->c;
    cf_bool     flush  = CF_FALSE;
    size_t      least  = ~(size_t)0;
    size_t      have   = 0u;
    size_t      blanks = 0u;
    size_t      n;
    const char* word;
    const char* line;
    cfi_spot    w;

    cfi_cur_here(c, &w);
    cfi_cur_steps(c, 2u);
    if ((c->p < c->end) && (*c->p == '-')) {
        flush = CF_TRUE;
        cfi_cur_step(c);
    }
    word = c->p;
    n    = hc_name_len(s);
    cfi_cur_steps(c, n);
    if (cfi_cur_sees(c, "\r\n") != CF_FALSE) {
        cfi_cur_step(c);
    }
    if ((n == 0u) || (c->p >= c->end) || (*c->p != '\n')) {
        return cfi_cur_fail_at(
            c, &w, CF_REASON_SYNTAX,
            "a heredoc is << and a word, alone at the end of a line");
    }
    cfi_cur_step(c);
    line = c->p;
    while ((line < c->end) && !hc_is_last(line, c->end, word, n, &blanks)) {
        if (hc_indent(line, c->end, &blanks) && (blanks < least)) {
            least = blanks;
        }
        line = hc_next_line(line, c->end);
    }
    if (line >= c->end) {
        return cfi_cur_fail_at(c, &w, CF_REASON_TRUNCATED,
                               "a heredoc that does not end");
    }
    while (c->p < line) {
        const char* next = hc_next_line(c->p, line);

        if ((flush != CF_FALSE) && hc_indent(c->p, line, &blanks)) {
            cfi_cur_steps(c, least);
        }
        while (c->p < next) {
            size_t k = 0u;

            while ((&c->p[k] < next) && (c->p[k] != '$') && (c->p[k] != '%')) {
                ++k;
            }
            if (!cfi_cur_put(c, &s->text, &have, c->p, k)) {
                return CF_FALSE;
            }
            cfi_cur_steps(c, k);
            if ((c->p < next) && !hc_dollar(s, &have)) {
                return CF_FALSE;
            }
        }
    }
    (void)hc_is_last(line, c->end, word, n, &blanks);
    cfi_cur_steps(c, blanks + n);
    *len = have;
    return cfi_tree_keep(c, (s->text.p != NULL) ? s->text.p : "", have, p);
}

/* The number at the cursor, a '-' before it read past or not. */
static cf_bool hc_number(hc_scan* s, const cfi_spot* w, cf_value* v) {
    const char*  p    = s->c.p;
    const size_t left = (size_t)(s->c.end - p);
    cf_bool      real = CF_FALSE;
    size_t       n    = (*p == '-') ? 1u : 0u;

    while ((n < left) && hc_is_digit(p[n])) {
        ++n;
    }
    if (((n + 1u) < left) && (p[n] == '.') && hc_is_digit(p[n + 1u])) {
        real = CF_TRUE;
        ++n;
        while ((n < left) && hc_is_digit(p[n])) {
            ++n;
        }
    }
    if ((n < left) && ((p[n] == 'e') || (p[n] == 'E'))) {
        size_t k = n + 1u;

        if ((k < left) && ((p[k] == '+') || (p[k] == '-'))) {
            ++k;
        }
        if ((k < left) && hc_is_digit(p[k])) {
            real = CF_TRUE;
            while ((k < left) && hc_is_digit(p[k])) {
                ++k;
            }
            n = k;
        }
    }
    cfi_cur_steps(&s->c, n);
    return cfi_cur_number(&s->c, w, p, n, real, v);
}

/* The value at the cursor as the member `name`, or the next of a list: a scalar is
   read, a container opened. */
static cf_bool hc_value(hc_scan* s, const char* name, size_t nlen) {
    cfi_cur*     c    = &s->c;
    const size_t left = (size_t)(c->end - c->p);
    const char   b    = *((left != 0u) ? c->p : "");
    const size_t word = hc_name_len(s);
    cfi_kind     kind = CFI_SCALAR;
    const char*  p    = NULL;
    size_t       len  = 0u;
    cf_u32       id   = 0u;
    cf_bool      num  = CF_FALSE;
    cf_value     v;
    cfi_spot     w;

    cfi_cur_here(c, &w);
    cf_value_null(&v);
    if ((left == 0u) || (b == '\n') || (b == '}') || (b == ']') || (b == ',')) {
        return cfi_cur_fail_at(c, &w,
                               (left == 0u) ? CF_REASON_TRUNCATED : CF_REASON_SYNTAX,
                               "no value where one belongs");
    }
    if ((b == '[') || (b == '{')) {
        kind = (b == '[') ? CFI_ARRAY : CFI_TABLE;
        cfi_cur_step(c);
    } else if (b == '"') {
        if (!hc_string(s, &p, &len)) {
            return CF_FALSE;
        }
        cf_value_text(&v, p, len);
    } else if (cfi_cur_sees(c, "<<") != CF_FALSE) {
        if (!hc_heredoc(s, &p, &len)) {
            return CF_FALSE;
        }
        cf_value_text(&v, p, len);
    } else if (hc_is_digit(b) || ((b == '-') && (left > 1u) && hc_is_digit(c->p[1]))) {
        if (!hc_number(s, &w, &v)) {
            return CF_FALSE;
        }
        num = CF_TRUE;
    } else if ((word == 4u) && (memcmp(c->p, "true", 4u) == 0)) {
        cf_value_bool(&v, CF_TRUE);
        cfi_cur_steps(c, word);
    } else if ((word == 5u) && (memcmp(c->p, "false", 5u) == 0)) {
        cf_value_bool(&v, CF_FALSE);
        cfi_cur_steps(c, word);
    } else if ((word == 4u) && (memcmp(c->p, "null", 4u) == 0)) {
        cfi_cur_steps(c, word);
    } else {
        return hc_code(s);
    }
    if (!cfi_tree_add(&s->t, s->open, kind, name, nlen, &w, &id)) {
        return CF_FALSE;
    }
    s->t.is[id].v      = v;
    s->t.is[id].number = (num != CF_FALSE) ? 1u : 0u;
    if (kind != CFI_SCALAR) {
        s->t.is[id].flags = HC_OPEN;
        s->open           = id;
    } else {
        s->t.is[s->open].flags = (unsigned char)(s->t.is[s->open].flags | HC_VALUE);
    }
    return CF_TRUE;
}

/* The container that is open closes, its brace read: the one around it goes on, past
   the tables of a block's labels. */
static void hc_close(hc_scan* s) {
    cf_u32 i = s->open;

    s->t.is[i].flags =
        (unsigned char)(s->t.is[i].flags & (unsigned)~(HC_OPEN | HC_LINE | HC_VALUE));
    do {
        i = s->t.is[i].parent;
    } while ((i != 0u) && ((s->t.is[i].flags & HC_OPEN) == 0u));
    s->open          = i;
    s->t.is[i].flags = (unsigned char)(s->t.is[i].flags | HC_VALUE);
}

/* A label, or the type before it: the table of that name in `in`, made when it is not
   there. */
static cf_bool hc_table(hc_scan* s, cf_u32 in, const char* name, size_t nlen,
                        const cfi_spot* w, cf_u32* id) {
    *id = cfi_tree_find(&s->t, in, name, nlen);
    if (*id == 0u) {
        return cfi_tree_add(&s->t, in, CFI_TABLE, name, nlen, w, id);
    }
    if ((s->t.is[*id].flags & HC_BODY) == 0u) {
        return cfi_cur_fail_text(&s->c, w, CF_REASON_STRUCTURE,
                                 "an attribute and a block of one name,", name, nlen);
    }
    return CF_TRUE;
}

/* The block whose type was read: its labels, and its body opened. */
static cf_bool hc_block(hc_scan* s, const char* name, size_t nlen, const cfi_spot* w) {
    cfi_cur* c     = &s->c;
    cf_u32   id    = 0u;
    cf_bool  broke = CF_FALSE;

    if (!hc_table(s, s->open, name, nlen, w, &id)) {
        return CF_FALSE;
    }
    for (;;) {
        const char* label = c->p;
        size_t      len   = hc_name_len(s);
        cf_u32      inner = 0u;
        cfi_spot    at;

        s->t.is[id].flags = (unsigned char)(s->t.is[id].flags | HC_BODY);
        cfi_cur_here(c, &at);
        if (cfi_cur_sees(c, "{") != CF_FALSE) {
            break;
        }
        if (len != 0u) {
            cfi_cur_steps(c, len);
        } else if (!cfi_cur_sees(c, "\"")) {
            return cfi_cur_fail(
                c, CF_REASON_SYNTAX,
                "neither = and a value nor a block's labels and { after "
                "a name");
        } else if (!hc_string(s, &label, &len)) {
            return CF_FALSE;
        } else {
            /* a quoted label */
        }
        if (!hc_table(s, id, label, len, &at, &inner)) {
            return CF_FALSE;
        }
        id = inner;
        if (!hc_blanks(s, CF_FALSE, &broke)) {
            return CF_FALSE;
        }
    }
    cfi_cur_step(c);
    /* A body that was closed has been read; the tables of labels have none. */
    if ((s->t.is[id].flags & HC_READ) != 0u) {
        return cfi_cur_fail_text(c, w, CF_REASON_DUPLICATE_KEY,
                                 "a block defined twice, with the same labels,", name,
                                 nlen);
    }
    s->t.is[id].flags = (unsigned char)(HC_OPEN | HC_BODY | HC_READ);
    s->open           = id;
    if (!hc_blanks(s, CF_FALSE, &broke)) {
        return CF_FALSE;
    }
    if (broke == CF_FALSE) {
        s->t.is[id].flags = (unsigned char)(s->t.is[id].flags | HC_LINE);
    }
    return CF_TRUE;
}

/* An attribute's name was read, and the '=' after it is at the cursor. */
static cf_bool hc_attribute(hc_scan* s, const char* name, size_t nlen,
                            const cfi_spot* w) {
    const cf_u32 old   = cfi_tree_find(&s->t, s->open, name, nlen);
    cf_bool      broke = CF_FALSE;

    if (old != 0u) {
        return ((s->t.is[old].flags & HC_BODY) != 0u)
                   ? cfi_cur_fail_text(&s->c, w, CF_REASON_STRUCTURE,
                                       "an attribute and a block of one name,", name,
                                       nlen)
                   : cfi_cur_fail_text(&s->c, w, CF_REASON_DUPLICATE_KEY,
                                       "an attribute defined twice,", name, nlen);
    }
    cfi_cur_step(&s->c);
    return (hc_blanks(s, CF_FALSE, &broke) && hc_value(s, name, nlen)) ? CF_TRUE
                                                                       : CF_FALSE;
}

/* What stands after a value or a block in a body: a line's end, or the brace that
   closes a block written on one line. */
static cf_bool hc_after(hc_scan* s) {
    cfi_cur*      c    = &s->c;
    cfi_node*     body = &s->t.is[s->open];
    const cf_bool line = ((body->flags & HC_LINE) != 0u) ? CF_TRUE : CF_FALSE;
    const cf_bool shut = cfi_cur_sees(c, "}");

    if ((line != CF_FALSE) && (shut != CF_FALSE)) {
        cfi_cur_step(c);
        hc_close(s);
        return CF_TRUE;
    }
    if (line != CF_FALSE) {
        return cfi_cur_fail(
            c, CF_REASON_SYNTAX,
            "a block that is written on one line has one attribute, and "
            "ends there");
    }
    if (*c->p == '\n') {
        body->flags = (unsigned char)(body->flags & (unsigned)~HC_VALUE);
        return CF_TRUE;
    }
    if ((shut != CF_FALSE) || (*c->p == '"') || (*c->p == ',') ||
        (hc_name_len(s) != 0u)) {
        return cfi_cur_fail(c, CF_REASON_SYNTAX,
                            "a line that goes on after its attribute or block");
    }
    return hc_code(s);
}

/* The next of a body: an attribute, a block, or its end. */
static cf_bool hc_body(hc_scan* s, cf_bool* done) {
    cfi_cur*       c     = &s->c;
    const unsigned flags = s->t.is[s->open].flags;
    cf_bool        broke = CF_FALSE;
    const char*    name;
    size_t         n;
    cfi_spot       w;

    if (!hc_blanks(s, ((flags & HC_VALUE) == 0u) ? CF_TRUE : CF_FALSE, &broke)) {
        return CF_FALSE;
    }
    cfi_cur_here(c, &w);
    if (c->p >= c->end) {
        *done = CF_TRUE;
        return (s->open == 0u)
                   ? CF_TRUE
                   : cfi_cur_fail_at(c, &s->t.is[s->open].at, CF_REASON_TRUNCATED,
                                     "a block that does not end");
    }
    if ((flags & HC_VALUE) != 0u) {
        return hc_after(s);
    }
    if (*c->p == '}') {
        if (s->open == 0u) {
            return cfi_cur_fail(c, CF_REASON_SYNTAX, "a } that closes nothing");
        }
        cfi_cur_step(c);
        hc_close(s);
        return CF_TRUE;
    }
    name = c->p;
    n    = hc_name_len(s);
    if (n == 0u) {
        return cfi_cur_fail(c,
                            ((unsigned char)*c->p >= 0x80u) ? CF_REASON_UNSUPPORTED
                                                            : CF_REASON_SYNTAX,
                            ((unsigned char)*c->p >= 0x80u)
                                ? "an identifier with a letter past ASCII"
                                : "no name of an attribute or a block where one "
                                  "belongs");
    }
    cfi_cur_steps(c, n);
    if (!hc_blanks(s, CF_FALSE, &broke)) {
        return CF_FALSE;
    }
    if (cfi_cur_sees(c, "=") && !cfi_cur_sees(c, "==")) {
        return hc_attribute(s, name, n, &w);
    }
    if ((flags & HC_LINE) != 0u) {
        return cfi_cur_fail(
            c, CF_REASON_SYNTAX,
            "a block that is written on one line has one attribute, and "
            "ends there");
    }
    return hc_block(s, name, n, &w);
}

/* The next member of an object at the cursor. */
static cf_bool hc_member(hc_scan* s) {
    cfi_cur*    c     = &s->c;
    cf_bool     broke = CF_FALSE;
    const char* name  = c->p;
    size_t      n     = hc_name_len(s);
    cf_u32      old;
    cfi_spot    w;

    cfi_cur_here(c, &w);
    if ((n == 3u) && (memcmp(name, "for", 3u) == 0) && (s->t.is[s->open].first == 0u)) {
        return hc_code(s); /* what begins an object that is computed */
    }
    if (n != 0u) {
        cfi_cur_steps(c, n);
    } else if (*c->p != '"') {
        return hc_code(s);
    } else if (!hc_string(s, &name, &n)) {
        return CF_FALSE;
    } else {
        /* a quoted name */
    }
    if (!hc_blanks(s, CF_FALSE, &broke)) {
        return CF_FALSE;
    }
    if (c->p >= c->end) {
        return cfi_cur_fail_at(c, &w, CF_REASON_TRUNCATED, "a name without its value");
    }
    if (((*c->p != '=') && (*c->p != ':')) || cfi_cur_sees(c, "==")) {
        return hc_code(s);
    }
    cfi_cur_step(c);
    if (!hc_blanks(s, CF_FALSE, &broke)) {
        return CF_FALSE;
    }
    /* Of two members of a name the later is the object's. */
    old = cfi_tree_find(&s->t, s->open, name, n);
    if (old != 0u) {
        cfi_tree_replace(&s->t, old,
                         (cfi_cur_sees(c, "[") || cfi_cur_sees(c, "{")) ? CFI_TABLE
                                                                        : CFI_SCALAR);
    }
    return hc_value(s, name, n);
}

/* The next of a list or an object: a value, what parts two, or its end. */
static cf_bool hc_items(hc_scan* s) {
    cfi_cur*      c     = &s->c;
    cfi_node*     x     = &s->t.is[s->open];
    const cf_bool list  = (x->kind == (unsigned char)CFI_ARRAY) ? CF_TRUE : CF_FALSE;
    const cf_bool after = ((x->flags & HC_VALUE) != 0u) ? CF_TRUE : CF_FALSE;
    cf_bool       broke = CF_FALSE;

    if (!hc_blanks(s, CF_TRUE, &broke)) {
        return CF_FALSE;
    }
    if (c->p >= c->end) {
        return cfi_cur_fail_at(c, &x->at, CF_REASON_TRUNCATED,
                               (list != CF_FALSE) ? "a list that does not end"
                                                  : "an object that does not end");
    }
    if (*c->p == ((list != CF_FALSE) ? ']' : '}')) {
        cfi_cur_step(c);
        hc_close(s);
        return CF_TRUE;
    }
    if (after != CF_FALSE) {
        x->flags = (unsigned char)(x->flags & (unsigned)~HC_VALUE);
        if ((*c->p == ',') && ((list != CF_FALSE) || (broke == CF_FALSE))) {
            cfi_cur_step(c);
            return CF_TRUE;
        }
        /* A line's end parts the members of an object as well. */
        if ((list != CF_FALSE) || (broke == CF_FALSE)) {
            return hc_code(s);
        }
    }
    return (list != CF_FALSE) ? hc_value(s, NULL, 0u) : hc_member(s);
}

static cf_bool hc_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    hc_scan  s;
    cfi_spot w;
    cf_bool  done = CF_FALSE;

    (void)memset(&s, 0, sizeof s);
    cfi_cur_open(&s.c, in, out, "<hcl>", err);
    cfi_cur_here(&s.c, &w);
    if (!cfi_tree_open(&s.t, &s.c, &w)) {
        return CF_FALSE;
    }
    s.t.is[0].flags = HC_BODY;
    while (done == CF_FALSE) {
        const cf_bool body =
            ((s.t.is[s.open].flags & HC_BODY) != 0u) ? CF_TRUE : CF_FALSE;

        if ((body != CF_FALSE) ? !hc_body(&s, &done) : !hc_items(&s)) {
            return CF_FALSE;
        }
    }
    return cfi_tree_emit(&s.t);
}

#if CF_WITH_EMIT
const cf_codec cf_codec_hcl = {sizeof(cf_codec),
                               "hcl",
                               ".hcl;.tfvars",
                               CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_TYPED |
                                   CF_CODEC_ARRAYS,
                               hc_decode,
                               cfi_hcl_encoder,
                               sizeof(brace_enc),
                               NULL,
                               NULL,
                               NULL,
                               NULL};
#else
const cf_codec cf_codec_hcl = {sizeof(cf_codec),
                               "hcl",
                               ".hcl;.tfvars",
                               CF_CODEC_READ | CF_CODEC_TYPED | CF_CODEC_ARRAYS,
                               hc_decode,
                               NULL,
                               0,
                               NULL,
                               NULL,
                               NULL,
                               NULL};
#endif

#endif /* CF_WITH_HCL */
