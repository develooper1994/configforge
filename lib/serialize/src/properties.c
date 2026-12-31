/*
 * properties.c - Java .properties, read. C89.
 *
 * The format java.util.Properties reads, which Spring Boot's
 * application.properties and most JVM configuration are written in:
 *
 *     # a comment, and so is a line starting with !
 *     server.port = 8080          key, '=' or ':' or whitespace, value
 *     greeting: hello world       the value runs to the end of the line
 *     path=C:\\data\\app          \\ \t \n \r \f and the u escape are escapes
 *     long = first \             a line ending in an odd number of
 *            second              backslashes continues on the next
 *
 * Keys are the library's keys, dots and all, and a key it cannot hold
 * is refused by name: Spring's relaxed spellings (camelCase, hyphens)
 * are Spring's to relax, and guessing which one was meant is exactly
 * what this library does not do. Values are text, typed by the contract
 * as INI's are (D-24). The file is read as UTF-8, the encoding every
 * other format here uses and the one Java has defaulted to for
 * resource bundles since 9; the u escape - a backslash, u and four hex
 * digits - writes anything else. (Not spelt out here: pcc's lexer reads
 * that sequence as a universal character name even in a comment.)
 * The format has no quoting, so a value written is read back as text,
 * whatever it was (properties_emit.c).
 *
 * Read as a stream (M-7), one logical line is had whole before it is read
 * (prop_line_ends): in the window over the feed, or gathered when it is
 * longer. A comment goes by in pieces.
 *
 * Written here rather than taken from a library: there is no C reader
 * for it, and the grammar is a page.
 */

#include "codecs_internal.h"
#include "doc_sink_internal.h"
#include "properties_internal.h"
#include "window_internal.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include <string.h>

#if CF_WITH_PROPERTIES

typedef struct prop_scan {
    cfi_text    t;
    const char* file;
    cf_error*   err;
    const char* eol; /* the end of the physical line an element is read from */
} prop_scan;

static cf_bool prop_fail(prop_scan* s, int reason, const char* what) {
    return cf_text_fail_at(s->err, CF_E_SOURCE, s->file, s->t.tr.line, 0,
                           cfi_text_offset(&s->t, s->t.p), reason, "%s", what);
}

/* The end of the physical line at s->t.p, without moving. */
static const char* prop_eol(const prop_scan* s) {
    const char* const p  = s->t.p;
    const char*       to = s->t.end;

    if (p < to) {
        const char* q = (const char*)memchr(p, '\n', (size_t)(to - p));
        to            = (q != NULL) ? q : to;
        q             = (const char*)memchr(p, '\r', (size_t)(to - p));
        to            = (q != NULL) ? q : to;
    }
    return to;
}

/* Past a line break, counting it. */
static void prop_next_line(prop_scan* s) {
    s->t.p += cf_text_break(CF_NL_ANY, s->t.p, s->t.end);
    cf_text_track_line(&s->t.tr, s->t.p);
}

/* The escapes of a .properties file, as data (D-102): the letters for a
   tab, a line feed, a carriage return and a form feed, and the four-digit
   escape with UTF-16 pairs, as Java writes anything above U+FFFF. Any other
   letter after a backslash stands for itself. */
static const cf_text_esc_simple prop_simple[] = {
    {'t', 9}, {'n', 10}, {'r', 13}, {'f', 12}, {0, 0}};
static const cf_text_esc_family prop_family = {
    prop_simple, "", "u", "", CF_ESC_PAIRS, CF_ESC_AT_LETTER, CF_NL_NONE};

/* Read one logical line's element - the key, or the value - unescaping
   it into out. A key stops at an unescaped '=', ':' or whitespace; a
   value runs to the end of the logical line. Continuations are followed:
   the backslash and the line break go, and the next line's leading
   whitespace with them. */
static cf_bool prop_element(prop_scan* s, cf_bool is_key, char* out, size_t cap,
                            size_t* len) {
    size_t n = 0;

    for (;;) {
        const char* const eol = s->eol;

        while (s->t.p < eol) {
            char        c = *s->t.p;
            cf_text_esc r;
            if (is_key && ((c == '=') || (c == ':') || (c == ' ') || (c == '\t') ||
                           (c == '\f'))) {
                *len = n;
                return CF_TRUE;
            }
            if (c == '\\') {
                if ((s->t.p + 1) == eol) {
                    break; /* a continuation, handled below */
                }
                ++s->t.p;
                cf_text_esc_decode(&prop_family, s->t.p, eol, &r);
                if (r.kind == CF_ESC_E_DIGITS) {
                    return prop_fail(s, CF_REASON_ESCAPE,
                                     "\\"
                                     "u needs four hexadecimal digits");
                }
                if ((r.kind == CF_ESC_E_HIGH) || (r.kind == CF_ESC_E_LOW)) {
                    return prop_fail(s, CF_REASON_ESCAPE,
                                     "a \\"
                                     "u escape is half a surrogate pair");
                }
                if (r.kind == CF_ESC_CP) {
                    char   enc[4];
                    size_t ek = cf_text_utf8_encode(r.cp, enc);

                    if ((n + ek) > cap) {
                        return prop_fail(s, CF_REASON_TOO_LONG,
                                         is_key ? "the key is too long"
                                                : "the value is too long");
                    }
                    (void)memcpy(out + n, enc, ek);
                    n += ek;
                    s->t.p += r.used;
                    continue;
                }
                /* No escape of this format: the letter stands for itself. */
                c = *s->t.p;
            }
            if (n >= cap) {
                return prop_fail(s, CF_REASON_TOO_LONG,
                                 is_key ? "the key is too long"
                                        : "the value is too long");
            }
            out[n++] = c;
            ++s->t.p;
        }
        /* Escaped backslashes went in pairs above, so a backslash left
           alone at the end of the line is the one that continues it;
           stopping anywhere else ended the element. */
        if (!(((s->t.p + 1) == eol) && (*s->t.p == '\\'))) {
            break;
        }
        /* A continuation: past the backslash and the break, and past the
           next line's leading whitespace. */
        s->t.p = eol;
        prop_next_line(s);
        s->t.p = cf_text_blanks(CF_BLANK_PROP, s->t.p, s->t.end);
        if (s->t.p >= s->t.end) {
            break;
        }
        s->eol = prop_eol(s);
    }
    *len = n;
    return CF_TRUE;
}

/* A logical line ends before the break that no odd run of backslashes escapes:
   the first bit of the state is an escaping backslash, the second a CR whose LF
   may follow. */
static cf_bool prop_line_ends(const char* p, size_t n, size_t* i, unsigned* state) {
    size_t k = *i;

    for (; k < n; ++k) {
        const char c = p[k];

        if (*state == 2u) {
            *state = 0u;
            if (c == '\n') {
                continue;
            }
        }
        if (*state == 1u) {
            *state = (c == '\r') ? 2u : 0u;
        } else if (c == '\\') {
            *state = 1u;
        } else if ((c == '\n') || (c == '\r')) {
            break;
        } else {
            /* every other case needs nothing */
        }
    }
    *i = k;
    return (k < n) ? CF_TRUE : CF_FALSE;
}

/* The value at the cursor: where it lies in the document when its line has no
   backslash, else unescaped into `own`, or into what the sink lends when the lines it
   is on are longer. */
static cf_bool prop_value(prop_scan* s, const cf_doc_sink* out, char* own, size_t cap,
                          cf_value* v) {
    const char* const p    = s->t.p;
    size_t            n    = 0u;
    char*             to   = own;
    size_t            room = cap;

    if (p < s->t.end) {
        s->eol = prop_eol(s);
        n      = (size_t)(s->eol - p);
        if ((n == 0u) || (memchr(p, '\\', n) == NULL)) {
            s->t.p = s->eol;
            cf_value_text(v, p, n);
            return CF_TRUE;
        }
        if (cfi_doc_sink_has_text(out) != CF_FALSE) {
            unsigned state = 0u;

            /* No escape is shorter than what it stands for. */
            n = 0u;
            (void)prop_line_ends(p, (size_t)(s->t.end - p), &n, &state);
            if (n > cap) {
                to   = out->reserve_text(out->ctx, n + 1u);
                room = n;
                if (to == NULL) {
                    return prop_fail(s, CF_REASON_STORAGE, "no room for the value");
                }
            }
        }
        n = 0u;
        if (!prop_element(s, CF_FALSE, to, room, &n)) {
            return CF_FALSE;
        }
    }
    cf_value_text(v, to, n);
    return CF_TRUE;
}

/* The document, its text at s->t. */
static cf_bool prop_document(prop_scan* s, const cf_doc_sink* out, cf_error* err) {
    char key[CF_KEY_MAX];
    /* For a value with an escape or of more lines than one, as long as two paths, so
       that the frame grows and shrinks with the build's limits (D-37), as the minimal
       preset's 1 KB budget needs. The sink lends room for a longer one; one that lends
       none has it refused as too long, by name. */
    char val[CF_PATH_MAX * 2];

    if (!out->begin_table(out->ctx, NULL, 0)) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, s->file, "sink refused");
        cf_error_place(err, CF_REASON_STORAGE, 0, 0);
        return CF_FALSE;
    }
    for (;;) {
        size_t       klen = 0;
        unsigned int line;
        unsigned int col;
        cf_value     v;
        cf_loc       at;
        size_t       kstart;

        /* Blanks go by in pieces, and what follows has the two bytes that a
           line break may be. */
        if ((s->t.p < s->t.end) && (*s->t.p == '\n')) {
            ++s->t.p;
            cf_text_track_line(&s->t.tr, s->t.p);
        }
        /* Where two bytes in a row are white space, more are likely. */
        if (((s->t.end - s->t.p) >= 2) &&
            ((unsigned char)s->t.p[0] <= (unsigned char)' ') &&
            ((unsigned char)s->t.p[1] <= (unsigned char)' ')) {
            s->t.p = cfi_text_blank_run(&s->t.tr, s->t.p, s->t.end);
        }
        s->t.p = cf_text_blanks(CF_BLANK_PROP, s->t.p, s->t.end);
        if (cfi_text_short(&s->t) != CF_FALSE) {
            cfi_text_more(&s->t, (size_t)CFI_TEXT_AHEAD);
            continue;
        }
        if (s->t.p >= s->t.end) {
            break;
        }
        if ((*s->t.p == '\n') || (*s->t.p == '\r')) {
            prop_next_line(s);
            continue;
        }
        if ((*s->t.p == '#') || (*s->t.p == '!')) {
            s->t.p = prop_eol(s);
            while ((s->t.p >= s->t.end) && cfi_text_short(&s->t)) {
                cfi_text_more(&s->t, (size_t)CFI_TEXT_AHEAD);
                s->t.p = prop_eol(s);
            }
            continue;
        }
        if (cfi_streamed(s->t.w) &&
            !cfi_text_hold(&s->t, out, prop_line_ends, 0u, err)) {
            return CF_FALSE;
        }
        line   = s->t.tr.line;
        col    = cfi_text_col(&s->t, s->t.p);
        kstart = cfi_text_offset(&s->t, s->t.p);
        s->eol = prop_eol(s);
        if (!prop_element(s, CF_TRUE, key, sizeof key, &klen)) {
            return CF_FALSE;
        }
        /* Whitespace, then at most one '=' or ':', then whitespace. */
        s->t.p = cf_text_blanks(CF_BLANK_PROP, s->t.p, s->t.end);
        if ((s->t.p < s->t.end) && ((*s->t.p == '=') || (*s->t.p == ':'))) {
            ++s->t.p;
            s->t.p = cf_text_blanks(CF_BLANK_PROP, s->t.p, s->t.end);
        }
        if (!prop_value(s, out, val, sizeof val, &v)) {
            return CF_FALSE;
        }
        if (klen == 0u) {
            return cf_text_fail_at(err, CF_E_SOURCE, s->file, line, 0, kstart,
                                   CF_REASON_KEY, "empty key");
        }
        at.file = s->file;
        at.line = line;
        at.col  = col;
        if (!out->scalar(out->ctx, key, klen, &v, CF_TRUE, &at)) {
            return cf_text_fail_at(err, CF_E_KEY, s->file, line, 0, kstart,
                                   CF_REASON_KEY,
                                   "a name that is not a valid key; a value of more "
                                   "than one line needs a '\\' at the end of each");
        }
    }
    if (cfi_text_failed(&s->t) != CF_FALSE) {
        return CF_FALSE;
    }
    (void)out->end(out->ctx);
    return CF_TRUE;
}

static cf_bool prop_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    prop_scan s;

    cfi_text_open(&s.t, in); /* a byte order mark is not part of the first key */
    s.file = (in->name != NULL) ? in->name : "<properties>";
    s.err  = err;
    return prop_document(&s, out, err);
}

#if CF_WITH_STREAM
/* The same document from a feed. */
static cf_bool prop_decode_stream(const cf_codec* self, cf_feed* in,
                                  const cf_doc_sink* out, cf_error* err) {
    cfi_window w;
    prop_scan  s;

    (void)self;
    if (!cfi_window_sink(&w, in, out, err)) {
        return CF_FALSE;
    }
    cfi_window_utf8(&w);
    if (!cfi_text_stream(&s.t, &w)) {
        return CF_FALSE;
    }
    s.file = (in->name != NULL) ? in->name : "<feed>";
    s.err  = err;
    return prop_document(&s, out, err);
}
#define PROP_STREAM prop_decode_stream
#else
#define PROP_STREAM NULL
#endif

#if CF_WITH_EMIT

const cf_codec cf_codec_properties = {sizeof(cf_codec),
                                      "properties",
                                      ".properties",
                                      CF_CODEC_READ | CF_CODEC_WRITE,
                                      prop_decode,
                                      cfi_properties_encoder,
                                      sizeof(prop_enc),
                                      NULL,
                                      NULL,
                                      PROP_STREAM};

#else /* !CF_WITH_EMIT: read only */

const cf_codec cf_codec_properties = {sizeof(cf_codec),
                                      "properties",
                                      ".properties",
                                      CF_CODEC_READ,
                                      prop_decode,
                                      NULL,
                                      0,
                                      NULL,
                                      NULL,
                                      PROP_STREAM};

#endif /* CF_WITH_EMIT */

#endif /* CF_WITH_PROPERTIES */
