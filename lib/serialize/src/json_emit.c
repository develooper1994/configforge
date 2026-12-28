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
#include "csv_internal.h"
#include "json_internal.h"
#include "sink_internal.h"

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
static void js_new_line(js_enc* e) {
    cfi_sink_putc(e->out, '\n');
    if (e->depth >= 0) {
        cfi_sink_indent(e->out, (size_t)e->depth + 1u);
    }
}

CF_INLINE void js_indent(js_enc* e) {
    if ((e->head.flags & CF_ENCODE_COMPACT) == 0u) {
        js_new_line(e);
    }
}

CF_INLINE void js_sep(js_enc* e) {
    if (e->depth >= 0 && e->depth <= e->most && e->need_comma[e->depth]) {
        cfi_sink_putc(e->out, ',');
    }
    js_indent(e);
    if (e->depth >= 0 && e->depth <= e->most) {
        e->need_comma[e->depth] = 1;
    }
}

CF_INLINE void js_name(js_enc* e, const char* name, size_t n) {
    if (name != NULL) {
        cf_sink_json_string(e->out, name, n);
        cfi_sink_putc(e->out, ':');
        if ((e->head.flags & CF_ENCODE_COMPACT) == 0u) {
            cfi_sink_putc(e->out, ' ');
        }
    }
}

/* The place of a member without blanks, or NULL: with blanks, or where the sink has not
   room for a comma, a name of n bytes, its colon and a number whatever they hold. */
CF_INLINE char* js_place(const js_enc* e, size_t n) {
    const cf_sink* const out = e->out;

    if (((e->head.flags & CF_ENCODE_COMPACT) == 0u) || (e->depth < 0) ||
        (e->depth > e->most) || (out->buf == NULL) || (out->len >= out->cap) ||
        (((out->cap - out->len) / 8u) <= (n + 8u))) {
        return NULL;
    }
    return &out->buf[out->len];
}

#if CF_WORD_LITTLE
/* A name of one to eight bytes that needs no escape, as most are: it and its quotes in
   one step, and how long they are; 0 where a byte needs one. */
static CF_NOINLINE size_t js_short_name(char* to, const char* p, size_t n) {
    const cf_u64 ones = CF_U64_MAX / (cf_u64)0xFFu;
    const cf_u64 low7 = ones * 0x7Fu;
    cf_u64       w;
    cf_u64       full;
    cf_u64       plain;

    if (n >= 4u) {
        cf_u32 first;
        cf_u32 last;

        (void)memcpy(&first, p, sizeof first);
        (void)memcpy(&last, &p[n - 4u], sizeof last);
        w = (cf_u64)first | ((cf_u64)last << (8u * (n - 4u)));
    } else {
        w = (cf_u64)(unsigned char)p[0] |
            ((cf_u64)(unsigned char)p[n >> 1] << (8u * (n >> 1))) |
            ((cf_u64)(unsigned char)p[n - 1u] << (8u * (n - 1u)));
    }
    /* 'a' where the text has ended. */
    full  = w | ((n < 8u) ? ((ones * 0x61u) << (8u * n)) : (cf_u64)0);
    plain = (((full & low7) + (ones * 0x60u)) | full) &
            ((((full ^ (ones * 0x22u)) & low7) + low7) | full) &
            ((((full ^ (ones * 0x5Cu)) & low7) + low7) | full) &
            ((((full ^ (ones * 0x7Fu)) & low7) + low7) | full);
    if ((plain & (ones * 0x80u)) != (ones * 0x80u)) {
        return 0u;
    }
    to[0] = '"';
    (void)memcpy(&to[1], &w, sizeof w);
    to[n + 1u] = '"';
    return n + 2u;
}
#endif

/* The comma and the name at `to`, from js_place, and how long they are. The sink's
   length moves once a member and not once a mark: each move waits for the last. */
CF_INLINE size_t js_head_at(js_enc* e, char* to, const char* name, size_t n) {
    size_t at = (e->need_comma[e->depth] != 0u) ? 1u : 0u;

    to[0]                   = ',';
    e->need_comma[e->depth] = 1;
    if (name != NULL) {
#if CF_WORD_LITTLE
        const size_t few = ((n - 1u) < 8u) ? js_short_name(&to[at], name, n) : 0u;

        at += (few != 0u) ? few : cfi_json_string_at(&to[at], name, n);
#else
        at += cfi_json_string_at(&to[at], name, n);
#endif
        to[at] = ':';
        ++at;
    }
    return at;
}

CF_INLINE cf_bool js_number_in(js_enc* e, const char* name, size_t n, cf_i64 v) {
    char* const to = js_place(e, n);

    if (to != NULL) {
        const size_t at = js_head_at(e, to, name, n);

        e->out->len += at + cf_i64_to_text(v, &to[at], 32u);
        return CF_TRUE;
    }
    return CF_FALSE;
}

/* The comma and the name of a member, and `mark` behind them unless it is 0. */
static void js_head(js_enc* e, const char* name, size_t n, char mark) {
    char* const to = js_place(e, n);

    if (to != NULL) {
        size_t at = js_head_at(e, to, name, n);

        to[at] = mark;
        at += (mark != '\0') ? 1u : 0u;
        e->out->len += at;
        return;
    }
    js_sep(e);
    js_name(e, name, n);
    if (mark != '\0') {
        cfi_sink_putc(e->out, mark);
    }
}

static cf_bool js_enc_open(js_enc* e, const char* name, size_t n, char brace) {
    int level;
    /* The document and JS_MAX_DEPTH - 1 levels inside it: what the
       decoder takes, so that nothing written is refused when read.
       Compared without adding to it, so no depth overflows its type, and
       a depth below the document's own (-1) is refused, not indexed; the
       new level is fixed before anything else is written. */
    if (e->depth < -1 || e->depth >= e->most - 1) {
        return CF_FALSE;
    }
    level = e->depth + 1;
    if (e->depth >= 0) {
        js_head(e, name, n, brace);
    } else {
        js_name(e, name, n);
        cfi_sink_putc(e->out, brace);
    }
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
        cfi_sink_putc(e->out, '{');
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
    switch (v->type) {
    case CF_TYPE_TEXT:
        cf_sink_json_string(out, v->u.t.p, v->u.t.n);
        break;
    case CF_TYPE_NULL:
        cfi_sink_put(out, "null", 4u);
        break;
    case CF_TYPE_BOOL:
        cfi_sink_put(out, v->u.b ? "true" : "false", v->u.b ? 4u : 5u);
        break;
    case CF_TYPE_INT:
    case CF_TYPE_REAL:
        cfi_sink_value(out, v);
        break;
    }
}

static cf_bool js_enc_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                             cf_bool textual, const cf_loc* at) {
    js_enc* e = (js_enc*)ctx;

    (void)at;
    if ((v->type == CF_TYPE_INT) && js_number_in(e, name, n, v->u.i)) {
        return CF_TRUE;
    }
    if (cfi_value_nonfinite(v)) {
        return CF_FALSE; /* JSON has no spelling for it */
    }
    js_head(e, name, n, '\0');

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
    cfi_sink_putc(e->out, (open_brace == '[') ? ']' : '}');
    if (e->depth < 0 && (e->head.flags & CF_ENCODE_COMPACT) == 0u) {
        cfi_sink_putc(e->out, '\n');
    }
    return CF_TRUE;
}

cf_bool cfi_json_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    js_enc* e = (js_enc*)state;

    if (e == NULL || sink == NULL) {
        return CF_FALSE;
    }
    memset(e, 0, sizeof *e);
    e->out        = out;
    e->depth      = -1;
    e->most       = JS_MAX_DEPTH;
    e->need_comma = e->own_comma;
    e->brace      = e->own_brace;

    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = js_enc_table;
    sink->begin_array = js_enc_array;
    sink->scalar      = js_enc_scalar;
    sink->end         = js_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

size_t cfi_json_enc_room(size_t most) {
    return 2u * (most + 2u);
}

void cfi_json_enc_deepen(void* state, void* room, size_t most) {
    js_enc* const e = (js_enc*)state;

    (void)memset(room, 0, cfi_json_enc_room(most));
    e->need_comma = (cf_u8*)room;
    e->brace      = &((char*)room)[most + 2u];
    e->most       = (int)most;
}

#if CF_WITH_JSONL
/* ------------------------------------------------------------------ *
 * JSON Lines (D-322): the records of the one list "rows", each by JSON's writer
 * ------------------------------------------------------------------ */

/* The document and its list are two of the levels that a reader takes. */
#define JSL_DEEPEST(e) ((e)->most - 3)

static cf_bool jsl_enc_table(void* ctx, const char* name, size_t n) {
    jsl_enc* const e = (jsl_enc*)ctx;

    if (e->record.depth >= 0) {
        return (e->record.depth < JSL_DEEPEST(&e->record))
                   ? js_enc_table(&e->record, name, n)
                   : CF_FALSE;
    }
    if (e->at == JSL_AT_START) {
        e->at = JSL_AT_TOP;
        e->record.head.flags |= CF_ENCODE_COMPACT;
        return CF_TRUE;
    }
    return (e->at == JSL_AT_ROWS) ? js_enc_table(&e->record, NULL, 0) : CF_FALSE;
}

static cf_bool jsl_enc_array(void* ctx, const char* name, size_t n) {
    jsl_enc* const e = (jsl_enc*)ctx;

    if (e->record.depth >= 0) {
        return (e->record.depth < JSL_DEEPEST(&e->record))
                   ? js_enc_array(&e->record, name, n)
                   : CF_FALSE;
    }
    if ((e->at != JSL_AT_TOP) || (name == NULL) || (n != (sizeof CSV_ROWS - 1u)) ||
        (memcmp(name, CSV_ROWS, n) != 0)) {
        return CF_FALSE;
    }
    e->at = JSL_AT_ROWS;
    return CF_TRUE;
}

static cf_bool jsl_enc_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                              cf_bool textual, const cf_loc* at) {
    jsl_enc* const e = (jsl_enc*)ctx;

    return (e->record.depth >= 0) ? js_enc_scalar(&e->record, name, n, v, textual, at)
                                  : CF_FALSE;
}

static cf_bool jsl_enc_end(void* ctx) {
    jsl_enc* const e = (jsl_enc*)ctx;

    if (e->record.depth >= 0) {
        const cf_bool ended = js_enc_end(&e->record);

        if (e->record.depth < 0) {
            cfi_sink_putc(e->record.out, '\n');
        }
        return ended;
    }
    if (e->at == JSL_AT_ROWS) {
        e->at = JSL_AT_END;
        return CF_TRUE;
    }
    return (e->at == JSL_AT_END) ? CF_TRUE : CF_FALSE;
}

cf_bool cfi_jsonl_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    jsl_enc* const e = (jsl_enc*)state;

    if ((e == NULL) || !cfi_json_encoder(out, &e->record, sink)) {
        return CF_FALSE;
    }
    e->at             = JSL_AT_START;
    sink->begin_table = jsl_enc_table;
    sink->begin_array = jsl_enc_array;
    sink->scalar      = jsl_enc_scalar;
    sink->end         = jsl_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

void cfi_jsonl_enc_deepen(void* state, void* room, size_t most) {
    cfi_json_enc_deepen(&((jsl_enc*)state)->record, room, most);
}
#endif /* CF_WITH_JSONL */

#endif /* CF_WITH_JSON && CF_WITH_EMIT */
