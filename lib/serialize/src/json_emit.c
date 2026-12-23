/*
 * json_emit.c - the writer of JSON (JSON5 is written as JSON), linked only where
 * CF_WITH_EMIT is on (D-150); the codec's table is in json.c with the reader. C89.
 */

#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"
#include "number_internal.h"
#include "json_internal.h"

#include <string.h>
#include <stddef.h>

#if CF_WITH_JSON && CF_WITH_EMIT

/* ================================================================== *
 * Encoding
 * ================================================================== */

/* Members sit one level inside their container, and a closing bracket
   sits at the container's own level. Both are depth + 1 once the
   bracket has been accounted for, which is why there is one function
   and not two. */
static void js_indent(js_enc* e) {
    int i;
    if ((e->head.flags & CF_ENCODE_COMPACT) != 0u) {
        return;
    }
    cf_sink_putc(e->out, '\n');
    for (i = 0; i <= e->depth; ++i) {
        cf_sink_puts(e->out, "  ");
    }
}

static void js_sep(js_enc* e) {
    if (e->depth >= 0 && e->depth <= JS_MAX_DEPTH && e->need_comma[e->depth]) {
        cf_sink_putc(e->out, ',');
    }
    js_indent(e);
    if (e->depth >= 0 && e->depth <= JS_MAX_DEPTH) {
        e->need_comma[e->depth] = 1;
    }
}

static void js_name(js_enc* e, const char* name, size_t n) {
    if (name != NULL) {
        cf_sink_json_string(e->out, name, n);
        cf_sink_puts(e->out, ((e->head.flags & CF_ENCODE_COMPACT) != 0u) ? ":" : ": ");
    }
}

static cf_bool js_enc_open(js_enc* e, const char* name, size_t n, char brace) {
    int level;
    /* The document and JS_MAX_DEPTH - 1 levels inside it: what the
       decoder takes, so that nothing written is refused when read.
       Compared without adding to it, so no depth overflows its type, and
       a depth below the document's own (-1) is refused, not indexed; the
       new level is fixed before anything else is written. */
    if (e->depth < -1 || e->depth >= JS_MAX_DEPTH - 1) {
        return CF_FALSE;
    }
    level = e->depth + 1;
    if (e->depth >= 0) {
        js_sep(e);
    }
    js_name(e, name, n);
    cf_sink_putc(e->out, brace);
    e->depth             = level;
    e->need_comma[level] = 0;
    e->brace[level]      = brace;
    return CF_TRUE;
}

static cf_bool js_enc_table(void* ctx, const char* name, size_t n) {
    js_enc* e = (js_enc*)ctx;
    if (e->depth < 0) { /* the document itself */
        e->depth         = 0;
        e->need_comma[0] = 0;
        e->brace[0]      = '{';
        cf_sink_putc(e->out, '{');
        return CF_TRUE;
    }
    return js_enc_open(e, name, n, '{');
}

static cf_bool js_enc_array(void* ctx, const char* name, size_t n) {
    return js_enc_open((js_enc*)ctx, name, n, '[');
}

/* Only the JSON5 override writer may emit these decoder-marked numbers. */
static cf_bool js5_native_number(const char* p, size_t n) {
    if (n != 0 && (*p == '+' || *p == '-')) {
        ++p;
        --n;
    }
    return ((n == 8 && memcmp(p, "Infinity", 8) == 0) ||
            (n == 3 && memcmp(p, "NaN", 3) == 0))
               ? CF_TRUE
               : CF_FALSE;
}

void cfi_json_put_value(cf_sink* out, const cf_value* v) {
    char   tmp[CF_VALUE_TEXT_MAX];
    size_t len;

    switch (v->type) {
    case CF_TYPE_TEXT:
        cf_sink_json_string(out, v->u.t.p, v->u.t.n);
        break;
    case CF_TYPE_NULL:
        cf_sink_puts(out, "null");
        break;
    case CF_TYPE_BOOL:
        cf_sink_puts(out, v->u.b ? "true" : "false");
        break;
    case CF_TYPE_INT:
    case CF_TYPE_REAL:
        len = cf_value_to_text(v, tmp, sizeof tmp);
        cf_sink_write(out, tmp, len);
        break;
    }
}

static cf_bool js_enc_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                             cf_bool textual, const cf_loc* at) {
    js_enc* e = (js_enc*)ctx;

    (void)at;
    if (cfi_value_nonfinite(v)) {
        return CF_FALSE; /* JSON has no spelling for it */
    }
    js_sep(e);
    js_name(e, name, n);

    if (v->type != CF_TYPE_TEXT) {
        cfi_json_put_value(e->out, v);
        return CF_TRUE;
    }
    if (textual == CFI_TEXTUAL_NUMBER) {
        return cfi_sink_literal(e->out, v->u.t.p, v->u.t.n);
    }
    if ((e->head.flags & CFI_ENCODE_TEXT_WRITEBACK) != 0 && textual &&
        js5_native_number(v->u.t.p, v->u.t.n)) {
        cf_sink_write(e->out, v->u.t.p, v->u.t.n);
    } else {
        cf_sink_json_string(e->out, v->u.t.p, v->u.t.n);
    }
    return CF_TRUE;
}

static cf_bool js_enc_end(void* ctx) {
    js_enc* e = (js_enc*)ctx;
    cf_bool had_any;
    char    open_brace;

    if (e->depth < 0) {
        return CF_FALSE;
    }
    had_any    = e->need_comma[e->depth];
    open_brace = e->brace[e->depth];
    --e->depth;
    if (had_any) {
        js_indent(e);
    }
    cf_sink_putc(e->out, (open_brace == '[') ? ']' : '}');
    if (e->depth < 0 && (e->head.flags & CF_ENCODE_COMPACT) == 0u) {
        cf_sink_putc(e->out, '\n');
    }
    return CF_TRUE;
}

cf_bool cfi_json_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    js_enc* e = (js_enc*)state;

    if (e == NULL || sink == NULL) {
        return CF_FALSE;
    }
    memset(e, 0, sizeof *e);
    e->out   = out;
    e->depth = -1;

    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = js_enc_table;
    sink->begin_array = js_enc_array;
    sink->scalar      = js_enc_scalar;
    sink->end         = js_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

#endif /* CF_WITH_JSON && CF_WITH_EMIT */
