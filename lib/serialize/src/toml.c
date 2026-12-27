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
 * Read as a stream (M-8), the text is a window over the feed. White space
 * and comments go by in pieces; a key up to its '=', a header, a string and
 * a word are had whole first (cfi_text_hold), in the window or gathered when
 * they are longer. A stream is read once, so an array of tables reopened
 * after another table is refused, as for a sink without workspace.
 *
 * Every value carries its line and column, so explain() names the place
 * in a TOML file exactly as it does in any other.
 */

#include "codecs_internal.h"
#include "doc_sink_internal.h"
#include "toml_internal.h"
#include "window_internal.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_text.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"
#include "digits_internal.h"
#include "escapes_internal.h"
#include "number_internal.h"

#include <string.h>
#include <stddef.h>

#if CF_WITH_TOML

/* ================================================================== *
 * Decoding
 * ================================================================== */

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
const cf_text_esc_family cfi_toml_family = {toml_simple,      "x",       "u", "U", 0u,
                                            CF_ESC_AT_DIGITS, CF_NL_NONE};

/* Those of one letter, but \x, for escapes_run. */
static const char toml_letters[ESCAPES_LETTERS] = {
    0,    0, '"',  0, 0,    0, 0,    0, 0, 0,      0,    0, 0, 0, 0, 0, 0, 0, 0,    0,
    0,    0, 0,    0, 0,    0, 0,    0, 0, 0,      0,    0, 0, 0, 0, 0, 0, 0, 0,    0,
    0,    0, 0,    0, 0,    0, 0,    0, 0, 0,      0,    0, 0, 0, 0, 0, 0, 0, 0,    0,
    '\\', 0, 0,    0, 0,    0, '\b', 0, 0, '\033', '\f', 0, 0, 0, 0, 0, 0, 0, '\n', 0,
    0,    0, '\r', 0, '\t', 0, 0,    0, 0, 0,      0,    0, 0, 0, 0, 0};

/* What the open path is made of. A table segment is one header segment;
   an array of tables is one segment plus an element that has no name. */
typedef enum toml_kind { TOML_TABLE, TOML_ARRAY, TOML_ELEMENT } toml_kind;

/* Names are kept one after another in a single key-sized buffer, not a
   key-sized buffer each: the whole path has to fit in one configuration
   key anyway, and thirty-two of those would be eight kilobytes of stack
   spent on nothing (the budget is two). */
typedef struct toml_open {
    toml_len  at; /* the name, in toml_scan.names */
    toml_len  n;  /* for an unnamed element, its closed-path mark */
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

/* A table's keys are kept in a list while they are few, or come in order: a key above
   the last of them is none of them, and has no hash. Any other table has them in the
   buckets, and so has what headers make. */
#define TOML_FEW 8u
#define TOML_HASHED ((cf_u32) - 1)

typedef struct toml_node {
    cf_u32 parent;
    cf_u32
        chain; /* the next node in the same bucket, or in its table's list; 0 ends it */
    cf_u32   name;  /* the name's offset in the pool, or the element's number */
    cf_u32   count; /* elements so far, for an array; the last of a table's list */
    cf_u32   head;  /* the plan's list (toml_plan): its first item, */
    cf_u32   tail;  /* and its last; 0 when there is none           */
    toml_len len;
    cf_u8    kind; /* a toml_def */
    cf_u8    elem; /* an element of an array, named by its number */
} toml_node;

typedef struct toml_scan {
    cfi_text             t;
    const char*          file;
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
    size_t               closed_used; /* of closed_buf */
    size_t               klimit;      /* the longest a key may be (cf_sink_key_limit) */
    unsigned             numbers;     /* CF_NUMBERS_* the sink asked for */
    cf_bool              long_number; /* the number read is past its buffer */
    char*                tbuf; /* a long string with escapes: NULL, or a block lent */
    size_t               tcap;
    char                 names_buf[CF_KEY_MAX];
    /* The paths of the arrays closed so far, for a sink without workspace. */
    unsigned char closed_buf[CF_KEY_MAX + TOML_MAX_DEPTH + sizeof(toml_len)];

    /* The definitions, when the sink lends workspace; node 0 is the root,
       and a bucket or a chain of 0 is empty, since the root is no one's
       child. `body` is the table a key = value line defines into. */
    cf_bool    track;
    toml_node* nodes;
    size_t     nnodes;
    size_t     cnodes;
    cf_u32*    buckets;
    size_t     nbuckets;
    cf_bool    stale; /* nothing is in the buckets, which are not cleared yet */
    cf_u32     many;  /* the keys in the list of `body`, or TOML_HASHED */
    char*      pool;
    size_t     npool;
    size_t     cpool;
    cf_u32     body;
    cf_u32     path[TOML_MAX_DEPTH]; /* the nodes that the last header went through */
    cf_u32     seed;                 /* what every hash of a name starts from */
    cf_u32     hash;                 /* of the name that toml_find looked for last */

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

static cf_bool toml_position_say(toml_scan* s, const char* at, const char* count_at,
                                 cf_bool ok) {
    cf_bool result = ok;

    if (!s->plan && (s->order != NULL)) {
        if (at != NULL) {
            size_t offset = cfi_text_offset(&s->t, at);

            if (count_at != NULL) {
                size_t count = cfi_text_offset(&s->t, count_at);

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

/* Two calls an event, and nearly every reading has nobody to tell: the test
   is the part that is inlined. */
static cf_bool toml_position(toml_scan* s, const char* at, const char* count_at,
                             cf_bool ok) {
    return (s->position != NULL) ? toml_position_say(s, at, count_at, ok) : ok;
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
    if ((textual == CF_FALSE) &&
        ((v->type == CF_TYPE_INT) || (v->type == CF_TYPE_REAL) ||
         ((v->type == CF_TYPE_TEXT) && (v->u.t.p == at)))) {
        /* The literal, from `at` to where the reader stands, goes with the
           value, or is it (D-241): a string's text is past its quote. */
        ok = cf_sink_number(s->out, name, n, v, at, (size_t)(s->t.p - at), loc);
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
    out->line = s->t.tr.line;
    out->col  = cfi_text_col(&s->t, at);
}

static cf_bool toml_fail(toml_scan* s, const char* at, int reason, const char* what) {
    if (cfi_text_failed(&s->t) != CF_FALSE) {
        return CF_FALSE; /* the feed's own error is why */
    }
    return cf_text_fail_at(s->err, CF_E_SOURCE, s->file, s->t.tr.line,
                           cfi_text_col(&s->t, at), cfi_text_offset(&s->t, at), reason,
                           "%s", what);
}

static void toml_blank(toml_scan* s) {
    const char* const p = s->t.p;

    if ((p < s->t.end) && ((unsigned char)*p <= (unsigned char)' ')) {
        s->t.p = ((*p == ' ') && (&p[1] < s->t.end) &&
                  ((unsigned char)p[1] > (unsigned char)' '))
                     ? &p[1] /* most often the only one */
                     : cf_text_blanks(CF_BLANK_TOML, p, s->t.end);
    }
}

/* The same where no pointer into the text is kept: a stream is read on. */
static void toml_blank_on(toml_scan* s) {
    toml_blank(s);
    while (cfi_text_short(&s->t) != CF_FALSE) {
        cfi_text_more(&s->t, (size_t)CFI_TEXT_AHEAD);
        toml_blank(s);
        if (s->t.p < s->t.soft) {
            break;
        }
    }
}

/* What a skip came to, s->t.p at the byte it refused. */
static cf_bool toml_comment_result(toml_scan* s, int result) {
    if (result == CF_SKIP_CONTROL) {
        return toml_fail(s, s->t.p, CF_REASON_CONTROL,
                         "a comment may not contain a control character");
    }
    if (result == CF_SKIP_UTF8) {
        return toml_fail(s, s->t.p, CF_REASON_UTF8, "a comment is not valid UTF-8");
    }
    return CF_TRUE;
}

static cf_bool toml_space_lines(toml_scan* s) {
    const char* p = s->t.p; /* never NULL, which the analyzer is not sure of */

    /* Most often there is nothing to skip: a blank, a break and a comment
       are all below '$'. */
    if ((p != NULL) && (p < s->t.soft) && ((unsigned char)*p >= (unsigned char)'$')) {
        return CF_TRUE;
    }
    /* Or one space, behind a comma. */
    if ((p != NULL) && (p < s->t.soft) && (*p == ' ') && (&p[1] < s->t.soft) &&
        ((unsigned char)p[1] >= (unsigned char)'$')) {
        s->t.p = &p[1];
        return CF_TRUE;
    }
    return toml_comment_result(s, cfi_text_skip(&s->t, &toml_syntax));
}

/* After a value or a header: only a comment may follow on the line. */
static cf_bool toml_end_of_line(toml_scan* s) {
    toml_blank_on(s);
    if ((s->t.p < s->t.end) && (*s->t.p == '#') &&
        !toml_comment_result(s, cfi_text_comment(&s->t, &toml_syntax))) {
        return CF_FALSE;
    }
    if ((s->t.p < s->t.end) && (*s->t.p != '\n')) {
        return toml_fail(s, s->t.p, CF_REASON_SYNTAX, "expected the end of the line");
    }
    return CF_TRUE;
}

/* Append k bytes, keeping room for the NUL; false, with the error set,
   when they do not fit. A NULL destination only counts. */
static cf_bool toml_put(toml_scan* s, char* dst, size_t room, size_t* n, size_t cap,
                        const char* p, size_t k) {
    if ((*n + k + 1u) > cap) {
        return toml_fail(s, s->t.p, CF_REASON_TOO_LONG, "the string is too long");
    }
    if ((dst != NULL) && ((*n + k) < room)) {
        (void)memcpy(dst + *n, p, k);
    }
    *n += k;
    return CF_TRUE;
}

/* A line break inside a multi-line string, LF or CRLF: counted as a
   line, so what follows has its own line and column. */
static size_t toml_newline(toml_scan* s) {
    size_t k = cf_text_break(CF_NL_TOML, s->t.p, s->t.end);

    if (k != 0u) {
        s->t.p += k;
        cf_text_track_line(&s->t.tr, s->t.p);
    }
    return k;
}

/* Decode, or measure with a NULL destination, using the same grammar.
   `multi` allows the multi-line forms, """ and ''', which a key may not
   be: their opening line break is dropped, line breaks are LF, and in
   the basic form a backslash ending a line drops it and the space and
   line breaks after it. A string of `cap` bytes or more is refused; one of `room` or
   more is measured to its end, and what is at dst is then worth nothing. */
static size_t toml_string_in(toml_scan* s, char* dst, size_t room, size_t cap,
                             cf_bool multi) {
    char    q  = *s->t.p;
    size_t  n  = 0;
    cf_bool ml = CF_FALSE;

    if (((s->t.end - s->t.p) >= 3) && (s->t.p[1] == q) && (s->t.p[2] == q)) {
        if (!multi) {
            (void)toml_fail(s, s->t.p, CF_REASON_SYNTAX,
                            "a key may not be a multi-line string");
            return (size_t)-1;
        }
        ml = CF_TRUE;
        s->t.p += 3;
        (void)toml_newline(s);
    } else {
        ++s->t.p;
    }
    while (s->t.p < s->t.end) {
        /* A backslash is a plain byte between single quotes, and goes one at a
           time there. */
        size_t plain =
            ((*s->t.p == '\\') || (*s->t.p == q))
                ? 0u
                : cf_text_plain_ascii(s->t.p, (size_t)(s->t.end - s->t.p), q);
        unsigned char c;

        if (plain != 0u) {
            if ((n + plain + 1u) > cap) {
                s->t.p += cap - n - 1u;
                (void)toml_fail(s, s->t.p, CF_REASON_TOO_LONG,
                                multi ? "the string is too long"
                                      : "the key is too long");
                return (size_t)-1;
            }
            if ((dst != NULL) && (n < room) && (plain < (room - n))) {
                (void)memcpy(dst + n, s->t.p, plain);
            }
            n += plain;
            s->t.p += plain;
            if (s->t.p >= s->t.end) {
                break;
            }
        }
        c = (unsigned char)*s->t.p;
        if (c == (unsigned char)q) {
            size_t run = 1;
            if (ml != CF_FALSE) {
                while (((s->t.p + run) < s->t.end) && (s->t.p[run] == q)) {
                    ++run;
                }
                if (run < 3u) {
                    if (!toml_put(s, dst, room, &n, cap, s->t.p, run)) {
                        return (size_t)-1;
                    }
                    s->t.p += run;
                    continue;
                }
                if (run > 5u) {
                    (void)toml_fail(s, s->t.p + 5, CF_REASON_SYNTAX,
                                    "more than two quotes before the closing three");
                    return (size_t)-1;
                }
                /* """"" is two quotes in the string, then its end. */
                if (!toml_put(s, dst, room, &n, cap, s->t.p, run - 3u)) {
                    return (size_t)-1;
                }
            }
            s->t.p += run;
            if ((dst != NULL) && (n < room)) {
                dst[n] = '\0';
            }
            return n;
        }
        if (ml && ((c == '\n') || (c == '\r'))) {
            if (toml_newline(s) == 0u) {
                (void)toml_fail(s, s->t.p, CF_REASON_CONTROL,
                                "a string may not contain a control character");
                return (size_t)-1;
            }
            if (!toml_put(s, dst, room, &n, cap, "\n", 1)) {
                return (size_t)-1;
            }
            continue;
        }
        if (ml && (c == '\\') && (q == '"')) {
            /* A backslash, then only space to the end of the line. */
            const char* t = s->t.p + 1;
            while ((t < s->t.end) && ((*t == ' ') || (*t == '\t'))) {
                ++t;
            }
            if ((t < s->t.end) &&
                ((*t == '\n') ||
                 ((*t == '\r') && ((s->t.end - t) >= 2) && (t[1] == '\n')))) {
                s->t.p = t;
                for (;;) {
                    if (toml_newline(s) > 0u) {
                        continue;
                    }
                    if ((s->t.p < s->t.end) &&
                        ((*s->t.p == ' ') || (*s->t.p == '\t'))) {
                        ++s->t.p;
                        continue;
                    }
                    break;
                }
                continue;
            }
        }
        if (c == '\n') {
            (void)toml_fail(s, s->t.p, CF_REASON_TRUNCATED,
                            "the string is not closed on its line");
            return (size_t)-1;
        }
        if (((c < 0x20u) && (c != '\t')) || (c == 0x7Fu)) {
            (void)toml_fail(s, s->t.p, CF_REASON_CONTROL,
                            "a string may not contain a control character");
            return (size_t)-1;
        }
        if (c >= 0x80u) {
            /* A run of any letters, as far as it is valid. */
            const size_t k = cf_text_utf8_valid(
                s->t.p, cf_text_plain(s->t.p, (size_t)(s->t.end - s->t.p), q));
            if (k == 0u) {
                (void)toml_fail(s, s->t.p, CF_REASON_UTF8,
                                "a string is not valid UTF-8");
                return (size_t)-1;
            }
            if ((n + k + 1u) > cap) {
                (void)toml_fail(s, s->t.p, CF_REASON_TOO_LONG,
                                multi ? "the string is too long"
                                      : "the key is too long");
                return (size_t)-1;
            }
            if ((dst != NULL) && (n < room) && (k < (room - n))) {
                (void)memcpy(dst + n, s->t.p, k);
            }
            n += k;
            s->t.p += k;
            continue;
        }
        if ((c == '\\') && (q == '"')) {
            cf_text_esc       r;
            char              enc[4];
            size_t            k;
            const char* const was = s->t.p;

            n = escapes_run(toml_letters, CF_FALSE, &s->t.p, s->t.end, dst, room, cap,
                            n);
            if (s->t.p != was) {
                continue;
            }
            ++s->t.p;
            if (s->t.p >= s->t.end) {
                (void)toml_fail(s, s->t.p, CF_REASON_TRUNCATED,
                                "escape at the end of the input");
                return (size_t)-1;
            }
            cf_text_esc_decode(&cfi_toml_family, s->t.p, s->t.end, &r);
            if (r.kind == CF_ESC_OTHER) {
                (void)toml_fail(s, s->t.p, CF_REASON_ESCAPE, "unknown escape");
                return (size_t)-1;
            }
            if (r.kind == CF_ESC_E_DIGITS) {
                (void)toml_fail(s, s->t.p + r.at, CF_REASON_ESCAPE,
                                TOML_UNICODE_DIGITS);
                return (size_t)-1;
            }
            if (r.kind == CF_ESC_E_SCALAR) {
                (void)toml_fail(s, s->t.p + r.at, CF_REASON_ESCAPE,
                                "not a Unicode scalar value");
                return (size_t)-1;
            }
            s->t.p += r.used;
            k = cf_text_utf8_encode(r.cp, enc);
            if ((n + k + 1u) > cap) {
                (void)toml_fail(s, s->t.p, CF_REASON_TOO_LONG,
                                multi ? "the string is too long"
                                      : "the key is too long");
                return (size_t)-1;
            }
            if ((dst != NULL) && (n < room) && (k < (room - n))) {
                (void)memcpy(dst + n, enc, k);
            }
            n += k;
            continue;
        }
        if ((n + 2u) > cap) {
            (void)toml_fail(s, s->t.p, CF_REASON_TOO_LONG,
                            multi ? "the string is too long" : "the key is too long");
            return (size_t)-1;
        }
        if ((dst != NULL) && (n < room)) {
            dst[n] = (char)c;
        }
        ++n;
        ++s->t.p;
    }
    (void)toml_fail(s, s->t.p, CF_REASON_TRUNCATED, "the string is not closed");
    return (size_t)-1;
}

static size_t toml_string(toml_scan* s, char* dst, size_t cap, cf_bool multi) {
    return toml_string_in(s, dst, cap, cap, multi);
}

/* The refusal of a byte past ASCII in a bare key. */
#define TOML_BARE_ASCII                                                                \
    "a bare key holds only ASCII letters, digits, '_' and '-'; quote it"

/* 1 for each byte of a bare key: A-Z, a-z, 0-9, '_' and '-'. */
/* clang-format off */
static const unsigned char toml_bare_class[256] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0,
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0,
    0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 1,
    0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
/* clang-format on */

CF_INLINE cf_bool toml_bare(unsigned char c) {
    return (toml_bare_class[c] != 0u) ? CF_TRUE : CF_FALSE;
}

/* One key segment: bare, "quoted" or 'quoted'. A quoted one that does not
   fit is refused as a key, as a bare one is, not with the string scanner's
   words: the fix is a shorter key (tomldiff.known, "the key is too long"). */
static size_t toml_key_segment(toml_scan* s, char* dst, size_t cap) {
    size_t n = 0;

    if ((s->t.p < s->t.end) && ((*s->t.p == '"') || (*s->t.p == '\''))) {
        return toml_string(s, dst, cap, CF_FALSE);
    }
    while ((s->t.p < s->t.end) && toml_bare((unsigned char)*s->t.p)) {
        if ((n + 1u) >= cap) {
            (void)toml_fail(s, s->t.p, CF_REASON_TOO_LONG, "the key is too long");
            return (size_t)-1;
        }
        dst[n++] = *s->t.p++;
    }
    {
        /* TOML 1.0 and 1.1, Keys: a bare key is A-Za-z0-9_- only, and a key
           with any other letter is quoted. Said apart from "expected a key",
           so the user learns the fix (K-4b: tomlc17 reads such a key). */
        const char* why = NULL;

        if ((s->t.p < s->t.end) && ((unsigned char)*s->t.p >= 0x80u)) {
            why = TOML_BARE_ASCII;
        } else if (n == 0u) {
            why = "expected a key";
        } else {
            dst[n] = '\0';
        }
        if (why != NULL) {
            (void)toml_fail(s, s->t.p, CF_REASON_SYNTAX, why);
            n = (size_t)-1;
        }
    }
    return n;
}

static cf_bool toml_no_room(toml_scan* s);

/* The length of the key segment at s->t.p, measured and left where it was:
   0 for a bare one that is empty, which the decoder then refuses. */
static size_t toml_key_measure(toml_scan* s) {
    const char* start = s->t.p;
    size_t      n     = 0;

    if ((s->t.p < s->t.end) && ((*s->t.p == '"') || (*s->t.p == '\''))) {
        n = toml_string(s, NULL, (size_t)-1, CF_FALSE);
    } else {
        while ((s->t.p < s->t.end) && toml_bare((unsigned char)*s->t.p)) {
            ++s->t.p;
        }
        n = (size_t)(s->t.p - start);
    }
    s->t.p = start;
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
    if (n == 0u) {
        return CF_TRUE; /* nothing there: the decoder says what is wrong */
    }
    if ((used + n) > s->klimit) {
        return toml_fail(s, s->t.p, CF_REASON_BUDGET,
                         "a key is longer than the sizing cap");
    }
    if (!cf_sink_grow(s->out, &k->buf, &k->cap, used, used + n + 1u)) {
        return toml_no_room(s);
    }
    return CF_TRUE;
}

/* A bare segment that fits as it is, copied and its length told; 0 for any other, which
   is left where it stands for toml_key_segment, whose words say what is wrong. */
static size_t toml_key_bare(toml_scan* s, const toml_dkey* k, size_t used) {
    const char* const p    = s->t.p;
    const size_t      left = (size_t)(s->t.end - p);
    char* const       dst  = &k->buf[used];
    size_t            most = k->cap - used;
    size_t            n    = 0;

    if ((s->klimit - used) < most) {
        most = s->klimit - used;
    }
    if (left < most) {
        most = left;
    }
    while ((n < most) && toml_bare((unsigned char)p[n])) {
        dst[n] = p[n];
        ++n;
    }
    if ((n == most) || ((unsigned char)p[n] >= 0x80u)) {
        n = 0;
    } else {
        dst[n] = '\0';
        s->t.p = &p[n];
    }
    return n;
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
            return toml_fail(s, s->t.p, CF_REASON_TOO_LONG,
                             "the key has too many parts");
        }
        n = ((used < k->cap) && (used < s->klimit)) ? toml_key_bare(s, k, used) : 0u;
        if (n == 0u) {
            if ((s->klimit > ((size_t)CF_KEY_MAX - 1u)) && !toml_key_grow(s, k, used)) {
                return CF_FALSE;
            }
            if ((used + 2u) > k->cap) {
                return toml_fail(s, s->t.p, CF_REASON_TOO_LONG, "the key is too long");
            }
            n = toml_key_segment(s, k->buf + used, k->cap - used);
        }
        if (n == (size_t)-1) {
            return CF_FALSE;
        }
        k->at[k->n]  = (toml_len)used;
        k->len[k->n] = (toml_len)n;
        ++k->n;
        used += n + 1u;
        /* The header's path and this key joined with dots are one byte less
           than their segments and NULs: the last NUL has no dot after it. */
        if ((s->klimit <= ((size_t)CF_KEY_MAX - 1u)) &&
            (((prefix + used) - 1u) > ((size_t)CF_KEY_MAX - 2u))) {
            ok = toml_fail(s, s->t.p, CF_REASON_TOO_LONG, "the key is too long");
        } else {
            if ((s->t.p < s->t.end) && (*s->t.p != '.')) {
                toml_blank(s);
            }
            if ((s->t.p < s->t.end) && (*s->t.p == '.')) {
                ++s->t.p;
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
    size_t room = sizeof text - 4u; /* two quotes, a space, the NUL */
    size_t w = strlen(what), k = 0;

    if (w > room) {
        w = room;
    }
    if (n > (room - w)) {
        n = room - w;
    }
    text[k++] = '\'';
    (void)memcpy(text + k, name, n);
    k += n;
    text[k++] = '\'';
    text[k++] = ' ';
    (void)memcpy(text + k, what, w);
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

/* The hash of a name in `parent`, or of the element numbered `index`. */
static cf_u32 toml_hash(cf_u32 seed, cf_u32 parent, cf_u8 elem, const char* p, size_t n,
                        cf_u32 index) {
    const size_t from = (size_t)seed ^ ((size_t)parent * 2654435761u);

    return (elem != 0u) ? (cf_u32)cf_text_hash(~from, (const char*)&index, sizeof index)
                        : (cf_u32)cf_text_hash(from, p, n);
}

/* Whether the node is the child of `parent` named p[0..n). */
static cf_bool toml_named(const toml_scan* s, const toml_node* x, cf_u32 parent,
                          const char* p, size_t n) {
    return ((x->parent == parent) && (x->elem == 0u) && ((size_t)x->len == n) &&
            (memcmp(s->pool + x->name, p, n) == 0))
               ? CF_TRUE
               : CF_FALSE;
}

/* The node into the bucket of its hash. */
CF_IN_PLACE void toml_insert(toml_scan* s, cf_u32 i, cf_u32 hash) {
    cf_u32* const b = &s->buckets[hash & (s->nbuckets - 1u)];

    if (s->stale != CF_FALSE) {
        (void)memset(s->buckets, 0, s->nbuckets * sizeof *s->buckets);
        s->stale = CF_FALSE;
    }
    s->nodes[i].chain = *b;
    *b                = i;
}

/* The keys in the list of the table into the buckets. */
static CF_NOINLINE void toml_unlist(toml_scan* s, cf_u32 table) {
    cf_u32 i = s->nodes[table].count;

    while (i != 0u) {
        const toml_node* const x    = &s->nodes[i];
        const cf_u32           next = x->chain;

        toml_insert(s, i, toml_hash(s->seed, table, 0, s->pool + x->name, x->len, 0));
        i = next;
    }
    s->nodes[table].count = 0;
    if (table == s->body) {
        s->many = TOML_HASHED;
    }
}

/* The child of `parent` named p[0..n), or element `index` of it; 0 when
   there is none. */
static cf_u32 toml_find(toml_scan* s, cf_u32 parent, cf_u8 elem, const char* p,
                        size_t n, cf_u32 index) {
    cf_u32 i;

    if ((elem == 0u) && (s->nodes[parent].count != 0u) &&
        (s->nodes[parent].kind != (cf_u8)TOML_TABLES)) {
        toml_unlist(s, parent);
    }
    s->hash = toml_hash(s->seed, parent, elem, p, n, index);
    i = (s->stale == CF_FALSE) ? s->buckets[s->hash & (s->nbuckets - 1u)] : (cf_u32)0;
    while (i != 0u) {
        const toml_node* x = &s->nodes[i];
        if ((elem != 0u)
                ? ((x->parent == parent) && (x->elem == elem) && (x->name == index))
                : (toml_named(s, x, parent, p, n) != CF_FALSE)) {
            return i;
        }
        i = x->chain;
    }
    return 0;
}

/* The same for segment `i` of a header, which most often is the last header's too: that
   node is tried first, and is the one when its parent and its name are. */
static cf_u32 toml_step(toml_scan* s, cf_u32 parent, const toml_dkey* k, int i) {
    const char* const p = TOML_SEG(k, i);
    const size_t      n = k->len[i];

    if ((s->path[i] == 0u) || !toml_named(s, &s->nodes[s->path[i]], parent, p, n)) {
        s->path[i] = toml_find(s, parent, 0, p, n, 0);
    }
    return s->path[i];
}

/* Room for one more node: a block twice the size, the nodes copied, and
   a bucket array twice that, rehashed. What was outgrown stays where the
   sink put it until the decode is over. */
static CF_NOINLINE cf_bool toml_room(toml_scan* s, size_t text) {
    if ((s->nnodes + 1u) > s->cnodes) {
        size_t     c  = s->cnodes * 2u;
        size_t     nb = c * 2u;
        toml_node* nodes;
        cf_u32*    buckets;
        if ((c > ((cf_u32)-1 / 4u)) || (nb > ((size_t)-1 / sizeof *buckets))) {
            return toml_no_room(s);
        }
        nodes   = (toml_node*)s->out->reserve_work(s->out->ctx, c * sizeof *nodes);
        buckets = (cf_u32*)s->out->reserve_work(s->out->ctx, nb * sizeof *buckets);
        if ((nodes == NULL) || (buckets == NULL)) {
            return toml_no_room(s);
        }
        (void)memcpy(nodes, s->nodes, s->nnodes * sizeof *nodes);
        if (s->stale == CF_FALSE) {
            size_t i;

            (void)memset(buckets, 0, nb * sizeof *buckets);
            for (i = 1; i < s->nnodes;
                 ++i) { /* in their order, which is that of memory */
                toml_node* const       x  = &nodes[i];
                const toml_node* const up = &nodes[x->parent];

                if ((x->elem != 0u) || (up->count == 0u) ||
                    (up->kind == (cf_u8)TOML_TABLES)) { /* not in a list */
                    const char* const nm = x->elem ? NULL : (s->pool + x->name);
                    const cf_u32      h =
                        toml_hash(s->seed, x->parent, x->elem, nm, x->len, x->name) &
                        (cf_u32)(nb - 1u);

                    x->chain   = buckets[h];
                    buckets[h] = (cf_u32)i;
                }
            }
        }
        s->nodes    = nodes;
        s->cnodes   = c;
        s->buckets  = buckets;
        s->nbuckets = nb;
    }
    if ((s->npool + text) > s->cpool) {
        size_t c = s->cpool * 2u;
        char*  pool;
        while (c < (s->npool + text)) {
            c *= 2u;
        }
        if (c > (cf_u32)-1) {
            return toml_no_room(s);
        }
        pool = (char*)s->out->reserve_work(s->out->ctx, c);
        if (pool == NULL) {
            return toml_no_room(s);
        }
        (void)memcpy(pool, s->pool, s->npool);
        s->pool  = pool;
        s->cpool = c;
    }
    return CF_TRUE;
}

/* A new child of `parent` that nothing finds yet; 0, with the error set, when there is
   no room. An element's name is its number. */
CF_IN_PLACE cf_u32 toml_new(toml_scan* s, cf_u32 parent, cf_u8 elem, const char* p,
                            size_t n, cf_u32 index, toml_def kind) {
    toml_node* x;
    cf_u32     i;

    if (((s->nnodes >= s->cnodes) || (n > (s->cpool - s->npool))) &&
        !toml_room(s, elem ? 0 : n)) {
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
        (void)memcpy(s->pool + s->npool, p, n);
        x->name = (cf_u32)s->npool;
        x->len  = (toml_len)n;
        s->npool += n;
    }
    return i;
}

/* The same, in the buckets. An element is never looked up by text, so its hash takes
   the number in place of a name. A name is added only where toml_find has just not
   found it, and its hash is that one's. */
static cf_u32 toml_add(toml_scan* s, cf_u32 parent, cf_u8 elem, const char* p, size_t n,
                       cf_u32 index, toml_def kind) {
    const cf_u32 i = toml_new(s, parent, elem, p, n, index, kind);

    if (i != 0u) {
        toml_insert(s, i,
                    (elem != 0u) ? toml_hash(s->seed, parent, elem, p, n, index)
                                 : s->hash);
    }
    return i;
}

/* The name beside that of node i, a shorter one below a longer, so that numbered keys
   are in order (k9, k10): below 0, 0 or above 0. */
static int toml_order(const toml_scan* s, const char* p, size_t n, cf_u32 i) {
    const toml_node* const x = &s->nodes[i];

    if (n != (size_t)x->len) {
        return (n < (size_t)x->len) ? -1 : 1;
    }
    return memcmp(p, s->pool + x->name, n);
}

/* toml_find for a key of the table that lines are read into. */
CF_IN_PLACE cf_u32 toml_key_find(toml_scan* s, const char* p, size_t n) {
    if (s->many == TOML_HASHED) {
        return toml_find(s, s->body, 0, p, n, 0);
    }
    if (s->many <= TOML_FEW) {
        cf_u32 i;

        for (i = s->nodes[s->body].count; i != 0u; i = s->nodes[i].chain) {
            const toml_node* const x = &s->nodes[i];

            if (((size_t)x->len == n) &&
                ((n == 0u) || ((s->pool[x->name] == *p) &&
                               (memcmp(s->pool + x->name, p, n) == 0)))) {
                return i;
            }
        }
        return 0;
    }
    {
        const int c = toml_order(s, p, n, s->nodes[s->body].count);

        if (c >= 0) {
            return (c > 0) ? (cf_u32)0 : s->nodes[s->body].count;
        }
    }
    return toml_find(s, s->body, 0, p, n, 0);
}

/* toml_add for it, where toml_key_find has just not found it. */
static cf_u32 toml_key_add(toml_scan* s, const char* p, size_t n, toml_def kind) {
    const cf_u32 body = s->body;
    cf_u32       i;

    if (s->many == TOML_HASHED) {
        return toml_add(s, body, 0, p, n, 0, kind);
    }
    i = toml_new(s, body, 0, p, n, 0, kind);
    if (i != 0u) {
        s->nodes[i].chain    = s->nodes[body].count;
        s->nodes[body].count = i;
        ++s->many;
        if (s->many ==
            (TOML_FEW + 1u)) { /* a list from now on only if it is in order */
            cf_u32 k = i;

            while (s->nodes[k].chain != 0u) {
                const toml_node* const x = &s->nodes[k];

                if (toml_order(s, s->pool + x->name, x->len, x->chain) <= 0) {
                    toml_unlist(s, body);
                    break;
                }
                k = x->chain;
            }
        }
    }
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
    (void)memset(s->path, 0, sizeof s->path);
    if (!cfi_doc_sink_has_work(o)) {
        return CF_TRUE;
    }
    s->cnodes   = 64;
    s->nbuckets = 128;
    s->cpool    = 0;
    s->nodes    = (toml_node*)o->reserve_work(o->ctx, s->cnodes * sizeof *s->nodes);
    s->buckets  = (cf_u32*)o->reserve_work(o->ctx, s->nbuckets * sizeof *s->buckets);
    if (!cf_sink_grow(o, &s->pool, &s->cpool, 0u, 512u) || (s->nodes == NULL) ||
        (s->buckets == NULL)) {
        return toml_no_room(s);
    }
    (void)memset(&s->nodes[0], 0, sizeof s->nodes[0]);
    s->nodes[0].kind = (cf_u8)TOML_HEADER;
    s->nnodes        = 1;
    s->stale         = CF_TRUE;
    s->many          = 0;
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

    for (i = 0; (i + 1) < k->n; ++i) {
        cf_u32 c;
        c = (i == 0) ? toml_key_find(s, TOML_SEG(k, i), k->len[i])
                     : toml_find(s, node, 0, TOML_SEG(k, i), k->len[i], 0);
        if (c == 0u) {
            c = (i == 0)
                    ? toml_key_add(s, TOML_SEG(k, i), k->len[i], TOML_DOTTED)
                    : toml_add(s, node, 0, TOML_SEG(k, i), k->len[i], 0, TOML_DOTTED);
            if (c == 0u) {
                return 0;
            }
        } else if (s->nodes[c].kind == (cf_u8)TOML_IMPLICIT) {
            /* Only on the way to a header's table: defined now, and by this. */
            s->nodes[c].kind = (cf_u8)TOML_DOTTED;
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
            (void)toml_fail_named(s, at, TOML_SEG(k, i), k->len[i], CF_REASON_STRUCTURE,
                                  why);
            return 0;
        } else {
            /* every other case needs nothing */
        }
        node = c;
    }
    if (((i == 0) ? toml_key_find(s, TOML_SEG(k, i), k->len[i])
                  : toml_find(s, node, 0, TOML_SEG(k, i), k->len[i], 0)) != 0u) {
        (void)toml_fail_named(s, at, TOML_SEG(k, i), k->len[i], CF_REASON_DUPLICATE_KEY,
                              "is already defined; TOML defines a key once");
        return 0;
    }
    return (i == 0) ? toml_key_add(s, TOML_SEG(k, i), k->len[i], kind)
                    : toml_add(s, node, 0, TOML_SEG(k, i), k->len[i], 0, kind);
}

/* A [header] or [[header]]: each leading segment a table, or the last
   element of an array of tables, and the last one a table defined here
   for the first time, or an array of tables given a new element. Sets
   the body the lines after it define into, *existed when the array was
   there before, and *through to the last leading segment that is an
   array of tables (-1 when none is). */
static cf_bool toml_define_header(toml_scan* s, const toml_dkey* k, const char* at,
                                  cf_bool is_array, cf_bool* existed, int* through) {
    cf_u32 node = 0;
    cf_u32 many = 0;
    cf_u32 c;
    int    i;

    *existed = CF_FALSE;
    *through = -1;
    for (i = 0; (i + 1) < k->n; ++i) {
        c = toml_step(s, node, k, i);
        if (c == 0u) {
            c = toml_add(s, node, 0, TOML_SEG(k, i), k->len[i], 0, TOML_IMPLICIT);
            if (c == 0u) {
                return CF_FALSE;
            }
            s->path[i] = c;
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
    c = toml_step(s, node, k, i);
    if (is_array != CF_FALSE) {
        if (c == 0u) {
            c = toml_add(s, node, 0, TOML_SEG(k, i), k->len[i], 0, TOML_TABLES);
            if (c == 0u) {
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
        if (node == 0u) {
            return CF_FALSE;
        }
        ++s->nodes[c].count;
    } else if (c == 0u) {
        node = toml_add(s, node, 0, TOML_SEG(k, i), k->len[i], 0, TOML_HEADER);
        if (node == 0u) {
            return CF_FALSE;
        }
        s->path[i] = node;
    } else if (s->nodes[c].kind == (cf_u8)TOML_IMPLICIT) {
        s->nodes[c].kind = (cf_u8)TOML_HEADER;
        node             = c;
        many             = TOML_HASHED; /* what headers made in it */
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
    s->many = many;
    return CF_TRUE;
}

/* The character at s->t.p into `buf`. With no room for it the number is a
   long one, read on for its syntax alone: its digits stay in the document. */
static void toml_number_put(toml_scan* s, char* buf, size_t cap, size_t* n) {
    if ((*n + 1u) < cap) {
        buf[*n] = *s->t.p;
        ++(*n);
    } else {
        s->long_number = CF_TRUE;
    }
    ++s->t.p;
}

/* One run of digits in `base`, as the TOML 1.0 ABNF writes it: a digit,
   then digits each optionally after one underscore - so an underscore
   only ever stands between two digits. Appended to buf without the
   underscores; false when there is no digit, or an underscore is not
   between two. `before`: a digit of the run has been read. */
static cf_bool toml_digits(toml_scan* s, cf_bool before, int base, char* buf,
                           size_t cap, size_t* n) {
    cf_bool any = before;

    for (;;) {
        int d = (s->t.p < s->t.end) ? cf_text_hex_value((unsigned char)*s->t.p) : -1;
        if ((d >= 0) && (d < base)) {
            toml_number_put(s, buf, cap, n);
            any = CF_TRUE;
            continue;
        }
        if (any && ((s->t.p + 1) < s->t.end) && (*s->t.p == '_')) {
            int next = cf_text_hex_value((unsigned char)s->t.p[1]);
            if ((next >= 0) && (next < base)) {
                ++s->t.p;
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
static int toml_fixed(const char* p, const char* end, size_t n) {
    const char* at = p;
    cf_u64      w  = 0u;

    return (((end - p) >= (ptrdiff_t)n) && (digits_read(&at, &p[n], &w) == n)) ? (int)w
                                                                               : -1;
}

/* HH:MM[:SS[.fraction]] at s->t.p, as TOML 1.1 writes a time: seconds
   are optional, a fraction only after them, and 60 is a leap second. */
static cf_bool toml_time(toml_scan* s) {
    int h = toml_fixed(s->t.p, s->t.end, 2), m, sec;
    if ((h < 0) || ((s->t.end - s->t.p) < 5) || (s->t.p[2] != ':')) {
        return CF_FALSE;
    }
    m = toml_fixed(s->t.p + 3, s->t.end, 2);
    if ((h > 23) || (m < 0) || (m > 59)) {
        return CF_FALSE;
    }
    if (((s->t.end - s->t.p) < 6) || (s->t.p[5] != ':')) {
        s->t.p += 5;
        return CF_TRUE; /* no seconds */
    }
    sec = ((s->t.end - s->t.p) >= 8) ? toml_fixed(s->t.p + 6, s->t.end, 2) : -1;
    if ((sec < 0) || (sec > 60)) {
        return CF_FALSE;
    }
    s->t.p += 8;
    if ((s->t.p < s->t.end) && (*s->t.p == '.')) {
        ++s->t.p;
        if ((s->t.p >= s->t.end) || !cf_is_digit((unsigned char)*s->t.p)) {
            return CF_FALSE;
        }
        while ((s->t.p < s->t.end) && cf_is_digit((unsigned char)*s->t.p)) {
            ++s->t.p;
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
    const char*      start    = s->t.p;

    if ((toml_fixed(s->t.p, s->t.end, 4) >= 0) && ((s->t.end - s->t.p) >= 10) &&
        (s->t.p[4] == '-') && (s->t.p[7] == '-')) {
        int y    = toml_fixed(s->t.p, s->t.end, 4),
            mo   = toml_fixed(s->t.p + 5, s->t.end, 2),
            d    = toml_fixed(s->t.p + 8, s->t.end, 2);
        int leap = (((y % 4) == 0) && ((y % 100) != 0)) || ((y % 400) == 0);
        if ((mo < 1) || (mo > 12) || (d < 1) || (d > days[mo - 1]) ||
            ((mo == 2) && (d == 29) && !leap)) {
            return toml_fail(s, start, CF_REASON_NUMBER,
                             "not a date: the month or the day is out of range");
        }
        s->t.p += 10;
        /* A space is the delimiter only when a time follows it. */
        if ((s->t.p < s->t.end) &&
            ((*s->t.p == 'T') || (*s->t.p == 't') ||
             ((*s->t.p == ' ') && (toml_fixed(s->t.p + 1, s->t.end, 2) >= 0) &&
              ((s->t.end - s->t.p) > 3) && (s->t.p[3] == ':')))) {
            ++s->t.p;
            if (!toml_time(s)) {
                return toml_fail(s, start, CF_REASON_NUMBER,
                                 "not a date-time: the time is malformed");
            }
            if ((s->t.p < s->t.end) && ((*s->t.p == 'Z') || (*s->t.p == 'z'))) {
                ++s->t.p;
            } else if ((s->t.p < s->t.end) && ((*s->t.p == '+') || (*s->t.p == '-'))) {
                int oh = toml_fixed(s->t.p + 1, s->t.end, 2);
                int om;
                if ((oh < 0) || ((s->t.end - s->t.p) < 6) || (s->t.p[3] != ':')) {
                    return toml_fail(s, start, CF_REASON_NUMBER,
                                     "not a date-time: the offset is malformed");
                }
                om = toml_fixed(s->t.p + 4, s->t.end, 2);
                if ((oh > 23) || (om < 0) || (om > 59)) {
                    return toml_fail(s, start, CF_REASON_NUMBER,
                                     "not a date-time: the offset is out of range");
                }
                s->t.p += 6;
            } else {
                /* every other case needs nothing */
            }
        }
    } else if (!toml_time(s)) {
        return toml_fail(s, start, CF_REASON_NUMBER, "not a time: HH:MM or HH:MM:SS");
    } else {
        /* every other case needs nothing */
    }
    if ((s->t.p < s->t.end) &&
        (cf_is_alnum((unsigned char)*s->t.p) || (*s->t.p == '.') || (*s->t.p == ':') ||
         (*s->t.p == '-') || (*s->t.p == '+'))) {
        return toml_fail(s, start, CF_REASON_NUMBER, "malformed date or time");
    }
    cf_value_text(v, start, (size_t)(s->t.p - start));
    return CF_TRUE;
}

/* Append the marker and optional exponent sign. The caller already checked
   the marker. */
static cf_bool toml_number_part(toml_scan* s, char* buf, size_t cap, size_t* n,
                                cf_bool exponent) {
    toml_number_put(s, buf, cap, n);
    if ((exponent == CF_TRUE) && (s->t.p < s->t.end) &&
        ((*s->t.p == '+') || (*s->t.p == '-'))) {
        toml_number_put(s, buf, cap, n);
    }
    return toml_digits(s, CF_FALSE, 10, buf, cap, n);
}

/* Known power-of-two radix: preserve syntax and
   error order. Report overflow only after syntax, even for long tails. */
static cf_bool toml_radix_int(toml_scan* s, const char* start, cf_value* v,
                              unsigned base) {
    cf_bool overflow = CF_FALSE;
    cf_u64  acc      = 0u;
    cf_bool any      = CF_FALSE;
    cf_bool ok       = CF_FALSE;
    cf_bool more     = CF_TRUE;

    /* Read to its end past the range too: that check follows the token's. */
    while (more != CF_FALSE) {
        const char* const from = s->t.p;

        more = CF_FALSE;
        if (digits_read_base(&s->t.p, s->t.end, base, &acc, &overflow) != 0u) {
            any = CF_TRUE;
        }
        if ((any == CF_TRUE) && (s->t.p != from) && ((s->t.end - s->t.p) > 1) &&
            (*s->t.p == '_')) {
            const int next = cf_text_hex_value((unsigned char)s->t.p[1]);

            if ((next >= 0) && ((unsigned)next < base)) {
                ++s->t.p;
                more = CF_TRUE;
            }
        }
    }
    if (any == CF_FALSE) {
        ok = toml_fail(s, start, CF_REASON_NUMBER, "malformed integer");
    } else if ((s->t.p < s->t.end) &&
               (cf_is_alpha((unsigned char)*s->t.p) || (*s->t.p == '_') ||
                (*s->t.p == '.') || cf_is_digit((unsigned char)*s->t.p))) {
        ok = toml_fail(s, start, CF_REASON_NUMBER, "malformed number");
    } else if (((overflow == CF_TRUE) || (acc > (cf_u64)CF_I64_MAX)) &&
               ((s->numbers & CF_NUMBERS_TEXT) != 0u)) {
        cf_value_text(v, start, (size_t)(s->t.p - start));
        ok = CF_TRUE;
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

#if CF_WITH_REAL
/* A real past the number's buffer, whose text is the document's own bytes from
   `start`; with a '_' in them it is a copy without, in the sink's workspace. */
static cf_bool toml_long_real(toml_scan* s, const char* start, const char** text,
                              size_t* len) {
    const size_t n = (size_t)(s->t.p - start);
    char*        copy;
    size_t       i;
    size_t       k = 0u;

    *text = start;
    *len  = n;
    if (memchr(start, '_', n) == NULL) {
        return CF_TRUE;
    }
    if (!cfi_doc_sink_has_work(s->out)) {
        return toml_fail(s, start, CF_REASON_STORAGE,
                         "a real this long with digit separators needs work storage, "
                         "which its sink does not lend");
    }
    copy = (char*)s->out->reserve_work(s->out->ctx, n);
    if (copy == NULL) {
        return toml_no_room(s);
    }
    for (i = 0u; i < n; ++i) {
        if (start[i] != '_') {
            copy[k] = start[i];
            ++k;
        }
    }
    *text = copy;
    *len  = k;
    return CF_TRUE;
}
#endif

/* What may come after a number that is read at once. */
static cf_bool toml_number_ends(char c) {
    return ((c == ',') || (c == ']') || (c == '\n') || (c == '\r') || (c == ' ') ||
            (c == '}'))
               ? CF_TRUE
               : CF_FALSE;
}

#if CF_WITH_REAL
/* The rest of a real whose n digits before `at`, worth w, are read. Apart, so that an
   integer does not carry what a real needs. */
static CF_NOINLINE cf_bool toml_short_real(toml_scan* s, cf_value* v, const char* at,
                                           size_t n, cf_u64 w) {
    const char* const end  = s->t.end;
    const cf_bool     neg  = (*s->t.p == '-') ? CF_TRUE : CF_FALSE;
    cf_u64            e    = 0u;
    size_t            frac = 0u;
    size_t            en   = 0u;
    cf_bool           less = CF_FALSE;
    double            d    = 0.0;

    if (*at == '.') {
        ++at;
        frac = digits_read_long(&at, end, &w);
        if (frac == 0u) {
            return CF_FALSE;
        }
    }
    if ((at < end) && ((*at == 'e') || (*at == 'E'))) {
        ++at;
        if ((at < end) && ((*at == '+') || (*at == '-'))) {
            less = (*at == '-') ? CF_TRUE : CF_FALSE;
            ++at;
        }
        en = digits_read(&at, end, &e);
        if (en == 0u) {
            return CF_FALSE;
        }
    }
    if ((at < end) && toml_number_ends(*at) &&
        digits_f64(n + frac, w, frac, en, e, less, neg, &d)) {
        cf_value_real(v, d);
        s->t.p = at;
        return CF_TRUE;
    }
    return CF_FALSE;
}
#endif

/* In both of its callers, which a compiler that counts them would not do (D-307).
   A decimal number with nothing special in it, and what ends it: the most of them.
   CF_FALSE for any other, which is left where it stands, and the digits that it begins
   with, behind its sign, are counted: DIGITS_U64 at most. */
CF_IN_PLACE cf_bool toml_short_number(toml_scan* s, cf_value* v, size_t* digits) {
    const char* const p    = s->t.p;
    const char* const end  = s->t.end;
    const cf_bool     neg  = ((p < end) && (*p == '-')) ? CF_TRUE : CF_FALSE;
    const char* const from = &p[neg];
    const char*       at   = from;
    cf_u64            w    = 0u;
    const size_t      n    = digits_read(&at, end, &w);
    cf_i64            i    = 0;

    /* From one digit to DIGITS_U64. */
    if ((at < end) && (n != 0u) && (n <= DIGITS_U64) && ((n == 1u) || (*from != '0'))) {
        if (toml_number_ends(*at) && digits_i64(n, w, neg, &i)) {
            cf_value_int(v, i);
            s->t.p = at;
            return CF_TRUE;
        }
#if CF_WITH_REAL
        if (((*at == '.') || (*at == 'e') || (*at == 'E')) &&
            toml_short_real(s, v, at, n, w)) {
            return CF_TRUE;
        }
#endif
    }
    *digits = (n < DIGITS_U64) ? n : DIGITS_U64;
    return CF_FALSE;
}

static cf_bool toml_number(toml_scan* s, cf_value* v, cf_bool* textual) {
    const char* start = s->t.p;
    char        buf[CF_VALUE_TEXT_MAX + 8]; /* decimal numeric text */
    size_t      n       = 0;
    size_t      digits  = 0;
    cf_bool     is_real = CF_FALSE;

    *textual       = CF_FALSE;
    s->long_number = CF_FALSE;
    if (toml_short_number(s, v, &digits) != CF_FALSE) {
        return CF_TRUE;
    }
    /* Four digits and '-', or two and ':', begin a date or a time. */
    if (((toml_fixed(s->t.p, s->t.end, 4) >= 0) && ((s->t.end - s->t.p) > 4) &&
         (s->t.p[4] == '-')) ||
        ((toml_fixed(s->t.p, s->t.end, 2) >= 0) && ((s->t.end - s->t.p) > 2) &&
         (s->t.p[2] == ':'))) {
        *textual = CF_TRUE;
        return toml_datetime(s, v);
    }
    if ((s->t.p < s->t.end) && ((*s->t.p == '+') || (*s->t.p == '-'))) {
        buf[n++] = *s->t.p++;
    }
    /* TOML's infinities and not-a-number. The library holds no value that
       is not finite (a range check means nothing against NaN), so the
       value is its text, as written: a key defined as real refuses it by
       name, a key defined as text takes it. */
    if (((s->t.end - s->t.p) >= 3) &&
        ((memcmp(s->t.p, "inf", 3) == 0) || (memcmp(s->t.p, "nan", 3) == 0))) {
        s->t.p += 3;
        if ((s->t.p < s->t.end) && (cf_is_alnum((unsigned char)*s->t.p) ||
                                    (*s->t.p == '_') || (*s->t.p == '.'))) {
            return toml_fail(s, start, CF_REASON_NUMBER, "malformed number");
        }
#if CF_WITH_REAL
        if ((s->numbers & CF_NUMBERS_NONFINITE) != 0u) {
            cf_value_real(v, cfi_f64_nonfinite(s->t.p[-1] == 'n', *start == '-'));
            return CF_TRUE;
        }
#endif
        *textual = CF_TRUE;
        cf_value_text(v, start, (size_t)(s->t.p - start));
        return CF_TRUE;
    }
    if (((s->t.end - s->t.p) >= 2) && (s->t.p[0] == '0') &&
        ((s->t.p[1] == 'x') || (s->t.p[1] == 'o') || (s->t.p[1] == 'b'))) {
        unsigned base;
        if (n > 0u) {
            return toml_fail(s, start, CF_REASON_NUMBER,
                             "a hexadecimal, octal or binary integer has no sign");
        }
        base = (s->t.p[1] == 'x') ? 16u : (s->t.p[1] == 'o') ? 8u : 2u;
        s->t.p += 2;
        return toml_radix_int(s, start, v, base);
    }
    {
        size_t first = n;
        if (digits != 0u) { /* those that were read above */
            (void)memcpy(&buf[n], s->t.p, digits);
            n += digits;
            s->t.p = &s->t.p[digits];
        }
        if (!toml_digits(s, (digits != 0u) ? CF_TRUE : CF_FALSE, 10, buf, sizeof buf,
                         &n)) {
            return toml_fail(s, start, (n == 0u) ? CF_REASON_SYNTAX : CF_REASON_NUMBER,
                             (n == 0u) ? "expected a value" : "malformed number");
        }
        /* Digits then '-' or ':' that were not a date or a time above. */
        if ((s->t.p < s->t.end) &&
            ((*s->t.p == ':') || ((*s->t.p == '-') && (first == 0u)))) {
            return toml_fail(s, start, CF_REASON_NUMBER,
                             "malformed date, time or number");
        }
        if ((buf[first] == '0') && ((n - first) > 1u)) {
            return toml_fail(s, start, CF_REASON_NUMBER,
                             "malformed number: a leading zero");
        }
        if ((s->t.p < s->t.end) && (*s->t.p == '.')) {
            is_real = CF_TRUE;
            if (!toml_number_part(s, buf, sizeof buf, &n, CF_FALSE)) {
                return toml_fail(s, start, CF_REASON_NUMBER,
                                 "malformed number: no digit after the point");
            }
        }
        if ((s->t.p < s->t.end) && ((*s->t.p == 'e') || (*s->t.p == 'E'))) {
            is_real = CF_TRUE;
            if (!toml_number_part(s, buf, sizeof buf, &n, CF_TRUE)) {
                return toml_fail(s, start, CF_REASON_NUMBER,
                                 "malformed number: no digit in the exponent");
            }
        }
    }
    /* What follows a number ends it: a letter or another digit sign means
       the text was not one (1x, 0x1.5, 1e5.0). */
    if ((s->t.p < s->t.end) &&
        (cf_is_alpha((unsigned char)*s->t.p) || (*s->t.p == '_') || (*s->t.p == '.') ||
         cf_is_digit((unsigned char)*s->t.p))) {
        return toml_fail(s, start, CF_REASON_NUMBER, "malformed number");
    }
    if (!is_real) {
        cf_i64 i;
        /* No leading zero, so one past the buffer is past the range. */
        if (s->long_number || !cf_text_to_i64(buf, n, &i, NULL)) {
            if ((s->numbers & CF_NUMBERS_TEXT) != 0u) {
                cf_value_text(v, start, (size_t)(s->t.p - start));
                return CF_TRUE;
            }
            return toml_fail(s, start, CF_REASON_NUMBER_RANGE,
                             "the integer does not fit in 64 bits");
        }
        cf_value_int(v, i);
        return CF_TRUE;
    }
#if CF_WITH_REAL
    {
        const char* text = buf;
        double      d;
        unsigned    flags = 0u;
        cf_bool     ok;

        if (s->long_number && !toml_long_real(s, start, &text, &n)) {
            return CF_FALSE;
        }
        ok = cf_text_to_f64_flags(text, n, &d, NULL, &flags);
        if ((flags & CF_F64_UNDERFLOW) != 0u &&
            (s->numbers & CF_NUMBERS_NO_UNDERFLOW) != 0u) {
            return toml_fail(s, start, CF_REASON_NUMBER_RANGE, CFI_UNDERFLOW_TEXT);
        }
        if ((flags & CF_F64_OVERFLOW) != 0u && (s->numbers & CF_NUMBERS_TEXT) != 0u) {
            cf_value_text(v, start, (size_t)(s->t.p - start));
            return CF_TRUE;
        }
        if (!ok) {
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

/* ------------------------------------------------------------------ *
 * What a stream has whole in hand (cfi_text_hold)
 * ------------------------------------------------------------------ */

enum {
    TOML_IN_BASIC   = 1u, /* in "...", */
    TOML_IN_LITERAL = 2u, /* and in '...' */
    TOML_IN_ESCAPE  = 4u,
    TOML_IN_BEGUN   = 8u,
    TOML_IN_HEADER  = 16u,
    TOML_IN_ARRAY   = 32u, /* a [[header]] */
    TOML_IN_LAST    = 64u  /* its first ']' is past */
};

/* A key ends after its '=', and a header after its ']' or ']]'; both after a
   line's end, where neither may go on. */
static cf_bool toml_key_ends(const char* p, size_t n, size_t* i, unsigned* state) {
    size_t   k    = *i;
    unsigned in   = *state;
    cf_bool  done = CF_FALSE;

    if (((in & (unsigned)TOML_IN_BEGUN) == 0u) && (n < 2u)) {
        return CF_FALSE;
    }
    if ((in & (unsigned)TOML_IN_BEGUN) == 0u) {
        in |= (unsigned)TOML_IN_BEGUN;
        if (p[0] == '[') {
            in |= (p[1] == '[') ? ((unsigned)TOML_IN_HEADER | (unsigned)TOML_IN_ARRAY)
                                : (unsigned)TOML_IN_HEADER;
            k = (p[1] == '[') ? 2u : 1u;
        }
    }
    for (; (k < n) && !done; ++k) {
        const char c = p[k];

        if ((c == '\n') || ((in & (unsigned)TOML_IN_LAST) != 0u)) {
            done = CF_TRUE;
        } else if ((in & (unsigned)TOML_IN_ESCAPE) != 0u) {
            in &= ~(unsigned)TOML_IN_ESCAPE;
        } else if ((in & (unsigned)TOML_IN_BASIC) != 0u) {
            in ^= (c == '\\') ? (unsigned)TOML_IN_ESCAPE
                              : ((c == '"') ? (unsigned)TOML_IN_BASIC : 0u);
        } else if ((in & (unsigned)TOML_IN_LITERAL) != 0u) {
            in ^= (c == '\'') ? (unsigned)TOML_IN_LITERAL : 0u;
        } else if (c == '"') {
            in |= (unsigned)TOML_IN_BASIC;
        } else if (c == '\'') {
            in |= (unsigned)TOML_IN_LITERAL;
        } else if ((c == ']') && ((in & (unsigned)TOML_IN_ARRAY) != 0u)) {
            in |= (unsigned)TOML_IN_LAST;
        } else {
            done = (c == (((in & (unsigned)TOML_IN_HEADER) != 0u) ? ']' : '='))
                       ? CF_TRUE
                       : CF_FALSE;
        }
    }
    *i     = k;
    *state = in;
    return done;
}

/* A string: how many quotes its opening has had, 3 of them when it is a multi-line
   one, whose closing run is `run` long so far. */
#define TOML_STR_OPEN(s) ((s) & 3u)
#define TOML_STR_BODY 4u
#define TOML_STR_ESCAPE 8u
#define TOML_STR_LITERAL 16u
#define TOML_STR_RUN 32u
#define TOML_STR_RUNS(s) ((s) / TOML_STR_RUN)

/* A string ends after its quote, or the line's end that it may not have; a
   multi-line one after its closing quotes, which are three to five. */
static cf_bool toml_string_ends(const char* p, size_t n, size_t* i, unsigned* state) {
    const char q    = ((*state & TOML_STR_LITERAL) != 0u) ? '\'' : '"';
    unsigned   in   = *state;
    size_t     k    = *i;
    cf_bool    done = CF_FALSE;

    while ((k < n) && !done) {
        const char c = p[k];

        if ((in & TOML_STR_BODY) == 0u) {
            if (c == q) {
                ++in; /* one more of the opening */
                ++k;
                in |= (TOML_STR_OPEN(in) == 3u) ? TOML_STR_BODY : 0u;
            } else if (TOML_STR_OPEN(in) == 2u) {
                done = CF_TRUE; /* "" */
            } else {
                in |= TOML_STR_BODY;
            }
            continue;
        }
        if (TOML_STR_RUNS(in) != 0u && ((c != q) || TOML_STR_RUNS(in) > 5u)) {
            if (TOML_STR_RUNS(in) >= 3u) {
                break; /* before c */
            }
            in &= TOML_STR_RUN - 1u;
        }
        if ((in & TOML_STR_ESCAPE) != 0u) {
            in &= ~TOML_STR_ESCAPE;
        } else if (c == q) {
            in += TOML_STR_RUN;
            done = (TOML_STR_OPEN(in) != 3u) ? CF_TRUE : CF_FALSE;
        } else if ((c == '\\') && ((in & TOML_STR_LITERAL) == 0u)) {
            in |= TOML_STR_ESCAPE;
        } else if (c == '\n') {
            done = (TOML_STR_OPEN(in) != 3u) ? CF_TRUE : CF_FALSE;
        } else {
            k += cf_text_plain(p + k, n - k, q);
            if ((k < n) && (p[k] == c)) {
                ++k;
            }
            continue;
        }
        ++k;
    }
    done   = (done || (k < n)) ? CF_TRUE : CF_FALSE;
    *i     = k;
    *state = in;
    return done;
}

/* A number, a date or a word ends before a byte that none of them holds. The
   space between a date and a time is looked past. */
static cf_bool toml_word_ends(const char* p, size_t n, size_t* i, unsigned* state) {
    size_t k = *i;

    for (; k < n; ++k) {
        const int c = (unsigned char)p[k];

        if ((c == ' ') && (*state == 0u) && (k == 10u) && (p[4] == '-') &&
            (p[7] == '-')) {
            *state = 1u;
        } else if (!(cf_is_alnum(c) || (c == '_') || (c == '+') || (c == '-') ||
                     (c == '.') || (c == ':'))) {
            break;
        } else {
            /* every other case needs nothing */
        }
    }
    *i = k;
    return (k < n) ? CF_TRUE : CF_FALSE;
}

/* A stream's value at s->t.p, whole in hand but for a container. */
static cf_bool toml_hold(toml_scan* s) {
    cf_bool ok = CF_TRUE;

    if (*s->t.p == '"') {
        ok = cfi_text_hold(&s->t, s->out, toml_string_ends, 0u, s->err);
    } else if (*s->t.p == '\'') {
        ok = cfi_text_hold(&s->t, s->out, toml_string_ends, TOML_STR_LITERAL, s->err);
    } else if ((*s->t.p != '[') && (*s->t.p != '{')) {
        ok = cfi_text_hold(&s->t, s->out, toml_word_ends, 0u, s->err);
    } else {
        /* read as it comes */
    }
    return ok;
}

/* Open the leading segments of a dotted key as tables, run the value,
   close them again. "a.b.c = 1" is a table a, a table b, a scalar c. */
static cf_bool toml_keyval(toml_scan* s) {
    toml_dkey   k;
    int         n;
    int         i;
    const char* at;
    cf_u32      node = 0;

    toml_blank_on(s);
    if (cfi_streamed(s->t.w) &&
        !cfi_text_hold(&s->t, s->out, toml_key_ends, 0u, s->err)) {
        return CF_FALSE;
    }
    at = s->t.p;
    if (!toml_key(s, &k, s->nused)) {
        return CF_FALSE;
    }
    n = k.n;
    if ((s->t.p >= s->t.end) || (*s->t.p != '=')) {
        return toml_fail(s, s->t.p, CF_REASON_SYNTAX, "expected '=' after the key");
    }
    ++s->t.p;
    if (s->track != CF_FALSE) {
        node = toml_define_key(s, &k, at, TOML_VALUE);
        if (node == 0u) {
            return CF_FALSE;
        }
    }
    toml_blank_on(s);
    if ((node != 0u) && (s->t.p < s->t.end) && (*s->t.p == '{')) {
        s->nodes[node].kind = (cf_u8)TOML_INLINE;
    }
    for (i = 0; (i + 1) < n; ++i) {
        if (!toml_emit_begin(s, TOML_SEG(&k, i), k.len[i], CF_FALSE, at)) {
            return toml_fail(s, s->t.p, CF_REASON_KEY, "not a valid key");
        }
    }
    if (!toml_value(s, TOML_SEG(&k, n - 1), k.len[n - 1], node)) {
        return CF_FALSE;
    }
    for (i = 0; (i + 1) < n; ++i) {
        if (!toml_emit_end(s, s->t.p, NULL)) {
            return toml_fail(s, s->t.p, CF_REASON_STORAGE,
                             "the document could not be recorded");
        }
    }
    return CF_TRUE;
}

/* Whether a number of TOML that toml_short_number takes may begin with c. */
CF_INLINE cf_bool toml_numeric(char c) {
    return (cf_is_digit((unsigned char)c) || (c == '-')) ? CF_TRUE : CF_FALSE;
}

/* The comma at the cursor and the space, or the line feed and its indentation, that
   most often follow it: CF_TRUE with the cursor at a number, and CF_FALSE, the cursor
   where it was, for anything else. */
CF_INLINE cf_bool toml_comma(toml_scan* s) {
    const char* const end  = s->t.end;
    const char*       p    = s->t.p;
    const char*       line = NULL;

    if (((end - p) < 3) || (*p != ',')) {
        return CF_FALSE;
    }
    ++p;
    if (*p == '\n') {
        ++p;
        line = p;
    }
    while ((p < end) && (*p == ' ')) {
        ++p;
    }
    if ((p >= end) || !toml_numeric(*p)) {
        return CF_FALSE;
    }
    if (line != NULL) {
        s->t.tr.line_start = line;
        ++s->t.tr.line;
    }
    s->t.p = p;
    return CF_TRUE;
}

/* The numbers from the cursor on in the array of a whole document, each as toml_value
   reads and gives it: a list of them needs no more of what the other values do. How
   many were read is added to *count. The cursor is left behind the last one, or at a
   value that toml_short_number does not take, and *at_value says which. */
static CF_NOINLINE cf_bool toml_numbers(toml_scan* s, cf_u32* count,
                                        cf_bool* at_value) {
    const cf_doc_sink* const out = s->out;
    const cf_bool            own =
        ((out->size >= (offsetof(cf_doc_sink, number) + sizeof out->number)) &&
         (out->number != NULL))
            ? CF_TRUE
            : CF_FALSE;
    cf_value v;
    cf_loc   at;
    size_t   digits = 0u;

    *at_value      = CF_FALSE;
    s->long_number = CF_FALSE;
    cf_value_null(&v);
    do {
        const char* const start = s->t.p;
        cf_bool           ok;

        if (!toml_short_number(s, &v, &digits)) {
            *at_value = CF_TRUE;
            return CF_TRUE;
        }
        ++*count;
        toml_loc(s, start, &at);
        if (own != CF_FALSE) {
            ok = out->number(out->ctx, NULL, 0, &v, start, (size_t)(s->t.p - start),
                             &at);
        } else {
            ok = out->scalar(out->ctx, NULL, 0, &v, CF_FALSE, &at);
        }
        if (!ok) {
            return toml_fail(s, start, CF_REASON_KEY, "not a valid key");
        }
    } while (toml_comma(s));
    return CF_TRUE;
}

/* `node`, when the definitions are kept, is the array's: an element that
   is a table or an array is recorded under it by number, so that a key
   twice in `[{a = 1, a = 2}]` is found as anywhere else. */
static cf_bool toml_array(toml_scan* s, const char* name, size_t nlen, cf_u32 node) {
    cf_u32  count = 0;
    cf_bool run   = CF_FALSE; /* whether toml_numbers is to be asked */

    if (++s->depth > TOML_MAX_DEPTH) {
        return toml_fail(s, s->t.p, CF_REASON_DEPTH, "nesting is too deep");
    }
    if (!toml_emit_begin(s, name, nlen, CF_TRUE, s->t.p)) {
        return toml_fail(s, s->t.p, CF_REASON_KEY, "not a valid key");
    }
    ++s->t.p; /* '[' */
    for (;;) {
        if (!toml_space_lines(s)) {
            return CF_FALSE;
        }
        if (s->t.p >= s->t.end) {
            return toml_fail(s, s->t.p, CF_REASON_TRUNCATED, "the array is not closed");
        }
        if (*s->t.p == ']') {
            ++s->t.p;
            break;
        }
        {
            cf_u32  elem     = 0;
            cf_bool at_value = CF_TRUE;
            if ((node != 0u) && ((*s->t.p == '{') || (*s->t.p == '['))) {
                elem = toml_add(s, node, 1, NULL, 0, count,
                                (*s->t.p == '{') ? TOML_INLINE : TOML_VALUE);
                if (elem == 0u) {
                    return CF_FALSE;
                }
            }
            /* From the second on: a list of one is read as any value. */
            if ((run != CF_FALSE) && toml_numeric(*s->t.p)) {
                const cf_u32 before = count;

                if (!toml_numbers(s, &count, &at_value)) {
                    return CF_FALSE;
                }
                run = (count != before) ? CF_TRUE : CF_FALSE; /* dates are asked once */
            } else if (count == 0u) {
                run =
                    ((s->order == NULL) && !cfi_streamed(s->t.w)) ? CF_TRUE : CF_FALSE;
            } else {
                /* asked already */
            }
            if (at_value != CF_FALSE) {
                ++count;
                if (!toml_value(s, NULL, 0, elem)) {
                    return CF_FALSE;
                }
            }
        }
        if (!toml_space_lines(s)) {
            return CF_FALSE;
        }
        if ((s->t.p < s->t.end) && (*s->t.p == ',')) {
            ++s->t.p; /* a trailing comma is allowed */
            continue;
        }
        if ((s->t.p < s->t.end) && (*s->t.p == ']')) {
            ++s->t.p;
            break;
        }
        return toml_fail(s, s->t.p, CF_REASON_SYNTAX, "expected ',' or ']'");
    }
    --s->depth;
    return toml_emit_end(s, s->t.p - 1, NULL)
               ? CF_TRUE
               : toml_fail(s, s->t.p, CF_REASON_STORAGE,
                           "the document could not be recorded");
}

/* `node`, when the definitions are kept, is the table's: its keys are
   defined into it, and once it is read it is sealed, since TOML has an
   inline table complete as written. */
static cf_bool toml_inline_table(toml_scan* s, const char* name, size_t nlen,
                                 cf_u32 node) {
    cf_bool first = CF_TRUE;
    cf_u32  body  = s->body;
    cf_u32  many  = s->many;

    if (++s->depth > TOML_MAX_DEPTH) {
        return toml_fail(s, s->t.p, CF_REASON_DEPTH, "nesting is too deep");
    }
    if (!toml_emit_begin(s, name, nlen, CF_FALSE, s->t.p)) {
        return toml_fail(s, s->t.p, CF_REASON_KEY, "not a valid key");
    }
    ++s->t.p; /* '{' */
    if (node != 0u) {
        s->body = node;
        s->many = 0;
    }
    /* TOML 1.1: over several lines, with comments, and a comma after the
       last key. */
    for (;;) {
        if (!toml_space_lines(s)) {
            return CF_FALSE;
        }
        if (s->t.p >= s->t.end) {
            return toml_fail(s, s->t.p, CF_REASON_TRUNCATED,
                             "the inline table is not closed");
        }
        if (*s->t.p == '}') {
            ++s->t.p;
            break;
        }
        if (!first) {
            if (*s->t.p != ',') {
                return toml_fail(s, s->t.p, CF_REASON_SYNTAX, "expected ',' or '}'");
            }
            ++s->t.p;
            if (!toml_space_lines(s)) {
                return CF_FALSE;
            }
            if ((s->t.p < s->t.end) && (*s->t.p == '}')) {
                ++s->t.p;
                break;
            }
        }
        first = CF_FALSE;
        if (!toml_keyval(s)) {
            return CF_FALSE;
        }
    }
    if (node != 0u) {
        s->nodes[node].kind = (cf_u8)TOML_SEALED;
        s->body             = body;
        s->many             = many;
    }
    --s->depth;
    return toml_emit_end(s, &s->t.p[-1], NULL)
               ? CF_TRUE
               : toml_fail(s, s->t.p, CF_REASON_STORAGE,
                           "the document could not be recorded");
}

/* Where in the document the text of a string is, which is from `p` to `end` with its
   quotes and measured `n` bytes; NULL when it is not there as it is. An escape, a line
   that goes on and a CR LF are each longer than what they stand for, so a string as
   long as its bytes has none of them (D-149). */
static const char* toml_lies(const char* p, const char* end, size_t n) {
    const size_t whole = (size_t)(end - p);
    size_t       open  = 1u;
    size_t       close = 1u;

    if ((whole >= 6u) && (p[1] == *p) && (p[2] == *p)) {
        close = 3u;
        open  = (p[3] == '\n') ? 4u : ((p[3] == '\r') ? 5u : 3u);
    }
    return (whole == (open + n + close)) ? &p[open] : NULL;
}

static cf_bool toml_emit_text(toml_scan* s, const char* name, size_t nlen,
                              const cf_value* v, const cf_loc* at, const char* start) {
    return toml_emit_scalar(s, name, nlen, v, CF_FALSE, at, start)
               ? CF_TRUE
               : cf_text_fail_at(s->err, CF_E_SOURCE, s->file, at->line, at->col,
                                 cfi_text_offset(&s->t, start), CF_REASON_KEY,
                                 "not a valid key");
}

static cf_bool toml_value(toml_scan* s, const char* name, size_t nlen, cf_u32 node) {
    cf_value    v;
    cf_loc      at;
    const char* start;
    cf_bool     textual = CF_FALSE;

    if (s->t.p >= s->t.end) {
        return toml_fail(s, s->t.p, CF_REASON_SYNTAX, "expected a value");
    }
    if (cfi_streamed(s->t.w) && !toml_hold(s)) {
        return CF_FALSE;
    }
    start = s->t.p;
    toml_loc(s, start, &at);
    switch (*s->t.p) {
    case '[':
        return toml_array(s, name, nlen, node);
    case '{':
        return toml_inline_table(s, name, nlen, node);
    case '"':
    case '\'': {
        char          local[256];
        char*         text = (s->tbuf != NULL) ? s->tbuf : local;
        char* const   into = text;
        const size_t  room = (s->tbuf != NULL) ? s->tcap : sizeof local;
        const char*   lies;
        cf_text_track tr = s->t.tr;
        size_t        n;

        n = cf_text_plain_ascii(&start[1], (size_t)(s->t.end - start) - 1u, *start);
        if ((n != 0u) && ((size_t)(s->t.end - start) > (n + 1u)) &&
            (start[n + 1u] == *start)) {
            s->t.p = &start[n + 2u]; /* no escape in it: most have none */
        } else {
            n = toml_string_in(s, s->plan ? NULL : into, room, (size_t)-1, CF_TRUE);
        }
        if (n == (size_t)-1) {
            return CF_FALSE;
        }
        /* Planning emits no text, so it must leave the receiver's output storage
           for the real pass. */
        if (s->plan == CF_TRUE) {
            return CF_TRUE;
        }
        lies = toml_lies(start, s->t.p, n);
        if ((lies != NULL) && ((s->numbers & CF_SINK_TEXT_LENT) != 0u)) {
            cf_value_text(&v, lies, n);
            return toml_emit_text(s, name, nlen, &v, &at, start);
        }
        if (n >= sizeof local) {
            if (!cfi_doc_sink_has_text(s->out)) {
                return cf_text_fail_at(s->err, CF_E_SOURCE, s->file, at.line, at.col,
                                       cfi_text_offset(&s->t, start), CF_REASON_STORAGE,
                                       "a long string needs sink text storage");
            }
            text = s->out->reserve_text(s->out->ctx, n + 1u);
            if (text == NULL) {
                s->starved = CF_TRUE;
                return cf_error_set(s->err, CF_E_MEMORY, NULL, s->file,
                                    "no room to decode a TOML string");
            }
        }
        if (lies != NULL) {
            (void)memcpy(text, lies, n);
            text[n] = '\0';
        } else if ((n < room) && (text != into)) {
            (void)memcpy(text, into, n + 1u);
        } else if (n < room) {
            /* it is there already */
        } else {
            /* The second pass reads the same lines again. The next long string has a
               block, where there is one to lend. */
            s->t.p  = start;
            s->t.tr = tr;
            if (toml_string(s, text, n + 1u, CF_TRUE) == (size_t)-1) {
                return CF_FALSE;
            }
            if (n < ESCAPES_BLOCK) {
                (void)cf_sink_grow(s->out, &s->tbuf, &s->tcap, 0u, n + 1u);
            }
        }
        cf_value_text(&v, text, n);
        return toml_emit_text(s, name, nlen, &v, &at, start);
    }
    case 't':
        if (((s->t.end - s->t.p) < 4) || (memcmp(s->t.p, "true", 4) != 0)) {
            return toml_fail(s, start, CF_REASON_SYNTAX, "expected a value");
        }
        s->t.p += 4;
        cf_value_bool(&v, CF_TRUE);
        break;
    case 'f':
        if (((s->t.end - s->t.p) < 5) || (memcmp(s->t.p, "false", 5) != 0)) {
            return toml_fail(s, start, CF_REASON_SYNTAX, "expected a value");
        }
        s->t.p += 5;
        cf_value_bool(&v, CF_FALSE);
        break;
    default:
        cf_value_null(&v); /* an analyzer cannot see that a refusal ends here */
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

/* Whether nothing but blanks is before `at` on its line, which begins behind a line's
   end, the document's start or its mark (a byte past ASCII, which no value ends with
   but in a comment or a text). */
static cf_bool toml_line_first(const char* p, size_t at) {
    size_t i = at;

    while ((i != 0u) && ((p[i - 1u] == ' ') || (p[i - 1u] == '\t'))) {
        --i;
    }
    return ((i == 0u) || (p[i - 1u] == '\n') || ((unsigned char)p[i - 1u] >= 0x80u))
               ? CF_TRUE
               : CF_FALSE;
}

/* Whether the document may have an array of tables: a [[ that is first on its line. One
   behind a key is an array in an array. */
cf_bool cfi_toml_has_tables(const char* p, size_t n) {
    const char* const end   = p + n;
    const char*       q     = p;
    cf_bool           found = CF_FALSE;

    /* From one '[' to the next: a document has few of them. */
    while ((found == CF_FALSE) && ((end - q) > 1)) {
        q = (const char*)memchr(q, '[', (size_t)(end - q) - 1u);
        if (q == NULL) {
            q = end;
        } else {
            ++q;
            found = (*q == '[') ? toml_line_first(p, (size_t)(q - p) - 1u) : CF_FALSE;
        }
    }
    return found;
}

/* Room for one more section and two more items. */
static cf_bool toml_plan_room(toml_scan* s) {
    if ((s->nsections + 1u) > s->csections) {
        size_t        c = (s->csections == 0u) ? 16u : (s->csections * 2u);
        toml_section* x;
        if (c > ((cf_u32)-1 / 2u)) {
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
        if (c > ((cf_u32)-1 / 2u)) {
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
    if ((key->n + c) > TOML_MAX_DEPTH) {
        return toml_fail(s, s->t.p, CF_REASON_DEPTH, "tables are nested too deeply");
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
    if ((s->sections == NULL) || (s->items == NULL)) {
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
    (void)memset(&s->nodes[0], 0, sizeof s->nodes[0]);
    s->nodes[0].kind = (cf_u8)TOML_HEADER;
    s->nnodes        = 1;
    s->stale         = CF_TRUE;
    s->many          = 0;
    s->npool         = 0;
    s->body          = 0;
    (void)memset(s->path, 0, sizeof s->path);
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

/* Retain the full segment lengths and bytes for closed arrays. An
   element's mark discards its own arrays when the next element starts.
   If the history no longer fits, refuse rather than reusing an index. */
static cf_bool toml_remember_closed(toml_scan* s, int keep) {
    int            parent = s->nopen - 2;
    size_t         bytes  = s->nused;
    toml_len       record_size;
    unsigned char* record;
    int            i;

    while ((parent >= 0) && (s->open[parent].kind != TOML_ELEMENT)) {
        --parent;
    }
    if (parent >= keep) {
        return CF_TRUE; /* the containing element is also closing */
    }
    for (i = 0; i < s->nopen; ++i) {
        if (s->open[i].kind != TOML_ELEMENT) {
            bytes += sizeof(toml_len) - 1u;
        }
    }
    if ((bytes > (size_t)(toml_len)-1) ||
        ((bytes + sizeof record_size) > (sizeof s->closed_buf - s->closed_used))) {
        return toml_no_room(s);
    }
    record      = s->closed_buf + s->closed_used;
    record_size = (toml_len)bytes;
    (void)memcpy(record, &record_size, sizeof record_size);
    record += sizeof record_size;
    for (i = 0; i < s->nopen; ++i) {
        const toml_open* part = &s->open[i];

        if (part->kind != TOML_ELEMENT) {
            (void)memcpy(record, &part->n, sizeof part->n);
            record += sizeof part->n;
            (void)memcpy(record, s->names + part->at, part->n);
            record += part->n;
        }
    }
    s->closed_used += sizeof record_size + bytes;
    return CF_TRUE;
}

/* A header into a closed array cannot be represented by the event stream. */
static cf_bool toml_closed_prefix(const toml_scan* s, const toml_dkey* k) {
    size_t pos = 0;

    while (pos < s->closed_used) {
        const unsigned char* record = s->closed_buf + pos;
        toml_len             record_size;
        size_t               matched = 0;
        int                  i;

        (void)memcpy(&record_size, record, sizeof record_size);
        record += sizeof record_size;
        for (i = 0; (i < k->n) && (matched < record_size); ++i) {
            toml_len len;

            (void)memcpy(&len, record + matched, sizeof len);
            if ((len != k->len[i]) ||
                (memcmp(record + matched + sizeof len, TOML_SEG(k, i), len) != 0)) {
                break;
            }
            matched += sizeof len + len;
        }
        if (matched == record_size) {
            return CF_TRUE;
        }
        pos += sizeof record_size + record_size;
    }
    return CF_FALSE;
}

static cf_bool toml_close_to(toml_scan* s, int keep, cf_bool remember) {
    cf_bool ok = CF_TRUE;

    while ((ok == CF_TRUE) && (s->nopen > keep)) {
        const toml_open* o        = &s->open[s->nopen - 1];
        const char*      count_at = NULL;

        if (o->kind == TOML_ELEMENT) {
            s->closed_used = o->n;
        } else if (o->kind == TOML_ARRAY) {
            if ((remember == CF_TRUE) && (s->track != CF_TRUE)) {
                ok = toml_remember_closed(s, keep);
            }
            if (s->last_append != NULL) {
                count_at = s->last_append[s->nopen - 1];
            }
        } else {
            /* a table leaves nothing to remember */
        }
        if (ok == CF_TRUE) {
            if (toml_emit_end(s, s->section_close, count_at) == CF_TRUE) {
                s->nused = o->at;
                --s->nopen;
            } else {
                ok = toml_fail(s, s->t.p, CF_REASON_STORAGE,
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
        return toml_fail(s, s->t.p, CF_REASON_DEPTH, "tables are nested too deeply");
    }
    o     = &s->open[s->nopen];
    o->at = (toml_len)s->nused;
    o->n  = 0;

    if (kind == TOML_ELEMENT) {
        o->n = (toml_len)s->closed_used;
        ok   = toml_emit_begin(s, NULL, 0u, CF_FALSE, at);
    } else {
        if ((s->nused + n + 1u) > s->ncap) {
            if (s->klimit <= ((size_t)CF_KEY_MAX - 1u)) {
                return toml_fail(s, s->t.p, CF_REASON_TOO_LONG, "the key is too long");
            }
            if ((s->nused + n) > s->klimit) {
                return toml_fail(s, s->t.p, CF_REASON_BUDGET,
                                 "a key is longer than the sizing cap");
            }
            if (!cf_sink_grow(s->out, &s->names, &s->ncap, s->nused,
                              s->nused + n + 1u)) {
                return toml_no_room(s);
            }
        }
        ok = toml_emit_begin(s, name, n, (kind == TOML_ARRAY) ? CF_TRUE : CF_FALSE, at);
        (void)memcpy(&s->names[s->nused], name, n);
        s->names[s->nused + n] = '\0';
        o->n                   = (toml_len)n;
        s->nused += n + 1u;
    }
    if (!ok) {
        return toml_fail(s, s->t.p, CF_REASON_KEY, "not a valid key");
    }
    o->kind = kind;
    ++s->nopen;
    return CF_TRUE;
}

static cf_bool toml_header(toml_scan* s) {
    toml_dkey     k;
    cf_bool       is_array = CF_FALSE;
    cf_bool       existed  = CF_FALSE;
    const char*   at;
    cf_text_track tr;
    int           through = -1;
    int           n;
    int           i;
    int           o;
    int           keep;

    if (cfi_streamed(s->t.w) &&
        !cfi_text_hold(&s->t, s->out, toml_key_ends, 0u, s->err)) {
        return CF_FALSE;
    }
    at = s->t.p;
    tr = s->t.tr;

    ++s->t.p; /* '[' */
    if ((s->t.p < s->t.end) && (*s->t.p == '[')) {
        is_array = CF_TRUE;
        ++s->t.p;
    }
    if (!toml_key(s, &k, 0)) {
        return CF_FALSE;
    }
    n = k.n;
    if ((s->t.p >= s->t.end) || (*s->t.p != ']') ||
        (is_array && (((s->t.end - s->t.p) < 2) || (s->t.p[1] != ']')))) {
        return toml_fail(s, s->t.p, CF_REASON_SYNTAX,
                         is_array ? "expected ']]'" : "expected ']'");
    }
    s->t.p += is_array ? 2 : 1;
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
        if ((i >= n) || ((size_t)k.len[i] != (size_t)s->open[o].n) ||
            (memcmp(TOML_SEG(&k, i), s->names + s->open[o].at, k.len[i]) != 0)) {
            break;
        }
        /* The same array of tables again: a new element in it. */
        if (is_array && (i == (n - 1)) && (s->open[o].kind == TOML_ARRAY)) {
            if (s->last_append != NULL) {
                s->last_append[o] = at;
            }
            if (!toml_close_to(s, o + 1, CF_TRUE) ||
                !toml_push(s, NULL, 0u, TOML_ELEMENT, at)) {
                return CF_FALSE;
            }
            return toml_end_of_line(s);
        }
        ++i;
        keep = o + 1;
    }
    if (!toml_close_to(s, keep, CF_TRUE)) {
        return CF_FALSE;
    }
    /* The plan groups arrays and their children before emitting them.
       Without a plan, an array already closed cannot be reopened: known by
       the definitions where they are kept, else by the paths closed. */
    if ((s->track == CF_TRUE) ? ((is_array && existed) || (through >= i))
                              : toml_closed_prefix(s, &k)) {
        return s->starved
                   ? toml_no_room(s)
                   : toml_fail(s, at, CF_REASON_STRUCTURE,
                               "an array of tables reopened after another table; "
                               "keep its [[blocks]] together");
    }
    for (; i < n; ++i) {
        toml_kind kind = (is_array && (i == (n - 1))) ? TOML_ARRAY : TOML_TABLE;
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

/* Past a line feed that stands right behind a value, where the next line begins with
   its text, as most do; CF_FALSE, and the cursor where it was, for anything else. */
CF_INLINE cf_bool toml_next_line(toml_scan* s) {
    const char* const p = s->t.p;

    if (((s->t.soft - p) < 2) || (p[0] != '\n') ||
        ((unsigned char)(p[1] - '$') > (unsigned char)('~' - '$'))) {
        return CF_FALSE;
    }
    s->t.p             = &p[1];
    s->t.tr.line_start = &p[1];
    ++s->t.tr.line;
    return CF_TRUE;
}

/* After a line that toml_pairs does not take come others like it, most often: so many
   are read by toml_keyval before it is asked again. A header begins anew. */
#define TOML_WAIT 7u

/* Whether toml_pairs may read: the text is all there, the definitions are kept, and the
   sink takes a name where it lies and asks for no positions. */
static cf_bool toml_pairs_may(const toml_scan* s) {
    return (!cfi_streamed(s->t.w) && (s->track != CF_FALSE) && (s->plan == CF_FALSE) &&
            ((s->numbers & CF_SINK_TEXT_LENT) != 0u) && (s->position == NULL))
               ? CF_TRUE
               : CF_FALSE;
}

/* The value at the cursor that ends its line or has what may follow it: a number that
   toml_short_number takes, a string with no escape, true or false. CF_FALSE, and the
   cursor where it was, for any other. */
CF_IN_PLACE cf_bool toml_short_value(toml_scan* s, cf_value* v) {
    const char* const p    = s->t.p;
    const size_t      left = (size_t)(s->t.end - p);
    size_t            n    = 0u;

    if ((*p == '"') || (*p == '\'')) {
        n = cf_text_plain_ascii(&p[1], left - 1u, *p);
        if ((n == 0u) || (left <= (n + 1u)) || (p[n + 1u] != *p)) {
            return CF_FALSE;
        }
        v->type  = CF_TYPE_TEXT;
        v->u.t.p = &p[1];
        v->u.t.n = n;
        s->t.p   = &p[n + 2u];
        return CF_TRUE;
    }
    if (cf_is_digit((unsigned char)*p) || (*p == '-')) {
        return toml_short_number(s, v, &n);
    }
    if ((left > 4u) && (memcmp(p, "true\n", 5u) == 0)) {
        cf_value_bool(v, CF_TRUE);
        s->t.p = &p[4];
        return CF_TRUE;
    }
    if ((left > 5u) && (memcmp(p, "false\n", 6u) == 0)) {
        cf_value_bool(v, CF_FALSE);
        s->t.p = &p[5];
        return CF_TRUE;
    }
    return CF_FALSE;
}

/* The lines from the cursor on that are a bare key and a simple value, each as
   toml_keyval reads and gives it. The cursor is left at the first line of another kind,
   and *there says so, or behind a value with something else than the next line. */
static CF_NOINLINE cf_bool toml_pairs(toml_scan* s, cf_bool* there) {
    const cf_doc_sink* const out = s->out;
    const cf_bool            own =
        ((out->size >= (offsetof(cf_doc_sink, number) + sizeof out->number)) &&
         (out->number != NULL))
            ? CF_TRUE
            : CF_FALSE;
    cf_value v;
    cf_loc   at;

    s->long_number = CF_FALSE;
    cf_value_null(&v);
    do {
        const char* const name = s->t.p;
        const char*       p    = name;
        const char*       start;
        size_t            n;
        cf_bool           ok;

        *there = CF_TRUE;
        while ((p < s->t.end) && toml_bare((unsigned char)*p)) {
            ++p;
        }
        n = (size_t)(p - name);
        if ((n == 0u) || ((s->t.end - p) < 4) || (n >= s->klimit) ||
            ((s->nused + n) > ((size_t)CF_KEY_MAX - 2u))) {
            return CF_TRUE;
        }
        p += (*p == ' ') ? 1 : 0;
        if (*p != '=') {
            return CF_TRUE;
        }
        ++p;
        p += (*p == ' ') ? 1 : 0;
        start  = p;
        s->t.p = p;
        if (!toml_short_value(s, &v) || (toml_key_find(s, name, n) != 0u)) {
            s->t.p = name;
            return CF_TRUE;
        }
        if (toml_key_add(s, name, n, TOML_VALUE) == 0u) {
            return CF_FALSE;
        }
        toml_loc(s, start, &at);
        if ((own != CF_FALSE) &&
            ((v.type == CF_TYPE_INT) || (v.type == CF_TYPE_REAL))) {
            ok = out->number(out->ctx, name, n, &v, start, (size_t)(s->t.p - start),
                             &at);
        } else {
            ok = out->scalar(out->ctx, name, n, &v, CF_FALSE, &at);
        }
        if (!ok) {
            return toml_fail(s, start, CF_REASON_KEY, "not a valid key");
        }
        *there = toml_next_line(s);
    } while (*there != CF_FALSE);
    return CF_TRUE;
}

/* Read up to the next header, or to EOF when headers are included. */
static cf_bool toml_lines(toml_scan* s, cf_bool read_headers) {
    const cf_bool pairs = toml_pairs_may(s);
    unsigned      wait  = 0u; /* the lines before toml_pairs is asked again */
    cf_bool there = CF_FALSE; /* the cursor is on the first byte of a line's text */

    for (;;) {
        if ((there == CF_FALSE) && !toml_space_lines(s)) {
            return CF_FALSE;
        }
        there = CF_FALSE;
        if (s->t.p >= s->t.end) {
            return cfi_text_failed(&s->t) ? CF_FALSE : CF_TRUE;
        }
        if (*s->t.p == '[') {
            if (!read_headers) {
                return CF_TRUE;
            }
            if (!toml_header(s)) {
                return CF_FALSE;
            }
            wait = 0u;
        } else {
            const char* const was = s->t.p;

            if ((pairs != CF_FALSE) && (wait == 0u) && !toml_pairs(s, &there)) {
                return CF_FALSE;
            }
            if (s->t.p == was) {
                wait = (wait == 0u) ? TOML_WAIT : (wait - 1u);
                if (!toml_keyval(s)) {
                    return CF_FALSE;
                }
                there = toml_next_line(s);
            }
            if ((there == CF_FALSE) && !toml_end_of_line(s)) {
                return CF_FALSE;
            }
        }
    }
}

/* One reading of the document, from its first byte: in its own order, or
   the plan's (s->order). */
static cf_bool toml_read(toml_scan* s, const cf_text_track* tr) {
    s->t.p           = tr->line_start;
    s->t.tr          = *tr;
    s->depth         = 0;
    s->nopen         = 0;
    s->nused         = 0;
    s->closed_used   = 0;
    s->body          = 0;
    s->section_close = tr->line_start;
    if (!toml_emit_begin(s, NULL, 0u, CF_FALSE, tr->line_start)) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->file, "sink refused");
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
            s->t.p                = x->at;
            s->t.tr               = x->tr;
            if ((s->order[k] != 0u) && !toml_header(s)) {
                return CF_FALSE;
            }
            if (!toml_lines(s, CF_FALSE)) {
                return CF_FALSE;
            }
            /* This is the physical end of this section, not the next
               header in the reordered traversal. */
            s->section_close = (s->t.p > x->at) ? &s->t.p[-1] : x->at;
        }
    }
    if (!toml_close_to(s, 0, CF_FALSE)) {
        return CF_FALSE;
    }
    return toml_emit_end(s, s->t.end, NULL)
               ? CF_TRUE
               : toml_fail(s, s->t.end, CF_REASON_STORAGE,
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

/* The document, its text at s->t. */
static cf_bool toml_document(toml_scan* s, const cf_doc_sink* out, cf_error* err,
                             cfi_toml_position_fn position,
                             cfi_toml_observer*   position_ctx) {
    const cf_text_track tr = s->t.tr;
    cf_bool             ok;

    s->out          = out;
    s->err          = err;
    s->position     = position;
    s->position_ctx = position_ctx;
    s->last_append  = NULL;
    s->names        = s->names_buf;
    s->ncap         = sizeof s->names_buf;
    s->klimit       = cf_sink_key_limit(out);
    s->numbers      = cfi_sink_numbers(out);
    if (s->klimit > (size_t)65535u) {
        s->klimit = 65535u;
    }
    s->tbuf      = NULL;
    s->tcap      = 0u;
    s->plan      = CF_FALSE;
    s->starved   = CF_FALSE;
    s->order     = NULL;
    s->nsections = 0;
    s->body      = 0;
    ok           = toml_track_init(s);
    if ((ok == CF_TRUE) && (s->track == CF_TRUE) && (!cfi_streamed(s->t.w)) &&
        cfi_toml_has_tables(s->t.p, (size_t)(s->t.end - s->t.p))) {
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

static cf_bool toml_decode_scan(toml_scan* s, const cf_blob* in, const cf_doc_sink* out,
                                cf_error* err, cfi_toml_position_fn position,
                                cfi_toml_observer* position_ctx) {
    cfi_text_open(&s->t, in);
    s->file = (in->name != NULL) ? in->name : "<toml>";
    return toml_document(s, out, err, position, position_ctx);
}

#if CF_WITH_STREAM
/* The same document from a feed. */
static cf_bool toml_decode_stream(const cf_codec* self, cf_feed* in,
                                  const cf_doc_sink* out, cf_error* err) {
    cfi_window w;
    toml_scan  s;

    (void)self;
    if (!cfi_window_sink(&w, in, out, err)) {
        return CF_FALSE;
    }
    cfi_window_utf8(&w);
    if (!cfi_text_stream(&s.t, &w)) {
        return CF_FALSE;
    }
    s.file = (in->name != NULL) ? in->name : "<feed>";
    return toml_document(&s, out, err, NULL, NULL);
}
#define TOML_STREAM toml_decode_stream
#else
#define TOML_STREAM NULL
#endif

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

const cf_codec cf_codec_toml = {sizeof(cf_codec),
                                "toml",
                                ".toml",
                                CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_TYPED |
                                    CF_CODEC_ARRAYS | CF_CODEC_COMPACT,
                                toml_decode,
                                cfi_toml_encoder,
                                sizeof(toml_enc),
                                NULL,
                                NULL,
                                TOML_STREAM};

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
                                TOML_STREAM};

#endif /* CF_WITH_EMIT */

#endif /* CF_WITH_TOML */
