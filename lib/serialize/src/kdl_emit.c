/*
 * kdl_emit.c - the writer of KDL 2, linked only where CF_WITH_EMIT is on (D-150); the
 * codec's table is in kdl.c with the reader. C89.
 *
 * The reader's projection (D-146) the other way: a key is a node, a value its one
 * argument, an array of values its arguments, a table the nodes in its block.
 *
 *     port 8080
 *     ports 80 443
 *     server {
 *         host "a"
 *     }
 *
 * What would be read as another value is refused: an array of one value, which is that
 * value; an array of none and a table of none, which are null; and an array of tables
 * or of arrays, which has no form.
 */

#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"
#include "kdl_internal.h"
#include "number_internal.h"
#include "sink_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_KDL && CF_WITH_EMIT

/* The letter after the backslash for an ASCII character that a quoted text cannot have
   as it is, or 0 for one that has no letter. */
static char kdl_letter(char c) {
    char to;

    switch (c) {
    case '\b':
        to = 'b';
        break;
    case '\t':
        to = 't';
        break;
    case '\n':
        to = 'n';
        break;
    case '\f':
        to = 'f';
        break;
    case '\r':
        to = 'r';
        break;
    case '"':
    case '\\':
        to = c;
        break;
    default:
        to = '\0';
        break;
    }
    return to;
}

/* Whether a character past ASCII may stand in a quoted text only as an escape: the line
   ends, and what no document may have (kdl.c, kd_newline and kd_is_forbidden). */
static cf_bool kdl_is_escaped(cf_u32 cp) {
    return ((cp == 0x85u) || (cp == 0x200Eu) || (cp == 0x200Fu) ||
            ((cp >= 0x2028u) && (cp <= 0x202Eu)) ||
            ((cp >= 0x2066u) && (cp <= 0x2069u)) || (cp == 0xFEFFu))
               ? CF_TRUE
               : CF_FALSE;
}

/* `\u{85}`, of a character below U+10000. */
static void kdl_hex(cf_sink* out, cf_u32 cp) {
    static const char hex[] = "0123456789abcdef";
    unsigned          shift = 12u;

    while ((shift != 0u) && ((cp >> shift) == 0u)) {
        shift -= 4u;
    }
    cfi_sink_put(out, "\\u{", 3u);
    for (;;) {
        cfi_sink_putc(out, hex[(cp >> shift) & 15u]);
        if (shift == 0u) {
            break;
        }
        shift -= 4u;
    }
    cfi_sink_putc(out, '}');
}

static void kdl_quoted(cf_sink* out, const char* p, size_t n) {
    size_t from = 0u;
    size_t i    = 0u;

    cfi_sink_putc(out, '"');
    while (i < n) {
        cf_u32 cp  = 0u;
        size_t len = 1u;

        i += cf_text_plain_ascii(&p[i], n - i, '"');
        if (i >= n) {
            break;
        }
        if ((unsigned char)p[i] >= 0x80u) {
            len = cf_text_utf8_decode(&p[i], &p[n], &cp);
            if (kdl_is_escaped(cp) != CF_FALSE) {
                cfi_sink_put(out, &p[from], i - from);
                kdl_hex(out, cp);
                from = i + len;
            }
        } else {
            const char to = kdl_letter(p[i]);

            cfi_sink_put(out, &p[from], i - from);
            if (to != '\0') {
                cfi_sink_putc(out, '\\');
                cfi_sink_putc(out, to);
            } else {
                kdl_hex(out, (cf_u32)(unsigned char)p[i]);
            }
            from = i + 1u;
        }
        i += len;
    }
    cfi_sink_put(out, &p[from], n - from);
    cfi_sink_putc(out, '"');
}

/* Whether the name is written without quotes: a letter or '_' and then what
   cfi_name_bare takes, and no word that KDL keeps to its keywords. */
static cf_bool kdl_is_bare(const char* p, size_t n) {
    static const char* const kept[] = {"true", "false", "null", "inf", "nan"};
    size_t                   i;

    if ((n == 0u) || (*p == '-') || ((*p >= '0') && (*p <= '9')) ||
        !cfi_name_bare(p, n)) {
        return CF_FALSE;
    }
    for (i = 0u; i < (sizeof kept / sizeof kept[0]); ++i) {
        if ((strlen(kept[i]) == n) && (memcmp(kept[i], p, n) == 0)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The node of the member that is named, on a line of its own. */
static cf_bool kdl_node(kdl_enc* e, const char* name, size_t n) {
    int i;

    if ((e->depth <= 0) || (e->array != CF_FALSE) || (name == NULL) ||
        (cf_text_utf8_valid(name, n) != n)) {
        return CF_FALSE;
    }
    for (i = 1; i < e->depth; ++i) {
        cfi_sink_put(e->out, "    ", 4u);
    }
    if (kdl_is_bare(name, n) != CF_FALSE) {
        cfi_sink_put(e->out, name, n);
    } else {
        kdl_quoted(e->out, name, n);
    }
    e->some = CF_TRUE;
    return CF_TRUE;
}

static cf_bool kdl_enc_table(void* ctx, const char* name, size_t n) {
    kdl_enc* const e = (kdl_enc*)ctx;

    if (e->depth >= e->most) {
        return CF_FALSE;
    }
    if (e->depth > 0) {
        if (!kdl_node(e, name, n)) {
            return CF_FALSE;
        }
        cfi_sink_put(e->out, " {\n", 3u);
    }
    ++e->depth;
    e->some = CF_FALSE;
    return CF_TRUE;
}

static cf_bool kdl_enc_array(void* ctx, const char* name, size_t n) {
    kdl_enc* const e = (kdl_enc*)ctx;

    if ((e->depth >= e->most) || !kdl_node(e, name, n)) {
        return CF_FALSE;
    }
    e->array = CF_TRUE;
    e->args  = 0u;
    return CF_TRUE;
}

/* The value as an argument. */
static cf_bool kdl_argument(cf_sink* out, const cf_value* v, cf_bool textual) {
    cfi_sink_putc(out, ' ');
    switch (v->type) {
    case CF_TYPE_TEXT:
        if (textual == CFI_TEXTUAL_NUMBER) {
            return cfi_sink_literal(out, v->u.t.p, v->u.t.n);
        }
        if (cf_text_utf8_valid(v->u.t.p, v->u.t.n) != v->u.t.n) {
            return CF_FALSE;
        }
        kdl_quoted(out, v->u.t.p, v->u.t.n);
        break;
    case CF_TYPE_NULL:
        cfi_sink_put(out, "#null", 5u);
        break;
    case CF_TYPE_BOOL:
        cfi_sink_puts(out, (v->u.b != CF_FALSE) ? "#true" : "#false");
        break;
    case CF_TYPE_INT:
    case CF_TYPE_REAL:
        if (cfi_value_nonfinite(v)) {
            cfi_sink_putc(out, '#'); /* #inf, #-inf, #nan */
        }
        cfi_sink_value(out, v);
        break;
    }
    return CF_TRUE;
}

static cf_bool kdl_enc_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                              cf_bool textual, const cf_loc* at) {
    kdl_enc* const e = (kdl_enc*)ctx;

    (void)at;
    if (e->array != CF_FALSE) {
        ++e->args;
        return kdl_argument(e->out, v, textual);
    }
    if (!kdl_node(e, name, n) || !kdl_argument(e->out, v, textual)) {
        return CF_FALSE;
    }
    cfi_sink_putc(e->out, '\n');
    return CF_TRUE;
}

static cf_bool kdl_enc_end(void* ctx) {
    kdl_enc* const e = (kdl_enc*)ctx;

    if (e->array != CF_FALSE) {
        e->array = CF_FALSE;
        cfi_sink_putc(e->out, '\n');
        return (e->args > 1u) ? CF_TRUE : CF_FALSE;
    }
    if ((e->depth <= 0) || ((e->some == CF_FALSE) && (e->depth > 1))) {
        return CF_FALSE;
    }
    --e->depth;
    if (e->depth > 0) {
        int i;

        for (i = 1; i < e->depth; ++i) {
            cfi_sink_put(e->out, "    ", 4u);
        }
        cfi_sink_put(e->out, "}\n", 2u);
    }
    e->some = CF_TRUE; /* the table around it has this one */
    return CF_TRUE;
}

cf_bool cfi_kdl_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    kdl_enc* const e = (kdl_enc*)state;

    if ((e == NULL) || (sink == NULL)) {
        return CF_FALSE;
    }
    (void)memset(e, 0, sizeof *e);
    e->out  = out;
    e->most = CF_MAX_DEPTH;

    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = kdl_enc_table;
    sink->begin_array = kdl_enc_array;
    sink->scalar      = kdl_enc_scalar;
    sink->end         = kdl_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

/* A level needs no room, so there is none to take. */
void cfi_kdl_enc_deepen(void* state, void* room, size_t most) {
    kdl_enc* const e = (kdl_enc*)state;

    (void)room;
    e->most = (int)most;
}

#endif /* CF_WITH_KDL && CF_WITH_EMIT */
