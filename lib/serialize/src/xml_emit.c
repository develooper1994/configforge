/*
 * xml_emit.c - the writer of XML (D-308), linked only where CF_WITH_EMIT is on
 * (D-150); the codec's table is in xml.c with the reader. C89.
 *
 * The root is `config`. A table is an element, a value an element with text,
 * an array its name repeated. "#text", the first value of its table, is the
 * element's text, and the other values of that table are its attributes: an
 * attribute goes where the start tag ends, in the output, and nothing is
 * kept of a value; behind a text they are written after it and change places with it
 * once, at the table's end. A declaration, "xmlns" or "xmlns:p", is an attribute in
 * every table and comes before its other members, so a name's prefix is
 * looked for among those that are written (D-311).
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
#include "sink_internal.h"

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
    XE_ATTR   = 64, /* a table that has an attribute                 */
    XE_ASKS   = 128 /* a table whose name has a prefix that is not declared
                       above it: it may declare it itself            */
};

/* What the reader trims off either end of an element's text. */
static cf_bool xe_blank(char c) {
    return (c == ' ' || c == '\n' || c == '\t' || c == '\r') ? CF_TRUE : CF_FALSE;
}

static cf_bool xe_trimmed(const char* p, size_t n) {
    return (n == 0 || (!xe_blank(p[0]) && !xe_blank(p[n - 1]))) ? CF_TRUE : CF_FALSE;
}

/* Below this many bytes a look at each costs less than a scan by blocks does. */
#define XE_SHORT 16u

/* Whether the bytes are UTF-8 and every character of them is one XML has. */
static cf_bool xe_chars(const char* p, size_t n) {
    size_t   next = (n < XE_SHORT) ? n : 0u;
    size_t   gap  = XE_SHORT;
    unsigned high = 0u;
    size_t   i;

    i = 0u;
    if (n < XE_SHORT) { /* most are, and of ASCII */
        while ((i < n) && ((unsigned char)p[i] >= 0x20u) &&
               ((unsigned char)p[i] < 0x80u)) {
            ++i;
        }
        if (i == n) {
            return CF_TRUE;
        }
    }
    /* By blocks, and byte by byte behind each place where a scan stops. */
    for (; i < n; ++i) {
        unsigned char c;

        if (i >= next) {
            const size_t run = cfi_text_markup(&p[i], n - i, '<');

            gap = (run < XE_SHORT) ? (gap + gap) : XE_SHORT;
            if (run != 0u) {
                high = 0x80u; /* bytes past ASCII are not asked for there */
            }
            i += run;
            if (i >= n) {
                break;
            }
            next = i + gap;
        }
        c = (unsigned char)p[i];
        if ((c < 0x20u) && (c != '\t') && (c != '\n') && (c != '\r')) {
            return CF_FALSE;
        }
        if ((c == 0xEFu) && ((n - i) > 2u) && ((unsigned char)p[i + 1u] == 0xBFu) &&
            ((unsigned char)p[i + 2u] >= 0xBEu)) { /* U+FFFE and U+FFFF */
            return CF_FALSE;
        }
        high |= c;
    }
    if (high < 0x80u) {
        return CF_TRUE;
    }
    return (cf_text_utf8_valid(p, n) == n) ? CF_TRUE : CF_FALSE;
}

/* A name as the reader takes it back, and the length of its prefix where that has to
   be declared: 0 for a name with no colon and for the prefix `xml`. */
static cf_bool xe_name(const char* p, size_t n, size_t* pre) {
    const char* colon;

    *pre = 0u;
    if (p == NULL) {
        return CF_FALSE;
    }
    if (n != 0u && (cf_is_alpha((unsigned char)p[0]) || p[0] == '_') &&
        cfi_name_bare(p, n)) {
        return CF_TRUE; /* as nearly all are */
    }
    colon = (const char*)memchr(p, ':', n);
    if (colon != NULL) {
        const size_t k = (size_t)(colon - p);

        if (!cfi_xml_name_ok(p, k) || (k == 5u && memcmp(p, "xmlns", 5) == 0)) {
            return CF_FALSE;
        }
        if (k != 3u || memcmp(p, "xml", 3) != 0) {
            *pre = k;
        }
        p += k + 1u;
        n -= k + 1u;
    }
    return cfi_xml_name_ok(p, n);
}

/* Where the parts of the block are, for `most` levels (xml_internal.h). */
static unsigned xe_slots(const xml_enc* e) {
    return (2u * e->most) + 2u;
}

/* The bytes of XE_* of the frames, which stand before the path. */
CF_INLINE unsigned char* xe_is(const xml_enc* e) {
    return &((unsigned char*)e->path)[-(ptrdiff_t)xe_slots(e)];
}

/* The state's parts put into its block. */
static void xe_parts(xml_enc* e, void* block) {
    e->from = (cf_u16*)block;
    e->path = &((char*)block)[(size_t)xe_slots(e) * 3u];
}

/* The room of the open names: what a key may be, and past the build's levels
   eight bytes each, as CF_KEY_MAX has for its 32; from[] holds sixteen bits. */
static size_t xe_names(unsigned most) {
    const size_t names =
        (size_t)CF_KEY_MAX + (8u * ((size_t)most - (size_t)CF_MAX_DEPTH));

    return (names < (size_t)60000u) ? names : (size_t)60000u;
}

/* The path's bytes, the prefixes' with the names'. */
static size_t xe_size(const xml_enc* e) {
    return xe_names(e->most) + (2u * (size_t)e->most) + 8u;
}

/* The levels a value's element may be at. Past the build's number the reader counts
   the tables and gives their values one level more (cfi_depth_guard_sink), so what was
   read with a number is written with it. */
static unsigned xe_leaf(const xml_enc* e) {
#if CF_DEPTH_CEILING > CF_MAX_DEPTH
    return ((e->most > (unsigned)CF_MAX_DEPTH) &&
            (e->most < (unsigned)CF_DEPTH_CEILING))
               ? (e->most + 1u)
               : e->most;
#else
    return e->most;
#endif
}

/* What stands before a prefix that is kept: the frame, two bytes, and the length. */
#define XE_HEAD 3u

static unsigned xe_owner(const xml_enc* e) {
    return ((unsigned)(unsigned char)e->path[e->low] << 8) |
           (unsigned)(unsigned char)e->path[e->low + 1];
}

/* Whether an open element declares the prefix. */
static cf_bool xe_declared(const xml_enc* e, const char* pre, size_t n) {
    size_t i = e->low;

    while ((i + 2u) < xe_size(e)) {
        const size_t len = (size_t)(unsigned char)e->path[i + 2u];

        if (len == n && memcmp(e->path + i + XE_HEAD, pre, n) == 0) {
            return CF_TRUE;
        }
        i += len + XE_HEAD;
    }
    return CF_FALSE;
}

/* A name as the reader takes it back where no other declaration can follow. */
CF_INLINE cf_bool xe_known(const xml_enc* e, const char* p, size_t n) {
    size_t pre;

    return (xe_name(p, n, &pre) && (pre == 0u || xe_declared(e, p, pre))) ? CF_TRUE
                                                                          : CF_FALSE;
}

/* The declarations of the last table are over: its own name's prefix is one of them or
   one from above. */
CF_INLINE cf_bool xe_settled(const xml_enc* e) {
    const unsigned top = e->frames - 1u;

    if ((xe_is(e)[top] & XE_ASKS) == 0u) {
        return CF_TRUE;
    }
    xe_is(e)[top] ^= (unsigned char)XE_ASKS; /* it is set */
    return xe_known(e, e->path + e->from[top], e->plen - e->from[top]);
}

cf_bool cfi_xml_declares(const char* name, size_t n) {
    return (name != NULL && n >= 5u && memcmp(name, "xmlns", 5) == 0 &&
            (n == 5u || name[5] == ':'))
               ? CF_TRUE
               : CF_FALSE;
}

/* A text, escaped for an element or, with `attr`, for an attribute's value,
   where the reader makes a space of a blank that is written as itself. */
static void xe_escape(cf_sink* out, const char* p, size_t n, cf_bool attr,
                      cf_bool refs) {
    /* The scan stops at all that is escaped but a quote and a dollar sign: a text that
       has one where it counts goes byte by byte, and so do a short text and the bytes
       behind an escape, for where they stand close the scan's start would cost more. */
    size_t from = 0;
    size_t next = 0;
    size_t gap  = XE_SHORT;
    size_t i;

    if ((n < XE_SHORT) || (attr && memchr(p, '"', n) != NULL) ||
        (refs && memchr(p, '$', n) != NULL)) {
        next = n;
    }
    for (i = 0; i < n; ++i) {
        const char* as;
        size_t      len = 0u;

        if (i >= next) {
            const size_t run = cfi_text_markup(&p[i], n - i, '>');

            gap = (run < XE_SHORT) ? (gap + gap) : XE_SHORT;
            i += run;
            if (i >= n) {
                break;
            }
            next = i + gap;
        }
        if ((unsigned char)p[i] > (unsigned char)'>') {
            continue;
        }
        switch (p[i]) {
        case '&':
            as  = "&amp;";
            len = 5u;
            break;
        case '<':
            as  = "&lt;";
            len = 4u;
            break;
        case '>':
            as  = "&gt;";
            len = 4u;
            break;
        case '\r':
            as  = "&#13;";
            len = 5u;
            break;
        case '"':
            as  = attr ? "&quot;" : NULL;
            len = 6u;
            break;
        case '\n':
            as  = attr ? "&#10;" : NULL;
            len = 5u;
            break;
        case '\t':
            as  = attr ? "&#9;" : NULL;
            len = 4u;
            break;
        case '$': /* "${" is written "$${": one '$' more, before it */
            if (refs && i + 1u < n && p[i + 1u] == '{') {
                cf_sink_write(out, p + from, i - from);
                cfi_sink_putc(out, '$');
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
            cfi_sink_put(out, as, len);
            from = i + 1u;
        }
    }
    cf_sink_write(out, p + from, n - from);
}

static void xe_attribute(cf_sink* out, const char* name, size_t n, const char* p,
                         size_t len, cf_bool refs) {
    cfi_sink_putc(out, ' ');
    cfi_sink_put(out, name, n);
    cfi_sink_puts(out, "=\"");
    xe_escape(out, p, len, CF_TRUE, refs);
    cfi_sink_putc(out, '"');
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

static void xe_turn(char* p, size_t n) {
    size_t i;

    for (i = 0; i < n / 2u; ++i) {
        const char c = p[i];

        p[i]          = p[n - 1u - i];
        p[n - 1u - i] = c;
    }
}

/* The attributes behind the text, if any, put at the mark and the text behind them:
   each turned about, and then both together. */
static void xe_settle(xml_enc* e) {
    if (e->tail != 0u) {
        const size_t text = e->tail - e->mark;
        const size_t more = e->out->len - e->tail;

        if (e->out->buf != NULL && e->out->cap > 0) {
            char* const p = e->out->buf + e->mark;

            xe_turn(p, text);
            xe_turn(p + text, more);
            xe_turn(p, text + more);
        }
        e->mark += more;
        e->tail = 0u;
    }
}

/* An attribute of the last table. Behind a text it is only written, or each would move
   all of it; where the room ends each is put in its place, for the buffer to hold the
   beginning of the document. */
static void xe_add(xml_enc* e, const char* name, size_t n, const char* p, size_t len,
                   cf_bool refs) {
    cf_sink* const out = e->out;
    cf_sink        size;

    if ((xe_is(e)[e->frames - 1u] & XE_TEXT) == 0u) {
        xe_insert(e, name, n, p, len, refs);
        return;
    }
    cf_sink_init(&size, NULL, 0);
    xe_attribute(&size, name, n, p, len, refs);
    if (out->buf == NULL || out->cap == 0u ||
        (out->len < out->cap && size.len < out->cap - out->len)) {
        if (e->tail == 0u) {
            e->tail = out->len;
        }
        xe_attribute(out, name, n, p, len, refs);
    } else {
        xe_settle(e);
        xe_insert(e, name, n, p, len, refs);
    }
}

/* A new line at the indentation of an element with `level` above it. */
static void xe_line(xml_enc* e, unsigned level) {
    if ((e->head.flags & CF_ENCODE_COMPACT) == 0u) {
        cfi_sink_putc(e->out, '\n');
        cfi_sink_indent(e->out, level);
    }
}

static void xe_tag(xml_enc* e, cf_bool end, const char* name, size_t n) {
    cfi_sink_putc(e->out, '<');
    if (end) {
        cfi_sink_putc(e->out, '/');
    }
    cfi_sink_put(e->out, name, n);
    cfi_sink_putc(e->out, '>');
}

/* A frame, with a name of its own where `name` is not NULL. */
static void xe_push(xml_enc* e, const char* name, size_t n, unsigned is) {
    e->from[e->frames] =
        (cf_u16)((name != NULL || e->frames == 0u) ? e->plen : e->from[e->frames - 1u]);
    xe_is(e)[e->frames++] = (unsigned char)is;
    if (name != NULL) {
        memcpy(e->path + e->plen, name, n);
        e->plen += (unsigned)n;
    }
}

/* Whether there is room for a name of `n` bytes, or prefix, below the open ones. */
static cf_bool xe_room(const xml_enc* e, size_t n) {
    return (n < xe_names(e->most) - e->plen && n <= e->low - e->plen) ? CF_TRUE
                                                                      : CF_FALSE;
}

/* A declaration of the last table, whose start tag is the last thing written but for
   its text and its other attributes. */
static cf_bool xe_declare(xml_enc* e, const char* name, size_t n, const char* p,
                          size_t len, cf_bool refs) {
    unsigned char* const is = &xe_is(e)[e->frames - 1u];

    if ((*is & (XE_HOLDS | XE_TEXT)) == XE_HOLDS) {
        return CF_FALSE;
    }
    if (n > 5u) {
        const char* const pre = name + 6;
        const size_t      k   = n - 6u;

        if (len == 0u || !cfi_xml_name_ok(pre, k) ||
            (k == 5u && memcmp(pre, "xmlns", 5) == 0)) {
            return CF_FALSE;
        }
        if (!xe_declared(e, pre, k)) {
            if (k > 255u || !xe_room(e, k + XE_HEAD)) {
                return CF_FALSE;
            }
            e->low -= (unsigned)(k + XE_HEAD);
            e->path[e->low]     = (char)(unsigned char)(e->frames >> 8);
            e->path[e->low + 1] = (char)(unsigned char)(e->frames & 0xFFu);
            e->path[e->low + 2] = (char)(unsigned char)k;
            memcpy(e->path + e->low + XE_HEAD, pre, k);
        }
    }
    if ((*is & (XE_TEXT | XE_ATTR)) == 0u) {
        e->mark = e->out->len - 1u;
    }
    xe_add(e, name, n, p, len, refs);
    *is |= XE_ATTR;
    return CF_TRUE;
}

/* The name is not looked at in an array, nor for the document. */
static cf_bool xe_table(void* ctx, const char* name, size_t n) {
    xml_enc* e = (xml_enc*)ctx;
    unsigned top;
    size_t   pre;

    if (e->frames == 0u) {
        cfi_sink_puts(e->out, "<config>");
        xe_push(e, NULL, 0u, 0u);
        e->level = 1u;
        return CF_TRUE;
    }
    top = e->frames - 1u;
    if ((xe_is(e)[top] & XE_TEXT) != 0u || e->level >= e->most ||
        e->frames >= xe_slots(e) || !xe_settled(e)) {
        return CF_FALSE;
    }
    if ((xe_is(e)[top] & XE_ARRAY) != 0u) {
        xe_push(e, NULL, 0u, XE_MEMBER);
    } else if (xe_name(name, n, &pre) && xe_room(e, n)) {
        xe_is(e)[top] |= XE_HOLDS;
        xe_push(e, name, n, 0u);
    } else {
        return CF_FALSE;
    }
    name = e->path + e->from[top + 1u];
    n    = e->plen - e->from[top + 1u];
    if (!xe_known(e, name, n)) {
        xe_is(e)[top + 1u] |= XE_ASKS;
    }
    xe_line(e, e->level);
    xe_tag(e, CF_FALSE, name, n);
    ++e->level;
    return CF_TRUE;
}

static cf_bool xe_array(void* ctx, const char* name, size_t n) {
    xml_enc* e = (xml_enc*)ctx;
    unsigned top;
    size_t   pre;

    if (e->frames == 0u) {
        return CF_FALSE;
    }
    top = e->frames - 1u;
    if ((xe_is(e)[top] & (XE_ARRAY | XE_TEXT)) != 0u || e->frames >= xe_slots(e) ||
        !xe_settled(e) || !xe_name(name, n, &pre) || !xe_room(e, n)) {
        return CF_FALSE;
    }
    xe_is(e)[top] |= XE_HOLDS;
    xe_push(e, name, n, XE_ARRAY);
    return CF_TRUE;
}

/* One element more of the array in the frame `at`. */
static void xe_count(const xml_enc* e, unsigned at) {
    if ((xe_is(e)[at] & XE_ARRAY) != 0u) {
        xe_is(e)[at] |=
            (unsigned char)(((xe_is(e)[at] & XE_ONE) != 0u) ? XE_TWO : XE_ONE);
    }
}

static cf_bool xe_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* at) {
    xml_enc*       e = (xml_enc*)ctx;
    char           tmp[CF_VALUE_TEXT_MAX];
    const char*    p   = tmp;
    size_t         len = 4u;
    cf_bool        refs;
    unsigned       top;
    unsigned char* is; /* the top frame's */

    (void)textual;
    (void)at;
    if (e->frames == 0u || cfi_value_nonfinite(v)) {
        return CF_FALSE;
    }
    top  = e->frames - 1u;
    is   = &xe_is(e)[top];
    refs = ((e->head.flags & CF_ENCODE_ESCAPE_REFS) != 0u) ? CF_TRUE : CF_FALSE;
    if (v->type == CF_TYPE_TEXT) {
        p   = v->u.t.p;
        len = v->u.t.n;
    } else if (v->type == CF_TYPE_NULL) {
        p = "null";
    } else {
        len = cf_value_to_text(v, tmp, sizeof tmp);
    }
    if ((p != tmp) && !xe_chars(p, len)) {
        return CF_FALSE;
    }

    if ((*is & XE_ARRAY) == 0u) {
        if (n == 5u && name != NULL && memcmp(name, "#text", 5) == 0) {
            /* First in its table, so the start tag is the last thing
               written. */
            if ((*is & (XE_HOLDS | XE_ATTR)) != 0u || len == 0u ||
                !xe_trimmed(p, len)) {
                return CF_FALSE;
            }
            e->mark = e->out->len - 1u;
            xe_escape(e->out, p, len, CF_FALSE, refs);
            *is |= XE_TEXT | XE_HOLDS;
            return CF_TRUE;
        }
        if (cfi_xml_declares(name, n)) {
            return xe_declare(e, name, n, p, len, refs);
        }
        if (!xe_settled(e)) {
            return CF_FALSE;
        }
        if ((*is & XE_TEXT) != 0u) {
            if (!xe_known(e, name, n)) {
                return CF_FALSE;
            }
            xe_add(e, name, n, p, len, refs);
            *is |= XE_ATTR;
            return CF_TRUE;
        }
        if (!xe_room(e, n)) {
            return CF_FALSE;
        }
    } else {
        name = e->path + e->from[top];
        n    = e->plen - e->from[top];
    }
    if (!xe_known(e, name, n)) {
        return CF_FALSE;
    }
    if (e->level >= xe_leaf(e) || !xe_trimmed(p, len)) {
        return CF_FALSE;
    }
    xe_line(e, e->level);
    xe_tag(e, CF_FALSE, name, n);
    if (p == tmp) {
        cf_sink_write(e->out, p, len); /* a number or a boolean */
    } else {
        xe_escape(e->out, p, len, CF_FALSE, refs);
    }
    xe_tag(e, CF_TRUE, name, n);
    *is |= XE_HOLDS;
    xe_count(e, top);
    return CF_TRUE;
}

static cf_bool xe_end(void* ctx) {
    xml_enc*    e = (xml_enc*)ctx;
    unsigned    top;
    unsigned    is;
    const char* name;
    size_t      n;

    if (e->frames == 0u || !xe_settled(e)) {
        return CF_FALSE;
    }
    while ((e->low + XE_HEAD) <= xe_size(e) && xe_owner(e) == e->frames) {
        e->low += (unsigned)(unsigned char)e->path[e->low + 2] + XE_HEAD;
    }
    top  = --e->frames;
    is   = xe_is(e)[top];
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
        xe_settle(e);
        /* Without an attribute the reader gives the text as the value. */
        if ((is & XE_ATTR) == 0u) {
            return CF_FALSE;
        }
    } else if ((is & XE_HOLDS) != 0u) {
        xe_line(e, e->level);
    } else if ((is & XE_ATTR) == 0u && top != 0u) {
        return CF_FALSE; /* the reader takes an empty element for a text */
    } else {
        /* declarations alone, which have no text to give, or an empty document */
    }
    xe_tag(e, CF_TRUE, name, n);
    if (top != 0u) {
        xe_count(e, top - 1u);
    } else if ((e->head.flags & CF_ENCODE_COMPACT) == 0u) {
        cfi_sink_putc(e->out, '\n');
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
    e->out  = out;
    e->most = (unsigned)CF_MAX_DEPTH;
    xe_parts(e, e->own);
    e->low = (unsigned)xe_size(e);

    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = xe_table;
    sink->begin_array = xe_array;
    sink->scalar      = xe_scalar;
    sink->end         = xe_end;
    sink->ctx         = e;
    return CF_TRUE;
}

size_t cfi_xml_enc_room(size_t most) {
    xml_enc e;

    e.most = (unsigned)most;
    return ((size_t)xe_slots(&e) * 3u) + xe_size(&e);
}

void cfi_xml_enc_deepen(void* state, void* room, size_t most) {
    xml_enc* const e = (xml_enc*)state;

    (void)memset(room, 0, cfi_xml_enc_room(most));
    e->most = (unsigned)most;
    xe_parts(e, room);
    e->low = (unsigned)xe_size(e);
}

#endif /* CF_WITH_XML && CF_WITH_EMIT */
