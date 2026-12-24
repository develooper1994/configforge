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
 * Dates and data are refused by name. Values are placed by line and column.
 */

#include "doc_sink_internal.h"
#include "number_internal.h"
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

extern const cf_codec cf_codec_bplist;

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
    const char*        p;
    const char*        base;
    const char*        end;
    cf_text_track      tr;
    const char*        file;
    const cf_doc_sink* out;
    cf_error*          err;
    unsigned           numbers; /* CF_NUMBERS_* the sink asked for */
    cfi_gather         text;
    cfi_gather         key;
    int                depth;
    cf_bool            array[CF_MAX_DEPTH];
} px_scan;

/* Where a value begins, while the scan goes on past it. */
typedef struct px_place {
    const char*  at;
    unsigned int line;
    unsigned int col;
} px_place;

static void px_here(const px_scan* s, px_place* w) {
    w->at   = s->p;
    w->line = s->tr.line;
    w->col  = cf_text_track_col(&s->tr, s->p);
}

static cf_bool px_fail_at(px_scan* s, const px_place* w, int reason, const char* what) {
    return cf_text_fail_at(s->err, CF_E_SOURCE, s->file, w->line, w->col,
                           (size_t)(w->at - s->base), reason, "%s", what);
}

/* "<what> <<name>>" */
static cf_bool px_fail_tag(px_scan* s, const px_place* w, int reason, const char* what,
                           const px_tag* t) {
    return cf_text_fail_at(s->err, CF_E_SOURCE, s->file, w->line, w->col,
                           (size_t)(w->at - s->base), reason, "%s <%S>", what, t->p,
                           t->n);
}

static cf_bool px_fail(px_scan* s, int reason, const char* what) {
    px_place w;

    px_here(s, &w);
    return px_fail_at(s, &w, reason, what);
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
        const char c =
            ((p[i] >= 'A') && (p[i] <= 'Z')) ? (char)(p[i] + ('a' - 'A')) : p[i];

        same = (c == word[i]) ? CF_TRUE : CF_FALSE;
    }
    return same;
}

/* Past one byte, counting a line. */
static void px_step(px_scan* s) {
    const char c = *s->p;

    s->p = &s->p[1];
    if (c == '\n') {
        cf_text_track_line(&s->tr, s->p);
    }
}

static void px_steps(px_scan* s, size_t n) {
    size_t i;

    for (i = 0u; i < n; ++i) {
        px_step(s);
    }
}

static void px_spaces(px_scan* s) {
    while ((s->p < s->end) && px_is_space(*s->p)) {
        px_step(s);
    }
}

/* Whether the bytes at the cursor are `what`. */
static cf_bool px_sees(const px_scan* s, const char* what) {
    const size_t n = strlen(what);

    return (((size_t)(s->end - s->p) >= n) && (memcmp(s->p, what, n) == 0)) ? CF_TRUE
                                                                            : CF_FALSE;
}

/* Past everything up to `mark` and it. */
static cf_bool px_past(px_scan* s, const char* mark, const char* what) {
    px_place w;

    px_here(s, &w);
    while (s->p < s->end) {
        if ((*s->p == mark[0]) && px_sees(s, mark)) {
            px_steps(s, strlen(mark));
            return CF_TRUE;
        }
        px_step(s);
    }
    return px_fail_at(s, &w, CF_REASON_TRUNCATED, what);
}

/* A comment at the cursor: a "--" in it ends it. */
static cf_bool px_comment(px_scan* s) {
    px_steps(s, 4u);
    if (!px_past(s, "--", "a comment that does not end")) {
        return CF_FALSE;
    }
    if ((s->p >= s->end) || (*s->p != '>')) {
        return px_fail(s, CF_REASON_SYNTAX, "a comment with -- in it");
    }
    px_step(s);
    return CF_TRUE;
}

/* The declaration at the cursor may say an encoding: UTF-8, or the ASCII in it. */
static cf_bool px_declaration(px_scan* s) {
    static const char key[] = "encoding";
    px_place          w;
    const char*       q;
    size_t            n;

    px_here(s, &w);
    if (!px_past(s, "?>", "a processing instruction that does not end")) {
        return CF_FALSE;
    }
    for (q = w.at; (size_t)(s->p - q) > (sizeof key - 1u); q = &q[1]) {
        if (memcmp(q, key, sizeof key - 1u) == 0) {
            q = &q[sizeof key - 1u];
            while (px_is_space(*q) || (*q == '=') || (*q == '"') || (*q == '\'')) {
                q = &q[1];
            }
            n = 0u;
            while ((q[n] != '"') && (q[n] != '\'') && (q[n] != '?')) {
                ++n;
            }
            if (!px_says(q, n, "utf-8") && !px_says(q, n, "us-ascii") &&
                !px_says(q, n, "ascii")) {
                return cf_text_fail_at(s->err, CF_E_SOURCE, s->file, w.line, w.col,
                                       (size_t)(w.at - s->base), CF_REASON_UNSUPPORTED,
                                       "the encoding '%S': a property list is read as "
                                       "UTF-8",
                                       q, n);
            }
            return CF_TRUE;
        }
    }
    return CF_TRUE;
}

/* The document type at the cursor, read past: none of it is used, and none of it may
   declare anything. */
static cf_bool px_doctype(px_scan* s) {
    px_place w;

    px_here(s, &w);
    while (s->p < s->end) {
        const char c = *s->p;

        if (c == '[') {
            return px_fail_at(s, &w, CF_REASON_UNSUPPORTED,
                              "a document type with an internal subset, which could "
                              "declare entities");
        }
        px_step(s);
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
    return px_fail_at(s, &w, CF_REASON_TRUNCATED, "a document type that does not end");
}

/* Past white space, comments and processing instructions, to a tag or to the end;
   before the first element (`prolog`), past a document type too. Anything else is
   refused as `text` says. */
static cf_bool px_misc(px_scan* s, cf_bool prolog, const char* text) {
    cf_bool typed = CF_FALSE;

    for (;;) {
        px_spaces(s);
        if (s->p >= s->end) {
            return CF_TRUE;
        }
        if (*s->p != '<') {
            return px_fail(s, CF_REASON_SYNTAX, text);
        }
        if (px_sees(s, "<!--")) {
            if (!px_comment(s)) {
                return CF_FALSE;
            }
        } else if (px_sees(s, "<?")) {
            if (!px_past(s, "?>", "a processing instruction that does not end")) {
                return CF_FALSE;
            }
        } else if ((prolog != CF_FALSE) && (typed == CF_FALSE) &&
                   px_sees(s, "<!DOCTYPE")) {
            typed = CF_TRUE;
            if (!px_doctype(s)) {
                return CF_FALSE;
            }
        } else if (px_sees(s, "<!")) {
            return px_fail(s, CF_REASON_SYNTAX, text);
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
    const size_t left = (size_t)(s->end - s->p);
    size_t       n    = 0u;

    while ((n < left) && px_name_byte(s->p[n])) {
        ++n;
    }
    return n;
}

/* An attribute at the cursor, read past. A plist's version is looked at. */
static cf_bool px_attribute(px_scan* s, px_tag* t) {
    const char*  name = s->p;
    const size_t n    = px_name_len(s);
    const char*  value;
    char         quote[2];

    if (n == 0u) {
        return px_fail(s, CF_REASON_SYNTAX,
                       "a tag with something in it that is no "
                       "attribute");
    }
    px_steps(s, n);
    px_spaces(s);
    if ((s->p >= s->end) || (*s->p != '=')) {
        return px_fail(s, CF_REASON_SYNTAX, "an attribute without a value");
    }
    px_step(s);
    px_spaces(s);
    if ((s->p >= s->end) || ((*s->p != '"') && (*s->p != '\''))) {
        return px_fail(s, CF_REASON_SYNTAX, "an attribute whose value has no quotes");
    }
    quote[0] = *s->p;
    quote[1] = '\0';
    px_step(s);
    value = s->p;
    if (!px_past(s, quote, "an attribute that does not end")) {
        return CF_FALSE;
    }
    if ((t->name == PX_PLIST) && (n == 7u) && (memcmp(name, "version", 7u) == 0) &&
        (((size_t)(s->p - value) != 4u) || (memcmp(value, "1.0", 3u) != 0))) {
        t->old = CF_TRUE;
    }
    return CF_TRUE;
}

/* The tag at the cursor, a '<' that begins nothing else, read past. */
static cf_bool px_tag_read(px_scan* s, px_tag* t) {
    px_place w;
    unsigned i;

    (void)memset(t, 0, sizeof *t);
    px_here(s, &w);
    t->at   = s->p;
    t->name = PX_OTHER;
    px_step(s);
    if ((s->p < s->end) && (*s->p == '/')) {
        t->closes = CF_TRUE;
        px_step(s);
    }
    t->p = s->p;
    t->n = px_name_len(s);
    if (t->n == 0u) {
        return px_fail_at(s, &w, CF_REASON_SYNTAX, "a tag without a name");
    }
    px_steps(s, t->n);
    for (i = 0u; i < (unsigned)PX_OTHER; ++i) {
        if ((strlen(px_names[i]) == t->n) && (memcmp(px_names[i], t->p, t->n) == 0)) {
            t->name = (px_name)i;
        }
    }
    for (;;) {
        const char* before = s->p;

        px_spaces(s);
        if (s->p >= s->end) {
            return px_fail_at(s, &w, CF_REASON_TRUNCATED, "a tag that does not end");
        }
        if (*s->p == '>') {
            px_step(s);
            return CF_TRUE;
        }
        if ((t->closes == CF_FALSE) && px_sees(s, "/>")) {
            px_steps(s, 2u);
            t->empty = CF_TRUE;
            return CF_TRUE;
        }
        if ((t->closes != CF_FALSE) || (before == s->p)) {
            return px_fail(s, CF_REASON_SYNTAX,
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
static cf_bool px_number_char(px_scan* s, const px_place* w, cf_u32* c) {
    cf_u32  base   = 10u;
    cf_bool digits = CF_FALSE;

    *c = 0u;
    if ((s->p < s->end) && (*s->p == 'x')) {
        base = 16u;
        px_step(s);
    }
    while (s->p < s->end) {
        const char b = *s->p;
        cf_u32     d = 16u;

        if ((b >= '0') && (b <= '9')) {
            d = (cf_u32)b - (cf_u32)'0';
        } else if ((b >= 'a') && (b <= 'f')) {
            d = ((cf_u32)b - (cf_u32)'a') + 10u;
        } else if ((b >= 'A') && (b <= 'F')) {
            d = ((cf_u32)b - (cf_u32)'A') + 10u;
        } else {
            /* no digit */
        }
        if (d >= base) {
            break;
        }
        digits = CF_TRUE;
        *c     = (*c * base) + d;
        if (*c > 0x10FFFFu) {
            *c = 0x110000u; /* no character, and stays none */
        }
        px_step(s);
    }
    if ((digits == CF_FALSE) || (s->p >= s->end) || (*s->p != ';')) {
        return px_fail_at(s, w, CF_REASON_ESCAPE,
                          "a character by number that is not "
                          "&#<digits>; or &#x<digits>;");
    }
    px_step(s);
    return px_is_char(*c) ? CF_TRUE
                          : px_fail_at(s, w, CF_REASON_ESCAPE,
                                       "a number that is no character of XML");
}

/* The reference at the cursor, an '&', read past: its character. */
static cf_bool px_reference(px_scan* s, cf_u32* c) {
    static const char* const names[]  = {"&lt;", "&gt;", "&amp;", "&quot;", "&apos;"};
    static const char        values[] = {'<', '>', '&', '"', '\''};
    px_place                 w;
    unsigned                 i;

    px_here(s, &w);
    if (px_sees(s, "&#")) {
        px_steps(s, 2u);
        return px_number_char(s, &w, c);
    }
    for (i = 0u; i < 5u; ++i) {
        if (px_sees(s, names[i])) {
            px_steps(s, strlen(names[i]));
            *c = (cf_u32)(unsigned char)values[i];
            return CF_TRUE;
        }
    }
    return px_fail_at(s, &w, CF_REASON_ESCAPE,
                      "an entity that is not one of XML's own: &lt; &gt; &amp; &quot; "
                      "&apos;");
}

/* Puts `n` bytes after the `have` of `g`, with room for one more. */
static cf_bool px_put(px_scan* s, cfi_gather* g, size_t* have, const char* p,
                      size_t n) {
    if (!cf_sink_grow(s->out, &g->p, &g->cap, *have, *have + n + 1u)) {
        return cf_error_set(s->err, CF_E_MEMORY, NULL, s->file,
                            "no room to decode a string of a property list");
    }
    if (n != 0u) {
        (void)memcpy(&g->p[*have], p, n);
    }
    *have += n;
    return CF_TRUE;
}

/* How many bytes from the cursor stand for themselves: up to a '<', an '&', a carriage
   return, a "]]>" or a control. `in_cdata`, a '<' and an '&' do too. */
static size_t px_plain(const px_scan* s, cf_bool in_cdata) {
    const size_t left = (size_t)(s->end - s->p);
    size_t       n;

    for (n = 0u; n < left; ++n) {
        const unsigned char c = (unsigned char)s->p[n];

        if ((c < 0x20u) && (c != 9u) && (c != 10u)) {
            break;
        }
        if ((in_cdata == CF_FALSE) &&
            ((c == (unsigned char)'<') || (c == (unsigned char)'&'))) {
            break;
        }
        if ((c == (unsigned char)']') && ((left - n) >= 3u) &&
            (memcmp(&s->p[n], "]]>", 3u) == 0)) {
            break;
        }
    }
    return n;
}

/* One piece that is not plain, in the text or in a CDATA section. */
static cf_bool px_piece(px_scan* s, cfi_gather* g, size_t* have, cf_bool* in_cdata) {
    char   utf8[4];
    cf_u32 c = 0u;

    if (*s->p == '\r') {
        px_step(s); /* a line ends as XML has it, with a line feed alone */
        return ((s->p < s->end) && (*s->p == '\n')) ? CF_TRUE
                                                    : px_put(s, g, have, "\n", 1u);
    }
    if (px_sees(s, "]]>")) {
        if (*in_cdata == CF_FALSE) {
            return px_fail(s, CF_REASON_SYNTAX, "]]> outside of a CDATA section");
        }
        *in_cdata = CF_FALSE;
        px_steps(s, 3u);
        return CF_TRUE;
    }
    if (*s->p == '&') {
        return px_reference(s, &c)
                   ? px_put(s, g, have, utf8, cf_text_utf8_encode(c, utf8))
                   : CF_FALSE;
    }
    if (px_sees(s, "<![CDATA[")) {
        *in_cdata = CF_TRUE;
        px_steps(s, 9u);
        return CF_TRUE;
    }
    if (px_sees(s, "<!--")) {
        return px_comment(s);
    }
    if (px_sees(s, "<?")) {
        return px_past(s, "?>", "a processing instruction that does not end");
    }
    return px_fail(s, CF_REASON_SYNTAX,
                   (*s->p == '<') ? "a declaration inside of an element"
                                  : "a control character, which XML does not have");
}

/* The text of the element `t`, whose tag was read, and its end: a slice of the document
   where nothing in it stands for something else. */
static cf_bool px_text(px_scan* s, const px_tag* t, const px_place* w, cfi_gather* g,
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
    if (((size_t)(s->end - s->p) - n >= 2u) && (memcmp(&s->p[n], "</", 2u) == 0)) {
        *p    = s->p;
        *len  = n;
        whole = CF_TRUE;
        px_steps(s, n);
    }
    while (whole == CF_FALSE) {
        n = px_plain(s, in_cdata);
        if (!px_put(s, g, &have, s->p, n)) {
            return CF_FALSE;
        }
        px_steps(s, n);
        if (s->p >= s->end) {
            return px_fail_tag(s, w, CF_REASON_TRUNCATED, "the document ends inside",
                               t);
        }
        if ((in_cdata == CF_FALSE) && (*s->p == '<') && !px_sees(s, "<!") &&
            !px_sees(s, "<?")) {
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

/* The sink refused a value: its name is no key, or there was no room. */
static cf_bool px_refused(px_scan* s, const px_place* w, const char* name,
                          size_t nlen) {
    if (name == NULL) {
        return px_fail_at(s, w, CF_REASON_STORAGE, "the value could not be recorded");
    }
    return cf_text_fail_at(s->err, CF_E_KEY, s->file, w->line, w->col,
                           (size_t)(w->at - s->base), CF_REASON_KEY,
                           "'%S' is not a valid key", name, nlen);
}

static cf_bool px_emit(px_scan* s, const px_place* w, const char* name, size_t nlen,
                       const cf_value* v, cf_bool textual) {
    cf_loc loc;

    loc.file = s->file;
    loc.line = w->line;
    loc.col  = w->col;
    if (s->out->scalar(s->out->ctx, name, nlen, v, textual, &loc)) {
        return CF_TRUE;
    }
    return px_refused(s, w, name, nlen);
}

/* The digits of <integer>: decimal, or hexadecimal after 0x, and a sign. */
static cf_bool px_integer(px_scan* s, const px_place* w, const char* p, size_t len,
                          cf_value* v) {
    const cf_u64 most  = ~(cf_u64)0 >> 1;
    cf_u64       base  = 10u;
    cf_u64       n     = 0u;
    cf_u64       limit = most;
    cf_bool      minus = CF_FALSE;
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
        return px_fail_at(s, w, CF_REASON_SYNTAX, "an <integer> without digits");
    }
    for (; i < len; ++i) {
        const char c = p[i];
        cf_u64     d = 16u;

        if ((c >= '0') && (c <= '9')) {
            d = (cf_u64)c - (cf_u64)'0';
        } else if ((c >= 'a') && (c <= 'f')) {
            d = ((cf_u64)c - (cf_u64)'a') + 10u;
        } else if ((c >= 'A') && (c <= 'F')) {
            d = ((cf_u64)c - (cf_u64)'A') + 10u;
        } else {
            /* no digit */
        }
        if (d >= base) {
            return px_fail_at(s, w, CF_REASON_SYNTAX,
                              "an <integer> with something in it that is no digit");
        }
        if (n > ((limit - d) / base)) {
            if ((base == 10u) && ((s->numbers & CF_NUMBERS_TEXT) != 0u)) {
                cf_value_text(v, p, len); /* asked for (D-241) */
                return CF_TRUE;
            }
            return px_fail_at(s, w, CF_REASON_NUMBER_RANGE,
                              "an integer past 64 bits signed, which a configuration "
                              "does not hold");
        }
        n = (n * base) + d;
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

static cf_bool px_real(px_scan* s, const px_place* w, const char* p, size_t len,
                       cf_value* v, cf_bool* textual) {
    const char* word = px_not_finite(p, len);
#if CF_WITH_REAL
    double   d     = 0.0;
    unsigned flags = 0u;
    cf_bool  ok;
    size_t   i;
#endif

    if (word != NULL) {
        cf_value_text(v, word, strlen(word));
        *textual = CF_TRUE;
        return CF_TRUE;
    }
#if CF_WITH_REAL
    for (i = 0u; (i < len) &&
                 ((strchr("0123456789+-.eE", (int)p[i]) != NULL) && (p[i] != '\0'));
         ++i) {
        /* the bytes of a decimal */
    }
    ok = ((i == len) && (len != 0u)) ? cf_text_to_f64_flags(p, len, &d, NULL, &flags)
                                     : CF_FALSE;
    if (((flags & CF_F64_OVERFLOW) != 0u) && ((s->numbers & CF_NUMBERS_TEXT) != 0u)) {
        cf_value_text(v, p, len);
        return CF_TRUE;
    }
    if ((ok == CF_FALSE) && ((flags & CF_F64_OVERFLOW) != 0u)) {
        return px_fail_at(s, w, CF_REASON_NUMBER_RANGE,
                          "a real out of a double's range");
    }
    if (ok == CF_FALSE) {
        return px_fail_at(s, w, CF_REASON_SYNTAX, "a <real> that is no number");
    }
    if (((flags & CF_F64_UNDERFLOW) != 0u) &&
        ((s->numbers & CF_NUMBERS_NO_UNDERFLOW) != 0u)) {
        return px_fail_at(s, w, CF_REASON_NUMBER_RANGE, CFI_UNDERFLOW_TEXT);
    }
    cf_value_real(v, d);
    return CF_TRUE;
#else
    return px_fail_at(s, w, CF_REASON_UNSUPPORTED,
                      "this build has no floating point support");
#endif
}

/* The value of an element that is no container, its tag read. */
static cf_bool px_scalar(px_scan* s, const px_place* w, const px_tag* t,
                         const char* name, size_t nlen) {
    cf_bool     textual = CF_FALSE;
    cf_bool     ok      = CF_TRUE;
    const char* p       = NULL;
    size_t      len     = 0u;
    cf_value    v;

    if (!px_text(s, t, w, &s->text, &p, &len)) {
        return CF_FALSE;
    }
    if (t->name == PX_STRING) {
        cf_value_text(&v, p, len);
        return px_emit(s, w, name, nlen, &v, CF_FALSE);
    }
    while ((len != 0u) && px_is_space(p[len - 1u])) {
        --len;
    }
    while ((len != 0u) && px_is_space(p[0])) {
        p = &p[1];
        --len;
    }
    if (t->name == PX_INTEGER) {
        ok = px_integer(s, w, p, len, &v);
    } else if (t->name == PX_REAL) {
        ok = px_real(s, w, p, len, &v, &textual);
    } else if (len != 0u) {
        ok = px_fail_tag(s, w, CF_REASON_SYNTAX, "text inside", t);
    } else {
        cf_value_bool(&v, (t->name == PX_TRUE) ? CF_TRUE : CF_FALSE);
    }
    return ok ? px_emit(s, w, name, nlen, &v, textual) : CF_FALSE;
}

/* A container opens. An empty one closes at once. */
static cf_bool px_open(px_scan* s, const px_place* w, const px_tag* t, const char* name,
                       size_t nlen) {
    const cf_doc_sink* out   = s->out;
    const cf_bool      array = (t->name == PX_ARRAY) ? CF_TRUE : CF_FALSE;
    cf_bool            opened;

    if ((s->depth + 1) >= CF_MAX_DEPTH) {
        return cf_text_fail_at(s->err, CF_E_SOURCE, s->file, w->line, w->col,
                               (size_t)(w->at - s->base), CF_REASON_DEPTH,
                               "nests deeper than %d levels", (int)CF_MAX_DEPTH);
    }
    opened = (array != CF_FALSE) ? out->begin_array(out->ctx, name, nlen)
                                 : out->begin_table(out->ctx, name, nlen);
    if (!opened) {
        return px_refused(s, w, name, nlen);
    }
    ++s->depth;
    s->array[s->depth] = array;
    return CF_TRUE;
}

static cf_bool px_close(px_scan* s) {
    --s->depth;
    return s->out->end(s->out->ctx)
               ? CF_TRUE
               : px_fail(s, CF_REASON_STORAGE, "could not record this table");
}

/* The value whose tag was read, as `name`. */
static cf_bool px_value(px_scan* s, const px_place* w, const px_tag* t,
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
    case PX_TRUE:
    case PX_FALSE:
        return px_scalar(s, w, t, name, nlen);
    case PX_DATE:
        return px_fail_at(s, w, CF_REASON_UNSUPPORTED,
                          "a date, which a configuration has no type for");
    case PX_DATA:
        return px_fail_at(s, w, CF_REASON_UNSUPPORTED,
                          "data, which a configuration has no type for");
    case PX_KEY:
        return px_fail_at(s, w, CF_REASON_SYNTAX, "a <key> where a value belongs");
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
static cf_bool px_inner(px_scan* s, px_place* w, px_tag* t) {
    if (!px_misc(s, CF_FALSE, "text where an element belongs")) {
        return CF_FALSE;
    }
    if (s->p >= s->end) {
        return px_fail(s, CF_REASON_TRUNCATED,
                       (s->array[s->depth] != CF_FALSE)
                           ? "the document ends inside <array>"
                           : "the document ends inside <dict>");
    }
    px_here(s, w);
    return px_tag_read(s, t);
}

/* The next member of the container that is open, or its end. */
static cf_bool px_item(px_scan* s) {
    const cf_bool array = s->array[s->depth];
    const char*   key   = NULL;
    size_t        klen  = 0u;
    px_place      w;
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
            return px_fail_at(s, &w, CF_REASON_SYNTAX,
                              "a value with no <key> before it");
        }
        if (!px_text(s, &t, &w, &s->key, &key, &klen) || !px_inner(s, &w, &t)) {
            return CF_FALSE;
        }
        if ((t.closes != CF_FALSE) || (t.name == PX_KEY)) {
            return px_fail_at(s, &w, CF_REASON_SYNTAX,
                              "a <key> with no value after it");
        }
    }
    return px_value(s, &w, &t, key, klen);
}

/* <plist>, one dictionary, </plist>, and nothing after. */
static cf_bool px_document(px_scan* s) {
    static const char lost[] = "the document ends inside <plist>";
    px_place          w;
    px_tag            t;

    if (px_sees(s, "<?xml") && ((size_t)(s->end - s->p) > 5u) && px_is_space(s->p[5]) &&
        !px_declaration(s)) {
        return CF_FALSE;
    }
    if (!px_misc(s, CF_TRUE, "a property list is XML, and this is not")) {
        return CF_FALSE;
    }
    px_here(s, &w);
    if (s->p >= s->end) {
        return px_fail_at(s, &w, CF_REASON_EMPTY, "the document is empty");
    }
    if (!px_tag_read(s, &t)) {
        return CF_FALSE;
    }
    if ((t.name != PX_PLIST) || (t.closes != CF_FALSE)) {
        return px_fail_tag(s, &w, CF_REASON_SYNTAX,
                           "a property list begins with <plist>, and this with", &t);
    }
    if (t.old != CF_FALSE) {
        return px_fail_at(s, &w, CF_REASON_UNSUPPORTED,
                          "a property list of a version that is not 1.0");
    }
    if (t.empty == CF_FALSE) {
        if (!px_misc(s, CF_FALSE, "text where an element belongs")) {
            return CF_FALSE;
        }
        px_here(s, &w);
        if (s->p >= s->end) {
            return px_fail_at(s, &w, CF_REASON_TRUNCATED, lost);
        }
        if (!px_tag_read(s, &t)) {
            return CF_FALSE;
        }
    }
    if ((t.name != PX_DICT) || (t.closes != CF_FALSE)) {
        return px_fail_at(s, &w, CF_REASON_TOP_LEVEL,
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
    px_here(s, &w);
    if (s->p >= s->end) {
        return px_fail_at(s, &w, CF_REASON_TRUNCATED, lost);
    }
    if (!px_tag_read(s, &t)) {
        return CF_FALSE;
    }
    if ((t.name != PX_PLIST) || (t.closes == CF_FALSE)) {
        return px_fail_at(s, &w, CF_REASON_SYNTAX, "a property list with two values");
    }
    if (!px_misc(s, CF_FALSE, "data after the document")) {
        return CF_FALSE;
    }
    return (s->p >= s->end) ? CF_TRUE
                            : px_fail(s, CF_REASON_SYNTAX, "data after the document");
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
    s.base = (in->p != NULL) ? in->p : "";
    s.end  = &s.base[in->n];
    s.p    = s.base;
    if (px_sees(&s, "\xEF\xBB\xBF")) {
        s.p = &s.p[3];
    }
    cf_text_track_init(&s.tr, s.p);
    s.file    = (in->name != NULL) ? in->name : "<plist>";
    s.out     = out;
    s.err     = err;
    s.numbers = cfi_sink_numbers(out);
    s.depth   = -1;
    return px_document(&s);
}

/* Self-encoded, for the binary form is no text; the XML form is checked above. */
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
                                 NULL};

#endif /* CF_WITH_PLIST */
