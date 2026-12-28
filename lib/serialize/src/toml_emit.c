/*
 * toml_emit.c - the writer of TOML, linked only where CF_WITH_EMIT is on
 * (D-150); the codec's table is in toml.c with the reader. C89.
 */

#include "configforge/cf_serialize.h"
#include "configforge/cf_error.h"
#include "configforge/cf_text.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"
#include "toml_internal.h"
#include "sink_internal.h"

#include <string.h>
#include <stddef.h>

#if CF_WITH_TOML && CF_WITH_EMIT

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
 * only for this one. The document's own values come before its tables;
 * one that comes after a header is refused.
 * ================================================================== */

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
    size_t i     = 0u;
    size_t first = 0u;

    cfi_sink_putc(out, '"');
    for (;;) {
        char   esc[8];
        size_t len;

        i += cf_text_plain(&p[i], n - i, '"'); /* it stops at all that is escaped */
        if (i > first) {
            cf_sink_write(out, &p[first], i - first);
        }
        if (i >= n) {
            break;
        }
        len = cf_text_escape(&toml_escaper, (unsigned char)p[i], esc);
        cf_sink_write(out, esc, len);
        ++i;
        first = i;
    }
    cfi_sink_putc(out, '"');
}

/* A name the writer can spell, bare or quoted: a quoted key is a string,
   and a string is UTF-8. */
static cf_bool toml_name_ok(const char* p, size_t n) {
    return (cfi_name_bare(p, n) || (cf_text_utf8_valid(p, n) == n)) ? CF_TRUE
                                                                    : CF_FALSE;
}

/* One segment of a key: bare where TOML allows it, else quoted. */
void cfi_toml_put_name(cf_sink* out, const char* p, size_t n) {
    if ((n > 0u) && cfi_name_bare(p, n)) {
        cfi_sink_put(out, p, n);
    } else {
        toml_quote(out, p, n);
    }
}

/* The names of the tables below the header's, each with its dot. The path
   holds them as they are, dots between; stack[i] is its length before the
   i-th table's name went in. */
static void toml_enc_dotted(toml_enc* e) {
    int i;

    for (i = 2; i < e->depth; ++i) {
        const size_t from = (size_t)e->stack[i] + 1u;
        const size_t to   = (i + 1 < e->depth) ? (size_t)e->stack[i + 1] : e->plen;

        cfi_toml_put_name(e->out, e->path + from, to - from);
        cfi_sink_putc(e->out, '.');
    }
}

static cf_bool toml_compact(const toml_enc* e) {
    return (e->head.flags & CF_ENCODE_COMPACT) != 0 ? CF_TRUE : CF_FALSE;
}

/* Whether the reader takes the key that writes `name` here (#336): it holds
   the header's name and the dotted key joined, and for a key of an inline
   table the header's name and that key, to CF_KEY_MAX - 2 bytes. */
static cf_bool toml_key_fits(const toml_enc* e, size_t n) {
    size_t before = 0;

    if ((e->head.flags & CFI_ENCODE_LONG_KEYS) != 0) {
        return CF_TRUE;
    }
    if (e->depth >= 2) {
        before = ((e->inl > 0) ? e->hlen : e->plen) + 1u;
    }
    return (before <= (size_t)CF_KEY_MAX - 2u && n <= (size_t)CF_KEY_MAX - 2u - before)
               ? CF_TRUE
               : CF_FALSE;
}

/* What comes before a value. Inside an array: a separator only, since
   position is the name. Inside an inline table: a separator and the
   name. Outside both: the pending header, then the key relative to it. */
static cf_bool toml_enc_lead(toml_enc* e, const char* name, size_t n) {
    if ((e->inl == 0 || !e->is_array[e->inl]) && name != NULL &&
        (!toml_name_ok(name, n) || !toml_key_fits(e, n))) {
        return CF_FALSE;
    }
    if (e->inl > 0) {
        if (!e->first[e->inl]) {
            cfi_sink_puts(e->out, toml_compact(e) ? "," : ", ");
        }
        e->first[e->inl] = CF_FALSE;
        if (!e->is_array[e->inl] && name != NULL) {
            cfi_toml_put_name(e->out, name, n);
            cfi_sink_puts(e->out, toml_compact(e) ? "=" : " = ");
        }
        return CF_TRUE;
    }
    if (e->depth <= 1 && e->headed) {
        /* A value of the document after a header would be the header's
           table's. */
        return CF_FALSE;
    }
    if (e->header_pending) {
        cfi_sink_puts(e->out, toml_compact(e) ? "[" : "\n[");
        cfi_toml_put_name(e->out, e->path, e->hlen);
        cfi_sink_puts(e->out, "]\n");
        e->header_pending = CF_FALSE;
        e->headed         = CF_TRUE;
    }
    toml_enc_dotted(e);
    if (name != NULL) {
        cfi_toml_put_name(e->out, name, n);
    }
    cfi_sink_puts(e->out, toml_compact(e) ? "=" : " = ");
    return CF_TRUE;
}

static cf_bool toml_enc_open_inline(toml_enc* e, const char* name, size_t n,
                                    cf_bool array) {
    /* The tables above it count too: the decoder allows the document and
       TOML_MAX_DEPTH - 1 levels inside it, however they are written. */
    if (e->depth + e->inl >= e->most) {
        return CF_FALSE;
    }
    if (!toml_enc_lead(e, name, n)) {
        return CF_FALSE;
    }
    cfi_sink_puts(e->out, array ? "[" : (toml_compact(e) ? "{" : "{ "));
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
        /* A header has no more parts than the reader takes: a deeper table is a
           value, where more levels are asked for. */
        return toml_enc_open_inline(e, name, n, CF_FALSE);
    }
    /* Before anything is opened: a caller that leaves the table out goes on
       where it was. */
    if (name != NULL && (!toml_name_ok(name, n) || e->plen + n + 2 > sizeof e->path)) {
        return CF_FALSE;
    }
    e->stack[e->depth++] = (cf_u16)e->plen;
    if (name == NULL) {
        return CF_TRUE; /* the document itself */
    }
    if (e->depth > 2) { /* a table's name is before it, empty or not */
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

/* A hexadecimal, octal or binary integer, which TOML writes as it reads it,
   less the underscores; CF_FALSE, and nothing is written, for another text.
   One with a sign, which JSON5 has, is none of TOML's. */
static cf_bool toml_radix(cf_sink* out, const char* p, size_t n) {
    int    base = 0;
    size_t i;

    if (n > 2u && p[0] == '0') {
        base = (p[1] == 'x' || p[1] == 'X') ? 16
               : (p[1] == 'o')              ? 8
               : (p[1] == 'b')              ? 2
                                            : 0;
    }
    if (base == 0) {
        return CF_FALSE;
    }
    for (i = 2; i < n; ++i) {
        const int d = cf_text_hex_value((unsigned char)p[i]);
        if (p[i] != '_' && (d < 0 || d >= base)) {
            return CF_FALSE;
        }
    }
    cfi_sink_puts(out, (base == 16) ? "0x" : ((base == 8) ? "0o" : "0b"));
    for (i = 2; i < n; ++i) {
        if (p[i] != '_') {
            cfi_sink_putc(out, p[i]);
        }
    }
    return CF_TRUE;
}

void cfi_toml_put_value(cf_sink* out, const cf_value* v) {
    if (v->type == CF_TYPE_TEXT) {
        toml_quote(out, v->u.t.p, v->u.t.n);
    } else {
        cfi_sink_value(out, v); /* a real has a point always, and reads back as one */
    }
}

static cf_bool toml_enc_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                               cf_bool textual, const cf_loc* at) {
    toml_enc* e = (toml_enc*)ctx;

    (void)at;
    if (v->type == CF_TYPE_NULL) {
        /* TOML has no null; an absent key is how it says nothing. */
        return CF_FALSE;
    }
    if (!toml_enc_lead(e, name, n)) {
        return CF_FALSE;
    }
    switch (v->type) {
    case CF_TYPE_TEXT:
        if (textual == CFI_TEXTUAL_NUMBER) {
            if (!toml_radix(e->out, v->u.t.p, v->u.t.n) &&
                !cfi_sink_literal(e->out, v->u.t.p, v->u.t.n)) {
                return CF_FALSE;
            }
        } else if ((e->head.flags & CFI_ENCODE_TEXT_WRITEBACK) != 0 && textual) {
            size_t k;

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
            cfi_toml_put_value(e->out, v);
        }
        break;
    case CF_TYPE_BOOL:
    case CF_TYPE_INT:
    case CF_TYPE_REAL:
        cfi_toml_put_value(e->out, v);
        break;
    case CF_TYPE_NULL:
        break;
    }
    if (e->inl == 0) {
        cfi_sink_putc(e->out, '\n');
    }
    return CF_TRUE;
}

static cf_bool toml_enc_end(void* ctx) {
    toml_enc* e = (toml_enc*)ctx;

    if (e->inl > 0) {
        cfi_sink_puts(e->out,
                      e->is_array[e->inl] ? "]" : (toml_compact(e) ? "}" : " }"));
        --e->inl;
        if (e->inl == 0) {
            cfi_sink_putc(e->out, '\n');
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

cf_bool cfi_toml_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    toml_enc* e = (toml_enc*)state;

    if (e == NULL || sink == NULL) {
        return CF_FALSE;
    }
    memset(e, 0, sizeof *e);
    e->out            = out;
    e->most           = TOML_MAX_DEPTH;
    e->first          = e->own_first;
    e->is_array       = e->own_is_array;
    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = toml_enc_table;
    sink->begin_array = toml_enc_array;
    sink->scalar      = toml_enc_scalar;
    sink->end         = toml_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

size_t cfi_toml_enc_room(size_t most) {
    return 2u * (most + 2u);
}

void cfi_toml_enc_deepen(void* state, void* room, size_t most) {
    toml_enc* const e = (toml_enc*)state;

    (void)memset(room, 0, cfi_toml_enc_room(most));
    e->first    = (cf_u8*)room;
    e->is_array = &((cf_u8*)room)[most + 2u];
    e->most     = (int)most;
}

#endif /* CF_WITH_TOML && CF_WITH_EMIT */
