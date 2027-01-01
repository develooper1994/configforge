/*
 * plist_xml_emit.c - the writer of Apple's property list as XML, linked only where
 * CF_WITH_EMIT is on (D-150); the codec's table is in plist_xml.c with the reader. C89.
 *
 * The bytes are those that Python's plistlib writes: Apple's document type, a tab a
 * level below the top, an empty container as one tag. XML has no form for a control
 * character and the property list none for a null, so both are refused.
 */

#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"
#include "plist_internal.h"
#include "sink_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_PLIST && CF_WITH_EMIT

static const char px_prolog[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
    "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
    "<plist version=\"1.0\">\n";

/* Whether every character of it is one that XML has. */
static cf_bool px_writable(const char* p, size_t n) {
    size_t i;

    for (i = 0u; i < n; ++i) {
        const unsigned char c = (unsigned char)p[i];

        if ((c < 0x20u) && (c != 0x09u) && (c != 0x0Au) && (c != 0x0Du)) {
            return CF_FALSE;
        }
        if ((c == 0xEFu) && ((n - i) > 2u) && ((unsigned char)p[i + 1u] == 0xBFu) &&
            ((unsigned char)p[i + 2u] >= 0xBEu)) { /* U+FFFE and U+FFFF */
            return CF_FALSE;
        }
    }
    return (cf_text_utf8_valid(p, n) == n) ? CF_TRUE : CF_FALSE;
}

/* `<tag>text</tag>`, what XML reads as something else by its entity; a carriage return
   too, which a reader of XML would make a line feed. */
static cf_bool px_put_text(cf_sink* out, const char* tag, const char* p, size_t n) {
    size_t from = 0u;
    size_t i;

    if (!px_writable(p, n)) {
        return CF_FALSE;
    }
    cfi_sink_putc(out, '<');
    cfi_sink_puts(out, tag);
    cfi_sink_putc(out, '>');
    for (i = 0u; i < n; ++i) {
        const char* to = NULL;

        switch (p[i]) {
        case '&':
            to = "&amp;";
            break;
        case '<':
            to = "&lt;";
            break;
        case '>':
            to = "&gt;";
            break;
        case '\r':
            to = "&#13;";
            break;
        default:
            break;
        }
        if (to != NULL) {
            cfi_sink_put(out, &p[from], i - from);
            cfi_sink_puts(out, to);
            from = i + 1u;
        }
    }
    cfi_sink_put(out, &p[from], n - from);
    cfi_sink_put(out, "</", 2u);
    cfi_sink_puts(out, tag);
    cfi_sink_put(out, ">\n", 2u);
    return CF_TRUE;
}

static void px_tabs(const px_enc* e, int n) {
    int i;

    for (i = 0; i < n; ++i) {
        cfi_sink_putc(e->out, '\t');
    }
}

/* What stands before a value: the end of its container's tag, and its key. */
static cf_bool px_lead(px_enc* e, const char* name, size_t n) {
    if (e->depth < 0) {
        return CF_FALSE;
    }
    if (e->fresh != CF_FALSE) {
        cfi_sink_put(e->out, ">\n", 2u);
        e->fresh = CF_FALSE;
    }
    px_tabs(e, e->depth + 1);
    if (e->open[e->depth] == '{') {
        if ((name == NULL) || !px_put_text(e->out, "key", name, n)) {
            return CF_FALSE;
        }
        px_tabs(e, e->depth + 1);
    }
    return CF_TRUE;
}

static cf_bool px_enc_open(px_enc* e, const char* name, size_t n, char mark) {
    if (e->depth >= (e->most - 1)) {
        return CF_FALSE;
    }
    if (e->depth < 0) {
        cfi_sink_put(e->out, px_prolog, sizeof px_prolog - 1u);
    } else if (!px_lead(e, name, n)) {
        return CF_FALSE;
    } else {
        /* in its container */
    }
    cfi_sink_puts(e->out, (mark == '{') ? "<dict" : "<array");
    ++e->depth;
    e->open[e->depth] = mark;
    e->fresh          = CF_TRUE;
    return CF_TRUE;
}

static cf_bool px_enc_table(void* ctx, const char* name, size_t n) {
    return px_enc_open((px_enc*)ctx, name, n, '{');
}

static cf_bool px_enc_array(void* ctx, const char* name, size_t n) {
    return px_enc_open((px_enc*)ctx, name, n, '[');
}

/* A number by its text; one past 64 bits is a literal, an integer if it is digits. */
static cf_bool px_put_number(cf_sink* out, const cf_value* v) {
    const cf_bool literal = (v->type == CF_TYPE_TEXT) ? CF_TRUE : CF_FALSE;
    cf_bool       real    = (v->type == CF_TYPE_REAL) ? CF_TRUE : CF_FALSE;
    size_t        i;

    for (i = 0u; (literal != CF_FALSE) && (i < v->u.t.n); ++i) {
        if (strchr(".eE", (int)v->u.t.p[i]) != NULL) {
            real = CF_TRUE;
        }
    }
    cfi_sink_puts(out, (real != CF_FALSE) ? "<real>" : "<integer>");
    if (literal == CF_FALSE) {
        cfi_sink_value(out, v);
    } else if (!cfi_sink_literal(out, v->u.t.p, v->u.t.n)) {
        return CF_FALSE;
    } else {
        /* it is written */
    }
    cfi_sink_puts(out, (real != CF_FALSE) ? "</real>\n" : "</integer>\n");
    return CF_TRUE;
}

static cf_bool px_enc_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                             cf_bool textual, const cf_loc* at) {
    px_enc* const e  = (px_enc*)ctx;
    cf_bool       ok = CF_TRUE;

    (void)at;
    if ((v->type == CF_TYPE_NULL) || !px_lead(e, name, n)) {
        return CF_FALSE;
    }
    if (v->type == CF_TYPE_BOOL) {
        cfi_sink_puts(e->out, (v->u.b != CF_FALSE) ? "<true/>\n" : "<false/>\n");
    } else if ((v->type == CF_TYPE_TEXT) && (textual != CFI_TEXTUAL_NUMBER)) {
        ok = px_put_text(e->out, "string", v->u.t.p, v->u.t.n);
    } else {
        ok = px_put_number(e->out, v);
    }
    return ok;
}

static cf_bool px_enc_end(void* ctx) {
    px_enc* const e = (px_enc*)ctx;

    if (e->depth < 0) {
        return CF_FALSE;
    }
    if (e->fresh != CF_FALSE) {
        cfi_sink_put(e->out, "/>\n", 3u);
    } else {
        px_tabs(e, e->depth);
        cfi_sink_puts(e->out, (e->open[e->depth] == '{') ? "</dict>\n" : "</array>\n");
    }
    e->fresh = CF_FALSE;
    --e->depth;
    if (e->depth < 0) {
        cfi_sink_puts(e->out, "</plist>\n");
    }
    return CF_TRUE;
}

cf_bool cfi_plist_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    px_enc* const e = (px_enc*)state;

    if ((e == NULL) || (sink == NULL)) {
        return CF_FALSE;
    }
    (void)memset(e, 0, sizeof *e);
    e->out   = out;
    e->depth = -1;
    e->most  = CF_MAX_DEPTH;
    e->open  = e->own_open;

    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = px_enc_table;
    sink->begin_array = px_enc_array;
    sink->scalar      = px_enc_scalar;
    sink->end         = px_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

size_t cfi_plist_enc_room(size_t most) {
    return most;
}

void cfi_plist_enc_deepen(void* state, void* room, size_t most) {
    px_enc* const e = (px_enc*)state;

    (void)memset(room, 0, cfi_plist_enc_room(most));
    e->open = (char*)room;
    e->most = (int)most;
}

#endif /* CF_WITH_PLIST && CF_WITH_EMIT */
