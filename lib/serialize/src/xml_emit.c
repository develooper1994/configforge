/*
 * xml_emit.c - the writer of XML (D-308), linked only where CF_WITH_EMIT is on
 * (D-150); the codec's table is in xml.c with the reader. C89.
 *
 * The root is `config`. A table is an element, a value an element with text,
 * an array its name repeated. "#text", the first value of its table, is the
 * element's text, and the other values of that table are its attributes: an
 * attribute is put where the start tag ends, in the output, and nothing is
 * kept of a value.
 *
 * What the reader would not give back is refused. An array's length and
 * whether a table holds anything are known at its end, so those are refused
 * there; a refused end still closes what it ends.
 */

#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"
#include "number_internal.h"
#include "xml_internal.h"

#include <string.h>
#include <stddef.h>

#if CF_WITH_XML && CF_WITH_EMIT

/* What is known of a frame. */
enum {
    XE_ARRAY  = 1,
    XE_MEMBER = 2,  /* a table in an array                           */
    XE_HOLDS  = 4,  /* a table that has a child, a value or a text   */
    XE_ONE    = 8,  /* an array with an element                      */
    XE_TWO    = 16, /* an array with two or more                     */
    XE_TEXT   = 32, /* a table whose text is written                 */
    XE_ATTR   = 64  /* and that has an attribute                     */
};

/* What the reader trims off either end of an element's text. */
static cf_bool xe_blank(char c) {
    return (c == ' ' || c == '\n' || c == '\t' || c == '\r') ? CF_TRUE : CF_FALSE;
}

static cf_bool xe_trimmed(const char* p, size_t n) {
    return (n == 0 || (!xe_blank(p[0]) && !xe_blank(p[n - 1]))) ? CF_TRUE : CF_FALSE;
}

/* Whether the bytes are UTF-8 and every character of them is one XML has. */
static cf_bool xe_chars(const char* p, size_t n) {
    unsigned high = 0u;
    size_t   i;

    for (i = 0; i < n; ++i) {
        const unsigned char c = (unsigned char)p[i];

        if (c < 0x20u && c != '\t' && c != '\n' && c != '\r') {
            return CF_FALSE;
        }
        high |= c;
    }
    if (high < 0x80u) {
        return CF_TRUE;
    }
    if (cf_text_utf8_valid(p, n) != n) {
        return CF_FALSE;
    }
    for (i = 0; i + 2u < n; ++i) { /* U+FFFE and U+FFFF */
        if ((unsigned char)p[i] == 0xEFu && (unsigned char)p[i + 1u] == 0xBFu &&
            (unsigned char)p[i + 2u] >= 0xBEu) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* A name as the reader takes it back: one with no colon, or one whose prefix
   is `xml`, the only one that needs no declaration. Another prefix is declared
   by an attribute, which a value is not. */
static cf_bool xe_name(const char* p, size_t n) {
    if (p == NULL) {
        return CF_FALSE;
    }
    if (n > 4u && memcmp(p, "xml:", 4) == 0) {
        p += 4;
        n -= 4u;
    }
    return cfi_xml_name_ok(p, n);
}

/* A text, escaped for an element or, with `attr`, for an attribute's value,
   where the reader makes a space of a blank that is written as itself. */
static void xe_escape(cf_sink* out, const char* p, size_t n, cf_bool attr,
                      cf_bool refs) {
    size_t from = 0;
    size_t i;

    for (i = 0; i < n; ++i) {
        const char* as;

        if ((unsigned char)p[i] > (unsigned char)'>') {
            continue;
        }
        switch (p[i]) {
        case '&':
            as = "&amp;";
            break;
        case '<':
            as = "&lt;";
            break;
        case '>':
            as = "&gt;";
            break;
        case '\r':
            as = "&#13;";
            break;
        case '"':
            as = attr ? "&quot;" : NULL;
            break;
        case '\n':
            as = attr ? "&#10;" : NULL;
            break;
        case '\t':
            as = attr ? "&#9;" : NULL;
            break;
        case '$': /* "${" is written "$${": one '$' more, before it */
            if (refs && i + 1u < n && p[i + 1u] == '{') {
                cf_sink_write(out, p + from, i - from);
                cf_sink_putc(out, '$');
                from = i;
            }
            as = NULL;
            break;
        default:
            as = NULL;
            break;
        }
        if (as != NULL) {
            cf_sink_write(out, p + from, i - from);
            cf_sink_puts(out, as);
            from = i + 1u;
        }
    }
    cf_sink_write(out, p + from, n - from);
}

static void xe_attribute(cf_sink* out, const char* name, size_t n, const char* p,
                         size_t len, cf_bool refs) {
    cf_sink_putc(out, ' ');
    cf_sink_write(out, name, n);
    cf_sink_puts(out, "=\"");
    xe_escape(out, p, len, CF_TRUE, refs);
    cf_sink_putc(out, '"');
}

/* The attribute put at the mark, what follows it moved up. A buffer too short
   holds the beginning of the document before and after. */
static void xe_insert(xml_enc* e, const char* name, size_t n, const char* p, size_t len,
                      cf_bool refs) {
    cf_sink* const out = e->out;
    cf_sink        hole;
    size_t         k;

    cf_sink_init(&hole, NULL, 0);
    xe_attribute(&hole, name, n, p, len, refs);
    k = hole.len;
    if (out->buf != NULL && out->cap > 0) {
        const size_t limit = out->cap - 1u;
        const size_t end   = (out->len < limit) ? out->len : limit;

        if (e->mark < end && k < limit - e->mark) {
            size_t moved = end - e->mark;

            if (moved > limit - e->mark - k) {
                moved = limit - e->mark - k;
            }
            memmove(out->buf + e->mark + k, out->buf + e->mark, moved);
        }
    }
    hole     = *out;
    hole.len = e->mark;
    xe_attribute(&hole, name, n, p, len, refs);
    out->len += k;
    e->mark += k;
}

/* A new line at the indentation of an element with `level` above it. */
static void xe_line(xml_enc* e, unsigned level) {
    if ((e->head.flags & CF_ENCODE_COMPACT) == 0u) {
        cf_sink_putc(e->out, '\n');
        for (; level > 0u; --level) {
            cf_sink_puts(e->out, "  ");
        }
    }
}

static void xe_tag(xml_enc* e, const char* open, const char* name, size_t n) {
    cf_sink_puts(e->out, open);
    cf_sink_write(e->out, name, n);
    cf_sink_putc(e->out, '>');
}

/* A frame, with a name of its own where `name` is not NULL. */
static void xe_push(xml_enc* e, const char* name, size_t n, unsigned is) {
    e->from[e->frames] =
        (cf_u16)((name != NULL || e->frames == 0u) ? e->plen : e->from[e->frames - 1u]);
    e->is[e->frames++] = (unsigned char)is;
    if (name != NULL) {
        memcpy(e->path + e->plen, name, n);
        e->plen += n;
    }
}

/* Whether a name of `n` bytes is one the reader takes and there is room for. */
static cf_bool xe_new_name(const xml_enc* e, const char* name, size_t n) {
    return (xe_name(name, n) && n < sizeof e->path - e->plen) ? CF_TRUE : CF_FALSE;
}

/* The name is not looked at in an array, nor for the document. */
static cf_bool xe_table(void* ctx, const char* name, size_t n) {
    xml_enc* e = (xml_enc*)ctx;
    unsigned top;

    if (e->frames == 0u) {
        cf_sink_puts(e->out, "<config>");
        xe_push(e, NULL, 0u, 0u);
        e->level = 1u;
        return CF_TRUE;
    }
    top = e->frames - 1u;
    if ((e->is[top] & XE_TEXT) != 0u || e->level >= (unsigned)CF_MAX_DEPTH ||
        e->frames >= (unsigned)XE_FRAMES) {
        return CF_FALSE;
    }
    if ((e->is[top] & XE_ARRAY) != 0u) {
        xe_push(e, NULL, 0u, XE_MEMBER);
    } else if (xe_new_name(e, name, n)) {
        e->is[top] |= XE_HOLDS;
        xe_push(e, name, n, 0u);
    } else {
        return CF_FALSE;
    }
    xe_line(e, e->level);
    xe_tag(e, "<", e->path + e->from[top + 1u], e->plen - e->from[top + 1u]);
    ++e->level;
    return CF_TRUE;
}

static cf_bool xe_array(void* ctx, const char* name, size_t n) {
    xml_enc* e = (xml_enc*)ctx;
    unsigned top;

    if (e->frames == 0u) {
        return CF_FALSE;
    }
    top = e->frames - 1u;
    if ((e->is[top] & (XE_ARRAY | XE_TEXT)) != 0u || e->frames >= (unsigned)XE_FRAMES ||
        !xe_new_name(e, name, n)) {
        return CF_FALSE;
    }
    e->is[top] |= XE_HOLDS;
    xe_push(e, name, n, XE_ARRAY);
    return CF_TRUE;
}

/* One element more of the array in the frame `at`. */
static void xe_count(xml_enc* e, unsigned at) {
    if ((e->is[at] & XE_ARRAY) != 0u) {
        e->is[at] |= (unsigned char)(((e->is[at] & XE_ONE) != 0u) ? XE_TWO : XE_ONE);
    }
}

static cf_bool xe_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* at) {
    xml_enc*    e = (xml_enc*)ctx;
    char        tmp[CF_VALUE_TEXT_MAX];
    const char* p   = tmp;
    size_t      len = 4u;
    cf_bool     refs;
    unsigned    top;

    (void)textual;
    (void)at;
    if (e->frames == 0u || cfi_value_nonfinite(v)) {
        return CF_FALSE;
    }
    top  = e->frames - 1u;
    refs = ((e->head.flags & CF_ENCODE_ESCAPE_REFS) != 0u) ? CF_TRUE : CF_FALSE;
    if (v->type == CF_TYPE_TEXT) {
        p   = v->u.t.p;
        len = v->u.t.n;
    } else if (v->type == CF_TYPE_NULL) {
        p = "null";
    } else {
        len = cf_value_to_text(v, tmp, sizeof tmp);
    }
    if (!xe_chars(p, len)) {
        return CF_FALSE;
    }

    if ((e->is[top] & XE_ARRAY) == 0u) {
        if (n == 5u && name != NULL && memcmp(name, "#text", 5) == 0) {
            /* First in its table, so the start tag is the last thing
               written. */
            if ((e->is[top] & XE_HOLDS) != 0u || len == 0u || !xe_trimmed(p, len)) {
                return CF_FALSE;
            }
            e->mark = e->out->len - 1u;
            xe_escape(e->out, p, len, CF_FALSE, refs);
            e->is[top] |= XE_TEXT | XE_HOLDS;
            return CF_TRUE;
        }
        if ((e->is[top] & XE_TEXT) != 0u) {
            if (!xe_name(name, n)) {
                return CF_FALSE;
            }
            xe_insert(e, name, n, p, len, refs);
            e->is[top] |= XE_ATTR;
            return CF_TRUE;
        }
        if (!xe_new_name(e, name, n)) {
            return CF_FALSE;
        }
    } else {
        name = e->path + e->from[top];
        n    = e->plen - e->from[top];
    }
    if (e->level >= (unsigned)CF_MAX_DEPTH || !xe_trimmed(p, len)) {
        return CF_FALSE;
    }
    xe_line(e, e->level);
    xe_tag(e, "<", name, n);
    xe_escape(e->out, p, len, CF_FALSE, refs);
    xe_tag(e, "</", name, n);
    e->is[top] |= XE_HOLDS;
    xe_count(e, top);
    return CF_TRUE;
}

static cf_bool xe_end(void* ctx) {
    xml_enc*    e = (xml_enc*)ctx;
    unsigned    top;
    unsigned    is;
    const char* name;
    size_t      n;

    if (e->frames == 0u) {
        return CF_FALSE;
    }
    top  = --e->frames;
    is   = e->is[top];
    name = e->path + e->from[top];
    n    = e->plen - e->from[top];
    if ((is & XE_MEMBER) == 0u) {
        e->plen = e->from[top];
    }
    if ((is & XE_ARRAY) != 0u) {
        return ((is & XE_TWO) != 0u) ? CF_TRUE : CF_FALSE;
    }
    --e->level;
    if (top == 0u) {
        name = "config";
        n    = 6u;
    }
    if ((is & XE_TEXT) != 0u) {
        /* Without an attribute the reader gives the text as the value. */
        if ((is & XE_ATTR) == 0u) {
            return CF_FALSE;
        }
    } else if ((is & XE_HOLDS) != 0u) {
        xe_line(e, e->level);
    } else if (top != 0u) {
        return CF_FALSE; /* the reader takes an empty element for a text */
    } else {
        /* an empty document */
    }
    xe_tag(e, "</", name, n);
    if (top != 0u) {
        xe_count(e, top - 1u);
    } else if ((e->head.flags & CF_ENCODE_COMPACT) == 0u) {
        cf_sink_putc(e->out, '\n');
    } else {
        /* every other case needs nothing */
    }
    return CF_TRUE;
}

cf_bool cfi_xml_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    xml_enc* e = (xml_enc*)state;

    if (e == NULL || sink == NULL) {
        return CF_FALSE;
    }
    memset(e, 0, sizeof *e);
    e->out = out;

    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = xe_table;
    sink->begin_array = xe_array;
    sink->scalar      = xe_scalar;
    sink->end         = xe_end;
    sink->ctx         = e;
    return CF_TRUE;
}

#endif /* CF_WITH_XML && CF_WITH_EMIT */
