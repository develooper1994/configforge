/*
 * toml.c - the built-in TOML 1.1.0 reader and writer. C89.
 *
 * Written here rather than vendored for the reason the INI codec is:
 * streaming, allocation-free, and every value with its place (D-62 has
 * why no TOML library was adopted). Begun as D-23's subset, it now reads
 * all of TOML 1.1.0 (and so 1.0.0), which toml-test holds it to:
 *
 *     # comment
 *     [server]                 tables, dotted:   [server.tls]
 *     port = 8080              integers:         1_000  0x1F  0o17  0b101
 *     ratio = 0.75             floats:           1e3  -2.5E-3
 *     name = "a\tb\u00e9"      basic strings, with escapes
 *     path = 'C:\raw'          literal strings
 *     on = true                booleans
 *     ports = [80, 443,]       arrays, over several lines, trailing comma
 *     tls = { cert = "x" }     inline tables
 *     db.pool.size = 4         dotted keys
 *     [[upstream]]             arrays of tables, reopened after other tables too
 *     text = """..."""         multi-line strings, basic and '''literal'''
 *     when = 1979-05-27T07:32:00Z   dates and times, as their text
 *     big = inf                inf and nan, as their text
 *
 * The library has no date type and holds no value that is not finite,
 * so a date, a time, inf and nan are their text as written, for a
 * definition to type. An array of tables reopened after another table
 * came between is read in two readings ("The plan"), since the event
 * stream has an array in one piece; a sink without workspace refuses it,
 * with a message that says what to write instead.
 *
 * What TOML forbids defining twice is refused, as the specification
 * says: a key set twice, a table with two [headers], an inline table or
 * a value added to afterwards, a dotted key adding to a table a [header]
 * defined. The record of what is defined lives in the sink's workspace
 * (reserve_work); a sink without one reads as 1.1 did, the later of two
 * keys winning. docs/Conformance.md has the score against toml-test.
 *
 * Every value carries its line and column, so explain() names the place
 * in a TOML file exactly as it does in any other.
 */

#include "doc_sink_internal.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_text.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include <string.h>
#include <stddef.h>

#if CF_WITH_TOML

/* ================================================================== *
 * Decoding
 * ================================================================== */

#define TOML_MAX_DEPTH CF_MAX_DEPTH

/* A key's length and offsets, sixteen bits: a TOML key, however the sizing
   mode (D-176) grows it, is at most 65535 bytes. */
typedef cf_u16 toml_len;

/* Split after the backslash: the Portable C Compiler reads a "\\" followed
   by u as the start of a universal character name, and stops. */
#define TOML_UNICODE_DIGITS                                                            \
    "\\"                                                                               \
    "x needs two hex digits, \\"                                                       \
    "u four and \\"                                                                    \
    "U eight"

/* The escapes of a TOML basic string, as data (D-102); \x and \e are 1.1's. */
static const cf_text_esc_simple toml_simple[] = {{'"', 34}, {'\\', 92}, {'b', 8},
                                                 {'t', 9},  {'n', 10},  {'f', 12},
                                                 {'r', 13}, {'e', 27},  {0, 0}};
static const cf_text_esc_family toml_family   = {
    toml_simple, "x", "u", "U", 0u, CF_ESC_AT_DIGITS, CF_NL_NONE};

/* What the open path is made of. A table segment is one header segment;
   an array of tables is one segment plus an element that has no name. */
typedef enum toml_kind { TOML_TABLE, TOML_ARRAY, TOML_ELEMENT } toml_kind;

/* Names are kept one after another in a single key-sized buffer, not a
   key-sized buffer each: the whole path has to fit in one configuration
   key anyway, and thirty-two of those would be eight kilobytes of stack
   spent on nothing (the budget is two). */
typedef struct toml_open {
    toml_len  at; /* the name, in toml_scan.names */
    toml_len  n;
    toml_kind kind;
} toml_open;

/* What the document has defined, for TOML's rule that a key or a table is
   defined once (toml.io/en/v1.0.0, "Keys", "Table", "Inline Table",
   "Array of Tables"). A tree of names: a node is a table, a value, or an
   element of an array, found by its parent and its name through a hash.
   It lives in the sink's workspace (cf_doc_sink.reserve_work), so the
   reader still owns no memory and a fixed arena bounds it. */
typedef enum toml_def {
    TOML_IMPLICIT, /* named on the way to a header: [a.b] makes a     */
    TOML_HEADER,   /* defined by [header], or an element of [[array]] */
    TOML_DOTTED,   /* made by a dotted key: a.b = 1 makes a           */
    TOML_INLINE,   /* an inline table, while it is being read         */
    TOML_SEALED,   /* an inline table, read: nothing may add to it    */
    TOML_VALUE,    /* a value, a value array among them               */
    TOML_TABLES    /* an array of tables                              */
} toml_def;

typedef struct toml_node {
    cf_u32   parent;
    cf_u32   chain; /* the next node in the same bucket; 0 ends it */
    cf_u32   name;  /* the name's offset in the pool, or the element's number */
    cf_u32   count; /* elements so far, for an array */
    cf_u32   head;  /* the plan's list (toml_plan): its first item, */
    cf_u32   tail;  /* and its last; 0 when there is none           */
    toml_len len;
    cf_u8    kind; /* a toml_def */
    cf_u8    elem; /* an element of an array, named by its number */
} toml_node;

typedef struct toml_scan {
    const char*          p;
    const char*          end;
    const char*          file;
    cf_text_track        tr;
    const cf_doc_sink*   out;
    cf_error*            err;
    cfi_toml_position_fn position;
    cfi_toml_observer*   position_ctx;
    const char**         last_append;   /* by depth, only in the ordered second pass */
    const char*          section_close; /* source end of the last replayed section */
    int                  depth;         /* nesting inside one value */
    toml_open            open[TOML_MAX_DEPTH]; /* the header path currently open */
    int                  nopen;
    char*                names; /* names_buf, or a block the sink lent (D-176) */
    size_t               ncap;
    size_t               nused;
    char*                closed; /* last array of tables left: closed_buf or a block */
    size_t               ccap;
    cf_bool              closed_set; /* and whether there was one */
    size_t               klimit;     /* the longest a key may be (cf_sink_key_limit) */
    char                 names_buf[CF_KEY_MAX];
    char                 closed_buf[CF_KEY_MAX];

    /* The definitions, when the sink lends workspace; node 0 is the root,
       and a bucket or a chain of 0 is empty, since the root is no one's
       child. `body` is the table a key = value line defines into. */
    cf_bool     track;
    toml_node*  nodes;
    size_t      nnodes, cnodes;
    cf_u32*     buckets;
    size_t      nbuckets;
    char*       pool;
    size_t      npool, cpool;
    cf_u32      body;
    cf_u32      seed;  /* what every hash of a name starts from */
    const char* begin; /* the input's first byte, for an offset */

    /* The plan (toml_plan), on the first of two readings: the sections,
       a header and the lines after it, in the document's order, and the
       order to read them in, which keeps an array of tables together. */
    cf_bool              plan;    /* the first reading: record, emit nothing */
    cf_bool              starved; /* a refusal for want of workspace */
    struct toml_section* sections;
    size_t               nsections;
    size_t               csections;
    struct toml_item*    items;
    size_t               nitems;
    size_t               citems;
    cf_u32*              order; /* NULL: the document's own order */
} toml_scan;

/* A section: where its header starts (the document's start for the
   lines before the first header), and the line it is on. */
typedef struct toml_section {
    const char*   at;
    cf_text_track tr;
} toml_section;

/* One entry of a list in the plan: a section, or an array of tables,
   whose own list holds what is read inside it. */
/* Both ID domains already fit in 31 bits: toml_room bounds node
   capacity below 2^30; toml_plan_room bounds section capacity below 2^31.
   The tag is private, unsigned, and never written to the input/output. */
#define TOML_ITEM_NODE ((cf_u32)1u << 31)

typedef struct toml_item {
    cf_u32 next;
    cf_u32 id; /* section number, or tagged array-node number */
} toml_item;

/* A dotted key, its segments in one buffer for the same reason. A key
   may have as many segments as a document has levels, and no more: the
   encoder writes the whole path of a table in one header, so a smaller
   limit here is a document that is written and cannot be read back. */
#define TOML_KEY_PARTS TOML_MAX_DEPTH

typedef struct toml_dkey {
    char*    buf; /* inl, or a block the sink lent where the key outgrows it */
    size_t   cap;
    toml_len at[TOML_KEY_PARTS];
    toml_len len[TOML_KEY_PARTS];
    int      n;
    char     inl[CF_KEY_MAX];
} toml_dkey;

#define TOML_SEG(k, i) ((k)->buf + (k)->at[i])

static const cf_text_syntax toml_syntax = {CF_BLANK_TOML, CF_NL_TOML,
                                           CF_SYN_HASH | CF_SYN_TOML_COMMENT};

static size_t toml_source_offset(const toml_scan* s, const char* at) {
    ptrdiff_t offset = at - s->begin;

    return (size_t)offset;
}

static cf_bool toml_position(toml_scan* s, const char* at, const char* count_at,
                             cf_bool ok) {
    cf_bool result = ok;

    if ((s->position != NULL) && !s->plan && (s->order != NULL)) {
        if (at != NULL) {
            size_t offset = toml_source_offset(s, at);

            if (count_at != NULL) {
                size_t count = toml_source_offset(s, count_at);

                (void)s->position(s->position_ctx, offset, CF_TRUE, &count, CF_TRUE);
            } else {
                (void)s->position(s->position_ctx, offset, CF_TRUE, NULL, CF_TRUE);
            }
        } else {
            result = s->position(s->position_ctx, 0u, CF_FALSE, NULL, ok);
        }
    }
    return result;
}

static cf_bool toml_emit_begin(toml_scan* s, const char* name, size_t n, cf_bool array,
                               const char* at) {
    cf_bool ok;

    (void)toml_position(s, at, NULL, CF_TRUE);
    if (array == CF_TRUE) {
        ok = s->out->begin_array(s->out->ctx, name, n);
    } else {
        ok = s->out->begin_table(s->out->ctx, name, n);
    }
    return toml_position(s, NULL, NULL, ok);
}

static cf_bool toml_emit_scalar(toml_scan* s, const char* name, size_t n,
                                const cf_value* v, cf_bool textual, const cf_loc* loc,
                                const char* at) {
    cf_bool ok;

    (void)toml_position(s, at, NULL, CF_TRUE);
    if (textual == CF_FALSE && (v->type == CF_TYPE_INT || v->type == CF_TYPE_REAL)) {
        /* The literal, from `at` to where the reader stands, goes with the
           value (D-241). */
        ok = cf_sink_number(s->out, name, n, v, at, (size_t)(s->p - at), loc);
    } else {
        ok = s->out->scalar(s->out->ctx, name, n, v, textual, loc);
    }
    return toml_position(s, NULL, NULL, ok);
}

static cf_bool toml_emit_end(toml_scan* s, const char* at, const char* count_at) {
    cf_bool ok;

    (void)toml_position(s, at, count_at, CF_TRUE);
    ok = s->out->end(s->out->ctx);
    return toml_position(s, NULL, NULL, ok);
}

static void toml_loc(const toml_scan* s, const char* at, cf_loc* out) {
    out->file = s->file;
    out->line = s->tr.line;
    out->col  = cf_text_track_col(&s->tr, at);
}

static cf_bool toml_fail(toml_scan* s, const char* at, int reason, const char* what) {
    unsigned int col = cf_text_track_col(&s->tr, at);

    return cf_text_fail_at(s->err, CF_E_SOURCE, s->file, s->tr.line, col,
                           (size_t)(at - s->begin), reason, "%s", what);
}

static void toml_blank(toml_scan* s) {
    s->p = cf_text_blanks(CF_BLANK_TOML, s->p, s->end);
}

static cf_bool toml_comment_result(toml_scan* s, int result, const char* bad) {
    if (result == CF_SKIP_CONTROL) {
        return toml_fail(s, bad, CF_REASON_CONTROL,
                         "a comment may not contain a control character");
    }
    if (result == CF_SKIP_UTF8) {
        return toml_fail(s, bad, CF_REASON_UTF8, "a comment is not valid UTF-8");
    }
    return CF_TRUE;
}

static cf_bool toml_comment(toml_scan* s) {
    const char* bad    = NULL;
    int         result = cf_text_comment(&toml_syntax, &s->p, s->end, &bad);

    return toml_comment_result(s, result, bad);
}

static cf_bool toml_space_lines(toml_scan* s) {
    const char* bad    = NULL;
    int         result = cf_text_skip(&toml_syntax, &s->tr, &s->p, s->end, &bad);

    return toml_comment_result(s, result, bad);
}

/* After a value or a header: only a comment may follow on the line. */
static cf_bool toml_end_of_line(toml_scan* s) {
    toml_blank(s);
    if (s->p < s->end && *s->p == '#' && !toml_comment(s)) {
        return CF_FALSE;
    }
    if (s->p < s->end && *s->p != '\n') {
        return toml_fail(s, s->p, CF_REASON_SYNTAX, "expected the end of the line");
    }
    return CF_TRUE;
}

/* Append k bytes, keeping room for the NUL; false, with the error set,
   when they do not fit. A NULL destination only counts. */
static cf_bool toml_put(toml_scan* s, char* dst, size_t* n, size_t cap, const char* p,
                        size_t k) {
    if (*n + k + 1 > cap) {
        return toml_fail(s, s->p, CF_REASON_TOO_LONG, "the string is too long");
    }
    if (dst != NULL) {
        memcpy(dst + *n, p, k);
    }
    *n += k;
    return CF_TRUE;
}

/* A line break inside a multi-line string, LF or CRLF: counted as a
   line, so what follows has its own line and column. */
static size_t toml_newline(toml_scan* s) {
    size_t k = cf_text_break(CF_NL_TOML, s->p, s->end);

    if (k != 0) {
        s->p += k;
        cf_text_track_line(&s->tr, s->p);
    }
    return k;
}

/* Decode, or measure with a NULL destination, using the same grammar.
   `multi` allows the multi-line forms, """ and ''', which a key may not
   be: their opening line break is dropped, line breaks are LF, and in
   the basic form a backslash ending a line drops it and the space and
   line breaks after it. */
static size_t toml_string(toml_scan* s, char* dst, size_t cap, cf_bool multi) {
    char    q  = *s->p;
    size_t  n  = 0;
    cf_bool ml = CF_FALSE;

    if (s->end - s->p >= 3 && s->p[1] == q && s->p[2] == q) {
        if (!multi) {
            toml_fail(s, s->p, CF_REASON_SYNTAX,
                      "a key may not be a multi-line string");
            return (size_t)-1;
        }
        ml = CF_TRUE;
        s->p += 3;
        (void)toml_newline(s);
    } else {
        ++s->p;
    }
    while (s->p < s->end) {
        unsigned char c = (unsigned char)*s->p;
        if (c == (unsigned char)q) {
            size_t run = 1;
            if (ml) {
                while (s->p + run < s->end && s->p[run] == q) {
                    ++run;
                }
                if (run < 3) {
                    if (!toml_put(s, dst, &n, cap, s->p, run)) {
                        return (size_t)-1;
                    }
                    s->p += run;
                    continue;
                }
                if (run > 5) {
                    toml_fail(s, s->p + 5, CF_REASON_SYNTAX,
                              "more than two quotes before the closing three");
                    return (size_t)-1;
                }
                /* """"" is two quotes in the string, then its end. */
                if (!toml_put(s, dst, &n, cap, s->p, run - 3)) {
                    return (size_t)-1;
                }
            }
            s->p += run;
            if (dst != NULL) {
                dst[n] = '\0';
            }
            return n;
        }
        if (ml && (c == '\n' || c == '\r')) {
            if (toml_newline(s) == 0) {
                toml_fail(s, s->p, CF_REASON_CONTROL,
                          "a string may not contain a control character");
                return (size_t)-1;
            }
            if (!toml_put(s, dst, &n, cap, "\n", 1)) {
                return (size_t)-1;
            }
            continue;
        }
        if (ml && c == '\\' && q == '"') {
            /* A backslash, then only space to the end of the line. */
            const char* t = s->p + 1;
            while (t < s->end && (*t == ' ' || *t == '\t')) {
                ++t;
            }
            if (t < s->end &&
                (*t == '\n' || (*t == '\r' && s->end - t >= 2 && t[1] == '\n'))) {
                s->p = t;
                for (;;) {
                    if (toml_newline(s) > 0) {
                        continue;
                    }
                    if (s->p < s->end && (*s->p == ' ' || *s->p == '\t')) {
                        ++s->p;
                        continue;
                    }
                    break;
                }
                continue;
            }
        }
        if (c == '\n') {
            toml_fail(s, s->p, CF_REASON_TRUNCATED,
                      "the string is not closed on its line");
            return (size_t)-1;
        }
        if ((c < 0x20u && c != '\t') || c == 0x7Fu) {
            toml_fail(s, s->p, CF_REASON_CONTROL,
                      "a string may not contain a control character");
            return (size_t)-1;
        }
        if (c >= 0x80u) {
            cf_u32 cp;
            size_t k = cf_text_utf8_decode(s->p, s->end, &cp);
            if (k == 0) {
                toml_fail(s, s->p, CF_REASON_UTF8, "a string is not valid UTF-8");
                return (size_t)-1;
            }
            if (n + k + 1 > cap) {
                toml_fail(s, s->p, CF_REASON_TOO_LONG,
                          multi ? "the string is too long" : "the key is too long");
                return (size_t)-1;
            }
            if (dst != NULL) {
                memcpy(dst + n, s->p, k);
            }
            n += k;
            s->p += k;
            continue;
        }
        if (c == '\\' && q == '"') {
            cf_text_esc r;
            char        enc[4];
            size_t      k;

            ++s->p;
            if (s->p >= s->end) {
                toml_fail(s, s->p, CF_REASON_TRUNCATED,
                          "escape at the end of the input");
                return (size_t)-1;
            }
            cf_text_esc_decode(&toml_family, s->p, s->end, &r);
            if (r.kind == CF_ESC_OTHER) {
                toml_fail(s, s->p, CF_REASON_ESCAPE, "unknown escape");
                return (size_t)-1;
            }
            if (r.kind == CF_ESC_E_DIGITS) {
                toml_fail(s, s->p + r.at, CF_REASON_ESCAPE, TOML_UNICODE_DIGITS);
                return (size_t)-1;
            }
            if (r.kind == CF_ESC_E_SCALAR) {
                toml_fail(s, s->p + r.at, CF_REASON_ESCAPE,
                          "not a Unicode scalar value");
                return (size_t)-1;
            }
            s->p += r.used;
            k = cf_text_utf8_encode(r.cp, enc);
            if (n + k + 1 > cap) {
                toml_fail(s, s->p, CF_REASON_TOO_LONG,
                          multi ? "the string is too long" : "the key is too long");
                return (size_t)-1;
            }
            if (dst != NULL) {
                memcpy(dst + n, enc, k);
            }
            n += k;
            continue;
        }
        if (n + 2 > cap) {
            toml_fail(s, s->p, CF_REASON_TOO_LONG,
                      multi ? "the string is too long" : "the key is too long");
            return (size_t)-1;
        }
        if (dst != NULL) {
            dst[n] = (char)c;
        }
        ++n;
        ++s->p;
    }
    toml_fail(s, s->p, CF_REASON_TRUNCATED, "the string is not closed");
    return (size_t)-1;
}

/* The refusal of a byte past ASCII in a bare key. */
#define TOML_BARE_ASCII                                                                \
    "a bare key holds only ASCII letters, digits, '_' and '-'; quote it"

static cf_bool toml_bare(int c) {
    return (cf_is_alnum(c) || c == '_' || c == '-') ? CF_TRUE : CF_FALSE;
}

/* One key segment: bare, "quoted" or 'quoted'. A quoted one that does not
   fit is refused as a key, as a bare one is, not with the string scanner's
   words: the fix is a shorter key (tomldiff.known, "the key is too long"). */
static size_t toml_key_segment(toml_scan* s, char* dst, size_t cap) {
    size_t n = 0;

    if (s->p < s->end && (*s->p == '"' || *s->p == '\'')) {
        return toml_string(s, dst, cap, CF_FALSE);
    }
    while (s->p < s->end && toml_bare((unsigned char)*s->p)) {
        if (n + 1 >= cap) {
            toml_fail(s, s->p, CF_REASON_TOO_LONG, "the key is too long");
            return (size_t)-1;
        }
        dst[n++] = *s->p++;
    }
    {
        /* TOML 1.0 and 1.1, Keys: a bare key is A-Za-z0-9_- only, and a key
           with any other letter is quoted. Said apart from "expected a key",
           so the user learns the fix (K-4b: tomlc17 reads such a key). */
        const char* why = NULL;

        if ((s->p < s->end) && ((unsigned char)*s->p >= 0x80u)) {
            why = TOML_BARE_ASCII;
        } else if (n == 0u) {
            why = "expected a key";
        } else {
            dst[n] = '\0';
        }
        if (why != NULL) {
            toml_fail(s, s->p, CF_REASON_SYNTAX, why);
            n = (size_t)-1;
        }
    }
    return n;
}

static cf_bool toml_no_room(toml_scan* s);

/* The length of the key segment at s->p, measured and left where it was:
   0 for a bare one that is empty, which the decoder then refuses. */
static size_t toml_key_measure(toml_scan* s) {
    const char* start = s->p;
    size_t      n     = 0;

    if (s->p < s->end && (*s->p == '"' || *s->p == '\'')) {
        n = toml_string(s, NULL, (size_t)-1, CF_FALSE);
    } else {
        while (s->p < s->end && toml_bare((unsigned char)*s->p)) {
            ++s->p;
        }
        n = (size_t)(s->p - start);
    }
    s->p = start;
    return n;
}

/* Room in the key for a segment of n bytes after `used`, where the sizing
   mode allows more than the build's buffer: the buffer doubled, the
   segments before it copied. A segment past the limit is a budget. */
static cf_bool toml_key_grow(toml_scan* s, toml_dkey* k, size_t used) {
    size_t n = toml_key_measure(s);

    if (n == (size_t)-1) {
        return CF_FALSE;
    }
    if (n == 0) {
        return CF_TRUE; /* nothing there: the decoder says what is wrong */
    }
    if (used + n > s->klimit) {
        return toml_fail(s, s->p, CF_REASON_BUDGET,
                         "a key is longer than the sizing cap");
    }
    if (!cf_sink_grow(s->out, &k->buf, &k->cap, used, used + n + 1u)) {
        return toml_no_room(s);
    }
    return CF_TRUE;
}

/* A dotted key into segments. Only relative keys count the open path. */
static cf_bool toml_key(toml_scan* s, toml_dkey* k, size_t prefix) {
    size_t  used = 0;
    cf_bool ok   = CF_TRUE;

    k->buf = k->inl;
    k->cap = sizeof k->inl;
    k->n   = 0;
    for (;;) {
        size_t n;

        toml_blank(s);
        if (k->n >= TOML_KEY_PARTS) {
            return toml_fail(s, s->p, CF_REASON_TOO_LONG, "the key has too many parts");
        }
        if (s->klimit > (size_t)CF_KEY_MAX - 1u && !toml_key_grow(s, k, used)) {
            return CF_FALSE;
        }
        if (used + 2 > k->cap) {
            return toml_fail(s, s->p, CF_REASON_TOO_LONG, "the key is too long");
        }
        n = toml_key_segment(s, k->buf + used, k->cap - used);
        if (n == (size_t)-1) {
            return CF_FALSE;
        }
        k->at[k->n]  = (toml_len)used;
        k->len[k->n] = (toml_len)n;
        ++k->n;
        used += n + 1;
        /* The header's path and this key joined with dots are one byte less
           than their segments and NULs: the last NUL has no dot after it. */
        if ((s->klimit <= ((size_t)CF_KEY_MAX - 1u)) &&
            (((prefix + used) - 1u) > ((size_t)CF_KEY_MAX - 2u))) {
            ok = toml_fail(s, s->p, CF_REASON_TOO_LONG, "the key is too long");
        } else {
            toml_blank(s);
            if ((s->p < s->end) && (*s->p == '.')) {
                ++s->p;
                continue;
            }
        }
        break;
    }
    return ok;
}

/* ------------------------------------------------------------------ *
 * Definitions
 *
 * What TOML forbids defining twice, checked as the document is read: a
 * key set twice, a table given two [headers], a [header] or a dotted key
 * adding to an inline table or to a value, a dotted key adding to a
 * table a [header] defined, and [[name]] on what is not an array of
 * tables. Each costs a hash lookup, so a document of n keys costs O(n).
 * ------------------------------------------------------------------ */

static cf_bool toml_fail_named(toml_scan* s, const char* at, const char* name, size_t n,
                               int reason, const char* what) {
    /* cf_fmt has no precision for %s: the name is copied, cut short
       where the message would not hold it. */
    char   text[CF_MESSAGE_MAX];
    size_t room = sizeof text - 4; /* two quotes, a space, the NUL */
    size_t w = strlen(what), k = 0;

    if (w > room) {
        w = room;
    }
    if (n > room - w) {
        n = room - w;
    }
    text[k++] = '\'';
    memcpy(text + k, name, n);
    k += n;
    text[k++] = '\'';
    text[k++] = ' ';
    memcpy(text + k, what, w);
    k += w;
    text[k] = '\0';
    return toml_fail(s, at, reason, text);
}

static cf_bool toml_no_room(toml_scan* s) {
    s->starved = CF_TRUE;
    (void)cf_error_set(s->err, CF_E_MEMORY, NULL, s->file,
                       "no room to record the TOML document's definitions");
    return CF_FALSE;
}

/* FNV-1a from the decode's seed, over the parent, and the name or the
   element's number. */
static cf_u32 toml_hash(cf_u32 seed, cf_u32 parent, cf_u8 elem, const char* p, size_t n,
                        cf_u32 index) {
    cf_u32 h = seed;
    size_t i;
    for (i = 0; i < 4; ++i) {
        h = (h ^ ((parent >> (8 * i)) & 0xFFu)) * 16777619u;
    }
    if (elem) {
        for (i = 0; i < 4; ++i) {
            h = (h ^ ((index >> (8 * i)) & 0xFFu)) * 16777619u;
        }
        return (h ^ 0x5Au) * 16777619u;
    }
    for (i = 0; i < n; ++i) {
        h = (h ^ (cf_u32)(unsigned char)p[i]) * 16777619u;
    }
    return h;
}

/* The child of `parent` named p[0..n), or element `index` of it; 0 when
   there is none. */
static cf_u32 toml_find(const toml_scan* s, cf_u32 parent, cf_u8 elem, const char* p,
                        size_t n, cf_u32 index) {
    cf_u32 i =
        s->buckets[toml_hash(s->seed, parent, elem, p, n, index) & (s->nbuckets - 1)];
    while (i != 0) {
        const toml_node* x = &s->nodes[i];
        if (x->parent == parent && x->elem == elem &&
            (elem ? x->name == index
                  : ((size_t)x->len == n && memcmp(s->pool + x->name, p, n) == 0))) {
            return i;
        }
        i = x->chain;
    }
    return 0;
}

/* Room for one more node: a block twice the size, the nodes copied, and
   a bucket array twice that, rehashed. What was outgrown stays where the
   sink put it until the decode is over. */
static cf_bool toml_room(toml_scan* s, size_t text) {
    if (s->nnodes + 1 > s->cnodes) {
        size_t     c = s->cnodes * 2, nb = c * 2, i;
        toml_node* nodes;
        cf_u32*    buckets;
        if (c > (cf_u32)-1 / 4 || nb > (size_t)-1 / sizeof *buckets) {
            return toml_no_room(s);
        }
        nodes   = (toml_node*)s->out->reserve_work(s->out->ctx, c * sizeof *nodes);
        buckets = (cf_u32*)s->out->reserve_work(s->out->ctx, nb * sizeof *buckets);
        if (nodes == NULL || buckets == NULL) {
            return toml_no_room(s);
        }
        memcpy(nodes, s->nodes, s->nnodes * sizeof *nodes);
        memset(buckets, 0, nb * sizeof *buckets);
        for (i = 1; i < s->nnodes; ++i) {
            toml_node*  x  = &nodes[i];
            const char* nm = x->elem ? NULL : s->pool + x->name;
            cf_u32      h;

            h = toml_hash(s->seed, x->parent, x->elem, nm, x->len, x->name);
            h &= (cf_u32)(nb - 1);

            x->chain   = buckets[h];
            buckets[h] = (cf_u32)i;
        }
        s->nodes    = nodes;
        s->cnodes   = c;
        s->buckets  = buckets;
        s->nbuckets = nb;
    }
    if (s->npool + text > s->cpool) {
        size_t c = s->cpool * 2;
        char*  pool;
        while (c < s->npool + text) {
            c *= 2;
        }
        if (c > (cf_u32)-1) {
            return toml_no_room(s);
        }
        pool = (char*)s->out->reserve_work(s->out->ctx, c);
        if (pool == NULL) {
            return toml_no_room(s);
        }
        memcpy(pool, s->pool, s->npool);
        s->pool  = pool;
        s->cpool = c;
    }
    return CF_TRUE;
}

/* A new child of `parent`; 0, with the error set, when there is no room.
   An element's name is its number, and an element is never looked up by
   text, so its hash takes the number in place of a name. */
static cf_u32 toml_add(toml_scan* s, cf_u32 parent, cf_u8 elem, const char* p, size_t n,
                       cf_u32 index, toml_def kind) {
    toml_node* x;
    cf_u32     h, i;

    if (!toml_room(s, elem ? 0 : n)) {
        return 0;
    }
    i         = (cf_u32)s->nnodes++;
    x         = &s->nodes[i];
    x->parent = parent;
    x->count  = 0;
    x->head   = 0;
    x->tail   = 0;
    x->kind   = (cf_u8)kind;
    x->elem   = elem;
    if (elem) {
        x->name = index;
        x->len  = 0;
    } else {
        memcpy(s->pool + s->npool, p, n);
        x->name = (cf_u32)s->npool;
        x->len  = (toml_len)n;
        s->npool += n;
    }
    h = toml_hash(s->seed, parent, elem, p, n, index) & (cf_u32)(s->nbuckets - 1);
    x->chain      = s->buckets[h];
    s->buckets[h] = i;
    return i;
}

/* The workspace for the definitions, when the sink lends it: a sink too
   old to have reserve_work, or one that leaves it NULL, reads as 1.1 did,
   the later of two keys winning. */
static cf_bool toml_track_init(toml_scan* s) {
    const cf_doc_sink* o = s->out;

    s->track   = CF_FALSE;
    s->nodes   = NULL;
    s->buckets = NULL;
    s->pool    = NULL;
    s->seed    = (cf_u32)cf_text_seed(s);
    if (!cfi_doc_sink_has_work(o)) {
        return CF_TRUE;
    }
    s->cnodes   = 64;
    s->nbuckets = 128;
    s->cpool    = 0;
    s->nodes    = (toml_node*)o->reserve_work(o->ctx, s->cnodes * sizeof *s->nodes);
    s->buckets  = (cf_u32*)o->reserve_work(o->ctx, s->nbuckets * sizeof *s->buckets);
    if (!cf_sink_grow(o, &s->pool, &s->cpool, 0u, 512u) || s->nodes == NULL ||
        s->buckets == NULL) {
        return toml_no_room(s);
    }
    memset(s->buckets, 0, s->nbuckets * sizeof *s->buckets);
    memset(&s->nodes[0], 0, sizeof s->nodes[0]);
    s->nodes[0].kind = (cf_u8)TOML_HEADER;
    s->nnodes        = 1;
    s->npool         = 0;
    s->track         = CF_TRUE;
    return CF_TRUE;
}

/* A key = value line's key: each leading segment a table the dotted key
   makes or one it made before, and the last one new. Returns the node
   the value defines, or 0 with the error set. */
static cf_u32 toml_define_key(toml_scan* s, const toml_dkey* k, const char* at,
                              toml_def kind) {
    cf_u32 node = s->body;
    int    i;

    for (i = 0; i + 1 < k->n; ++i) {
        cf_u32 c;
        c = toml_find(s, node, 0, TOML_SEG(k, i), k->len[i], 0);
        if (c == 0) {
            c = toml_add(s, node, 0, TOML_SEG(k, i), k->len[i], 0, TOML_DOTTED);
            if (c == 0) {
                return 0;
            }
        } else if (s->nodes[c].kind != (cf_u8)TOML_DOTTED) {
            const char* why;
            switch ((toml_def)s->nodes[c].kind) {
            case TOML_VALUE:
                why = "is a value, not a table";
                break;
            case TOML_SEALED:
            case TOML_INLINE:
                why = "is an inline table, which is complete as written";
                break;
            case TOML_TABLES:
                why = "is an array of tables; a dotted key may not add to it";
                break;
            case TOML_IMPLICIT:
            case TOML_HEADER:
            case TOML_DOTTED:
            default:
                why = "is a table a [header] defines; a dotted key may not add to it";
                break;
            }
            toml_fail_named(s, at, TOML_SEG(k, i), k->len[i], CF_REASON_STRUCTURE, why);
            return 0;
        }
        node = c;
    }
    if (toml_find(s, node, 0, TOML_SEG(k, i), k->len[i], 0) != 0) {
        toml_fail_named(s, at, TOML_SEG(k, i), k->len[i], CF_REASON_DUPLICATE_KEY,
                        "is already defined; TOML defines a key once");
        return 0;
    }
    return toml_add(s, node, 0, TOML_SEG(k, i), k->len[i], 0, kind);
}

/* A [header] or [[header]]: each leading segment a table, or the last
   element of an array of tables, and the last one a table defined here
   for the first time, or an array of tables given a new element. Sets
   the body the lines after it define into, *existed when the array was
   there before, and *through to the last leading segment that is an
   array of tables (-1 when none is). */
static cf_bool toml_define_header(toml_scan* s, const toml_dkey* k, const char* at,
                                  cf_bool is_array, cf_bool* existed, int* through) {
    cf_u32 node = 0, c;
    int    i;

    *existed = CF_FALSE;
    *through = -1;
    for (i = 0; i + 1 < k->n; ++i) {
        c = toml_find(s, node, 0, TOML_SEG(k, i), k->len[i], 0);
        if (c == 0) {
            c = toml_add(s, node, 0, TOML_SEG(k, i), k->len[i], 0, TOML_IMPLICIT);
            if (c == 0) {
                return CF_FALSE;
            }
        } else {
            switch ((toml_def)s->nodes[c].kind) {
            case TOML_IMPLICIT:
            case TOML_HEADER:
            case TOML_DOTTED:
                break;
            case TOML_TABLES:
                c        = toml_find(s, c, 1, NULL, 0, s->nodes[c].count - 1u);
                *through = i;
                break;
            case TOML_VALUE:
                return toml_fail_named(s, at, TOML_SEG(k, i), k->len[i],
                                       CF_REASON_STRUCTURE, "is a value, not a table");
            case TOML_INLINE:
            case TOML_SEALED:
            default:
                return toml_fail_named(s, at, TOML_SEG(k, i), k->len[i],
                                       CF_REASON_STRUCTURE,
                                       "is an inline table, which is complete as "
                                       "written");
            }
        }
        node = c;
    }
    c = toml_find(s, node, 0, TOML_SEG(k, i), k->len[i], 0);
    if (is_array) {
        if (c == 0) {
            c = toml_add(s, node, 0, TOML_SEG(k, i), k->len[i], 0, TOML_TABLES);
            if (c == 0) {
                return CF_FALSE;
            }
        } else if (s->nodes[c].kind != (cf_u8)TOML_TABLES) {
            return toml_fail_named(s, at, TOML_SEG(k, i), k->len[i],
                                   CF_REASON_DUPLICATE_KEY,
                                   "is already defined, and not as an array of tables");
        } else {
            *existed = CF_TRUE;
        }
        node = toml_add(s, c, 1, NULL, 0, s->nodes[c].count, TOML_HEADER);
        if (node == 0) {
            return CF_FALSE;
        }
        ++s->nodes[c].count;
    } else if (c == 0) {
        node = toml_add(s, node, 0, TOML_SEG(k, i), k->len[i], 0, TOML_HEADER);
        if (node == 0) {
            return CF_FALSE;
        }
    } else if (s->nodes[c].kind == (cf_u8)TOML_IMPLICIT) {
        s->nodes[c].kind = (cf_u8)TOML_HEADER;
        node             = c;
    } else {
        const char* why;
        int         reason = CF_REASON_STRUCTURE;
        switch ((toml_def)s->nodes[c].kind) {
        case TOML_HEADER:
            reason = CF_REASON_DUPLICATE_KEY;
            why    = "is a table defined twice; TOML defines a table once";
            break;
        case TOML_DOTTED:
            reason = CF_REASON_DUPLICATE_KEY;
            why    = "was defined by dotted keys; a [header] may not define it again";
            break;
        case TOML_TABLES:
            why = "is an array of tables; [[...]] adds an element to it";
            break;
        case TOML_VALUE:
            why = "is a value, not a table";
            break;
        case TOML_IMPLICIT:
        case TOML_INLINE:
        case TOML_SEALED:
        default:
            why = "is an inline table, which is complete as written";
            break;
        }
        return toml_fail_named(s, at, TOML_SEG(k, i), k->len[i], reason, why);
    }
    s->body = node;
    return CF_TRUE;
}

#define TOML_NUMBER_CAPACITY "malformed number: too many digits"

/* One run of digits in `base`, as the TOML 1.0 ABNF writes it: a digit,
   then digits each optionally after one underscore - so an underscore
   only ever stands between two digits. Appended to buf without the
   underscores; false when there is no digit, or an underscore is not
   between two. */
static cf_bool toml_digits(toml_scan* s, int base, char* buf, size_t cap, size_t* n) {
    cf_bool any = CF_FALSE;

    for (;;) {
        int d = (s->p < s->end) ? cf_text_hex_value((unsigned char)*s->p) : -1;
        if (d >= 0 && d < base) {
            if (*n + 1 >= cap) {
                *n = cap; /* Sentinel: no byte was appended. */
                return CF_FALSE;
            }
            buf[(*n)++] = *s->p++;
            any         = CF_TRUE;
            continue;
        }
        if (any && s->p + 1 < s->end && *s->p == '_') {
            int next = cf_text_hex_value((unsigned char)s->p[1]);
            if (next >= 0 && next < base) {
                ++s->p;
                continue;
            }
        }
        return any;
    }
}

/* Integers and floats, by the TOML 1.0 grammar:
       dec-int   = [ "+" / "-" ] ( "0" / digit1-9 *( DIGIT / "_" DIGIT ) )
       hex-int   = "0x" HEXDIG *( HEXDIG / "_" HEXDIG )   (and 0o, 0b; unsigned)
       float     = dec-int ( exp / frac [ exp ] )
       frac      = "." zero-prefixable-int
       exp       = ( "e" / "E" ) [ "+" / "-" ] zero-prefixable-int
   The toml-test suite found 01, 1., .5, 1__0 and +0x1 accepted. Dates
   are recognised in order to refuse them. */
/* n digits at p as a number, or -1 when any is not a digit. */
static int toml_fixed(const char* p, const char* end, int n) {
    int v = 0, i;
    if (end - p < n) {
        return -1;
    }
    for (i = 0; i < n; ++i) {
        if (!cf_is_digit((unsigned char)p[i])) {
            return -1;
        }
        v = v * 10 + (p[i] - '0');
    }
    return v;
}

/* HH:MM[:SS[.fraction]] at s->p, as TOML 1.1 writes a time: seconds
   are optional, a fraction only after them, and 60 is a leap second. */
static cf_bool toml_time(toml_scan* s) {
    int h = toml_fixed(s->p, s->end, 2), m, sec;
    if (h < 0 || s->end - s->p < 5 || s->p[2] != ':') {
        return CF_FALSE;
    }
    m = toml_fixed(s->p + 3, s->end, 2);
    if (h > 23 || m < 0 || m > 59) {
        return CF_FALSE;
    }
    if (s->end - s->p < 6 || s->p[5] != ':') {
        s->p += 5;
        return CF_TRUE; /* no seconds */
    }
    sec = (s->end - s->p >= 8) ? toml_fixed(s->p + 6, s->end, 2) : -1;
    if (sec < 0 || sec > 60) {
        return CF_FALSE;
    }
    s->p += 8;
    if (s->p < s->end && *s->p == '.') {
        ++s->p;
        if (s->p >= s->end || !cf_is_digit((unsigned char)*s->p)) {
            return CF_FALSE;
        }
        while (s->p < s->end && cf_is_digit((unsigned char)*s->p)) {
            ++s->p;
        }
    }
    return CF_TRUE;
}

/* A date, a time, or both, with or without an offset: TOML's four kinds
   of date-time (RFC 3339, the date checked against its month, leap years
   included). The library has no date type, so the value is its text, as
   written, for a definition to type: a key defined as text takes it as
   it is, and nothing reads it as a number. Called only where the text
   begins as a date or a time does. */
static cf_bool toml_datetime(toml_scan* s, cf_value* v) {
    static const int days[12] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const char*      start    = s->p;

    if (toml_fixed(s->p, s->end, 4) >= 0 && s->end - s->p >= 10 && s->p[4] == '-' &&
        s->p[7] == '-') {
        int y = toml_fixed(s->p, s->end, 4), mo = toml_fixed(s->p + 5, s->end, 2),
            d    = toml_fixed(s->p + 8, s->end, 2);
        int leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
        if (mo < 1 || mo > 12 || d < 1 || d > days[mo - 1] ||
            (mo == 2 && d == 29 && !leap)) {
            return toml_fail(s, start, CF_REASON_NUMBER,
                             "not a date: the month or the day is out of range");
        }
        s->p += 10;
        /* A space is the delimiter only when a time follows it. */
        if (s->p < s->end && (*s->p == 'T' || *s->p == 't' ||
                              (*s->p == ' ' && toml_fixed(s->p + 1, s->end, 2) >= 0 &&
                               s->end - s->p > 3 && s->p[3] == ':'))) {
            ++s->p;
            if (!toml_time(s)) {
                return toml_fail(s, start, CF_REASON_NUMBER,
                                 "not a date-time: the time is malformed");
            }
            if (s->p < s->end && (*s->p == 'Z' || *s->p == 'z')) {
                ++s->p;
            } else if (s->p < s->end && (*s->p == '+' || *s->p == '-')) {
                int oh = toml_fixed(s->p + 1, s->end, 2), om;
                if (oh < 0 || s->end - s->p < 6 || s->p[3] != ':') {
                    return toml_fail(s, start, CF_REASON_NUMBER,
                                     "not a date-time: the offset is malformed");
                }
                om = toml_fixed(s->p + 4, s->end, 2);
                if (oh > 23 || om < 0 || om > 59) {
                    return toml_fail(s, start, CF_REASON_NUMBER,
                                     "not a date-time: the offset is out of range");
                }
                s->p += 6;
            }
        }
    } else if (!toml_time(s)) {
        return toml_fail(s, start, CF_REASON_NUMBER, "not a time: HH:MM or HH:MM:SS");
    }
    if (s->p < s->end && (cf_is_alnum((unsigned char)*s->p) || *s->p == '.' ||
                          *s->p == ':' || *s->p == '-' || *s->p == '+')) {
        return toml_fail(s, start, CF_REASON_NUMBER, "malformed date or time");
    }
    cf_value_text(v, start, (size_t)(s->p - start));
    return CF_TRUE;
}

/* Append the marker and optional exponent sign. Report capacity via the
   same sentinel as toml_digits. The caller already checked the marker. */
static cf_bool toml_number_part(toml_scan* s, char* buf, size_t cap, size_t* n,
                                cf_bool exponent) {
    size_t  room = cap - 1u;
    cf_bool ok   = CF_FALSE;

    if (*n < room) {
        buf[*n] = *s->p;
        ++(*n);
        ++s->p;
        if ((exponent == CF_TRUE) && (s->p < s->end) &&
            ((*s->p == '+') || (*s->p == '-'))) {
            if (*n < room) {
                buf[*n] = *s->p;
                ++(*n);
                ++s->p;
            } else {
                *n = cap;
            }
        }
        if (*n < cap) {
            ok = toml_digits(s, 10, buf, cap, n);
        }
    } else {
        *n = cap;
    }
    return ok;
}

/* Known power-of-two radix: preserve syntax and
   error order. Report overflow only after syntax, even for long tails. */
static cf_bool toml_radix_int(toml_scan* s, const char* start, cf_value* v, int base) {
    unsigned int shift;
    cf_bool      overflow = CF_FALSE;
    cf_u64       acc      = 0u;
    cf_bool      any      = CF_FALSE;
    cf_bool      ok       = CF_FALSE;
    if (base == 16) {
        shift = 4u;
    } else if (base == 8) {
        shift = 3u;
    } else {
        shift = 1u;
    }
    for (;;) {
        int d = (s->p < s->end) ? cf_text_hex_value((unsigned char)*s->p) : -1;
        if ((d >= 0) && (d < base)) {
            any = CF_TRUE;
            ++s->p;
            /* Keep reading syntax after overflow, but do not shift away
               bits: the range check follows the complete token check. */
            if (acc > (CF_U64_MAX >> shift)) {
                overflow = CF_TRUE;
            } else {
                acc = (acc << shift) | (cf_u64)d;
            }
            continue;
        }
        if ((any == CF_TRUE) && (s->p < s->end) && (&s->p[1] < s->end) &&
            (*s->p == '_')) {
            int next = cf_text_hex_value((unsigned char)s->p[1]);
            if ((next >= 0) && (next < base)) {
                ++s->p;
                continue;
            }
        }
        break;
    }
    if (any == CF_FALSE) {
        ok = toml_fail(s, start, CF_REASON_NUMBER, "malformed integer");
    } else if ((s->p < s->end) &&
               (cf_is_alpha((unsigned char)*s->p) || (*s->p == '_') || (*s->p == '.') ||
                cf_is_digit((unsigned char)*s->p))) {
        ok = toml_fail(s, start, CF_REASON_NUMBER, "malformed number");
    } else if (overflow == CF_TRUE) {
        ok = toml_fail(s, start, CF_REASON_NUMBER_RANGE,
                       "the integer does not fit in 64 bits");
    } else if (acc > (cf_u64)CF_I64_MAX) {
        ok = toml_fail(s, start, CF_REASON_NUMBER_RANGE,
                       "a hexadecimal, octal or binary integer is unsigned and "
                       "must fit in 63 bits");
    } else {
        cf_value_int(v, (cf_i64)acc);
        ok = CF_TRUE;
    }
    return ok;
}

static cf_bool toml_number(toml_scan* s, cf_value* v, cf_bool* textual) {
    const char* start = s->p;
    char        buf[CF_VALUE_TEXT_MAX + 8]; /* decimal numeric text */
    size_t      n       = 0;
    cf_bool     is_real = CF_FALSE;

    *textual = CF_FALSE;
    /* Four digits and '-', or two and ':', begin a date or a time. */
    if ((toml_fixed(s->p, s->end, 4) >= 0 && s->end - s->p > 4 && s->p[4] == '-') ||
        (toml_fixed(s->p, s->end, 2) >= 0 && s->end - s->p > 2 && s->p[2] == ':')) {
        *textual = CF_TRUE;
        return toml_datetime(s, v);
    }
    if (s->p < s->end && (*s->p == '+' || *s->p == '-')) {
        buf[n++] = *s->p++;
    }
    /* TOML's infinities and not-a-number. The library holds no value that
       is not finite (a range check means nothing against NaN), so the
       value is its text, as written: a key defined as real refuses it by
       name, a key defined as text takes it. */
    if (s->end - s->p >= 3 &&
        (memcmp(s->p, "inf", 3) == 0 || memcmp(s->p, "nan", 3) == 0)) {
        s->p += 3;
        if (s->p < s->end &&
            (cf_is_alnum((unsigned char)*s->p) || *s->p == '_' || *s->p == '.')) {
            return toml_fail(s, start, CF_REASON_NUMBER, "malformed number");
        }
        *textual = CF_TRUE;
        cf_value_text(v, start, (size_t)(s->p - start));
        return CF_TRUE;
    }
    if (s->end - s->p >= 2 && s->p[0] == '0' &&
        (s->p[1] == 'x' || s->p[1] == 'o' || s->p[1] == 'b')) {
        int base;
        if (n > 0) {
            return toml_fail(s, start, CF_REASON_NUMBER,
                             "a hexadecimal, octal or binary integer has no sign");
        }
        base = (s->p[1] == 'x') ? 16 : (s->p[1] == 'o') ? 8 : 2;
        s->p += 2;
        return toml_radix_int(s, start, v, base);
    }
    {
        size_t first = n;
        if (!toml_digits(s, 10, buf, sizeof buf, &n)) {
            return toml_fail(
                s, start, n == 0 ? CF_REASON_SYNTAX : CF_REASON_NUMBER,
                n == sizeof buf ? TOML_NUMBER_CAPACITY
                                : ((n == 0) ? "expected a value" : "malformed number"));
        }
        /* Digits then '-' or ':' that were not a date or a time above. */
        if (s->p < s->end && (*s->p == ':' || (*s->p == '-' && first == 0))) {
            return toml_fail(s, start, CF_REASON_NUMBER,
                             "malformed date, time or number");
        }
        if (buf[first] == '0' && n - first > 1) {
            return toml_fail(s, start, CF_REASON_NUMBER,
                             "malformed number: a leading zero");
        }
        if ((s->p < s->end) && (*s->p == '.')) {
            is_real = CF_TRUE;
            if (!toml_number_part(s, buf, sizeof buf, &n, CF_FALSE)) {
                return toml_fail(s, start, CF_REASON_NUMBER,
                                 (n == sizeof buf)
                                     ? TOML_NUMBER_CAPACITY
                                     : "malformed number: no digit after the point");
            }
        }
        if ((s->p < s->end) && ((*s->p == 'e') || (*s->p == 'E'))) {
            is_real = CF_TRUE;
            if (!toml_number_part(s, buf, sizeof buf, &n, CF_TRUE)) {
                return toml_fail(s, start, CF_REASON_NUMBER,
                                 (n == sizeof buf)
                                     ? TOML_NUMBER_CAPACITY
                                     : "malformed number: no digit in the exponent");
            }
        }
    }
    /* What follows a number ends it: a letter or another digit sign means
       the text was not one (1x, 0x1.5, 1e5.0). */
    if (s->p < s->end && (cf_is_alpha((unsigned char)*s->p) || *s->p == '_' ||
                          *s->p == '.' || cf_is_digit((unsigned char)*s->p))) {
        return toml_fail(s, start, CF_REASON_NUMBER, "malformed number");
    }
    if (!is_real) {
        cf_i64 i;
        if (!cf_text_to_i64(buf, n, &i, NULL)) {
            return toml_fail(s, start, CF_REASON_NUMBER_RANGE,
                             "the integer does not fit in 64 bits");
        }
        cf_value_int(v, i);
        return CF_TRUE;
    }
#if CF_WITH_REAL
    {
        double d;
        if (!cf_text_to_f64(buf, n, &d, NULL)) {
            return toml_fail(s, start, CF_REASON_NUMBER_RANGE,
                             "the number is out of a real's range");
        }
        cf_value_real(v, d);
        return CF_TRUE;
    }
#else
    return toml_fail(s, start, CF_REASON_UNSUPPORTED,
                     "this build has no floating point support");
#endif
}

static cf_bool toml_value(toml_scan* s, const char* name, size_t nlen, cf_u32 node);

/* Open the leading segments of a dotted key as tables, run the value,
   close them again. "a.b.c = 1" is a table a, a table b, a scalar c. */
static cf_bool toml_keyval(toml_scan* s) {
    toml_dkey   k;
    int         n, i;
    const char* at;
    cf_u32      node = 0;

    toml_blank(s);
    at = s->p;
    if (!toml_key(s, &k, s->nused)) {
        return CF_FALSE;
    }
    n = k.n;
    if (s->p >= s->end || *s->p != '=') {
        return toml_fail(s, s->p, CF_REASON_SYNTAX, "expected '=' after the key");
    }
    ++s->p;
    toml_blank(s);
    if (s->track) {
        toml_def kind = (s->p < s->end && *s->p == '{') ? TOML_INLINE : TOML_VALUE;
        node          = toml_define_key(s, &k, at, kind);
        if (node == 0) {
            return CF_FALSE;
        }
    }
    for (i = 0; i + 1 < n; ++i) {
        if (!toml_emit_begin(s, TOML_SEG(&k, i), k.len[i], CF_FALSE, at)) {
            return toml_fail(s, s->p, CF_REASON_KEY, "not a valid key");
        }
    }
    if (!toml_value(s, TOML_SEG(&k, n - 1), k.len[n - 1], node)) {
        return CF_FALSE;
    }
    for (i = 0; i + 1 < n; ++i) {
        if (!toml_emit_end(s, s->p, NULL)) {
            return toml_fail(s, s->p, CF_REASON_STORAGE,
                             "the document could not be recorded");
        }
    }
    return CF_TRUE;
}

/* `node`, when the definitions are kept, is the array's: an element that
   is a table or an array is recorded under it by number, so that a key
   twice in `[{a = 1, a = 2}]` is found as anywhere else. */
static cf_bool toml_array(toml_scan* s, const char* name, size_t nlen, cf_u32 node) {
    cf_u32 count = 0;

    if (++s->depth > TOML_MAX_DEPTH) {
        return toml_fail(s, s->p, CF_REASON_DEPTH, "nesting is too deep");
    }
    if (!toml_emit_begin(s, name, nlen, CF_TRUE, s->p)) {
        return toml_fail(s, s->p, CF_REASON_KEY, "not a valid key");
    }
    ++s->p; /* '[' */
    for (;;) {
        if (!toml_space_lines(s)) {
            return CF_FALSE;
        }
        if (s->p >= s->end) {
            return toml_fail(s, s->p, CF_REASON_TRUNCATED, "the array is not closed");
        }
        if (*s->p == ']') {
            ++s->p;
            break;
        }
        {
            cf_u32 elem = 0;
            if (node != 0 && (*s->p == '{' || *s->p == '[')) {
                elem = toml_add(s, node, 1, NULL, 0, count,
                                (*s->p == '{') ? TOML_INLINE : TOML_VALUE);
                if (elem == 0) {
                    return CF_FALSE;
                }
            }
            ++count;
            if (!toml_value(s, NULL, 0, elem)) {
                return CF_FALSE;
            }
        }
        if (!toml_space_lines(s)) {
            return CF_FALSE;
        }
        if (s->p < s->end && *s->p == ',') {
            ++s->p; /* a trailing comma is allowed */
            continue;
        }
        if (s->p < s->end && *s->p == ']') {
            ++s->p;
            break;
        }
        return toml_fail(s, s->p, CF_REASON_SYNTAX, "expected ',' or ']'");
    }
    --s->depth;
    return toml_emit_end(s, s->p - 1, NULL)
               ? CF_TRUE
               : toml_fail(s, s->p, CF_REASON_STORAGE,
                           "the document could not be recorded");
}

/* `node`, when the definitions are kept, is the table's: its keys are
   defined into it, and once it is read it is sealed, since TOML has an
   inline table complete as written. */
static cf_bool toml_inline_table(toml_scan* s, const char* name, size_t nlen,
                                 cf_u32 node) {
    cf_bool first = CF_TRUE;
    cf_u32  body  = s->body;

    if (++s->depth > TOML_MAX_DEPTH) {
        return toml_fail(s, s->p, CF_REASON_DEPTH, "nesting is too deep");
    }
    if (!toml_emit_begin(s, name, nlen, CF_FALSE, s->p)) {
        return toml_fail(s, s->p, CF_REASON_KEY, "not a valid key");
    }
    ++s->p; /* '{' */
    if (node != 0) {
        s->body = node;
    }
    /* TOML 1.1: over several lines, with comments, and a comma after the
       last key. */
    for (;;) {
        if (!toml_space_lines(s)) {
            return CF_FALSE;
        }
        if (s->p >= s->end) {
            return toml_fail(s, s->p, CF_REASON_TRUNCATED,
                             "the inline table is not closed");
        }
        if (*s->p == '}') {
            ++s->p;
            break;
        }
        if (!first) {
            if (*s->p != ',') {
                return toml_fail(s, s->p, CF_REASON_SYNTAX, "expected ',' or '}'");
            }
            ++s->p;
            if (!toml_space_lines(s)) {
                return CF_FALSE;
            }
            if (s->p < s->end && *s->p == '}') {
                ++s->p;
                break;
            }
        }
        first = CF_FALSE;
        if (!toml_keyval(s)) {
            return CF_FALSE;
        }
    }
    if (node != 0) {
        s->nodes[node].kind = (cf_u8)TOML_SEALED;
        s->body             = body;
    }
    --s->depth;
    return toml_emit_end(s, &s->p[-1], NULL)
               ? CF_TRUE
               : toml_fail(s, s->p, CF_REASON_STORAGE,
                           "the document could not be recorded");
}

static cf_bool toml_value(toml_scan* s, const char* name, size_t nlen, cf_u32 node) {
    cf_value    v;
    cf_loc      at;
    const char* start   = s->p;
    cf_bool     textual = CF_FALSE;

    if (s->p >= s->end) {
        return toml_fail(s, s->p, CF_REASON_SYNTAX, "expected a value");
    }
    toml_loc(s, start, &at);
    switch (*s->p) {
    case '[':
        return toml_array(s, name, nlen, node);
    case '{':
        return toml_inline_table(s, name, nlen, node);
    case '"':
    case '\'': {
        char          local[256];
        char*         text = local;
        cf_text_track tr   = s->tr;
        size_t        n    = toml_string(s, NULL, (size_t)-1, CF_TRUE);
        if (n == (size_t)-1) {
            return CF_FALSE;
        }
        /* Measuring uses the same grammar. Planning emits no text, so it
           must leave the receiver's output storage for the real pass. */
        if (s->plan == CF_TRUE) {
            return CF_TRUE;
        }
        if (n >= sizeof local) {
            if (!cfi_doc_sink_has_text(s->out)) {
                return cf_text_fail_at(s->err, CF_E_SOURCE, s->file, at.line, at.col,
                                       (size_t)(start - s->begin), CF_REASON_STORAGE,
                                       "a long string needs sink text storage");
            }
            text = s->out->reserve_text(s->out->ctx, n + 1);
            if (text == NULL) {
                s->starved = CF_TRUE;
                return cf_error_set(s->err, CF_E_MEMORY, NULL, s->file,
                                    "no room to decode a TOML string");
            }
        }
        /* The second pass reads the same lines again. */
        s->p  = start;
        s->tr = tr;
        if (toml_string(s, text, n + 1, CF_TRUE) == (size_t)-1) {
            return CF_FALSE;
        }
        cf_value_text(&v, text, n);
        return toml_emit_scalar(s, name, nlen, &v, CF_FALSE, &at, start)
                   ? CF_TRUE
                   : cf_text_fail_at(s->err, CF_E_SOURCE, s->file, at.line, at.col,
                                     (size_t)(start - s->begin), CF_REASON_KEY,
                                     "not a valid key");
    }
    case 't':
        if (s->end - s->p < 4 || memcmp(s->p, "true", 4) != 0) {
            return toml_fail(s, start, CF_REASON_SYNTAX, "expected a value");
        }
        s->p += 4;
        cf_value_bool(&v, CF_TRUE);
        break;
    case 'f':
        if (s->end - s->p < 5 || memcmp(s->p, "false", 5) != 0) {
            return toml_fail(s, start, CF_REASON_SYNTAX, "expected a value");
        }
        s->p += 5;
        cf_value_bool(&v, CF_FALSE);
        break;
    default:
        if (!toml_number(s, &v, &textual)) {
            return CF_FALSE;
        }
        break;
    }
    return toml_emit_scalar(s, name, nlen, &v, textual, &at, start)
               ? CF_TRUE
               : toml_fail(s, start, CF_REASON_KEY, "not a valid key");
}

/* ------------------------------------------------------------------ *
 * The plan: an array of tables reopened
 *
 * TOML lets [[a]] come again after another table, and [a.b] add to the
 * last element of a after one: a = [{x = 1}, {x = 2}] from
 * [[a]] x = 1, [b], [[a]] x = 2. The events cannot say that: an array
 * is one begin_array ... end, its elements numbered by the sink as they
 * come, and a second begin_array for a would start them from 0 again.
 * So when the sink lends workspace and the document has a [[, it is
 * read twice. The first reading emits nothing and checks everything; at
 * each header it records the section the header starts and the arrays
 * of tables its table is in. The second reads the sections in an order
 * that keeps each array of tables together: an array is read where its
 * first section is, and everything in it, in the document's order,
 * before what comes after that. Moving a section is safe because a
 * header's lines define only inside its table, and which element of an
 * array a header means changes only at a [[header]] of that array,
 * which moves with it. A document the first reading refuses is refused
 * with its error, in the document's order, and no event; one it gives up
 * on for want of workspace is read once more in its own order.
 * ------------------------------------------------------------------ */

/* Whether the document may have an array of tables: a [[ anywhere. */
cf_bool cfi_toml_has_tables(const char* p, size_t n) {
    size_t  at    = 1u;
    cf_bool found = CF_FALSE;

    /* A quick absence test skips an entire ordinary document. On a hit,
       prefilter short spans without converting memchr's returned pointer. */
    if ((n > 1u) && (memchr(&p[at], '[', n - at) != NULL)) {
        while ((found == CF_FALSE) && (at < n)) {
            const size_t left = n - at;
            const size_t span = (left < 32u) ? left : 32u;
            const size_t end  = at + span;

            if (memchr(&p[at], '[', span) != NULL) {
                while (at < end) {
                    if ((p[at] == '[') && (p[at - 1u] == '[')) {
                        found = CF_TRUE;
                        break;
                    }
                    ++at;
                }
            }
            at = end;
        }
    }
    return found;
}

/* Room for one more section and two more items. */
static cf_bool toml_plan_room(toml_scan* s) {
    if ((s->nsections + 1u) > s->csections) {
        size_t        c = (s->csections == 0u) ? 16u : (s->csections * 2u);
        toml_section* x;
        if (c > (cf_u32)-1 / 2u) {
            return toml_no_room(s);
        }
        x = (toml_section*)s->out->reserve_work(s->out->ctx, c * sizeof *x);
        if (x == NULL) {
            return toml_no_room(s);
        }
        if (s->sections != NULL) {
            (void)memcpy(x, s->sections, s->nsections * sizeof *x);
        }
        s->sections  = x;
        s->csections = c;
    }
    while ((s->nitems + 2u + (size_t)TOML_MAX_DEPTH) > s->citems) {
        size_t     c = (s->citems == 0u) ? 64u : (s->citems * 2u);
        toml_item* x;
        if (c > (cf_u32)-1 / 2u) {
            return toml_no_room(s);
        }
        x = (toml_item*)s->out->reserve_work(s->out->ctx, c * sizeof *x);
        if (x == NULL) {
            return toml_no_room(s);
        }
        if (s->items != NULL) {
            (void)memcpy(x, s->items, s->nitems * sizeof *x);
        }
        s->items  = x;
        s->citems = c;
    }
    return CF_TRUE;
}

/* Append an item to the list of `list`, a node: the root's, or an
   array of tables'. toml_plan_room has made the room. */
static void toml_plan_append(toml_scan* s, cf_u32 list, cf_u32 id, cf_u8 node) {
    cf_u32     i = (cf_u32)s->nitems;
    toml_node* l = &s->nodes[list];

    ++s->nitems;
    s->items[i].next = 0;
    s->items[i].id   = (node != 0u) ? (id | TOML_ITEM_NODE) : id;
    if (l->tail == 0u) {
        l->head = i;
    } else {
        s->items[l->tail].next = i;
    }
    l->tail = i;
}

/* The section a header starts, at `at` on the line `tr`, after the
   header has been defined (s->body is its table). Each array of tables
   the table is in, outermost first, joins the list of the one around it
   the first time a section is in it; the section joins the innermost
   one's list, or the root's. Each list so gets its items in the order of
   their first section. */
static cf_bool toml_plan_add(toml_scan* s, const char* at, const cf_text_track* tr,
                             const toml_dkey* key) {
    cf_u32 chain[TOML_MAX_DEPTH];
    cf_u32 x;
    cf_u32 list = 0;
    int    c    = 0;

    if (!toml_plan_room(s)) {
        return CF_FALSE;
    }
    for (x = s->body; x != 0u; x = s->nodes[x].parent) {
        if (s->nodes[x].elem != 0u) {
            if (c >= TOML_MAX_DEPTH) {
                return toml_fail(s, at, CF_REASON_DEPTH,
                                 "tables are nested too deeply");
            }
            chain[c] = s->nodes[x].parent;
            ++c;
        }
    }
    /* Track the real path, not the dry sink's event stack. A reopened
       array contributes one frame for its current element, regardless of
       how many sections or earlier elements it has. */
    if (key->n + c > TOML_MAX_DEPTH) {
        return toml_fail(s, s->p, CF_REASON_DEPTH, "tables are nested too deeply");
    }
    s->nused = (size_t)key->at[key->n - 1] + key->len[key->n - 1] + 1u;
    while (c > 0) {
        cf_u32 a;
        --c;
        a = chain[c];
        if (s->nodes[a].head == 0u) {
            toml_plan_append(s, list, a, 1u);
        }
        list = a;
    }
    s->sections[s->nsections].at = at;
    s->sections[s->nsections].tr = *tr;
    toml_plan_append(s, list, (cf_u32)s->nsections, 0u);
    ++s->nsections;
    return CF_TRUE;
}

/* The plan's start: section 0 is the lines before the first header. */
static cf_bool toml_plan_init(toml_scan* s, const cf_text_track* tr) {
    s->nsections = 0;
    s->csections = 0;
    s->nitems    = 1; /* item 0 ends a list */
    s->citems    = 0;
    s->sections  = NULL;
    s->items     = NULL;
    if (!toml_plan_room(s)) {
        return CF_FALSE;
    }
    /* Section zero and its list item both need backing storage. */
    if (s->sections == NULL || s->items == NULL) {
        return toml_no_room(s);
    }
    s->sections[0].at = tr->line_start;
    s->sections[0].tr = *tr;
    toml_plan_append(s, 0, 0, 0u);
    s->nsections = 1;
    return CF_TRUE;
}

/* The order to read the sections in: the lists, depth first. Leaves
   s->order NULL when that is the document's own order. */
static cf_bool toml_plan_order(toml_scan* s) {
    cf_u32  stack[TOML_MAX_DEPTH + 1];
    int     depth = 0;
    cf_u32  cur   = s->nodes[0].head;
    size_t  k     = 0;
    cf_bool moved = CF_FALSE;

    s->order =
        (cf_u32*)s->out->reserve_work(s->out->ctx, s->nsections * sizeof *s->order);
    if (s->order == NULL) {
        return toml_no_room(s);
    }
    for (;;) {
        if (cur == 0u) {
            if (depth == 0) {
                break;
            }
            --depth;
            cur = stack[depth];
        } else if ((s->items[cur].id & TOML_ITEM_NODE) != 0u) {
            if (depth > TOML_MAX_DEPTH) {
                return toml_no_room(s);
            }
            stack[depth] = s->items[cur].next;
            ++depth;
            cur = s->nodes[s->items[cur].id ^ TOML_ITEM_NODE].head;
        } else {
            if (k >= s->nsections) {
                return toml_no_room(s);
            }
            if (s->items[cur].id != (cf_u32)k) {
                moved = CF_TRUE;
            }
            s->order[k] = s->items[cur].id;
            ++k;
            cur = s->items[cur].next;
        }
    }
    if (k != s->nsections) {
        return toml_no_room(s);
    }
    if (!moved) {
        s->order = NULL;
    }
    return CF_TRUE;
}

/* The definitions forgotten, for the second reading; the memory kept. */
static void toml_track_reset(toml_scan* s) {
    (void)memset(s->buckets, 0, s->nbuckets * sizeof *s->buckets);
    (void)memset(&s->nodes[0], 0, sizeof s->nodes[0]);
    s->nodes[0].kind = (cf_u8)TOML_HEADER;
    s->nnodes        = 1;
    s->npool         = 0;
    s->body          = 0;
}

/* ------------------------------------------------------------------ *
 * Headers
 *
 * The document is events, so a header is "close what is open down to
 * where this path agrees with it, then open the rest". An array of
 * tables is one segment and an element with no name; a header that
 * extends the current element's path - [[a]] then [a.b] - is nested in
 * that element, which is what TOML means by it.
 * ------------------------------------------------------------------ */

static cf_bool toml_close_to(toml_scan* s, int keep) {
    cf_bool ok = CF_TRUE;

    while ((ok == CF_TRUE) && (s->nopen > keep)) {
        const toml_open* o        = &s->open[s->nopen - 1];
        const char*      count_at = NULL;

        if (o->kind == TOML_ARRAY) {
            /* Remember the closed name for sinks without reorder workspace. */
            size_t room = (size_t)o->n + 1u;

            if ((room > s->ccap) &&
                (cf_sink_grow(s->out, &s->closed, &s->ccap, 0u, room) != CF_TRUE)) {
                ok = toml_no_room(s);
            } else {
                memcpy(s->closed, &s->names[o->at], o->n);
                s->closed[o->n] = '\0';
                s->closed_set   = CF_TRUE;
                if (s->last_append != NULL) {
                    count_at = s->last_append[s->nopen - 1];
                }
            }
        }
        if (ok == CF_TRUE) {
            if (toml_emit_end(s, s->section_close, count_at) == CF_TRUE) {
                s->nused = o->at;
                --s->nopen;
            } else {
                ok = toml_fail(s, s->p, CF_REASON_STORAGE,
                               "the document could not be recorded");
            }
        }
    }
    return ok;
}

static cf_bool toml_push(toml_scan* s, const char* name, size_t n, toml_kind kind,
                         const char* at) {
    toml_open* o;
    cf_bool    ok;

    if (s->nopen >= TOML_MAX_DEPTH) {
        return toml_fail(s, s->p, CF_REASON_DEPTH, "tables are nested too deeply");
    }
    o     = &s->open[s->nopen];
    o->at = (toml_len)s->nused;
    o->n  = 0;

    if (kind == TOML_ELEMENT) {
        ok = toml_emit_begin(s, NULL, 0u, CF_FALSE, at);
    } else {
        if (s->nused + n + 1 > s->ncap) {
            if (s->klimit <= (size_t)CF_KEY_MAX - 1u) {
                return toml_fail(s, s->p, CF_REASON_TOO_LONG, "the key is too long");
            }
            if (s->nused + n > s->klimit) {
                return toml_fail(s, s->p, CF_REASON_BUDGET,
                                 "a key is longer than the sizing cap");
            }
            if (!cf_sink_grow(s->out, &s->names, &s->ncap, s->nused,
                              s->nused + n + 1u)) {
                return toml_no_room(s);
            }
        }
        ok = toml_emit_begin(s, name, n, (kind == TOML_ARRAY) ? CF_TRUE : CF_FALSE, at);
        memcpy(&s->names[s->nused], name, n);
        s->names[s->nused + n] = '\0';
        o->n                   = (toml_len)n;
        s->nused += n + 1;
    }
    if (!ok) {
        return toml_fail(s, s->p, CF_REASON_KEY, "not a valid key");
    }
    o->kind = kind;
    ++s->nopen;
    return CF_TRUE;
}

static cf_bool toml_header(toml_scan* s) {
    toml_dkey     k;
    cf_bool       is_array = CF_FALSE;
    cf_bool       existed  = CF_FALSE;
    const char*   at       = s->p;
    cf_text_track tr       = s->tr;
    int           through  = -1;
    int           n, i, o, keep;

    ++s->p; /* '[' */
    if (s->p < s->end && *s->p == '[') {
        is_array = CF_TRUE;
        ++s->p;
    }
    if (!toml_key(s, &k, 0)) {
        return CF_FALSE;
    }
    n = k.n;
    if (s->p >= s->end || *s->p != ']' ||
        (is_array && (s->end - s->p < 2 || s->p[1] != ']'))) {
        return toml_fail(s, s->p, CF_REASON_SYNTAX,
                         is_array ? "expected ']]'" : "expected ']'");
    }
    s->p += is_array ? 2 : 1;
    if (s->track && !toml_define_header(s, &k, at, is_array, &existed, &through)) {
        return CF_FALSE;
    }
    if (s->plan == CF_TRUE) {
        return toml_plan_add(s, at, &tr, &k) && toml_end_of_line(s);
    }

    /* How much of the open path this header agrees with. */
    keep = 0;
    i    = 0;
    for (o = 0; o < s->nopen; ++o) {
        if (s->open[o].kind == TOML_ELEMENT) {
            keep = o + 1;
            continue;
        }
        if (i >= n || (size_t)k.len[i] != (size_t)s->open[o].n ||
            memcmp(TOML_SEG(&k, i), s->names + s->open[o].at, k.len[i]) != 0) {
            break;
        }
        /* The same array of tables again: a new element in it. */
        if (is_array && i == n - 1 && s->open[o].kind == TOML_ARRAY) {
            if (s->last_append != NULL) {
                s->last_append[o] = at;
            }
            if (!toml_close_to(s, o + 1) || !toml_push(s, NULL, 0u, TOML_ELEMENT, at)) {
                return CF_FALSE;
            }
            return toml_end_of_line(s);
        }
        ++i;
        keep = o + 1;
    }
    if (!toml_close_to(s, keep)) {
        return CF_FALSE;
    }
    /* An array of tables seen before and not open now is being reopened:
       [[a]] again, or [a.b] into a's last element, after another table.
       The plan reads such a document in an order where that does not
       happen, so this is a sink without workspace (which falls back to the
       last array's name, and sees [[a]] only), or one that ran out of it.
       With the definitions kept, it is known exactly - [[a.b]] in the
       second element of [[a]] is a new array, not the first one's. */
    if ((is_array &&
         (s->track ? existed
                   : (s->closed_set && strlen(s->closed) == (size_t)k.len[n - 1] &&
                      memcmp(s->closed, TOML_SEG(&k, n - 1), k.len[n - 1]) == 0))) ||
        (through >= i)) {
        return s->starved
                   ? toml_no_room(s)
                   : toml_fail(s, at, CF_REASON_STRUCTURE,
                               "an array of tables reopened after another table; "
                               "keep its [[blocks]] together");
    }
    for (; i < n; ++i) {
        toml_kind kind = (is_array && i == n - 1) ? TOML_ARRAY : TOML_TABLE;
        if (!toml_push(s, TOML_SEG(&k, i), k.len[i], kind, at)) {
            return CF_FALSE;
        }
    }
    if (is_array == CF_TRUE) {
        if (s->last_append != NULL) {
            s->last_append[s->nopen - 1] = at;
        }
        if (!toml_push(s, NULL, 0u, TOML_ELEMENT, at)) {
            return CF_FALSE;
        }
    }
    return toml_end_of_line(s);
}

/* Read up to the next header, or to EOF when headers are included. */
static cf_bool toml_lines(toml_scan* s, cf_bool read_headers) {
    for (;;) {
        if (!toml_space_lines(s)) {
            return CF_FALSE;
        }
        if (s->p >= s->end) {
            return CF_TRUE;
        }
        if (*s->p == '[') {
            if (!read_headers) {
                return CF_TRUE;
            }
            if (!toml_header(s)) {
                return CF_FALSE;
            }
        } else if (!toml_keyval(s) || !toml_end_of_line(s)) {
            return CF_FALSE;
        }
    }
}

/* One reading of the document, from its first byte: in its own order, or
   the plan's (s->order). */
static cf_bool toml_read(toml_scan* s, const cf_text_track* tr) {
    s->p             = tr->line_start;
    s->tr            = *tr;
    s->depth         = 0;
    s->nopen         = 0;
    s->nused         = 0;
    s->closed[0]     = '\0';
    s->closed_set    = CF_FALSE;
    s->body          = 0;
    s->section_close = tr->line_start;
    if (!toml_emit_begin(s, NULL, 0u, CF_FALSE, tr->line_start)) {
        cf_error_set(s->err, CF_E_SOURCE, NULL, s->file, "sink refused");
        cf_error_place(s->err, CF_REASON_STORAGE, 0, 0);
        return CF_FALSE;
    }
    if (s->order == NULL) {
        if (!toml_lines(s, CF_TRUE)) {
            return CF_FALSE;
        }
    } else {
        size_t k;
        for (k = 0; k < s->nsections; ++k) {
            const toml_section* x = &s->sections[s->order[k]];
            s->p                  = x->at;
            s->tr                 = x->tr;
            if ((s->order[k] != 0u) && !toml_header(s)) {
                return CF_FALSE;
            }
            if (!toml_lines(s, CF_FALSE)) {
                return CF_FALSE;
            }
            /* This is the physical end of this section, not the next
               header in the reordered traversal. */
            s->section_close = (s->p > x->at) ? &s->p[-1] : x->at;
        }
    }
    if (!toml_close_to(s, 0)) {
        return CF_FALSE;
    }
    return toml_emit_end(s, s->end, NULL)
               ? CF_TRUE
               : toml_fail(s, s->end, CF_REASON_STORAGE,
                           "the document could not be recorded");
}

/* The first reading's sink: it takes everything and keeps nothing. */
static cf_bool toml_dry_open(void* ctx, const char* name, size_t n) {
    (void)ctx;
    (void)name;
    (void)n;
    return CF_TRUE;
}

static cf_bool toml_dry_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                               cf_bool textual, const cf_loc* at) {
    (void)ctx;
    (void)name;
    (void)n;
    (void)v;
    (void)textual;
    (void)at;
    return CF_TRUE;
}

static cf_bool toml_dry_end(void* ctx) {
    (void)ctx;
    return CF_TRUE;
}

/* The first reading (toml_plan): s->order set when the sections are to
   be read in another order. What it refuses is refused, with its error:
   it reads in the document's order, and checks what the second reading
   would, but for the sink's own refusals, and refuses nothing the second
   would not. Short of workspace, it gives up the plan and the document is
   read once more in its own order. */
static cf_bool toml_plan(toml_scan* s, const cf_text_track* tr) {
    cf_doc_sink        dry;
    const cf_doc_sink* out = s->out;
    cf_error*          err = s->err;
    cf_bool            ok;

    (void)memset(&dry, 0, sizeof dry);
    (void)memcpy(&dry, out, (out->size < sizeof dry) ? out->size : sizeof dry);
    dry.begin_table = toml_dry_open;
    dry.begin_array = toml_dry_open;
    dry.scalar      = toml_dry_scalar;
    dry.number      = NULL; /* a planned number has no literal to keep */
    dry.end         = toml_dry_end;
    s->out          = &dry;
    s->plan         = CF_TRUE;
    s->starved      = CF_FALSE;
    ok              = CF_FALSE;
    if (toml_plan_init(s, tr) && toml_read(s, tr) && toml_plan_order(s)) {
        ok = CF_TRUE;
    }
    s->out  = out;
    s->plan = CF_FALSE;
    toml_track_reset(s);
    if (!ok) {
        s->order = NULL;
        if (!s->starved) {
            return CF_FALSE;
        }
        cf_error_clear(err);
    }
    return CF_TRUE;
}

static cf_bool toml_decode_scan(toml_scan* s, const cf_blob* in, const cf_doc_sink* out,
                                cf_error* err, cfi_toml_position_fn position,
                                cfi_toml_observer* position_ctx) {
    cf_text_track tr;
    cf_bool       ok;
    size_t        bom   = cf_blob_skip_bom(in);
    const char*   first = in->p + bom;

    s->begin = in->p;
    s->end   = in->p + in->n;
    s->file  = (in->name != NULL) ? in->name : "<toml>";
    cf_text_track_init(&tr, first);
    s->out          = out;
    s->err          = err;
    s->position     = position;
    s->position_ctx = position_ctx;
    s->last_append  = NULL;
    s->names        = s->names_buf;
    s->ncap         = sizeof s->names_buf;
    s->closed       = s->closed_buf;
    s->ccap         = sizeof s->closed_buf;
    s->klimit       = cf_sink_key_limit(out);
    if (s->klimit > (size_t)65535u) {
        s->klimit = 65535u;
    }
    s->plan      = CF_FALSE;
    s->starved   = CF_FALSE;
    s->order     = NULL;
    s->nsections = 0;
    s->body      = 0;
    ok           = toml_track_init(s);
    if ((ok == CF_TRUE) && (s->track == CF_TRUE) &&
        cfi_toml_has_tables(first, in->n - bom)) {
        ok = toml_plan(s, &tr);
    }
    if ((ok == CF_TRUE) && (s->order != NULL) && (position != NULL)) {
        s->last_append = (const char**)out->reserve_work(
            out->ctx, (size_t)TOML_MAX_DEPTH * sizeof *s->last_append);
        if (s->last_append == NULL) {
            ok = toml_no_room(s);
        }
    }
    if (ok == CF_TRUE) {
        ok = toml_read(s, &tr);
    }
    return ok;
}

cf_bool cfi_toml_decode_ordered(const cf_blob* in, const cf_doc_sink* out,
                                cf_error* err, cfi_toml_position_fn position,
                                cfi_toml_observer* position_ctx) {
    toml_scan scan;

    return toml_decode_scan(&scan, in, out, err, position, position_ctx);
}

/* An included document already owns a byte arena. Use it for the reader
   frame too, so following an include does not retain a large scan on the
   calling thread's stack. The caller releases it with the blob. */
cf_bool cfi_toml_decode_include(const cf_blob* in, const cf_doc_sink* out,
                                cf_error* err, cfi_toml_position_fn position,
                                cfi_toml_observer* position_ctx, cf_arena* scratch) {
    toml_scan* scan = (toml_scan*)cf_arena_alloc(scratch, sizeof(toml_scan));

    if (scan == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, in->name,
                           "no room for TOML include reader state");
        cf_error_place(err, CF_REASON_STORAGE, 0, 0);
        return CF_FALSE;
    }
    return toml_decode_scan(scan, in, out, err, position, position_ctx);
}

static cf_bool toml_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    return cfi_toml_decode_ordered(in, out, err, NULL, NULL);
}

#if CF_WITH_EMIT

/* ================================================================== *
 * Encoding
 *
 * A [header] for each top-level table, and everything inside it as a
 * dotted key relative to that header: [server] then limits.ports = [..].
 * Arrays and their elements are written inline.
 *
 * Why not a header per table: the emitter hands over a table's leaves
 * and then its containers in name order, so an array can arrive after a
 * sub-table's header has been written - and TOML forbids writing the
 * parent's header again. A top-level table is visited exactly once, so
 * headers at that level never repeat, and dotted keys below them are
 * valid in any order. The result is valid TOML for every reader, not
 * only for this one.
 * ================================================================== */

typedef struct toml_enc {
    cf_encoder_head head; /* first: CF_ENCODE_COMPACT (D-243) */
    cf_sink*        out;
    char            path[CF_KEY_MAX];
    size_t          plen;
    size_t          hlen; /* how much of path the current [header] covers */
    cf_u16          stack[TOML_MAX_DEPTH + 2]; /* lengths within path */
    int             depth; /* tables open outside any inline value */
    int             inl;   /* inline levels open: arrays and inline tables */
    cf_u8           first[TOML_MAX_DEPTH + 2];
    cf_u8           is_array[TOML_MAX_DEPTH + 2];
    cf_bool         header_pending;
} toml_enc;

/* cf_emit keeps this on its own frame, in CF_ENCODER_STATE_MAX bytes. */
typedef char toml_enc_fits[(sizeof(toml_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];

/* What a TOML basic string escapes, as data (D-102): the quote, the
   backslash, three letters, the other C0 controls and DEL as backslash, u
   and four digits (this writer gives a backspace and a form feed no short
   form). Bytes from 0x80 go as they are. */
static const cf_text_escaper toml_escaper = {"\"\""
                                             "\\\\"
                                             "\nn"
                                             "\rr"
                                             "\tt",
                                             0x20u, 0x7Fu, 0x7Fu, 0u};

static void toml_quote(cf_sink* out, const char* p, size_t n) {
    size_t i;

    cf_sink_putc(out, '"');
    for (i = 0; i < n; ++i) {
        char   esc[8];
        size_t len = cf_text_escape(&toml_escaper, (unsigned char)p[i], esc);

        if (len == 0) {
            cf_sink_putc(out, p[i]);
        } else {
            cf_sink_write(out, esc, len);
        }
    }
    cf_sink_putc(out, '"');
}

static cf_bool toml_compact(const toml_enc* e) {
    return (e->head.flags & CF_ENCODE_COMPACT) != 0 ? CF_TRUE : CF_FALSE;
}

/* What comes before a value. Inside an array: a separator only, since
   position is the name. Inside an inline table: a separator and the
   name. Outside both: the pending header, then the key relative to it. */
static void toml_enc_lead(toml_enc* e, const char* name, size_t n) {
    if (e->inl > 0) {
        if (!e->first[e->inl]) {
            cf_sink_puts(e->out, toml_compact(e) ? "," : ", ");
        }
        e->first[e->inl] = CF_FALSE;
        if (!e->is_array[e->inl] && name != NULL) {
            cf_sink_write(e->out, name, n);
            cf_sink_puts(e->out, toml_compact(e) ? "=" : " = ");
        }
        return;
    }
    if (e->header_pending) {
        cf_sink_puts(e->out, toml_compact(e) ? "[" : "\n[");
        cf_sink_write(e->out, e->path, e->hlen);
        cf_sink_puts(e->out, "]\n");
        e->header_pending = CF_FALSE;
    }
    if (e->plen > e->hlen) {
        size_t from = (e->hlen > 0) ? e->hlen + 1 : 0;
        cf_sink_write(e->out, e->path + from, e->plen - from);
        cf_sink_putc(e->out, '.');
    }
    if (name != NULL) {
        cf_sink_write(e->out, name, n);
    }
    cf_sink_puts(e->out, toml_compact(e) ? "=" : " = ");
}

static cf_bool toml_enc_open_inline(toml_enc* e, const char* name, size_t n,
                                    cf_bool array) {
    /* The tables above it count too: the decoder allows the document and
       TOML_MAX_DEPTH - 1 levels inside it, however they are written. */
    if (e->depth + e->inl >= TOML_MAX_DEPTH) {
        return CF_FALSE;
    }
    toml_enc_lead(e, name, n);
    cf_sink_puts(e->out, array ? "[" : (toml_compact(e) ? "{" : "{ "));
    ++e->inl;
    e->first[e->inl]    = CF_TRUE;
    e->is_array[e->inl] = (cf_u8)(array ? 1 : 0);
    return CF_TRUE;
}

static cf_bool toml_enc_table(void* ctx, const char* name, size_t n) {
    toml_enc* e = (toml_enc*)ctx;

    if (e->inl > 0) {
        return toml_enc_open_inline(e, name, n, CF_FALSE);
    }
    if (e->depth >= TOML_MAX_DEPTH) {
        return CF_FALSE;
    }
    e->stack[e->depth++] = (cf_u16)e->plen;
    if (name == NULL) {
        return CF_TRUE; /* the document itself */
    }
    if (e->plen + n + 2 > sizeof e->path) {
        return CF_FALSE;
    }
    if (e->plen > 0) {
        e->path[e->plen++] = '.';
    }
    memcpy(e->path + e->plen, name, n);
    e->plen += n;
    if (e->depth == 2) {
        /* A top-level table: its own header, written at its first leaf
           so that a table holding only tables gets none. */
        e->hlen           = e->plen;
        e->header_pending = CF_TRUE;
    }
    return CF_TRUE;
}

static cf_bool toml_enc_array(void* ctx, const char* name, size_t n) {
    return toml_enc_open_inline((toml_enc*)ctx, name, n, CF_TRUE);
}

static cf_bool toml_enc_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                               cf_bool textual, const cf_loc* at) {
    toml_enc* e = (toml_enc*)ctx;
    char      tmp[CF_VALUE_TEXT_MAX + 2];
    size_t    len;
    size_t    k;

    (void)at;
    if (v->type == CF_TYPE_NULL) {
        /* TOML has no null; an absent key is how it says nothing. */
        return CF_FALSE;
    }
    toml_enc_lead(e, name, n);
    switch (v->type) {
    case CF_TYPE_TEXT:
        if ((e->head.flags & CFI_ENCODE_TEXT_WRITEBACK) != 0 && textual) {
            /* Only raw date/time and non-finite numeric tokens come
               from the TOML reader as textual. Keep their native
               type; reject framing bytes before writing raw text. */
            for (k = 0; k < v->u.t.n; ++k) {
                unsigned char c = (unsigned char)v->u.t.p[k];
                if (c == 0 || strchr("0123456789+-: .TtZzinfa", c) == NULL) {
                    return CF_FALSE;
                }
            }
            cf_sink_write(e->out, v->u.t.p, v->u.t.n);
        } else {
            toml_quote(e->out, v->u.t.p, v->u.t.n);
        }
        break;
    case CF_TYPE_BOOL:
        cf_sink_puts(e->out, v->u.b ? "true" : "false");
        break;
    case CF_TYPE_INT:
        len = cf_value_to_text(v, tmp, sizeof tmp);
        cf_sink_write(e->out, tmp, len);
        break;
    case CF_TYPE_REAL:
        /* A real must look like one, or it reads back as an integer. */
        k = cf_value_to_text(v, tmp, sizeof tmp - 2);
        cf_sink_write(e->out, tmp, k);
        if (memchr(tmp, '.', k) == NULL && memchr(tmp, 'e', k) == NULL &&
            memchr(tmp, 'E', k) == NULL) {
            cf_sink_puts(e->out, ".0");
        }
        break;
    case CF_TYPE_NULL:
        break;
    }
    if (e->inl == 0) {
        cf_sink_putc(e->out, '\n');
    }
    return CF_TRUE;
}

static cf_bool toml_enc_end(void* ctx) {
    toml_enc* e = (toml_enc*)ctx;

    if (e->inl > 0) {
        cf_sink_puts(e->out,
                     e->is_array[e->inl] ? "]" : (toml_compact(e) ? "}" : " }"));
        --e->inl;
        if (e->inl == 0) {
            cf_sink_putc(e->out, '\n');
        }
        return CF_TRUE;
    }
    if (e->depth <= 0) {
        return CF_FALSE;
    }
    e->plen = e->stack[--e->depth];
    if (e->depth <= 1) {
        e->hlen           = 0; /* back at the top: no header covers it */
        e->header_pending = CF_FALSE;
    }
    return CF_TRUE;
}

static cf_bool toml_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    toml_enc* e = (toml_enc*)state;

    if (e == NULL || sink == NULL) {
        return CF_FALSE;
    }
    memset(e, 0, sizeof *e);
    e->out            = out;
    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = toml_enc_table;
    sink->begin_array = toml_enc_array;
    sink->scalar      = toml_enc_scalar;
    sink->end         = toml_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

const cf_codec cf_codec_toml = {sizeof(cf_codec),
                                "toml",
                                ".toml",
                                CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_TYPED |
                                    CF_CODEC_ARRAYS | CF_CODEC_COMPACT,
                                toml_decode,
                                toml_encoder,
                                sizeof(toml_enc),
                                NULL,
                                NULL,
                                NULL};

#else /* !CF_WITH_EMIT: read only */

const cf_codec cf_codec_toml = {sizeof(cf_codec),
                                "toml",
                                ".toml",
                                CF_CODEC_READ | CF_CODEC_TYPED | CF_CODEC_ARRAYS,
                                toml_decode,
                                NULL,
                                0,
                                NULL,
                                NULL,
                                NULL};

#endif /* CF_WITH_EMIT */

#endif /* CF_WITH_TOML */
