/*
 * plist_xml.c - Apple's property list written as XML, read, and a property list file of
 * either form (D-143). C89.
 *
 * A file that begins with "bplist" is handed to bplist.c. The rest is the XML that
 * PropertyList-1.0.dtd describes: plist, dict, array, key, string, integer, real, true,
 * false, date and data. It is scanned here and not by an XML library, for the subset
 * is small: elements of eleven names, attributes that say nothing, comments and
 * processing instructions, CDATA, the five entities that XML has and characters by
 * number. A document type is read past and never expanded, and one with a subset of
 * its own is refused, so that no entity can be declared: neither the attacks by
 * expansion nor those by a file named from outside have anything to work with.
 *
 * A date is its text (D-326); data is refused by name. Values are placed by line and
 * column.
 */

#include "codecs_internal.h"
#include "plist_internal.h"
#include "doc_sink_internal.h"
#include "digits_internal.h"
#include "treescan_internal.h"
#include "window_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_encoding.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_PLIST

typedef enum px_name {
    PX_ARRAY = 0,
    PX_DATA,
    PX_DATE,
    PX_DICT,
    PX_FALSE,
    PX_INTEGER,
    PX_KEY,
    PX_PLIST,
    PX_REAL,
    PX_STRING,
    PX_TRUE,
    PX_OTHER
} px_name;

static const char* const px_names[] = {"array", "data",    "date", "dict",
                                       "false", "integer", "key",  "plist",
                                       "real",  "string",  "true"};

/* A tag: where it begins, its name, and whether it closes or is empty. */
typedef struct px_tag {
    const char* at;
    const char* p; /* its name */
    size_t      n;
    px_name     name;
    cf_bool     closes;
    cf_bool     empty;
    cf_bool     old; /* a plist of a version that is not 1.0 */
} px_tag;

typedef struct px_scan {
    cfi_cur    c;
    cfi_gather text;
    cfi_gather key;
    int        depth;
    int        most;  /* the levels it allows, the document the first */
    cf_bool*   array; /* own, or the sink's when more are asked for */
    cf_bool    own[CF_MAX_DEPTH];
} px_scan;

/* "<what> <<name>>", or without the name where it is none of a property list's: it
   may be a secret that was not escaped. */
static cf_bool px_fail_tag(px_scan* s, const cfi_spot* w, int reason, const char* what,
                           const px_tag* t) {
    const char* const p = (t->name != PX_OTHER) ? t->p : "...";
    const size_t      n = (t->name != PX_OTHER) ? t->n : 3u;

    return cf_text_fail_at(s->c.err, CF_E_SOURCE, s->c.file, w->line, w->col,
                           (size_t)(w->at - s->c.base), reason, "%s <%S>", what, p, n);
}

static cf_bool px_is_space(char c) {
    return ((c == ' ') || (c == '\t') || (c == '\n') || (c == '\r')) ? CF_TRUE
                                                                     : CF_FALSE;
}

/* Whether `n` bytes are `word`, which is in small letters, in any case. */
static cf_bool px_says(const char* p, size_t n, const char* word) {
    cf_bool same = (strlen(word) == n) ? CF_TRUE : CF_FALSE;
    size_t  i;

    for (i = 0u; (same != CF_FALSE) && (i < n); ++i) {
        const char c = p[i];
        const int  k = ((c >= 'A') && (c <= 'Z')) ? ((int)c + 32) : (int)c;

        same = (k == (int)word[i]) ? CF_TRUE : CF_FALSE;
    }
    return same;
}

static void px_spaces(px_scan* s) {
    while ((s->c.p < s->c.end) && px_is_space(*s->c.p)) {
        cfi_cur_step(&s->c);
    }
}

/* Past everything up to `mark` and it. */
static cf_bool px_past(px_scan* s, const char* mark, const char* what) {
    cfi_spot w;

    cfi_cur_here(&s->c, &w);
    while (s->c.p < s->c.end) {
        if ((*s->c.p == mark[0]) && cfi_cur_sees(&s->c, mark)) {
            cfi_cur_steps(&s->c, strlen(mark));
            return CF_TRUE;
        }
        cfi_cur_step(&s->c);
    }
    return cfi_cur_fail_at(&s->c, &w, CF_REASON_TRUNCATED, what);
}

/* A comment at the cursor: a "--" in it ends it. */
static cf_bool px_comment(px_scan* s) {
    cfi_cur_steps(&s->c, 4u);
    if (!px_past(s, "--", "a comment that does not end")) {
        return CF_FALSE;
    }
    if ((s->c.p >= s->c.end) || (*s->c.p != '>')) {
        return cfi_cur_fail(&s->c, CF_REASON_SYNTAX, "a comment with -- in it");
    }
    cfi_cur_step(&s->c);
    return CF_TRUE;
}

/* The declaration of XML, which stands at the document's first byte or nowhere. */
static cf_bool px_declares(const px_scan* s) {
    return (cfi_cur_sees(&s->c, "<?xml") && ((size_t)(s->c.end - s->c.p) > 5u) &&
            px_is_space(s->c.p[5]))
               ? CF_TRUE
               : CF_FALSE;
}

/* The processing instruction at the cursor, read past. */
static cf_bool px_instruction(px_scan* s) {
    if (px_declares(s) != CF_FALSE) {
        return cfi_cur_fail(&s->c, CF_REASON_SYNTAX,
                            "an XML declaration that is not at the start");
    }
    return px_past(s, "?>", "a processing instruction that does not end");
}

/* The declaration at the cursor may say an encoding: UTF-8, or the ASCII in it. */
static cf_bool px_declaration(px_scan* s) {
    static const char key[] = "encoding";
    cfi_spot          w;
    const char*       q;

    cfi_cur_here(&s->c, &w);
    if (!px_past(s, "?>", "a processing instruction that does not end")) {
        return CF_FALSE;
    }
    for (q = w.at; (size_t)(s->c.p - q) > (sizeof(key) - 1u); q = &q[1]) {
        if (memcmp(q, key, sizeof(key) - 1u) == 0) {
            const char* v = &q[sizeof(key) - 1u];
            size_t      n = 0u;

            while (px_is_space(*v) || (*v == '=') || (*v == '"') || (*v == '\'')) {
                v = &v[1];
            }
            while ((v[n] != '"') && (v[n] != '\'') && (v[n] != '?')) {
                ++n;
            }
            if (!px_says(v, n, "utf-8") && !px_says(v, n, "us-ascii") &&
                !px_says(v, n, "ascii")) {
                return cf_text_fail_at(s->c.err, CF_E_SOURCE, s->c.file, w.line, w.col,
                                       (size_t)(w.at - s->c.base),
                                       CF_REASON_UNSUPPORTED,
                                       "the encoding '%S': a property list is read as "
                                       "UTF-8",
                                       v, n);
            }
            return CF_TRUE;
        }
    }
    return CF_TRUE;
}

/* The document type at the cursor, read past: none of it is used, and none of it may
   declare anything. */
static cf_bool px_doctype(px_scan* s) {
    cfi_spot w;

    cfi_cur_here(&s->c, &w);
    while (s->c.p < s->c.end) {
        const char c = *s->c.p;

        if (c == '[') {
            return cfi_cur_fail_at(
                &s->c, &w, CF_REASON_UNSUPPORTED,
                "a document type with an internal subset, which could "
                "declare entities");
        }
        cfi_cur_step(&s->c);
        if (c == '>') {
            return CF_TRUE;
        }
        if ((c == '"') || (c == '\'')) {
            char quote[2];

            quote[0] = c;
            quote[1] = '\0';
            if (!px_past(s, quote, "a document type that does not end")) {
                return CF_FALSE;
            }
        }
    }
    return cfi_cur_fail_at(&s->c, &w, CF_REASON_TRUNCATED,
                           "a document type that does not end");
}

/* Past white space, comments and processing instructions, to a tag or to the end;
   before the first element (`prolog`), past a document type too. Anything else is
   refused as `text` says. */
static cf_bool px_misc(px_scan* s, cf_bool prolog, const char* text) {
    cf_bool typed = CF_FALSE;

    for (;;) {
        px_spaces(s);
        if (s->c.p >= s->c.end) {
            return CF_TRUE;
        }
        if (*s->c.p != '<') {
            return cfi_cur_fail(&s->c, CF_REASON_SYNTAX, text);
        }
        if (cfi_cur_sees(&s->c, "<!--") != CF_FALSE) {
            if (!px_comment(s)) {
                return CF_FALSE;
            }
        } else if (cfi_cur_sees(&s->c, "<?") != CF_FALSE) {
            if (!px_instruction(s)) {
                return CF_FALSE;
            }
        } else if ((prolog != CF_FALSE) && (typed == CF_FALSE) &&
                   cfi_cur_sees(&s->c, "<!DOCTYPE")) {
            typed = CF_TRUE;
            if (!px_doctype(s)) {
                return CF_FALSE;
            }
        } else if (cfi_cur_sees(&s->c, "<!") != CF_FALSE) {
            return cfi_cur_fail(&s->c, CF_REASON_SYNTAX, text);
        } else {
            return CF_TRUE;
        }
    }
}

static cf_bool px_name_byte(char c) {
    const unsigned char u = (unsigned char)c;

    return (((u >= (unsigned char)'a') && (u <= (unsigned char)'z')) ||
            ((u >= (unsigned char)'A') && (u <= (unsigned char)'Z')) ||
            ((u >= (unsigned char)'0') && (u <= (unsigned char)'9')) || (c == '-') ||
            (c == '_') || (c == ':') || (c == '.') || (u >= 0x80u))
               ? CF_TRUE
               : CF_FALSE;
}

static size_t px_name_len(const px_scan* s) {
    const size_t left = (size_t)(s->c.end - s->c.p);
    size_t       n    = 0u;

    while ((n < left) && px_name_byte(s->c.p[n])) {
        ++n;
    }
    return n;
}

/* An attribute at the cursor, read past. A plist's version is looked at. */
static cf_bool px_attribute(px_scan* s, px_tag* t) {
    const char*  name = s->c.p;
    const size_t n    = px_name_len(s);
    const char*  value;
    char         quote[2];

    if (n == 0u) {
        return cfi_cur_fail(&s->c, CF_REASON_SYNTAX,
                            "a tag with something in it that is no "
                            "attribute");
    }
    cfi_cur_steps(&s->c, n);
    px_spaces(s);
    if ((s->c.p >= s->c.end) || (*s->c.p != '=')) {
        return cfi_cur_fail(&s->c, CF_REASON_SYNTAX, "an attribute without a value");
    }
    cfi_cur_step(&s->c);
    px_spaces(s);
    if ((s->c.p >= s->c.end) || ((*s->c.p != '"') && (*s->c.p != '\''))) {
        return cfi_cur_fail(&s->c, CF_REASON_SYNTAX,
                            "an attribute whose value has no quotes");
    }
    quote[0] = *s->c.p;
    quote[1] = '\0';
    cfi_cur_step(&s->c);
    value = s->c.p;
    if (!px_past(s, quote, "an attribute that does not end")) {
        return CF_FALSE;
    }
    if ((t->name == PX_PLIST) && (n == 7u) && (memcmp(name, "version", 7u) == 0) &&
        (((size_t)(s->c.p - value) != 4u) || (memcmp(value, "1.0", 3u) != 0))) {
        t->old = CF_TRUE;
    }
    return CF_TRUE;
}

/* The tag at the cursor, a '<' that begins nothing else, read past. */
static cf_bool px_tag_read(px_scan* s, px_tag* t) {
    cfi_spot w;
    unsigned i;

    (void)memset(t, 0, sizeof *t);
    cfi_cur_here(&s->c, &w);
    t->at   = s->c.p;
    t->name = PX_OTHER;
    cfi_cur_step(&s->c);
    if ((s->c.p < s->c.end) && (*s->c.p == '/')) {
        t->closes = CF_TRUE;
        cfi_cur_step(&s->c);
    }
    t->p = s->c.p;
    t->n = px_name_len(s);
    if (t->n == 0u) {
        return cfi_cur_fail_at(&s->c, &w, CF_REASON_SYNTAX, "a tag without a name");
    }
    cfi_cur_steps(&s->c, t->n);
    for (i = 0u; i < (unsigned)PX_OTHER; ++i) {
        if ((px_names[i][0] == t->p[0]) && (strlen(px_names[i]) == t->n) &&
            (memcmp(px_names[i], t->p, t->n) == 0)) {
            t->name = (px_name)i;
        }
    }
    for (;;) {
        const char* before = s->c.p;

        px_spaces(s);
        if (s->c.p >= s->c.end) {
            return cfi_cur_fail_at(&s->c, &w, CF_REASON_TRUNCATED,
                                   "a tag that does not end");
        }
        if (*s->c.p == '>') {
            cfi_cur_step(&s->c);
            return CF_TRUE;
        }
        if ((t->closes == CF_FALSE) && cfi_cur_sees(&s->c, "/>")) {
            cfi_cur_steps(&s->c, 2u);
            t->empty = CF_TRUE;
            return CF_TRUE;
        }
        if ((t->closes != CF_FALSE) || (before == s->c.p)) {
            return cfi_cur_fail(&s->c, CF_REASON_SYNTAX,
                                "a tag with something in it that is no attribute");
        }
        if (!px_attribute(s, t)) {
            return CF_FALSE;
        }
    }
}

/* Whether XML has the character: most of the controls it has not. */
static cf_bool px_is_char(cf_u32 c) {
    return ((c == 9u) || (c == 10u) || (c == 13u) || ((c >= 0x20u) && (c < 0xD800u)) ||
            ((c >= 0xE000u) && (c < 0xFFFEu)) || ((c >= 0x10000u) && (c < 0x110000u)))
               ? CF_TRUE
               : CF_FALSE;
}

/* The character by number at the cursor, past its "&#". */
static cf_bool px_number_char(px_scan* s, const cfi_spot* w, cf_u32* c) {
    const char* at;
    unsigned    base = 10u;
    cf_u64      w64  = 0u;
    cf_bool     over = CF_FALSE;
    size_t      n;

    if ((s->c.p < s->c.end) && (*s->c.p == 'x')) {
        base = 16u;
        cfi_cur_step(&s->c);
    }
    at = s->c.p;
    n  = digits_read_base(&at, s->c.end, base, &w64, &over);
    cfi_cur_steps(&s->c, n);
    /* Past the last character it is none, and stays none. */
    *c = (over || (w64 > 0x10FFFFu)) ? 0x110000u : (cf_u32)w64;
    if ((n == 0u) || (s->c.p >= s->c.end) || (*s->c.p != ';')) {
        return cfi_cur_fail_at(&s->c, w, CF_REASON_ESCAPE,
                               "a character by number that is not "
                               "&#<digits>; or &#x<digits>;");
    }
    cfi_cur_step(&s->c);
    return px_is_char(*c) ? CF_TRUE
                          : cfi_cur_fail_at(&s->c, w, CF_REASON_ESCAPE,
                                            "a number that is no character of XML");
}

/* The reference at the cursor, an '&', read past: its character. */
static cf_bool px_reference(px_scan* s, cf_u32* c) {
    static const char* const names[]  = {"&lt;", "&gt;", "&amp;", "&quot;", "&apos;"};
    static const char        values[] = {'<', '>', '&', '"', '\''};
    cfi_spot                 w;
    unsigned                 i;

    cfi_cur_here(&s->c, &w);
    if (cfi_cur_sees(&s->c, "&#") != CF_FALSE) {
        cfi_cur_steps(&s->c, 2u);
        return px_number_char(s, &w, c);
    }
    for (i = 0u; i < 5u; ++i) {
        if (cfi_cur_sees(&s->c, names[i]) != CF_FALSE) {
            cfi_cur_steps(&s->c, strlen(names[i]));
            *c = (cf_u32)(unsigned char)values[i];
            return CF_TRUE;
        }
    }
    return cfi_cur_fail_at(
        &s->c, &w, CF_REASON_ESCAPE,
        "an entity that is not one of XML's own: &lt; &gt; &amp; &quot; "
        "&apos;");
}

/* How far one look for a text's end goes, so that a text of nothing but references
   costs each of them no more than this. */
#define PX_PIECE 256u

/* The first `b` of the `n` bytes at `p`, or n. */
static size_t px_before(const char* p, size_t n, char b) {
    const char* const at = (n != 0u) ? (const char*)memchr(p, (int)b, n) : NULL;

    return (at != NULL) ? (size_t)(at - p) : n;
}

/* Whether a byte at which cf_text_plain stops is one of a text. */
static cf_bool px_stands(char b, cf_bool in_cdata) {
    return ((b == '\t') || (b == '\n') || (b == '\\') || (b == '\x7F') ||
            ((b == '<') && (in_cdata != CF_FALSE)))
               ? CF_TRUE
               : CF_FALSE;
}

/* How many bytes from the cursor stand for themselves: up to a '<', an '&', a carriage
   return, a "]]>" or a control. `in_cdata`, a '<' and an '&' do too. */
static size_t px_plain(const px_scan* s, cf_bool in_cdata) {
    const char* const p    = s->c.p;
    const size_t      left = (size_t)(s->c.end - p);
    size_t            n    = 0u;

    while (n < left) {
        const size_t most  = ((left - n) < PX_PIECE) ? (left - n) : PX_PIECE;
        const size_t run   = cf_text_plain(&p[n], most, '<');
        const size_t amp   = (in_cdata == CF_FALSE) ? px_before(&p[n], run, '&') : run;
        size_t       close = px_before(&p[n], amp, ']');

        while ((close < amp) &&
               (((left - n - close) < 3u) || (memcmp(&p[n + close], "]]>", 3u) != 0))) {
            ++close;
            close += px_before(&p[n + close], amp - close, ']');
        }
        n += close;
        if ((close < run) || ((run < most) && !px_stands(p[n], in_cdata))) {
            break;
        }
        if (run < most) {
            ++n;
        }
    }
    return n;
}

/* One piece that is not plain, in the text or in a CDATA section. */
static cf_bool px_piece(px_scan* s, cfi_gather* g, size_t* have, cf_bool* in_cdata) {
    if (*s->c.p == '\r') {
        cfi_cur_step(&s->c); /* a line ends as XML has it, with a line feed alone */
        return ((s->c.p < s->c.end) && (*s->c.p == '\n'))
                   ? CF_TRUE
                   : cfi_cur_put(&s->c, g, have, "\n", 1u);
    }
    if (cfi_cur_sees(&s->c, "]]>") != CF_FALSE) {
        if (*in_cdata == CF_FALSE) {
            return cfi_cur_fail(&s->c, CF_REASON_SYNTAX,
                                "]]> outside of a CDATA section");
        }
        *in_cdata = CF_FALSE;
        cfi_cur_steps(&s->c, 3u);
        return CF_TRUE;
    }
    if (*s->c.p == '&') {
        char   utf8[4] = {0, 0, 0, 0};
        cf_u32 c       = 0u;
        size_t n;

        if (!px_reference(s, &c)) {
            return CF_FALSE;
        }
        n = cf_text_utf8_encode(c, utf8);
        return cfi_cur_put(&s->c, g, have, utf8, n);
    }
    if (cfi_cur_sees(&s->c, "<![CDATA[") != CF_FALSE) {
        *in_cdata = CF_TRUE;
        cfi_cur_steps(&s->c, 9u);
        return CF_TRUE;
    }
    if (cfi_cur_sees(&s->c, "<!--") != CF_FALSE) {
        return px_comment(s);
    }
    if (cfi_cur_sees(&s->c, "<?") != CF_FALSE) {
        return px_instruction(s);
    }
    return cfi_cur_fail(&s->c, CF_REASON_SYNTAX,
                        (*s->c.p == '<')
                            ? "a declaration inside of an element"
                            : "a control character, which XML does not have");
}

/* The text of the element `t`, whose tag was read, and its end: a slice of the document
   where nothing in it stands for something else. */
static cf_bool px_text(px_scan* s, const px_tag* t, const cfi_spot* w, cfi_gather* g,
                       const char** p, size_t* len) {
    cf_bool in_cdata = CF_FALSE;
    cf_bool whole    = CF_FALSE; /* whether *p is a slice */
    size_t  have     = 0u;
    size_t  n;
    px_tag  end;

    *p   = "";
    *len = 0u;
    if (t->empty != CF_FALSE) {
        return CF_TRUE;
    }
    n = px_plain(s, CF_FALSE);
    if ((((size_t)(s->c.end - s->c.p) - n) >= 2u) &&
        (memcmp(&s->c.p[n], "</", 2u) == 0)) {
        *p    = s->c.p;
        *len  = n;
        whole = CF_TRUE;
        cfi_cur_steps(&s->c, n);
    }
    while (whole == CF_FALSE) {
        n = px_plain(s, in_cdata);
        if (!cfi_cur_put(&s->c, g, &have, s->c.p, n)) {
            return CF_FALSE;
        }
        cfi_cur_steps(&s->c, n);
        if (s->c.p >= s->c.end) {
            return px_fail_tag(s, w, CF_REASON_TRUNCATED, "the document ends inside",
                               t);
        }
        if ((in_cdata == CF_FALSE) && (*s->c.p == '<') && !cfi_cur_sees(&s->c, "<!") &&
            !cfi_cur_sees(&s->c, "<?")) {
            break;
        }
        if (!px_piece(s, g, &have, &in_cdata)) {
            return CF_FALSE;
        }
    }
    if (whole == CF_FALSE) {
        *p   = g->p;
        *len = have;
    }
    if (!px_tag_read(s, &end)) {
        return CF_FALSE;
    }
    return ((end.closes != CF_FALSE) && (end.name == t->name))
               ? CF_TRUE
               : px_fail_tag(s, w, CF_REASON_SYNTAX,
                             "an element that its end does not "
                             "follow,",
                             t);
}

/* The digits of <integer>: decimal, or hexadecimal after 0x, and a sign. */
static cf_bool px_integer(px_scan* s, const cfi_spot* w, const char* p, size_t len,
                          cf_value* v) {
    const cf_u64 most  = ~(cf_u64)0 >> 1;
    unsigned     base  = 10u;
    cf_u64       n     = 0u;
    cf_u64       limit = most;
    cf_bool      minus = CF_FALSE;
    cf_bool      over  = CF_FALSE;
    size_t       i     = 0u;

    if ((i < len) && ((p[i] == '-') || (p[i] == '+'))) {
        minus = (p[i] == '-') ? CF_TRUE : CF_FALSE;
        ++i;
    }
    if (((len - i) > 2u) && (p[i] == '0') &&
        ((p[i + 1u] == 'x') || (p[i + 1u] == 'X'))) {
        base = 16u;
        i += 2u;
    }
    if (minus != CF_FALSE) {
        ++limit;
    }
    if (i >= len) {
        return cfi_cur_fail_at(&s->c, w, CF_REASON_SYNTAX,
                               "an <integer> without digits");
    }
    {
        const char* at = &p[i];

        (void)digits_read_base(&at, &p[len], base, &n, &over);
        if (at != &p[len]) {
            return cfi_cur_fail_at(
                &s->c, w, CF_REASON_SYNTAX,
                "an <integer> with something in it that is no digit");
        }
        /* cfi_cur_number has the last word on a decimal one. */
        over = ((base == 16u) && (over || (n > limit))) ? CF_TRUE : CF_FALSE;
    }
    if ((over != CF_FALSE) && ((s->c.numbers & CF_NUMBERS_TEXT) != 0u)) {
        cf_value_text(v, p, len);
        return CF_TRUE;
    }
    if (over != CF_FALSE) {
        return cfi_cur_fail_at(&s->c, w, CF_REASON_NUMBER_RANGE,
                               "an integer past 64 bits signed, which a "
                               "configuration does not hold");
    }
    if (base == 10u) {
        return cfi_cur_number(&s->c, w, p, len, CF_FALSE, v);
    }
    if ((minus != CF_FALSE) && (n != 0u)) {
        cf_value_int(v, -(cf_i64)(n - 1u) - 1);
    } else {
        cf_value_int(v, (cf_i64)n);
    }
    return CF_TRUE;
}

/* What <real> says that has no digits, as the text that it is for a configuration
   (D-62), or NULL. */
static const char* px_not_finite(const char* p, size_t len) {
    const cf_bool sign =
        ((len != 0u) && ((p[0] == '-') || (p[0] == '+'))) ? CF_TRUE : CF_FALSE;
    const char*  word = (sign != CF_FALSE) ? &p[1] : p;
    const size_t n    = (sign != CF_FALSE) ? (len - 1u) : len;
    const char*  text = NULL;

    if ((sign == CF_FALSE) && px_says(word, n, "nan")) {
        text = "nan";
    } else if (px_says(word, n, "inf") || px_says(word, n, "infinity")) {
        text = ((sign != CF_FALSE) && (p[0] == '-')) ? "-inf" : "inf";
    } else {
        /* digits, or nothing that it may say */
    }
    return text;
}

static cf_bool px_real(px_scan* s, const cfi_spot* w, const char* p, size_t len,
                       cf_value* v, cf_bool* textual) {
    const char* word = px_not_finite(p, len);
    size_t      i    = 0u;

    if (word != NULL) {
        cf_value_text(v, word, strlen(word));
        *textual = CF_TRUE;
        return CF_TRUE;
    }
    while ((i < len) && (p[i] != '\0') &&
           (strchr("0123456789+-.eE", (int)p[i]) != NULL)) {
        ++i; /* the bytes of a decimal */
    }
    if ((i != len) || (len == 0u)) {
        return cfi_cur_fail_at(&s->c, w, CF_REASON_SYNTAX, "a real that is no number");
    }
    return cfi_cur_number(&s->c, w, p, len, CF_TRUE, v);
}

/* The value of an element that is no container, its tag read. */
static cf_bool px_scalar(px_scan* s, const cfi_spot* w, const px_tag* t,
                         const char* name, size_t nlen) {
    cf_bool     textual = CF_FALSE;
    cf_bool     ok      = CF_TRUE;
    cf_bool     number  = CF_FALSE;
    const char* p       = NULL;
    size_t      len     = 0u;
    cf_value    v;

    if (!px_text(s, t, w, &s->text, &p, &len)) {
        return CF_FALSE;
    }
    if (t->name == PX_STRING) {
        cf_value_text(&v, p, len);
        return cfi_cur_emit(&s->c, w, name, nlen, &v, CF_FALSE, NULL, 0u);
    }
    while ((len != 0u) && px_is_space(p[len - 1u])) {
        --len;
    }
    while ((len != 0u) && px_is_space(p[0])) {
        p = &p[1];
        --len;
    }
    if (t->name == PX_INTEGER) {
        ok     = px_integer(s, w, p, len, &v);
        number = CF_TRUE;
    } else if (t->name == PX_REAL) {
        ok     = px_real(s, w, p, len, &v, &textual);
        number = (textual == CF_FALSE) ? CF_TRUE : CF_FALSE;
    } else if (t->name == PX_DATE) {
        cf_datetime d;

        textual = CF_TRUE;
        ok      = (cf_datetime_parse(p, len, &d, NULL) &&
                   ((d.has & CF_DATETIME_OFFSET) != 0u))
                      ? CF_TRUE
                      : cfi_cur_fail_at(&s->c, w, CF_REASON_SYNTAX,
                                        "a date that is not YYYY-MM-DDTHH:MM:SSZ");
        cf_value_text(&v, p, len);
    } else if (len != 0u) {
        ok = px_fail_tag(s, w, CF_REASON_SYNTAX, "text inside", t);
    } else {
        cf_value_bool(&v, (t->name == PX_TRUE) ? CF_TRUE : CF_FALSE);
    }
    return ok ? cfi_cur_emit(&s->c, w, name, nlen, &v, textual,
                             (number != CF_FALSE) ? p : NULL, len)
              : CF_FALSE;
}

/* A container opens. An empty one closes at once. */
static cf_bool px_open(px_scan* s, const cfi_spot* w, const px_tag* t, const char* name,
                       size_t nlen) {
    const cf_doc_sink* out   = s->c.out;
    const cf_bool      array = (t->name == PX_ARRAY) ? CF_TRUE : CF_FALSE;
    cf_bool            opened;

    if ((s->depth + 1) >= s->most) {
        return cf_text_fail_at(s->c.err, CF_E_SOURCE, s->c.file, w->line, w->col,
                               (size_t)(w->at - s->c.base), CF_REASON_DEPTH,
                               "nests deeper than %d levels", s->most);
    }
    opened = (array != CF_FALSE) ? out->begin_array(out->ctx, name, nlen)
                                 : out->begin_table(out->ctx, name, nlen);
    if (!opened) {
        return cfi_cur_refused(&s->c, w, name, nlen);
    }
    ++s->depth;
    s->array[s->depth] = array;
    return CF_TRUE;
}

static cf_bool px_close(px_scan* s) {
    --s->depth;
    return s->c.out->end(s->c.out->ctx)
               ? CF_TRUE
               : cfi_cur_fail(&s->c, CF_REASON_STORAGE, "could not record this table");
}

/* The value whose tag was read, as `name`. */
static cf_bool px_value(px_scan* s, const cfi_spot* w, const px_tag* t,
                        const char* name, size_t nlen) {
    switch (t->name) {
    case PX_DICT:
    case PX_ARRAY:
        if (!px_open(s, w, t, name, nlen)) {
            return CF_FALSE;
        }
        return (t->empty != CF_FALSE) ? px_close(s) : CF_TRUE;
    case PX_STRING:
    case PX_INTEGER:
    case PX_REAL:
    case PX_DATE:
    case PX_TRUE:
    case PX_FALSE:
        return px_scalar(s, w, t, name, nlen);
    case PX_DATA:
        return cfi_cur_fail_at(&s->c, w, CF_REASON_UNSUPPORTED,
                               "data, which a configuration has no type for");
    case PX_KEY:
        return cfi_cur_fail_at(&s->c, w, CF_REASON_SYNTAX,
                               "a <key> where a value belongs");
    case PX_PLIST:
    case PX_OTHER:
    default:
        break;
    }
    return px_fail_tag(s, w, CF_REASON_SYNTAX,
                       "an element that a property list does not "
                       "have here,",
                       t);
}

/* The next tag inside of the container that is open. */
static cf_bool px_inner(px_scan* s, cfi_spot* w, px_tag* t) {
    (void)memset(w, 0, sizeof *w);
    (void)memset(t, 0, sizeof *t);
    if (!px_misc(s, CF_FALSE, "text where an element belongs")) {
        return CF_FALSE;
    }
    if (s->c.p >= s->c.end) {
        return cfi_cur_fail(&s->c, CF_REASON_TRUNCATED,
                            (s->array[s->depth] != CF_FALSE)
                                ? "the document ends inside <array>"
                                : "the document ends inside <dict>");
    }
    cfi_cur_here(&s->c, w);
    return px_tag_read(s, t);
}

/* The next member of the container that is open, or its end. */
static cf_bool px_item(px_scan* s) {
    const cf_bool array = s->array[s->depth];
    const char*   key   = NULL;
    size_t        klen  = 0u;
    cfi_spot      w;
    px_tag        t;

    if (!px_inner(s, &w, &t)) {
        return CF_FALSE;
    }
    if (t.closes != CF_FALSE) {
        return (t.name == ((array != CF_FALSE) ? PX_ARRAY : PX_DICT))
                   ? px_close(s)
                   : px_fail_tag(s, &w, CF_REASON_SYNTAX, "an end that nothing began,",
                                 &t);
    }
    if (array == CF_FALSE) {
        if (t.name != PX_KEY) {
            return cfi_cur_fail_at(&s->c, &w, CF_REASON_SYNTAX,
                                   "a value with no <key> before it");
        }
        if (!px_text(s, &t, &w, &s->key, &key, &klen) || !px_inner(s, &w, &t)) {
            return CF_FALSE;
        }
        if ((t.closes != CF_FALSE) || (t.name == PX_KEY)) {
            return cfi_cur_fail_at(&s->c, &w, CF_REASON_SYNTAX,
                                   "a <key> with no value after it");
        }
    }
    return px_value(s, &w, &t, key, klen);
}

/* <plist>, one dictionary, </plist>, and nothing after. */
static cf_bool px_document(px_scan* s) {
    static const char lost[] = "the document ends inside <plist>";
    cfi_spot          w;
    px_tag            t;

    if (px_declares(s) && !px_declaration(s)) {
        return CF_FALSE;
    }
    if (!px_misc(s, CF_TRUE, "a property list is XML, and this is not")) {
        return CF_FALSE;
    }
    cfi_cur_here(&s->c, &w);
    if (s->c.p >= s->c.end) {
        return cfi_cur_fail_at(&s->c, &w, CF_REASON_EMPTY, "the document is empty");
    }
    if (!px_tag_read(s, &t)) {
        return CF_FALSE;
    }
    if ((t.name != PX_PLIST) || (t.closes != CF_FALSE)) {
        return px_fail_tag(s, &w, CF_REASON_SYNTAX,
                           "a property list begins with <plist>, and this with", &t);
    }
    if (t.old != CF_FALSE) {
        return cfi_cur_fail_at(&s->c, &w, CF_REASON_UNSUPPORTED,
                               "a property list of a version that is not 1.0");
    }
    if (t.empty == CF_FALSE) {
        if (!px_misc(s, CF_FALSE, "text where an element belongs")) {
            return CF_FALSE;
        }
        cfi_cur_here(&s->c, &w);
        if (s->c.p >= s->c.end) {
            return cfi_cur_fail_at(&s->c, &w, CF_REASON_TRUNCATED, lost);
        }
        if (!px_tag_read(s, &t)) {
            return CF_FALSE;
        }
    }
    if ((t.name != PX_DICT) || (t.closes != CF_FALSE)) {
        return cfi_cur_fail_at(
            &s->c, &w, CF_REASON_TOP_LEVEL,
            "a configuration is a <dict> at the top, and this is another "
            "value");
    }
    if (!px_value(s, &w, &t, NULL, 0u)) {
        return CF_FALSE;
    }
    while (s->depth >= 0) {
        if (!px_item(s)) {
            return CF_FALSE;
        }
    }
    if (!px_misc(s, CF_FALSE, "text where an element belongs")) {
        return CF_FALSE;
    }
    cfi_cur_here(&s->c, &w);
    if (s->c.p >= s->c.end) {
        return cfi_cur_fail_at(&s->c, &w, CF_REASON_TRUNCATED, lost);
    }
    if (!px_tag_read(s, &t)) {
        return CF_FALSE;
    }
    if ((t.name != PX_PLIST) || (t.closes == CF_FALSE)) {
        return cfi_cur_fail_at(&s->c, &w, CF_REASON_SYNTAX,
                               "a property list with two values");
    }
    if (!px_misc(s, CF_FALSE, "data after the document")) {
        return CF_FALSE;
    }
    return (s->c.p >= s->c.end)
               ? CF_TRUE
               : cfi_cur_fail(&s->c, CF_REASON_SYNTAX, "data after the document");
}

static cf_bool px_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    px_scan s;

    if ((in->n >= 6u) && (memcmp(in->p, "bplist", 6u) == 0)) {
        return cf_codec_bplist.decode(in, out, err);
    }
    if (!cf_encoding_check(in->name, in->p, in->n, err)) {
        return CF_FALSE;
    }
    (void)memset(&s, 0, sizeof s);
    cfi_cur_open(&s.c, in, out, "<plist>", err);
    s.depth = -1;
    s.most  = (int)cfi_doc_sink_depth(out);
    s.array = (cf_bool*)cfi_doc_sink_room(out, s.own, (size_t)CF_MAX_DEPTH,
                                          (size_t)s.most, sizeof *s.array);
    if (s.array == NULL) {
        return cfi_cur_fail(&s.c, CF_REASON_STORAGE,
                            "no work storage for the levels asked for");
    }
    return px_document(&s);
}

/* Self-encoded, for the binary form is no text; the XML form is checked above. */
#if CF_WITH_EMIT
const cf_codec cf_codec_plist = {sizeof(cf_codec),
                                 "plist",
                                 ".plist",
                                 CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_TYPED |
                                     CF_CODEC_ARRAYS | CF_CODEC_SELF_ENCODED,
                                 px_decode,
                                 cfi_plist_encoder,
                                 sizeof(px_enc),
                                 NULL,
                                 NULL,
                                 NULL,
                                 NULL};
#else
const cf_codec cf_codec_plist = {sizeof(cf_codec),
                                 "plist",
                                 ".plist",
                                 CF_CODEC_READ | CF_CODEC_TYPED | CF_CODEC_ARRAYS |
                                     CF_CODEC_SELF_ENCODED,
                                 px_decode,
                                 NULL,
                                 0,
                                 NULL,
                                 NULL,
                                 NULL,
                                 NULL};
#endif

#endif /* CF_WITH_PLIST */
