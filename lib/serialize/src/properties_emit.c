/*
 * properties_emit.c - the writer of Java .properties, linked only where CF_WITH_EMIT is
 * on (D-150); the codec's table is in properties.c with the reader. C89.
 *
 * A line is a value's whole path, a '=' and its text: `server.port=8080`. What is
 * escaped is what java.util.Properties.store escapes, but for the bytes of UTF-8,
 * which are written as they are. The format has no types and no quotes, so the reader
 * gives every value back as text, as INI's does.
 */

#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"
#include "number_internal.h"
#include "properties_internal.h"
#include "sink_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_PROPERTIES && CF_WITH_EMIT

/* The letter after the backslash for `c`, or 0 for a byte that needs none. 'u' is for
   a control character that has no letter. */
static char prop_letter(char c) {
    char to;

    switch (c) {
    case '\t':
        to = 't';
        break;
    case '\n':
        to = 'n';
        break;
    case '\r':
        to = 'r';
        break;
    case '\f':
        to = 'f';
        break;
    case '\\':
    case '=':
    case ':':
    case '#':
    case '!':
        to = c;
        break;
    default:
        to = ((unsigned char)c < 0x20u) ? 'u' : '\0';
        break;
    }
    return to;
}

/* The bytes of a name, whose blanks are escaped, or of a value, whose first is. */
static void prop_put(cf_sink* out, const char* p, size_t n, cf_bool name) {
    size_t from = 0;
    size_t i;

    for (i = 0; i < n; ++i) {
        char to = prop_letter(p[i]);

        if ((p[i] == ' ') && ((name != CF_FALSE) || (i == 0u))) {
            to = ' ';
        }
        if (to != '\0') {
            cfi_sink_put(out, &p[from], i - from);
            cfi_sink_putc(out, '\\');
            cfi_sink_putc(out, to);
            if (to == 'u') {
                static const char hex[] = "0123456789ABCDEF";
                const unsigned    c     = (unsigned char)p[i];

                cfi_sink_puts(out, "00");
                cfi_sink_putc(out, hex[(c >> 4) & 15u]);
                cfi_sink_putc(out, hex[c & 15u]);
            }
            from = i + 1u;
        }
    }
    cfi_sink_put(out, &p[from], n - from);
}

/* A name that is read back as one: a '.' in it would make it two. */
static cf_bool prop_name_ok(const char* p, size_t n) {
    return ((p != NULL) && (n != 0u) && (memchr(p, '.', n) == NULL) &&
            (cf_text_utf8_valid(p, n) == n))
               ? CF_TRUE
               : CF_FALSE;
}

static cf_bool prop_enc_table(void* ctx, const char* name, size_t n) {
    prop_enc* const e = (prop_enc*)ctx;

    if (e->depth >= CF_MAX_DEPTH) {
        return CF_FALSE;
    }
    e->stack[e->depth] = (cf_u16)e->plen;
    if (e->depth > 0) {
        if (!prop_name_ok(name, n) || (n >= (sizeof e->path - e->plen))) {
            return CF_FALSE;
        }
        (void)memcpy(&e->path[e->plen], name, n);
        e->path[e->plen + n] = '.';
        e->plen += n + 1u;
    }
    ++e->depth;
    e->some = CF_FALSE;
    return CF_TRUE;
}

/* The format has no list. */
static cf_bool prop_enc_array(void* ctx, const char* name, size_t n) {
    (void)ctx;
    (void)name;
    (void)n;
    return CF_FALSE;
}

static cf_bool prop_enc_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                               cf_bool textual, const cf_loc* at) {
    prop_enc* const e = (prop_enc*)ctx;

    (void)textual;
    (void)at;
    if ((e->depth <= 0) || !prop_name_ok(name, n) ||
        (n >= (sizeof e->path - e->plen)) || cfi_value_nonfinite(v)) {
        return CF_FALSE;
    }
    prop_put(e->out, e->path, e->plen, CF_TRUE);
    prop_put(e->out, name, n, CF_TRUE);
    cfi_sink_putc(e->out, '=');
    if (v->type == CF_TYPE_TEXT) {
        prop_put(e->out, v->u.t.p, v->u.t.n, CF_FALSE);
    } else {
        cfi_sink_value(e->out, v);
    }
    cfi_sink_putc(e->out, '\n');
    e->some = CF_TRUE;
    return CF_TRUE;
}

/* A table closes. One of nothing has no line that says it is there; the document may
   be empty. */
static cf_bool prop_enc_end(void* ctx) {
    prop_enc* const e = (prop_enc*)ctx;

    if ((e->depth <= 0) || ((e->some == CF_FALSE) && (e->depth > 1))) {
        return CF_FALSE;
    }
    --e->depth;
    e->plen = (size_t)e->stack[e->depth];
    return CF_TRUE;
}

cf_bool cfi_properties_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    prop_enc* const e = (prop_enc*)state;

    if ((e == NULL) || (sink == NULL)) {
        return CF_FALSE;
    }
    (void)memset(e, 0, sizeof *e);
    e->out = out;

    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = prop_enc_table;
    sink->begin_array = prop_enc_array;
    sink->scalar      = prop_enc_scalar;
    sink->end         = prop_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

#endif /* CF_WITH_PROPERTIES && CF_WITH_EMIT */
