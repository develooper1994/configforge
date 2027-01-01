/*
 * braces_emit.c - the writer of HCL and of HOCON, linked only where CF_WITH_EMIT is on
 * (D-150); the codecs' tables are in hcl.c and hocon.c with the readers. C89.
 *
 * One writer, for a document of values alone is written the same in both:
 *
 *     port = 8080
 *     tls = {
 *         on = true
 *     }
 *     list = [1, "a", {
 *         b = 2
 *     }]
 *
 * They differ in what a text escapes and in the names at the top. HCL's are attributes,
 * which are identifiers and have no quotes, so another name is refused there; in an
 * object it is quoted. A table is an object in HCL and never a block, for its reader
 * gives both as one.
 */

#include "braces_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"
#include "number_internal.h"
#include "sink_internal.h"

#include <stddef.h>
#include <string.h>

#if (CF_WITH_HCL || CF_WITH_HOCON) && CF_WITH_EMIT

/* `\u001f`: HCL has no letter for a control but for three. */
static void brace_hex(cf_sink* out, unsigned c) {
    static const char hex[] = "0123456789abcdef";

    cfi_sink_put(out, "\\u00", 4u);
    cfi_sink_putc(out, hex[(c >> 4) & 15u]);
    cfi_sink_putc(out, hex[c & 15u]);
}

/* A text of HCL's. `${` and `%{` would begin a template: the mark is doubled, or where
   the same mark is before it, and two of them could be read in two ways, escaped.
   With `refs` a `${` is first made the `$${` of CF_ENCODE_ESCAPE_REFS. */
static void hcl_quoted(cf_sink* out, const char* p, size_t n, cf_bool refs) {
    size_t from = 0u;
    size_t i;

    cfi_sink_putc(out, '"');
    for (i = 0u; i < n; ++i) {
        const char c = p[i];

        if (((c == '$') || (c == '%')) && ((i + 1u) < n) && (p[i + 1u] == '{')) {
            cfi_sink_put(out, &p[from], i - from);
            if ((refs != CF_FALSE) && (c == '$')) {
                cfi_sink_putc(out, c);
                brace_hex(out, (unsigned)(unsigned char)c);
            } else if ((i != 0u) && (p[i - 1u] == c)) {
                brace_hex(out, (unsigned)(unsigned char)c);
            } else {
                cfi_sink_putc(out, c);
                cfi_sink_putc(out, c);
            }
            from = i + 1u;
        } else if ((c == '"') || (c == '\\') || ((unsigned char)c < 0x20u) ||
                   (c == '\x7F')) {
            cfi_sink_put(out, &p[from], i - from);
            if ((c == '"') || (c == '\\')) {
                cfi_sink_putc(out, '\\');
                cfi_sink_putc(out, c);
            } else if (c == '\n') {
                cfi_sink_put(out, "\\n", 2u);
            } else if (c == '\r') {
                cfi_sink_put(out, "\\r", 2u);
            } else if (c == '\t') {
                cfi_sink_put(out, "\\t", 2u);
            } else {
                brace_hex(out, (unsigned)(unsigned char)c);
            }
            from = i + 1u;
        } else {
            /* as it is */
        }
    }
    cfi_sink_put(out, &p[from], n - from);
    cfi_sink_putc(out, '"');
}

static cf_bool brace_text(const brace_enc* e, const char* p, size_t n, cf_bool refs) {
    if (cf_text_utf8_valid(p, n) != n) {
        return CF_FALSE;
    }
    if (e->hcl != CF_FALSE) {
        hcl_quoted(e->out, p, n, refs);
    } else {
        cf_sink_json_string(e->out, p, n);
    }
    return CF_TRUE;
}

/* A letter or '_' first, then what cfi_name_bare takes. */
static cf_bool brace_is_name(const char* p, size_t n) {
    return ((n != 0u) && (*p != '-') && !((*p >= '0') && (*p <= '9')) &&
            cfi_name_bare(p, n))
               ? CF_TRUE
               : CF_FALSE;
}

/* The words that mean something where a name may stand: `for` begins an object of HCL
   that is computed and `include` takes HOCON another document; `null` is no name of an
   object of HCL's. */
static cf_bool brace_is_kept(const char* p, size_t n) {
    static const char* const kept[] = {"for", "include", "null", "true", "false"};
    size_t                   i;

    for (i = 0u; i < (sizeof kept / sizeof kept[0]); ++i) {
        if ((strlen(kept[i]) == n) && (memcmp(kept[i], p, n) == 0)) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

static void brace_indent(const brace_enc* e, int tables) {
    int i;

    for (i = 1; i < tables; ++i) {
        cfi_sink_put(e->out, "    ", 4u);
    }
}

/* What stands before a value: a name and '=' on a line of its own, or a comma. */
static cf_bool brace_lead(brace_enc* e, const char* name, size_t n) {
    if (e->depth <= 0) {
        return CF_FALSE;
    }
    if (e->open[e->depth - 1] == '[') {
        if (e->some != CF_FALSE) {
            cfi_sink_put(e->out, ", ", 2u);
        }
    } else {
        if (name == NULL) {
            return CF_FALSE;
        }
        if ((e->some == CF_FALSE) && (e->depth > 1)) {
            cfi_sink_putc(e->out, '\n');
        }
        brace_indent(e, e->tables);
        if (brace_is_name(name, n) &&
            (((e->hcl != CF_FALSE) && (e->depth == 1)) || !brace_is_kept(name, n))) {
            cfi_sink_put(e->out, name, n);
        } else if (((e->hcl != CF_FALSE) && (e->depth == 1)) ||
                   !brace_text(e, name, n, CF_FALSE)) {
            return CF_FALSE;
        } else {
            /* it is quoted */
        }
        cfi_sink_put(e->out, " = ", 3u);
    }
    e->some = CF_TRUE;
    return CF_TRUE;
}

/* What stands behind one: a member's line ends. */
static void brace_trail(const brace_enc* e) {
    if ((e->depth > 0) && (e->open[e->depth - 1] == '{')) {
        cfi_sink_putc(e->out, '\n');
    }
}

static cf_bool brace_open(brace_enc* e, const char* name, size_t n, char mark) {
    if (e->depth >= e->most) {
        return CF_FALSE;
    }
    if (e->depth > 0) {
        if (!brace_lead(e, name, n)) {
            return CF_FALSE;
        }
        cfi_sink_putc(e->out, mark);
    }
    e->open[e->depth] = mark;
    ++e->depth;
    e->some = CF_FALSE;
    return CF_TRUE;
}

static cf_bool brace_enc_table(void* ctx, const char* name, size_t n) {
    brace_enc* const e = (brace_enc*)ctx;

    if (!brace_open(e, name, n, '{')) {
        return CF_FALSE;
    }
    ++e->tables;
    return CF_TRUE;
}

static cf_bool brace_enc_array(void* ctx, const char* name, size_t n) {
    brace_enc* const e = (brace_enc*)ctx;

    return (e->depth > 0) ? brace_open(e, name, n, '[') : CF_FALSE;
}

static cf_bool brace_enc_scalar(void* ctx, const char* name, size_t n,
                                const cf_value* v, cf_bool textual, const cf_loc* at) {
    brace_enc* const e = (brace_enc*)ctx;

    (void)at;
    if (cfi_value_nonfinite(v) || !brace_lead(e, name, n)) {
        return CF_FALSE;
    }
    if (v->type == CF_TYPE_NULL) {
        cfi_sink_put(e->out, "null", 4u);
    } else if (v->type == CF_TYPE_BOOL) {
        cfi_sink_puts(e->out, (v->u.b != CF_FALSE) ? "true" : "false");
    } else if (v->type != CF_TYPE_TEXT) {
        cfi_sink_value(e->out, v);
    } else if (textual == CFI_TEXTUAL_NUMBER) {
        if (!cfi_sink_literal(e->out, v->u.t.p, v->u.t.n)) {
            return CF_FALSE;
        }
    } else if (!brace_text(e, v->u.t.p, v->u.t.n,
                           ((e->head.flags & CF_ENCODE_ESCAPE_REFS) != 0u)
                               ? CF_TRUE
                               : CF_FALSE)) {
        return CF_FALSE;
    } else {
        /* it is written */
    }
    brace_trail(e);
    return CF_TRUE;
}

static cf_bool brace_enc_end(void* ctx) {
    brace_enc* const e = (brace_enc*)ctx;
    char             mark;

    if (e->depth <= 0) {
        return CF_FALSE;
    }
    --e->depth;
    mark = e->open[e->depth];
    if (mark == '[') {
        cfi_sink_putc(e->out, ']');
    } else {
        --e->tables;
        if (e->depth > 0) {
            if (e->some != CF_FALSE) {
                brace_indent(e, e->tables);
            }
            cfi_sink_putc(e->out, '}');
        }
    }
    brace_trail(e);
    e->some = CF_TRUE; /* the level around it has this one */
    return CF_TRUE;
}

static cf_bool brace_encoder(cf_sink* out, void* state, cf_doc_sink* sink,
                             cf_bool hcl) {
    brace_enc* const e = (brace_enc*)state;

    if ((e == NULL) || (sink == NULL)) {
        return CF_FALSE;
    }
    (void)memset(e, 0, sizeof *e);
    e->out  = out;
    e->open = e->own_open;
    e->most = CF_MAX_DEPTH;
    e->hcl  = hcl;

    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = brace_enc_table;
    sink->begin_array = brace_enc_array;
    sink->scalar      = brace_enc_scalar;
    sink->end         = brace_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

#if CF_WITH_HCL
cf_bool cfi_hcl_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    return brace_encoder(out, state, sink, CF_TRUE);
}
#endif

#if CF_WITH_HOCON
cf_bool cfi_hocon_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    return brace_encoder(out, state, sink, CF_FALSE);
}
#endif

size_t cfi_brace_enc_room(size_t most) {
    return most + 1u;
}

void cfi_brace_enc_deepen(void* state, void* room, size_t most) {
    brace_enc* const e = (brace_enc*)state;

    (void)memset(room, 0, cfi_brace_enc_room(most));
    e->open = (char*)room;
    e->most = (int)most;
}

#endif /* (CF_WITH_HCL || CF_WITH_HOCON) && CF_WITH_EMIT */
