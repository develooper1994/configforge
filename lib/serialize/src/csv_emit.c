/*
 * csv_emit.c - CSV and TSV, written (D-312): RFC 4180, a line of names and a line a
 * record, each ended by CR LF. C89.
 *
 * The columns come first, and an encoder holds no memory, so who walks the document
 * finds them and gives them as a list at the head of "rows": cf_dom_write and
 * `configforge codec convert`. A record then has a value for each, null for a field of
 * nothing, which reads back as a key that is absent; the empty text is "".
 */

#include "csv_internal.h"
#include "configforge/cf_build_options.h"
#include "number_internal.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_CSV && CF_WITH_EMIT

#define CSV_BLOCK ((size_t)64u)

/* What a text asks for: 0 nothing, 1 quotes, 2 quotes with some doubled inside, -1 a
   NUL, which the format has no way to write. */
static int csv_form(const char* p, size_t n, char sep) {
    cf_u16 at[CSV_BLOCK];
    size_t from = 0u;
    int    form = (n == 0u) ? 1 : 0;

    while (from < n) {
        size_t       seen = 0u;
        const size_t got =
            cfi_text_marks(p + from, n - from, sep, at, (size_t)CSV_BLOCK, &seen);
        size_t i;

        for (i = 0u; i < got; ++i) {
            const char c = p[from + at[i]];

            if (c == '\0') {
                return -1;
            }
            if (c == '"') {
                form = 2;
            } else if ((form == 0) && ((c == sep) || (c == '\n') || (c == '\r'))) {
                form = 1;
            } else {
                /* another control byte is text */
            }
        }
        from += seen;
    }
    return form;
}

static cf_bool csv_put_text(csv_enc* e, const char* p, size_t n, cf_bool first) {
    int form = csv_form(p, n, e->sep);

    if (form < 0) {
        return CF_FALSE;
    }
    if (first && (n >= 3u) && (memcmp(p, "\xEF\xBB\xBF", 3) == 0) && (form == 0)) {
        form = 1; /* the reader would take it for the file's own mark */
    }
    if (form == 0) {
        cf_sink_write(e->out, p, n);
        return CF_TRUE;
    }
    cf_sink_putc(e->out, '"');
    if (form == 2) {
        const char* const end = p + n;
        const char*       q   = (const char*)memchr(p, '"', n);

        while (q != NULL) {
            cf_sink_write(e->out, p, (size_t)(q - p) + 1u);
            cf_sink_putc(e->out, '"');
            p = q + 1;
            q = (const char*)memchr(p, '"', (size_t)(end - p));
        }
        n = (size_t)(end - p);
    }
    cf_sink_write(e->out, p, n);
    cf_sink_putc(e->out, '"');
    return CF_TRUE;
}

static cf_bool csv_enc_table(void* ctx, const char* name, size_t n) {
    csv_enc* const e = (csv_enc*)ctx;

    (void)name;
    (void)n;
    if (e->at == CSV_AT_START) {
        e->at = CSV_AT_ROWS;
        return CF_TRUE;
    }
    if (e->at != CSV_AT_RECORDS) {
        return CF_FALSE;
    }
    e->at  = CSV_AT_FIELD;
    e->col = 0u;
    return CF_TRUE;
}

static cf_bool csv_enc_array(void* ctx, const char* name, size_t n) {
    csv_enc* const e = (csv_enc*)ctx;

    if ((e->at == CSV_AT_ROWS) && (name != NULL) && (n == (sizeof CSV_ROWS - 1u)) &&
        (memcmp(name, CSV_ROWS, n) == 0)) {
        e->at = CSV_AT_NAMES;
        return CF_TRUE;
    }
    if (e->at != CSV_AT_NAMES) {
        return CF_FALSE;
    }
    e->at = CSV_AT_NAME;
    return CF_TRUE;
}

static cf_bool csv_enc_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                              cf_bool textual, const cf_loc* at) {
    csv_enc* const e = (csv_enc*)ctx;

    (void)name;
    (void)n;
    (void)textual;
    (void)at;
    if (e->at == CSV_AT_NAME) {
        if ((v->type != CF_TYPE_TEXT) || (v->u.t.n == 0u)) {
            return CF_FALSE;
        }
        if (e->cols != 0u) {
            cf_sink_putc(e->out, e->sep);
        }
        ++e->cols;
        return csv_put_text(e, v->u.t.p, v->u.t.n,
                            (e->cols == 1u) ? CF_TRUE : CF_FALSE);
    }
    if ((e->at != CSV_AT_FIELD) || (e->col >= e->cols) || cfi_value_nonfinite(v)) {
        return CF_FALSE;
    }
    if (e->col != 0u) {
        cf_sink_putc(e->out, e->sep);
    }
    ++e->col;
    if (v->type == CF_TYPE_TEXT) {
        return csv_put_text(e, v->u.t.p, v->u.t.n, CF_FALSE);
    }
    if (v->type != CF_TYPE_NULL) {
        char         tmp[CF_VALUE_TEXT_MAX];
        const size_t len = cf_value_to_text(v, tmp, sizeof tmp);

        cf_sink_write(e->out, tmp, len);
    }
    return CF_TRUE;
}

static cf_bool csv_enc_end(void* ctx) {
    csv_enc* const e  = (csv_enc*)ctx;
    cf_bool        ok = CF_TRUE;

    if ((e->at == CSV_AT_NAME) || (e->at == CSV_AT_FIELD)) {
        ok = ((e->cols != 0u) && ((e->at == CSV_AT_NAME) || (e->col == e->cols)))
                 ? CF_TRUE
                 : CF_FALSE;
        cf_sink_puts(e->out, "\r\n");
        e->at = CSV_AT_RECORDS;
    } else if (e->at == CSV_AT_RECORDS) {
        e->at = CSV_AT_END;
    } else {
        ok = (e->at == CSV_AT_END) ? CF_TRUE : CF_FALSE;
    }
    return ok;
}

static cf_bool csv_begin(cf_sink* out, void* state, cf_doc_sink* sink, char sep) {
    csv_enc* const e = (csv_enc*)state;

    if ((e == NULL) || (sink == NULL)) {
        return CF_FALSE;
    }
    (void)memset(e, 0, sizeof *e);
    e->out            = out;
    e->sep            = sep;
    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = csv_enc_table;
    sink->begin_array = csv_enc_array;
    sink->scalar      = csv_enc_scalar;
    sink->end         = csv_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

cf_bool cfi_csv_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    return csv_begin(out, state, sink, ',');
}

cf_bool cfi_tsv_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    return csv_begin(out, state, sink, '\t');
}

#endif /* CF_WITH_CSV && CF_WITH_EMIT */
