/* INI encoder and codec descriptor. Internal to the serialization component. */
#include "ini_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_platform_file.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_INI

#if CF_WITH_EMIT

/* ------------------------------------------------------------------ *
 * Encoding
 *
 * Sections are emitted for every table, and a scalar at the top level
 * comes first so it does not land inside the previous section - the
 * classic way a hand-written INI writer corrupts its own output.
 * ------------------------------------------------------------------ */

typedef struct ini_enc {
    cf_encoder_head head; /* first: CF_ENCODE_COMPACT (D-243) */
    cf_sink*        out;
    char            path[CF_KEY_MAX];
    size_t          plen;
    cf_u16          stack[CF_MAX_DEPTH]; /* lengths within path */
    int             depth;
    cf_bool         header_pending;
    /* Inside an array: its name is path[arr_from, plen), written before
       each element's "[] = ". */
    cf_bool arrays;
    size_t  arr_from;
} ini_enc;

/* cf_emit keeps this on its own frame, in CF_ENCODER_STATE_MAX bytes. */
typedef char ini_enc_fits[(sizeof(ini_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];

static cf_bool ini_enc_push(ini_enc* e, const char* name, size_t n) {
    if (e->depth >= (int)(sizeof e->stack / sizeof e->stack[0])) {
        return CF_FALSE;
    }
    e->stack[e->depth++] = (cf_u16)e->plen;
    if (name != NULL) {
        if (e->plen + n + 2 > sizeof e->path) {
            return CF_FALSE;
        }
        if (e->plen > 0) {
            e->path[e->plen++] = '.';
        }
        memcpy(e->path + e->plen, name, n);
        e->plen += n;
        e->header_pending = CF_TRUE;
    }
    return CF_TRUE;
}

static cf_bool ini_compact(const ini_enc* e) {
    return (e->head.flags & CF_ENCODE_COMPACT) != 0 ? CF_TRUE : CF_FALSE;
}

static void ini_enc_header(ini_enc* e) {
    if (e->header_pending && e->plen > 0) {
        cf_sink_puts(e->out, ini_compact(e) ? "[" : "\n[");
        cf_sink_write(e->out, e->path, e->plen);
        cf_sink_puts(e->out, "]\n");
        e->header_pending = CF_FALSE;
    }
}

/* A table inside an array, and an array inside one, have no INI form;
   cf_emit asks first (CF_CODEC_SCALAR_ARRAYS), so these refusals are
   the last line of defence, not the way it is found. */
static cf_bool ini_enc_table(void* ctx, const char* name, size_t n) {
    ini_enc* e = (ini_enc*)ctx;
    if (e->arrays) {
        return CF_FALSE;
    }
    return ini_enc_push(e, name, n);
}

/* The array's elements become "name[] = value" lines, PHP's form (D-60),
   in the section of the table around it - whose header goes out first,
   since the array itself is not a section. */
static cf_bool ini_enc_array(void* ctx, const char* name, size_t n) {
    ini_enc* e = (ini_enc*)ctx;
    size_t   from;

    if (e->arrays || name == NULL) {
        return CF_FALSE;
    }
    ini_enc_header(e);
    from = (e->plen > 0) ? e->plen + 1 : 0;
    if (!ini_enc_push(e, name, n)) {
        return CF_FALSE;
    }
    e->header_pending = CF_FALSE;
    e->arrays         = CF_TRUE;
    e->arr_from       = from;
    return CF_TRUE;
}

/* How a text value goes into its line: 0 as it stands, 1 in quotes, and
   -1 not at all. The reader takes the blanks and the carriage returns at
   either end of a value to be the line's, and a pair of quotes round the
   whole of it to be quoting, so a value that has either of those at its
   ends has to be quoted to come back as it was; and one that holds a
   space, a quote or a comment character is quoted for the sake of the
   readers that are not this one. A line break has no escape in INI, and
   a value that holds one is not written: the line would end there. */
static int ini_text_form(const char* p, size_t n) {
    int    form = (n == 0) ? 1 : 0;
    size_t i;

    for (i = 0; i < n; ++i) {
        if (p[i] == '\n') {
            return -1;
        }
        if (p[i] == ' ' || p[i] == '\t' || p[i] == '\r' || p[i] == '"' || p[i] == '#' ||
            p[i] == ';') {
            form = 1;
        }
    }
    if (n >= 2 && p[0] == '\'' && p[n - 1] == '\'') {
        form = 1;
    }
    return form;
}

#if CF_LIBC_MEMCHR_AVAILABLE
static int ini_text_form_long(const char* p, size_t n) {
    int    form = (n == 0) ? 1 : 0;
    size_t i;

    for (i = 0; i < n; ++i) {
        if (p[i] == '\n') {
            return -1;
        }
        if (p[i] == ' ' || p[i] == '\t' || p[i] == '\r' || p[i] == '"' || p[i] == '#' ||
            p[i] == ';') {
            ++i;
            if (n - i >= 64) {
                return memchr(p + i, '\n', n - i) != NULL ? -1 : 1;
            }
            for (; i < n; ++i) {
                if (p[i] == '\n') {
                    return -1;
                }
            }
            return 1;
        }
    }
    if (n >= 2 && p[0] == '\'' && p[n - 1] == '\'') {
        form = 1;
    }
    return form;
}

#endif /* CF_LIBC_MEMCHR_AVAILABLE */

static void ini_name_eq(cf_sink* out, const char* name, size_t n, cf_bool compact) {
    size_t m = compact ? 1u : 3u;
    if (out->buf != NULL && out->len < out->cap) {
        size_t left = out->cap - out->len;
        if (n < left && m < left - n) {
            char*  dst = out->buf + out->len;
            size_t i;
            /* Direct encoder callers can supply a key inside the output
               buffer. Match cf_sink_write's forward order in that case. */
            for (i = 0; i < n; ++i) {
                dst[i] = name[i];
            }
            /* The separator byte by byte, not copied from one of two
               literals: Infer took the longer one's length with the
               shorter one's size (full run 50028546780). */
            if (compact) {
                dst[n] = '=';
            } else {
                dst[n]      = ' ';
                dst[n + 1u] = '=';
                dst[n + 2u] = ' ';
            }
            out->len += n + m;
            return;
        }
    }
    cf_sink_write(out, name, n);
    cf_sink_puts(out, compact ? "=" : " = ");
}

static cf_bool ini_enc_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                              cf_bool textual, const cf_loc* at) {
    ini_enc* e    = (ini_enc*)ctx;
    int      form = 0;

    (void)textual;
    (void)at;
    if (v->type == CF_TYPE_TEXT) {
#if CF_LIBC_MEMCHR_AVAILABLE
        form = v->u.t.n >= 64 ? ini_text_form_long(v->u.t.p, v->u.t.n)
                              : ini_text_form(v->u.t.p, v->u.t.n);
#else
        form = ini_text_form(v->u.t.p, v->u.t.n);
#endif
        if (form < 0) {
            return CF_FALSE;
        }
    }
    ini_enc_header(e);
    if (e->arrays) {
        cf_sink_write(e->out, e->path + e->arr_from, e->plen - e->arr_from);
        cf_sink_puts(e->out, "[]");
        cf_sink_puts(e->out, ini_compact(e) ? "=" : " = ");
    } else if (name != NULL) {
        ini_name_eq(e->out, name, n, ini_compact(e));
    } else {
        cf_sink_puts(e->out, ini_compact(e) ? "=" : " = ");
    }

    if (v->type == CF_TYPE_TEXT) {
        /* The quotes are the only escape INI has, and what is between
           them is written as it is. */
        if (form) {
            cf_sink_putc(e->out, '"');
        }
        cf_sink_write(e->out, v->u.t.p, v->u.t.n);
        if (form) {
            cf_sink_putc(e->out, '"');
        }
    } else {
        char   tmp[CF_VALUE_TEXT_MAX];
        size_t len = cf_value_to_text(v, tmp, sizeof tmp);
        cf_sink_write(e->out, tmp, len);
    }
    cf_sink_putc(e->out, '\n');
    return CF_TRUE;
}

static cf_bool ini_enc_end(void* ctx) {
    ini_enc* e = (ini_enc*)ctx;

    if (e->depth <= 0) {
        return CF_FALSE;
    }
    e->plen           = e->stack[--e->depth];
    e->arrays         = CF_FALSE;
    e->header_pending = CF_FALSE;
    return CF_TRUE;
}

static cf_bool ini_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    ini_enc* e = (ini_enc*)state;

    if (e == NULL || sink == NULL) {
        return CF_FALSE;
    }
    memset(e, 0, sizeof *e);
    e->out = out;

    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = ini_enc_table;
    sink->begin_array = ini_enc_array;
    sink->scalar      = ini_enc_scalar;
    sink->end         = ini_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

const cf_codec cf_codec_ini = {sizeof(cf_codec),
                               "ini",
                               ".ini;.cfg;.conf",
                               CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_SCALAR_ARRAYS |
                                   CF_CODEC_COMPACT,
                               cfi_ini_decode,
                               ini_encoder,
                               sizeof(ini_enc),
                               NULL,
                               NULL,
                               NULL};

#else /* !CF_WITH_EMIT: read only */

const cf_codec cf_codec_ini = {sizeof(cf_codec),
                               "ini",
                               ".ini;.cfg;.conf",
                               CF_CODEC_READ | CF_CODEC_SCALAR_ARRAYS,
                               cfi_ini_decode,
                               NULL,
                               0,
                               NULL,
                               NULL,
                               NULL};

#endif /* CF_WITH_EMIT */

#endif /* CF_WITH_INI */
