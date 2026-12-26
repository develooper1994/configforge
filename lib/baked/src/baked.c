/*
 * baked.c - reading the tables of a configuration that was resolved when the
 * program was built (D-208). C89, no allocation, and no call into another
 * component: the test gen_build.c holds a program that links only this to it.
 */

#include "configforge/cf_baked.h"
/* iwyu asks for this include and against it by turns (cf_port.h has it as
   well): it is kept. */
/* IWYU pragma: begin_keep */
#include "configforge/cf_build_options.h"
/* IWYU pragma: end_keep */
#include "configforge/cf_port.h"

#include <string.h>

const cf_baked_entry* cf_baked_find(const cf_baked* b, const char* key) {
    const cf_baked_entry* found = NULL;
    size_t                lo    = 0u;
    size_t                hi    = 0u;

    if ((b != NULL) && (key != NULL) && (b->size == sizeof *b) &&
        (b->version == CF_BAKED_VERSION)) {
        hi = b->count;
    }
    while ((found == NULL) && (lo < hi)) {
        const size_t mid = lo + ((hi - lo) / 2u);
        const int    cmp = strcmp(key, b->entries[mid].key);

        if (cmp == 0) {
            found = &b->entries[mid];
        } else if (cmp < 0) {
            hi = mid;
        } else {
            lo = mid + 1u;
        }
    }
    return found;
}

/* The key's entry when it is of that kind. */
static const cf_baked_entry* baked_of(const cf_baked* b, const char* key,
                                      cf_baked_kind kind) {
    const cf_baked_entry* e = cf_baked_find(b, key);

    return ((e != NULL) && (e->kind == kind)) ? e : NULL;
}

cf_bool cf_baked_get_int(const cf_baked* b, const char* key, cf_i64* out) {
    const cf_baked_entry* e  = baked_of(b, key, CF_BAKED_INT);
    cf_bool               ok = CF_FALSE;

    if ((e != NULL) && (out != NULL)) {
        *out = e->i;
        ok   = CF_TRUE;
    }
    return ok;
}

cf_bool cf_baked_get_bool(const cf_baked* b, const char* key, cf_bool* out) {
    const cf_baked_entry* e  = baked_of(b, key, CF_BAKED_BOOL);
    cf_bool               ok = CF_FALSE;

    if ((e != NULL) && (out != NULL)) {
        *out = (e->i != 0) ? CF_TRUE : CF_FALSE;
        ok   = CF_TRUE;
    }
    return ok;
}

#if CF_WITH_REAL
cf_bool cf_baked_get_real(const cf_baked* b, const char* key, double* out) {
    const cf_baked_entry* e  = baked_of(b, key, CF_BAKED_REAL);
    cf_bool               ok = CF_FALSE;

    if ((e != NULL) && (out != NULL)) {
        *out = e->f;
        ok   = CF_TRUE;
    }
    return ok;
}
#endif

cf_bool cf_baked_get_text(const cf_baked* b, const char* key, const char** out) {
    const cf_baked_entry* e  = baked_of(b, key, CF_BAKED_TEXT);
    cf_bool               ok = CF_FALSE;

    if ((e != NULL) && (out != NULL)) {
        *out = e->s;
        ok   = CF_TRUE;
    }
    return ok;
}

/* What explain writes into: `at` counts what does not fit too. */
typedef struct baked_out {
    char*  buf;
    size_t cap;
    size_t at;
} baked_out;

static void baked_put(baked_out* o, char c) {
    if ((o->buf != NULL) && ((o->at + 1u) < o->cap)) {
        o->buf[o->at] = c;
    }
    ++o->at;
}

static void baked_puts(baked_out* o, const char* s) {
    size_t i;

    for (i = 0u; s[i] != '\0'; ++i) {
        baked_put(o, s[i]);
    }
}

/* s[0, n) as explain of the library shows a text: a control character, DEL and one of
   C1 as "\\n", "\\x1b" and "\\u0085". */
static void baked_shown(baked_out* o, const char* s, size_t n) {
    static const char hex[] = "0123456789abcdef";
    size_t            i;

    for (i = 0u; i < n; ++i) {
        const unsigned c    = (unsigned)(unsigned char)s[i];
        const unsigned next = ((i + 1u) < n) ? (unsigned)(unsigned char)s[i + 1u] : 0u;

        if (c == 0x0Au) {
            baked_puts(o, "\\n");
        } else if (c == 0x0Du) {
            baked_puts(o, "\\r");
        } else if (c == 0x09u) {
            baked_puts(o, "\\t");
        } else if ((c < 0x20u) || (c == 0x7Fu)) {
            baked_puts(o, "\\x");
            baked_put(o, hex[c / 16u]);
            baked_put(o, hex[c % 16u]);
        } else if ((c == 0xC2u) && (next >= 0x80u) && (next < 0xA0u)) {
            baked_puts(o, "\\u00");
            baked_put(o, hex[next / 16u]);
            baked_put(o, hex[next % 16u]);
            ++i;
        } else {
            baked_put(o, s[i]);
        }
    }
}

/* To `width` from `from`, and by one space at least: explain's columns. */
static void baked_pad(baked_out* o, size_t from, size_t width) {
    do {
        baked_put(o, ' ');
    } while ((o->at - from) < width);
}

static void baked_size(baked_out* o, size_t n) {
    static const char digits[] = "0123456789";
    size_t            unit     = 1u;

    while ((n / unit) >= 10u) {
        unit *= 10u;
    }
    for (; unit != 0u; unit /= 10u) {
        baked_put(o, digits[(n / unit) % 10u]);
    }
}

static void baked_value(baked_out* o, const cf_baked_entry* e) {
    if (e->secret != CF_FALSE) {
        baked_puts(o, "<sensitive");
        if (e->kind == CF_BAKED_TEXT) {
            baked_puts(o, ", ");
            baked_size(o, e->n);
            baked_puts(o, " bytes");
        }
        baked_put(o, '>');
    } else if (e->kind == CF_BAKED_TEXT) {
        baked_put(o, '"');
        baked_shown(o, e->s, e->n);
        baked_put(o, '"');
    } else {
        baked_puts(o, e->s);
    }
}

size_t cf_baked_explain(const cf_baked* b, const char* key, char* buf, size_t cap) {
    static const char* const types[] = {"?", "bool", "int", "real", "text"};
    const cf_baked_entry*    e       = cf_baked_find(b, key);
    baked_out                o;

    o.buf = buf;
    o.cap = cap;
    o.at  = 0u;
    if (e != NULL) {
        size_t from;

        baked_puts(&o, e->key);
        baked_puts(&o, " = ");
        baked_value(&o, e);
        baked_puts(&o, "  (");
        baked_puts(&o, types[(int)e->kind]);
        baked_puts(&o, ")\n  ");
        from = o.at;
        baked_puts(&o, e->source);
        baked_pad(&o, from, 12u);
        from = o.at;
        baked_value(&o, e);
        baked_pad(&o, from, 22u);
        baked_puts(&o, "selected");
        if (e->origin != NULL) {
            baked_puts(&o, "   ");
            baked_puts(&o, e->origin);
        }
        baked_puts(&o, " (baked at build time)\n");
    }
    if ((buf != NULL) && (cap != 0u)) {
        buf[(o.at < cap) ? o.at : (cap - 1u)] = '\0';
    }
    return o.at;
}
