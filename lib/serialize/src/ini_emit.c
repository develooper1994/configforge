/*
 * ini_emit.c - the writer of INI, linked only where CF_WITH_EMIT is on
 * (D-150); the codec's table is in ini.c with the reader. C89.
 */

#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_platform_file.h"
#include "configforge/cf_port.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"
#include "number_internal.h"
#include "ini_internal.h"

#include <string.h>
#include <stddef.h>

#if CF_WITH_INI && CF_WITH_EMIT

/* ------------------------------------------------------------------ *
 * Encoding
 *
 * Sections are emitted for every table, and a scalar at the top level
 * comes first so it does not land inside the previous section - the
 * classic way a hand-written INI writer corrupts its own output. A table's
 * value after one of its subsections repeats the table's header, which the
 * reader adds to the same section; the document has no header to repeat,
 * and its value after any header is refused.
 * ------------------------------------------------------------------ */

/* What the reader trims off either end of a name. */
static cf_bool ini_blank(char c) {
    return (c == ' ' || c == '\t' || c == '\r') ? CF_TRUE : CF_FALSE;
}

/* Whether the name is UTF-8 and holds neither of the two bytes, in one pass:
   most names are short and ASCII. */
static cf_bool ini_name_bytes(const char* p, size_t n, char no1, char no2) {
    unsigned high = 0u;
    size_t   i;

    for (i = 0; i < n; ++i) {
        const char c = p[i];

        if (c == '\n' || c == no1 || c == no2) {
            return CF_FALSE;
        }
        high |= (unsigned char)c;
    }
    return (high < 0x80u || cf_text_utf8_valid(p, n) == n) ? CF_TRUE : CF_FALSE;
}

/* Whether the reader gives back the name of a "name = value" line, or of the
   "name[] = value" lines of an array. INI has no quoting for a name. */
cf_bool cfi_ini_key_ok(const char* p, size_t n, cf_bool array) {
    size_t index = 0;

    /* For an array "[]" comes after the name, and a '[' of its own would be
       taken for that one. */
    if (p == NULL || n == 0 || ini_blank(p[0]) || p[0] == '#' || p[0] == ';' ||
        p[0] == '[' || !ini_name_bytes(p, n, '=', array ? '[' : '=')) {
        return CF_FALSE;
    }
    if (n >= 3 && memcmp(p, "\xEF\xBB\xBF", 3) == 0) {
        return CF_FALSE; /* on the first line, a byte order mark */
    }
    return (array || (!ini_blank(p[n - 1]) && cfi_ini_bracket(p, n, &index) == 0))
               ? CF_TRUE
               : CF_FALSE;
}

/* Whether a table's name is one segment of a header as the reader splits it. */
cf_bool cfi_ini_segment_ok(const char* p, size_t n) {
    return (n > 0 && ini_name_bytes(p, n, '.', ']')) ? CF_TRUE : CF_FALSE;
}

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
    }
    return CF_TRUE;
}

static cf_bool ini_compact(const ini_enc* e) {
    return (e->head.flags & CF_ENCODE_COMPACT) != 0 ? CF_TRUE : CF_FALSE;
}

/* The lines that follow are to be the open table's: its header, unless the
   output is already in its section. False for the document after a header. */
static cf_bool ini_enc_header(ini_enc* e) {
    if (e->section == e->depth) {
        return CF_TRUE;
    }
    /* The reader trims the header's path. */
    if (e->plen == 0 || ini_blank(e->path[0]) || ini_blank(e->path[e->plen - 1])) {
        return CF_FALSE;
    }
    cf_sink_puts(e->out, ini_compact(e) ? "[" : "\n[");
    cf_sink_write(e->out, e->path, e->plen);
    cf_sink_puts(e->out, "]\n");
    e->section = e->depth;
    return CF_TRUE;
}

/* A table inside an array, and an array inside one, have no INI form;
   cf_emit asks first (CF_CODEC_SCALAR_ARRAYS), so these refusals are
   the last line of defence, not the way it is found. */
static cf_bool ini_enc_table(void* ctx, const char* name, size_t n) {
    ini_enc* e = (ini_enc*)ctx;
    if (e->arrays || (name != NULL && !cfi_ini_segment_ok(name, n))) {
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

    if (e->arrays || !cfi_ini_key_ok(name, n, CF_TRUE) || !ini_enc_header(e)) {
        return CF_FALSE;
    }
    from = (e->plen > 0) ? e->plen + 1 : 0;
    if (!ini_enc_push(e, name, n)) {
        return CF_FALSE;
    }
    e->arrays   = CF_TRUE;
    e->arr_from = from;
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

static void ini_put_value(cf_sink* out, const cf_value* v, int form) {
    if (v->type == CF_TYPE_TEXT) {
        /* The quotes are the only escape INI has, and what is between
           them is written as it is. */
        if (form) {
            cf_sink_putc(out, '"');
        }
        cf_sink_write(out, v->u.t.p, v->u.t.n);
        if (form) {
            cf_sink_putc(out, '"');
        }
    } else {
        char   tmp[CF_VALUE_TEXT_MAX];
        size_t len = cf_value_to_text(v, tmp, sizeof tmp);
        cf_sink_write(out, tmp, len);
    }
}

void cfi_ini_put_value(cf_sink* out, const cf_value* v) {
    ini_put_value(out, v,
                  (v->type == CF_TYPE_TEXT) ? ini_text_form(v->u.t.p, v->u.t.n) : 0);
}

static cf_bool ini_enc_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                              cf_bool textual, const cf_loc* at) {
    ini_enc* e    = (ini_enc*)ctx;
    int      form = 0;

    (void)textual;
    (void)at;
    if (cfi_value_nonfinite(v)) {
        return CF_FALSE; /* INI has no spelling for it */
    }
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
    /* An array's elements have its name, and are in the section its own
       opening saw to. */
    if (!e->arrays && (!cfi_ini_key_ok(name, n, CF_FALSE) || !ini_enc_header(e))) {
        return CF_FALSE;
    }
    if (e->arrays) {
        cf_sink_write(e->out, e->path + e->arr_from, e->plen - e->arr_from);
        cf_sink_puts(e->out, "[]");
        cf_sink_puts(e->out, ini_compact(e) ? "=" : " = ");
    } else {
        ini_name_eq(e->out, name, n, ini_compact(e));
    }

    ini_put_value(e->out, v, form);
    cf_sink_putc(e->out, '\n');
    return CF_TRUE;
}

static cf_bool ini_enc_end(void* ctx) {
    ini_enc* e = (ini_enc*)ctx;

    if (e->depth <= 0) {
        return CF_FALSE;
    }
    e->plen   = e->stack[--e->depth];
    e->arrays = CF_FALSE;
    if (e->section > e->depth) {
        e->section = 0; /* the section's table is closed */
    }
    return CF_TRUE;
}

cf_bool cfi_ini_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    ini_enc* e = (ini_enc*)state;

    if (e == NULL || sink == NULL) {
        return CF_FALSE;
    }
    memset(e, 0, sizeof *e);
    e->out     = out;
    e->section = 1;

    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = ini_enc_table;
    sink->begin_array = ini_enc_array;
    sink->scalar      = ini_enc_scalar;
    sink->end         = ini_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

#endif /* CF_WITH_INI && CF_WITH_EMIT */
