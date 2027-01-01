/*
 * bencode_emit.c - the writer of Bencode, linked only where CF_WITH_EMIT is on (D-150);
 * the codec's table is in bencode.c with the reader. C89.
 *
 * An integer and a text have a form; a real, a boolean and a null are written as their
 * text, as INI has them.
 *
 * The keys of a dictionary have to stand in the order of their bytes (BEP 3), and they
 * come in the document's. A writer has no storage of its own, so a dictionary whose
 * keys came in another order is put in order when it ends, in the sink's buffer: the
 * runs that are in order are merged in pairs, and two are merged by halving the first
 * and turning what lies between over (the merge without a buffer of the C++ libraries).
 * That reads and moves the dictionary's bytes as often as its size has bits, squared at
 * the most. The order takes no byte, so a sink that only measures needs none of it.
 */

#include "bencode_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"
#include "number_internal.h"
#include "sink_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_BENCODE && CF_WITH_EMIT

#define BE_LIST 1u  /* a list, else a dictionary */
#define BE_SOME 2u  /* it has a member */
#define BE_MIXED 4u /* a dictionary whose keys are not in order */
#define BE_PLACE 8u /* the place is counted in these */

/* ---- the order of a dictionary -------------------------------------------------- */

/* The text at `at`, its length in digits before a ':': where its bytes begin. */
static size_t be_text_at(const char* p, size_t at, size_t* n) {
    size_t i = at;

    *n = 0u;
    while (p[i] != ':') {
        *n = (*n * 10u) + (size_t)((unsigned char)p[i] - (unsigned char)'0');
        ++i;
    }
    return i + 1u;
}

/* Where the member that begins at `at` ends: its key and its value. */
static size_t be_past(const char* p, size_t at) {
    size_t n     = 0u;
    size_t i     = be_text_at(p, at, &n);
    size_t depth = 0u;

    i += n;
    do {
        const char c = p[i];

        if (c == 'i') {
            while (p[i] != 'e') {
                ++i;
            }
            ++i;
        } else if ((c == 'd') || (c == 'l')) {
            ++depth;
            ++i;
        } else if (c == 'e') {
            --depth;
            ++i;
        } else {
            i = be_text_at(p, i, &n);
            i += n;
        }
    } while (depth != 0u);
    return i;
}

/* Whether the key at `a` comes before the one at `b`. */
static cf_bool be_before(const char* p, size_t a, size_t b) {
    size_t       an = 0u;
    size_t       bn = 0u;
    const size_t at = be_text_at(p, a, &an);
    const size_t bt = be_text_at(p, b, &bn);
    const int    c  = memcmp(&p[at], &p[bt], (an < bn) ? an : bn);

    return ((c < 0) || ((c == 0) && (an < bn))) ? CF_TRUE : CF_FALSE;
}

static void be_turn(char* p, size_t from, size_t to) {
    size_t i = from;
    size_t j = to;

    while ((i + 1u) < j) {
        const char c = p[i];

        --j;
        p[i] = p[j];
        p[j] = c;
        ++i;
    }
}

/* Where the members from `at` that are in order end. */
static size_t be_run(const char* p, size_t at, size_t end) {
    size_t last = at;
    size_t i    = be_past(p, at);

    while ((i < end) && !be_before(p, i, last)) {
        last = i;
        i    = be_past(p, i);
    }
    return i;
}

/* Two runs side by side that are still to be made one. */
typedef struct be_pair {
    size_t from;
    size_t mid;
    size_t end;
} be_pair;

#define BE_PAIRS 20

/* The two runs become one. The first is halved by its bytes each time, so that BE_PAIRS
   levels are enough for a million; what is past them is left to the next round. */
static void be_merge(char* p, const be_pair* runs) {
    be_pair left[BE_PAIRS];
    int     n = 1;

    left[0] = *runs;
    while (n > 0) {
        be_pair m = left[n - 1];
        size_t  half;
        size_t  at;
        size_t  next;
        size_t  to;
        size_t  moved;

        --n;
        if ((m.from == m.mid) || (m.mid == m.end)) {
            continue;
        }
        /* The member of the first run that holds its middle, */
        half = m.from + ((m.mid - m.from) / 2u);
        at   = m.from;
        next = be_past(p, at);
        while (next <= half) {
            at   = next;
            next = be_past(p, at);
        }
        /* and all of the second that come before it, which change places with what is
           between. */
        to = m.mid;
        while ((to < m.end) && be_before(p, to, at)) {
            to = be_past(p, to);
        }
        moved = to - m.mid;
        if (moved != 0u) {
            be_turn(p, at, m.mid);
            be_turn(p, m.mid, to);
            be_turn(p, at, to);
        }
        /* That member is in its place now; before it and behind it are two pairs. */
        if (n < BE_PAIRS) {
            left[n].from = next + moved;
            left[n].mid  = to;
            left[n].end  = m.end;
            ++n;
        }
        if (n < BE_PAIRS) {
            left[n].from = m.from;
            left[n].mid  = at;
            left[n].end  = at + moved;
            ++n;
        }
    }
}

/* The members in from..end in the order of their keys; equal ones stay as they came. */
static void be_order(char* p, size_t from, size_t end) {
    cf_bool more = CF_TRUE;

    while (more != CF_FALSE) {
        size_t at = from;

        more = CF_FALSE;
        while (at < end) {
            be_pair runs;

            runs.from = at;
            runs.mid  = be_run(p, at, end);
            runs.end  = runs.mid;
            if (runs.mid < end) {
                runs.end = be_run(p, runs.mid, end);
                be_merge(p, &runs);
                more = CF_TRUE;
            }
            at = runs.end;
        }
    }
}

/* ---- the document ---------------------------------------------------------------- */

/* The document so far where the sink stored all of it, else NULL. */
static char* be_stored(const be_enc* e) {
    const cf_sink* const out = e->out;

    return ((out->buf != NULL) && (out->len < out->cap)) ? &out->buf[e->base] : NULL;
}

/* A length and the bytes; with `extra`, that many ${ as $${. */
static void be_put_text(cf_sink* out, const char* p, size_t n, size_t extra) {
    char b[24];

    (void)cf_u64_to_text((cf_u64)n + (cf_u64)extra, b, sizeof b);
    cfi_sink_puts(out, b);
    cfi_sink_putc(out, ':');
    cfi_sink_text_refs(out, p, n, extra);
}

/* What stands before a member of the container that is open, in a dictionary its key;
   and its place, which the next one's is held to. */
static cf_bool be_member(be_enc* e, const char* name, size_t n) {
    const size_t at   = e->out->len - e->base;
    const size_t was  = e->open[e->depth];
    size_t       bits = was & (BE_LIST | BE_MIXED);

    if (at > (((size_t)-1) / BE_PLACE)) {
        return CF_FALSE; /* a place that `open` has no bits for */
    }
    if ((was & BE_LIST) == 0u) {
        const char* p;

        if (name == NULL) {
            return CF_FALSE;
        }
        be_put_text(e->out, name, n, 0u);
        p = be_stored(e);
        if ((p != NULL) && ((was & BE_SOME) != 0u) &&
            be_before(p, at, was / BE_PLACE)) {
            bits |= BE_MIXED;
        }
    }
    e->open[e->depth] = (at * BE_PLACE) | bits | BE_SOME;
    return CF_TRUE;
}

static cf_bool be_enc_open(be_enc* e, const char* name, size_t n, size_t list) {
    if (e->depth >= (e->most - 1)) {
        return CF_FALSE;
    }
    if (e->depth < 0) {
        e->base = e->out->len;
    } else if (!be_member(e, name, n)) {
        return CF_FALSE;
    } else {
        /* in its container */
    }
    ++e->depth;
    e->open[e->depth] = list;
    cfi_sink_putc(e->out, (list != 0u) ? 'l' : 'd');
    return CF_TRUE;
}

static cf_bool be_enc_table(void* ctx, const char* name, size_t n) {
    return be_enc_open((be_enc*)ctx, name, n, 0u);
}

static cf_bool be_enc_array(void* ctx, const char* name, size_t n) {
    return be_enc_open((be_enc*)ctx, name, n, BE_LIST);
}

static cf_bool be_enc_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                             cf_bool textual, const cf_loc* at) {
    be_enc* const e = (be_enc*)ctx;

    (void)at;
    if ((e->depth < 0) || (textual == CFI_TEXTUAL_NUMBER) || cfi_value_nonfinite(v) ||
        !be_member(e, name, n)) {
        return CF_FALSE; /* no form here for a number past 64 bits */
    }
    if (v->type == CF_TYPE_TEXT) {
        be_put_text(e->out, v->u.t.p, v->u.t.n,
                    ((e->head.flags & CF_ENCODE_ESCAPE_REFS) != 0u)
                        ? cf_text_ref_count(v->u.t.p, v->u.t.n)
                        : 0u);
    } else if (v->type == CF_TYPE_INT) {
        cfi_sink_putc(e->out, 'i');
        cfi_sink_value(e->out, v);
        cfi_sink_putc(e->out, 'e');
    } else {
        char    b[64];
        cf_sink text;

        cf_sink_init(&text, b, sizeof b);
        cfi_sink_value(&text, v);
        if (text.len >= sizeof b) {
            return CF_FALSE;
        }
        be_put_text(e->out, b, text.len, 0u);
    }
    return CF_TRUE;
}

static cf_bool be_enc_end(void* ctx) {
    be_enc* const e = (be_enc*)ctx;
    char*         p;

    if (e->depth < 0) {
        return CF_FALSE;
    }
    p = be_stored(e);
    if ((p != NULL) && ((e->open[e->depth] & BE_MIXED) != 0u)) {
        size_t from = 0u;

        /* The dictionary is the last member of what holds it, behind its key. */
        if (e->depth > 0) {
            const size_t in = e->open[e->depth - 1];

            from = in / BE_PLACE;
            if ((in & BE_LIST) == 0u) {
                size_t n = 0u;

                from = be_text_at(p, from, &n);
                from += n;
            }
        }
        be_order(p, from + 1u, e->out->len - e->base);
    }
    cfi_sink_putc(e->out, 'e');
    --e->depth;
    return CF_TRUE;
}

cf_bool cfi_bencode_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    be_enc* const e = (be_enc*)state;

    if ((e == NULL) || (sink == NULL)) {
        return CF_FALSE;
    }
    (void)memset(e, 0, sizeof *e);
    e->out   = out;
    e->depth = -1;
    e->most  = CF_MAX_DEPTH;
    e->open  = e->own;

    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = be_enc_table;
    sink->begin_array = be_enc_array;
    sink->scalar      = be_enc_scalar;
    sink->end         = be_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

size_t cfi_bencode_enc_room(size_t most) {
    return most * sizeof(size_t);
}

void cfi_bencode_enc_deepen(void* state, void* room, size_t most) {
    be_enc* const e = (be_enc*)state;

    (void)memset(room, 0, cfi_bencode_enc_room(most));
    e->open = (size_t*)room;
    e->most = (int)most;
}

#endif /* CF_WITH_BENCODE && CF_WITH_EMIT */
