/*
 * csv.c - CSV and TSV, read (D-312). C89.
 *
 * RFC 4180, held strictly, and the same with a tab in place of the comma:
 *
 *     name,port,note            the first record is the names
 *     web,8080,"a, ""b"""       quotes hold the separator, line ends and ""
 *     db,,""                    nothing is a key that is absent, "" the empty text
 *
 * The document is a table with one key, "rows": a list of tables, one a record. Every
 * value is a text, as INI's are (D-24). What a reader has to guess is refused with its
 * place: a record of another length, a quote in the middle of a field, text behind a
 * closing one, a name that is empty or there twice.
 *
 * The places of the separators, quotes and line ends are looked for a run of lines at a
 * time (cfi_text_marks), and the reader goes from one to the next. As a stream one
 * record is had whole before it is read (csv_record_ends).
 */

#include "codecs_internal.h"
#include "csv_internal.h"
#include "doc_sink_internal.h"
#include "window_internal.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include <string.h>

#if CF_WITH_CSV

/* The places in hand: a block of them, small enough for the stack of a small device. */
#define CSV_MARKS 128u

typedef struct csv_name {
    const char* p;
    size_t      n;
} csv_name;

typedef struct csv_scan {
    cfi_text           t;
    const char*        file;
    const cf_doc_sink* out;
    cf_error*          err;
    const char*        from; /* where the block of places begins, */
    const char*        seen; /* and the byte after the last it looked at */
    const char*        till; /* t.end when it was made, */
    size_t             off;  /* and where that is in the document */
    size_t             nmarks;
    size_t             mark; /* the next of them */
    csv_name*          names;
    size_t             cols; /* 0 while the first record is read */
    cfi_gather         text; /* a quoted field without its doubled quotes */
    char               sep;
    cf_u16             at[CSV_MARKS];
} csv_scan;

typedef struct csv_field {
    const char* p;
    size_t      n;
    cf_bool     quoted;
    cf_bool     last; /* of its record */
} csv_field;

static cf_bool csv_fail(const csv_scan* s, const char* at, int reason,
                        const char* what) {
    return cf_text_fail_at(s->err, CF_E_SOURCE, s->file, s->t.tr.line,
                           cfi_text_col(&s->t, at), cfi_text_offset(&s->t, at), reason,
                           "%s", what);
}

/* ------------------------------------------------------------------ *
 * The places
 * ------------------------------------------------------------------ */

/* No place is in hand: the text was moved, or is read again from s->t.p. */
static void csv_forget(csv_scan* s) {
    s->from   = s->t.p;
    s->seen   = s->t.p;
    s->till   = s->t.end;
    s->off    = cfi_text_offset(&s->t, s->t.end);
    s->nmarks = 0u;
    s->mark   = 0u;
}

/* The next block of them. */
static CF_NOINLINE const char* csv_more(csv_scan* s) {
    while ((s->mark >= s->nmarks) && (s->seen < s->t.end)) {
        size_t got = 0u;

        s->from   = s->seen;
        s->mark   = 0u;
        s->nmarks = cfi_text_marks(s->from, (size_t)(s->t.end - s->from), s->sep, s->at,
                                   (size_t)CSV_MARKS, &got);
        s->seen   = s->from + got;
    }
    return (s->mark < s->nmarks) ? (s->from + s->at[s->mark]) : s->t.end;
}

/* The next mark, or the text's end. ++s->mark goes past it. */
CF_INLINE const char* csv_mark(csv_scan* s) {
    return (s->mark < s->nmarks) ? (s->from + s->at[s->mark]) : csv_more(s);
}

/* Past the next mark, which may be the first of a block not made yet. */
CF_INLINE void csv_past(csv_scan* s) {
    (void)csv_mark(s);
    ++s->mark;
}

/* ------------------------------------------------------------------ *
 * A field
 * ------------------------------------------------------------------ */

/* What stands behind a field, at q: the separator, a line's end or the text's. */
static cf_bool csv_behind(csv_scan* s, const char* q, csv_field* f) {
    f->last = CF_TRUE;
    if (q >= s->t.end) {
        s->t.p = q;
        return CF_TRUE;
    }
    if (*q == s->sep) {
        f->last = CF_FALSE;
        csv_past(s);
        s->t.p = q + 1;
        return CF_TRUE;
    }
    if (*q == '\r') {
        if (((s->t.end - q) < 2) || (q[1] != '\n')) {
            return csv_fail(s, q, CF_REASON_SYNTAX,
                            "a carriage return without a line feed; quote the field "
                            "that holds one");
        }
        csv_past(s);
        ++q;
    }
    if (*q != '\n') {
        return csv_fail(s, q, CF_REASON_SYNTAX,
                        "text after the closing quote of a field");
    }
    csv_past(s);
    s->t.p = q + 1;
    cf_text_track_line(&s->t.tr, s->t.p);
    return CF_TRUE;
}

/* The field whose quote is at s->t.p, which is the next mark. */
static CF_NOINLINE cf_bool csv_quoted(csv_scan* s, csv_field* f) {
    const char*  run   = s->t.p + 1;
    const char*  q     = s->t.p;
    size_t       n     = 0u;
    cf_bool      whole = CF_TRUE; /* it lies in the text as it is */
    unsigned int line  = s->t.tr.line;
    unsigned int col   = cfi_text_col(&s->t, q);
    size_t       off   = cfi_text_offset(&s->t, q);

    f->quoted = CF_TRUE;
    ++s->mark;
    for (;;) {
        q = csv_mark(s);
        if (q >= s->t.end) {
            return cf_text_fail_at(s->err, CF_E_SOURCE, s->file, line, col, off,
                                   CF_REASON_SYNTAX, "a quoted field is not closed");
        }
        if (*q == '\0') {
            return csv_fail(s, q, CF_REASON_SYNTAX, "a NUL byte");
        }
        ++s->mark;
        if (*q == '\n') {
            cf_text_track_line(&s->t.tr, q + 1);
        }
        if (*q == '"') {
            const size_t  got   = (size_t)(q - run);
            const cf_bool twice = (((s->t.end - q) >= 2) && (q[1] == '"'));
            const size_t  keep  = got + (twice ? 1u : 0u);

            if (!twice && whole) {
                f->p = run;
                f->n = got;
                break;
            }
            if (!cf_sink_grow(s->out, &s->text.p, &s->text.cap, n, n + keep + 1u)) {
                return cf_error_set(s->err, CF_E_MEMORY, NULL, s->file,
                                    "no room for a quoted field");
            }
            (void)memcpy(s->text.p + n, run, keep);
            n += keep;
            whole = CF_FALSE;
            if (!twice) {
                f->p = s->text.p;
                f->n = n;
                break;
            }
            csv_past(s); /* the second of the two is a mark as well */
            run = q + 2;
        }
    }
    return csv_behind(s, q + 1, f);
}

/* The field at s->t.p. */
CF_INLINE cf_bool csv_take(csv_scan* s, csv_field* f) {
    const char* q = csv_mark(s);

    if ((q == s->t.p) && (q < s->t.end) && (*q == '"')) {
        return csv_quoted(s, f);
    }
    f->quoted = CF_FALSE;
    f->p      = s->t.p;
    if ((q < s->t.end) && (*q == s->sep)) {
        f->n    = (size_t)(q - f->p);
        f->last = CF_FALSE;
        ++s->mark;
        s->t.p = q + 1;
        return CF_TRUE;
    }
    while ((q < s->t.end) && (*q != s->sep) && (*q != '\n') && (*q != '\r')) {
        if (*q == '"') {
            return csv_fail(s, q, CF_REASON_SYNTAX,
                            "a quote inside a field that does not begin with one");
        }
        if (*q == '\0') {
            return csv_fail(s, q, CF_REASON_SYNTAX, "a NUL byte");
        }
        ++s->mark; /* another control byte is text */
        q = csv_mark(s);
    }
    f->n = (size_t)(q - f->p);
    return csv_behind(s, q, f);
}

/* ------------------------------------------------------------------ *
 * The names
 * ------------------------------------------------------------------ */

/* The name of column `i`, copied behind the others at `to`: not empty, not too long,
   and not there already. `seen` has the columns by their names' hashes, one more than
   the column's place, 0 for none. */
static cf_bool csv_name_ok(csv_scan* s, const csv_field* f, const char* at,
                           cf_u32* seen, size_t room, size_t seed, size_t i) {
    const size_t limit = cf_sink_key_limit(s->out);
    size_t       h;

    if (f->n == 0u) {
        return csv_fail(s, at, CF_REASON_KEY, "a column without a name");
    }
    if (f->n > limit) {
        return csv_fail(s, at, CF_REASON_TOO_LONG, "the name of a column is too long");
    }
    h = cf_text_hash(seed, f->p, f->n) & (room - 1u);
    while (seen[h] != 0u) {
        const csv_name* const was = &s->names[seen[h] - 1u];

        if ((was->n == f->n) && (memcmp(was->p, f->p, f->n) == 0)) {
            return csv_fail(s, at, CF_REASON_DUPLICATE_KEY,
                            "two columns have the same name");
        }
        h = (h + 1u) & (room - 1u);
    }
    seen[h] = (cf_u32)(i + 1u);
    return CF_TRUE;
}

/* The first record, in hand: read once for how many names there are and how long they
   are together, and once for them. */
static cf_bool csv_header(csv_scan* s) {
    const cfi_text back  = s->t;
    size_t         count = 0u;
    size_t         bytes = 0u;
    size_t         room  = 4u;
    size_t         seed  = cf_text_seed(s);
    size_t         i;
    char*          to;
    cf_u32*        seen;
    csv_field      f = {NULL, 0u, CF_FALSE, CF_FALSE};

    do {
        if (!csv_take(s, &f)) {
            return CF_FALSE;
        }
        ++count;
        bytes += f.n;
    } while (!f.last);
    s->t = back;
    csv_forget(s);
    while ((room / 2u) < count) {
        room *= 2u;
    }
    s->names = (csv_name*)s->out->reserve_work(s->out->ctx, count * sizeof *s->names);
    seen     = (cf_u32*)s->out->reserve_work(s->out->ctx, room * sizeof *seen);
    to       = (char*)s->out->reserve_work(s->out->ctx, bytes + 1u);
    if ((s->names == NULL) || (seen == NULL) || (to == NULL)) {
        return cf_error_set(s->err, CF_E_MEMORY, NULL, s->file,
                            "no room for the names of the columns");
    }
    (void)memset(seen, 0, room * sizeof *seen);
    for (i = 0u; i < count; ++i) {
        const cfi_text at = s->t;
        cfi_text       after;

        if (!csv_take(s, &f)) {
            return CF_FALSE;
        }
        after = s->t;
        s->t  = at; /* a name that is refused is refused where it begins */
        if (!csv_name_ok(s, &f, at.p, seen, room, seed, i)) {
            return CF_FALSE;
        }
        s->t = after;
        (void)memcpy(to, f.p, f.n);
        s->names[i].p = to;
        s->names[i].n = f.n;
        to += f.n;
    }
    s->cols = count;
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * The records
 * ------------------------------------------------------------------ */

static cf_bool csv_refused(csv_scan* s, const cf_loc* at) {
    return cf_text_fail_at(s->err, CF_E_KEY, s->file, at->line, at->col, 0,
                           CF_REASON_KEY,
                           "the name of this column is not a valid key here");
}

static cf_bool csv_record(csv_scan* s) {
    const cf_doc_sink* const out = s->out;
    csv_field                f   = {NULL, 0u, CF_FALSE, CF_FALSE};
    size_t                   i   = 0u;
    cf_loc                   at;

    at.file = s->file;
    at.line = s->t.tr.line;
    at.col  = 1u;
    if (!out->begin_table(out->ctx, NULL, 0)) {
        return csv_refused(s, &at);
    }
    do {
        at.line = s->t.tr.line;
        at.col  = cfi_text_col(&s->t, s->t.p);
        if (!csv_take(s, &f)) {
            return CF_FALSE;
        }
        if (i >= s->cols) {
            return cf_text_fail_at(s->err, CF_E_SOURCE, s->file, at.line, at.col, 0,
                                   CF_REASON_STRUCTURE,
                                   "a record of more fields than there are columns "
                                   "(%lu)",
                                   (unsigned long)s->cols);
        }
        if ((f.n != 0u) || f.quoted) {
            cf_value v;

            cf_value_text(&v, f.p, f.n);
            if (!out->scalar(out->ctx, s->names[i].p, s->names[i].n, &v, CF_TRUE,
                             &at)) {
                return csv_refused(s, &at);
            }
        }
        ++i;
    } while (!f.last);
    if (i < s->cols) {
        return cf_text_fail_at(s->err, CF_E_SOURCE, s->file, at.line, at.col, 0,
                               CF_REASON_STRUCTURE,
                               "a record of %lu fields where there are %lu columns",
                               (unsigned long)i, (unsigned long)s->cols);
    }
    return out->end(out->ctx) ? CF_TRUE : csv_refused(s, &at);
}

/* A record ends behind the line feed that is not between quotes: the state is whether
   the quotes so far are odd. */
static cf_bool csv_record_ends(const char* p, size_t n, size_t* i, unsigned* state) {
    size_t k = *i;

    while (k < n) {
        if (p[k] == '"') {
            *state ^= 1u;
        } else if ((p[k] == '\n') && (*state == 0u)) {
            *i = k + 1u;
            return CF_TRUE;
        } else {
            /* every other case needs nothing */
        }
        ++k;
    }
    *i = k;
    return CF_FALSE;
}

/* Whether a record is at s->t.p, whole and in hand: lines of nothing are passed over,
   but where one column makes a record of them. */
static cf_bool csv_next(csv_scan* s, cf_bool* found) {
    *found = CF_FALSE;
    for (;;) {
        size_t n;

        if (cfi_streamed(s->t.w)) {
            if ((s->t.p >= s->t.end) || cfi_text_short(&s->t)) {
                cfi_text_more(&s->t, (size_t)CFI_TEXT_AHEAD);
            }
            if ((s->t.p < s->t.end) &&
                !cfi_text_hold(&s->t, s->out, csv_record_ends, 0u, s->err)) {
                return CF_FALSE;
            }
            if (cfi_text_failed(&s->t) != CF_FALSE) {
                return CF_FALSE;
            }
            if ((s->t.end != s->till) || (cfi_text_offset(&s->t, s->t.end) != s->off)) {
                csv_forget(s);
            }
        }
        if (s->t.p >= s->t.end) {
            return CF_TRUE;
        }
        n = cf_text_break(CF_NL_TOML, s->t.p, s->t.end);
        if ((n == 0u) || (s->cols == 1u)) {
            *found = CF_TRUE;
            return CF_TRUE;
        }
        csv_past(s);
        if (n == 2u) {
            csv_past(s); /* CR and LF are a mark each */
        }
        s->t.p += n;
        cf_text_track_line(&s->t.tr, s->t.p);
    }
}

static cf_bool csv_document(csv_scan* s) {
    const cf_doc_sink* const out  = s->out;
    cf_bool                  more = CF_FALSE;

    if (!cfi_doc_sink_has_work(out)) {
        return cf_error_set(s->err, CF_E_CAPABILITY, NULL, s->file,
                            "this sink has no room for the names of the columns; give "
                            "it reserve_work");
    }
    csv_forget(s);
    if (!csv_next(s, &more)) {
        return CF_FALSE;
    }
    if (!more) {
        return csv_fail(s, s->t.p, CF_REASON_STRUCTURE,
                        "no first record with the names of the columns");
    }
    if (!csv_header(s)) {
        return CF_FALSE;
    }
    if (!out->begin_table(out->ctx, NULL, 0) ||
        !out->begin_array(out->ctx, CSV_ROWS, sizeof CSV_ROWS - 1u)) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->file, "sink refused");
        cf_error_place(s->err, CF_REASON_STORAGE, 0, 0);
        return CF_FALSE;
    }
    for (;;) {
        if (!csv_next(s, &more)) {
            return CF_FALSE;
        }
        if (!more) {
            break;
        }
        if (!csv_record(s)) {
            return CF_FALSE;
        }
    }
    if (!out->end(out->ctx)) { /* the list, */
        return CF_FALSE;
    }
    return out->end(out->ctx); /* and the document */
}

static cf_bool csv_read(const cf_blob* in, const cf_doc_sink* out, char sep,
                        cf_error* err) {
    csv_scan s;

    (void)memset(&s, 0, sizeof s);
    cfi_text_open(&s.t, in);
    s.file = (in->name != NULL) ? in->name : "<csv>";
    s.out  = out;
    s.err  = err;
    s.sep  = sep;
    return csv_document(&s);
}

static cf_bool csv_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    return csv_read(in, out, ',', err);
}

static cf_bool tsv_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    return csv_read(in, out, '\t', err);
}

#if CF_WITH_STREAM
/* The same document from a feed. */
static cf_bool csv_decode_stream(const cf_codec* self, cf_feed* in,
                                 const cf_doc_sink* out, cf_error* err) {
    cfi_window w;
    csv_scan   s;

    (void)memset(&s, 0, sizeof s);
    if (!cfi_window_sink(&w, in, out, err)) {
        return CF_FALSE;
    }
    cfi_window_utf8(&w);
    if (!cfi_text_stream(&s.t, &w)) {
        return CF_FALSE;
    }
    s.file = (in->name != NULL) ? in->name : "<feed>";
    s.out  = out;
    s.err  = err;
    s.sep  = (self == &cf_codec_tsv) ? '\t' : ',';
    return csv_document(&s);
}
#define CSV_STREAM csv_decode_stream
#else
#define CSV_STREAM NULL
#endif

#if CF_WITH_EMIT
#define CSV_CAPS (CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_ARRAYS)
#define CSV_ENCODER cfi_csv_encoder
#define TSV_ENCODER cfi_tsv_encoder
#define CSV_STATE sizeof(csv_enc)
#else
#define CSV_CAPS (CF_CODEC_READ | CF_CODEC_ARRAYS)
#define CSV_ENCODER NULL
#define TSV_ENCODER NULL
#define CSV_STATE 0u
#endif

const cf_codec cf_codec_csv = {
    sizeof(cf_codec), "csv", ".csv", CSV_CAPS,   csv_decode, CSV_ENCODER,
    CSV_STATE,        NULL,  NULL,   CSV_STREAM, NULL};

const cf_codec cf_codec_tsv = {
    sizeof(cf_codec), "tsv", ".tsv;.tab", CSV_CAPS,   tsv_decode, TSV_ENCODER,
    CSV_STATE,        NULL,  NULL,        CSV_STREAM, NULL};

#endif /* CF_WITH_CSV */
