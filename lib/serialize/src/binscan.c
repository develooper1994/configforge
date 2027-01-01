/*
 * binscan.c - what the readers of the binary formats share (binscan_internal.h). C89.
 */

#include "binscan_internal.h"
#include "doc_sink_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "window_internal.h"

#include <stddef.h>
#include <string.h>

#if CFI_WITH_BINSCAN

void cfi_bin_blob(cfi_bin* s, const cf_blob* in, const cf_doc_sink* out,
                  const char* format, const char* unnamed, cf_error* err) {
    (void)memset(s, 0, offsetof(cfi_bin, place));
    s->v.base = (const unsigned char*)in->p;
    s->v.p    = s->v.base;
    s->v.end  = s->v.base;
    if (in->p != NULL) {
        s->v.end = &s->v.base[in->n];
    }
    s->name   = (in->name != NULL) ? in->name : unnamed;
    s->format = format;
    s->out    = out;
    s->err    = err;
    s->most   = CF_MAX_DEPTH;
    cfi_place_none(&s->place, cfi_sink_numbers(out), s->name);
}

#if CF_WITH_STREAM
cf_bool cfi_bin_feed(cfi_bin* s, cfi_window* w, cf_feed* in, const cf_doc_sink* out,
                     const char* format, cf_error* err) {
    if (!cfi_window_sink(w, in, out, err)) {
        return CF_FALSE;
    }
    (void)memset(s, 0, offsetof(cfi_bin, place));
    s->v.base = (const unsigned char*)w->buf;
    s->v.p    = s->v.base;
    s->v.end  = s->v.base;
    s->v.w    = w;
    s->name   = (in->name != NULL) ? in->name : "<feed>";
    s->format = format;
    s->out    = out;
    s->err    = err;
    s->most   = CF_MAX_DEPTH;
    cfi_place_none(&s->place, cfi_sink_numbers(out), s->name);
    return CF_TRUE;
}
#endif

cf_bool cfi_bin_fail(cfi_bin* s, size_t off, int reason, const char* what) {
    if ((reason == (int)CF_REASON_TRUNCATED) && !cfi_view_ended(&s->v)) {
        return CF_FALSE;
    }
    (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name, "%s, byte %zu: %s", s->name,
                       off, what);
    cf_error_place_at(s->err, reason, 0, 0, off);
    return CF_FALSE;
}

cf_bool cfi_bin_over(cfi_bin* s, size_t start, cf_u64 n, const char* of, size_t left) {
    (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                       "%s, byte %zu: a length of %U %s, %zu bytes are left", s->name,
                       start, n, of, left);
    cf_error_place_at(s->err, CF_REASON_TRUNCATED, 0, 0, start);
    return CF_FALSE;
}

cf_bool cfi_bin_deep(cfi_bin* s, size_t start) {
    (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                       "%s, byte %zu: nests deeper than %d levels", s->name, start,
                       s->most);
    cf_error_place_at(s->err, CF_REASON_DEPTH, 0, 0, start);
    return CF_FALSE;
}

cf_bool cfi_bin_refused(cfi_bin* s, size_t off, const char* name, size_t nlen) {
    if (name == NULL) {
        return cfi_bin_fail(s, off, CF_REASON_STORAGE,
                            "the value could not be recorded");
    }
    (void)cf_error_set(s->err, CF_E_KEY, NULL, s->name,
                       "%s, byte %zu: '%S' is not a valid key", s->name, off, name,
                       nlen);
    cf_error_place_at(s->err, CF_REASON_KEY, 0, 0, off);
    return CF_FALSE;
}

cf_bool cfi_bin_unrecorded(cfi_bin* s) {
    (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                       "%s: the document could not be recorded", s->name);
    cf_error_place(s->err, CF_REASON_STORAGE, 0, 0);
    return CF_FALSE;
}

cf_bool cfi_bin_fits_not(cfi_bin* s, size_t start, cf_u64 n, size_t unit,
                         const char* of) {
    if (cfi_streamed(s->v.w) != CF_FALSE) {
        cfi_view_fill(&s->v, (n <= (CF_U64_MAX / (cf_u64)unit)) ? (n * (cf_u64)unit)
                                                                : CF_U64_MAX);
        if ((n <= (cf_u64)(cfi_view_left(&s->v) / unit)) ||
            (cfi_view_left(&s->v) >= (size_t)CF_STREAM_WINDOW)) {
            return CF_TRUE;
        }
    }
    return cfi_view_ended(&s->v) ? cfi_bin_over(s, start, n, of, cfi_view_left(&s->v))
                                 : CF_FALSE;
}

/* A stream's string that a slice of the window cannot be. */
static cf_bool bin_gather(cfi_bin* s, size_t start, cf_u64 n, cfi_gather* g) {
    cf_bool      whole = CF_FALSE;
    const size_t got   = cfi_view_gather(&s->v, s->out, g, 0u, n, &whole);

    if (whole != CF_FALSE) {
        return cf_error_set(s->err, CF_E_MEMORY, NULL, s->name,
                            "no room to decode a %s string", s->format);
    }
    if ((cf_u64)got == n) {
        return CF_TRUE;
    }
    return cfi_view_ended(&s->v) ? cfi_bin_over(s, start, n, "bytes", got) : CF_FALSE;
}

cf_bool cfi_bin_text(cfi_bin* s, size_t start, cf_u64 n, cfi_gather* g, cf_bool kept,
                     const char** p, size_t* len) {
    if (cfi_streamed(s->v.w) &&
        ((kept != CF_FALSE) || (n > (cf_u64)CF_STREAM_WINDOW))) {
        if (!bin_gather(s, start, n, g)) {
            return CF_FALSE;
        }
        *p   = g->p;
        *len = (size_t)n;
    } else {
        /* asked here first: a string that is there is every one but the last */
        if ((n > (cf_u64)cfi_view_left(&s->v)) &&
            !cfi_bin_fits(s, start, n, 1, "bytes")) {
            return CF_FALSE;
        }
        *p   = (const char*)s->v.p;
        *len = (size_t)n;
        if (cfi_view_utf8(&s->v, *len) != CF_FALSE) {
            s->v.p = &s->v.p[*len];
            return CF_TRUE;
        }
        return cfi_bin_fail(s, start, CF_REASON_UTF8, "a string that is not UTF-8");
    }
    if (!cf_text_is_utf8(*p, *len)) {
        return cfi_bin_fail(s, start, CF_REASON_UTF8, "a string that is not UTF-8");
    }
    return CF_TRUE;
}

cf_bool cfi_bin_emit(cfi_bin* s, size_t start, const char* name, size_t nlen,
                     const cf_value* v, cf_bool textual) {
    return cfi_bin_give(s, start, name, nlen, v, textual);
}

#if CF_WITH_REAL
cf_bool cfi_bin_real(cfi_bin* s, size_t start, double d, const char* name,
                     size_t nlen) {
    const cf_u64 bits = cf_f64_bits(d);
    cf_value     v;

    if (((bits >> 52) & 0x7FFu) == 0x7FFu) {
        const char* t = "nan";

        if (s->writeback != CF_FALSE) {
            (void)cf_error_set(s->err, CF_E_CAPABILITY, NULL, s->name,
                               "%s, byte %zu: cannot write back a non-finite %s number",
                               s->name, start, s->format);
            cf_error_place_at(s->err, CF_REASON_UNSUPPORTED, 0, 0, start);
            return CF_FALSE;
        }
        if ((bits & (((cf_u64)1 << 52) - 1u)) == 0u) {
            t = ((bits >> 63) != 0u) ? "-inf" : "inf";
        }
        cf_value_text(&v, t, strlen(t));
        return cfi_bin_emit(s, start, name, nlen, &v, CF_TRUE);
    }
    cf_value_real(&v, d);
    return cfi_bin_emit(s, start, name, nlen, &v, CF_FALSE);
}
#endif

#if CF_WITH_THRIFT || CF_WITH_FLATBUFFERS || CF_WITH_CAPNP
/* One number of a row, as its bytes say it. */
CF_INLINE cf_u64 row_bits(const unsigned char* p, unsigned width, cf_bool big) {
    cf_u64   u = 0u;
    unsigned i = width;

    if (big != CF_FALSE) {
#if CF_WORD_LITTLE
        return (width == 8u) ? CF_WORD_SWAP(cfi_little_at(p))
                             : cfi_big_at(p, (size_t)width);
#else
        return cfi_big_at(p, (size_t)width);
#endif
    }
    if (width == 8u) {
        return cfi_little_at(p);
    }
    while (i != 0u) {
        --i;
        u = (u << 8) | (cf_u64)p[i];
    }
    return u;
}

#if CF_WITH_REAL
static cf_bool row_reals(cfi_bin* s, cfi_row* r) {
    cf_bool  ok = CF_TRUE;
    cf_value v;

    while ((ok != CF_FALSE) && (r->left != 0u)) {
        cf_u64 u = row_bits(r->p, r->width, r->big);

        if (r->width == 4u) {
            u = cf_f64_bits(cf_f64_from_f32_bits((cf_u32)u));
        }
        if (((u >> 52) & 0x7FFu) == 0x7FFu) {
            break;
        }
        cfi_value_bits(&v, u);
        ok = cfi_bin_give(s, r->at, NULL, 0u, &v, CF_FALSE);
        --r->left;
        if (r->left != 0u) {
            r->p = &r->p[r->step];
            r->at += r->step;
        }
    }
    return ok;
}
#endif

cf_bool cfi_bin_row(cfi_bin* s, cfi_row* r) {
    const unsigned top  = (r->width * 8u) - 1u;
    const cf_u64   sign = (r->of == CFI_ROW_SIGNED) ? ((cf_u64)1u << top) : (cf_u64)0u;
    cf_bool        ok   = CF_TRUE;
    cf_value       v;

    if (r->of == CFI_ROW_REAL) {
#if CF_WITH_REAL
        return row_reals(s, r);
#else
        return CF_TRUE;
#endif
    }
    while ((ok != CF_FALSE) && (r->left != 0u)) {
        /* the sign bit turned and taken off again is the sign in all 64 */
        const cf_u64 u = (row_bits(r->p, r->width, r->big) ^ sign) - sign;

        if ((sign == 0u) && (u > (cf_u64)CF_I64_MAX)) {
            break;
        }
        v.type = CF_TYPE_INT;
        (void)memcpy(&v.u.i, &u, sizeof u);
        ok = cfi_bin_give(s, r->at, NULL, 0u, &v, CF_FALSE);
        --r->left;
        if (r->left != 0u) {
            r->p = &r->p[r->step];
            r->at += r->step;
        }
    }
    return ok;
}
#endif

#if CF_WITH_MSGPACK || CF_WITH_BSON || CF_WITH_ION || CF_WITH_PLIST
cf_bool cfi_bin_datetime(cfi_bin* s, size_t start, cf_i64 seconds, cf_u32 nanosecond,
                         const char* name, size_t nlen) {
    char        t[CF_DATETIME_TEXT_MAX];
    cf_datetime d;
    size_t      len;

    if (!cf_datetime_from_unix(seconds, nanosecond, &d)) {
        return cfi_bin_fail(s, start, CF_REASON_NUMBER_RANGE,
                            "a date outside the years 0 to 9999");
    }
    len = cf_datetime_format(&d, t, sizeof t);
    return cfi_bin_date(s, start, t, len, name, nlen);
}

cf_bool cfi_bin_date(cfi_bin* s, size_t start, const char* t, size_t n,
                     const char* name, size_t nlen) {
    cf_value v;

    if (s->writeback != CF_FALSE) {
        (void)cf_error_set(s->err, CF_E_CAPABILITY, NULL, s->name,
                           "%s, byte %zu: cannot write back a %s date", s->name, start,
                           s->format);
        cf_error_place_at(s->err, CF_REASON_UNSUPPORTED, 0, 0, start);
        return CF_FALSE;
    }
    cf_value_text(&v, t, n);
    return cfi_bin_emit(s, start, name, nlen, &v, CF_TRUE);
}

#endif

cf_bool cfi_bin_marker(cfi_bin* s, size_t start, const char* what, char marker) {
    const unsigned char c     = (unsigned char)marker;
    const cf_bool       shown = ((c > 0x20u) && (c < 0x7Fu)) ? CF_TRUE : CF_FALSE;

    if (shown != CF_FALSE) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name, "%s, byte %zu: %s '%S'",
                           s->name, start, what, &marker, (size_t)1);
    } else {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: %s of byte %u", s->name, start, what,
                           (unsigned)c);
    }
    cf_error_place_at(s->err, CF_REASON_SYNTAX, 0, 0, start);
    return CF_FALSE;
}

cf_bool cfi_bin_fail_u(cfi_bin* s, size_t start, int reason, const char* what,
                       cf_u64 x) {
    (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name, "%s, byte %zu: %s %U",
                       s->name, start, what, x);
    cf_error_place_at(s->err, reason, 0, 0, start);
    return CF_FALSE;
}

cf_bool cfi_bin_next(cfi_bin* s, size_t start, unsigned* c) {
    if (!cfi_view_has(&s->v, 1u)) {
        return cfi_bin_fail(s, start, CF_REASON_TRUNCATED,
                            "the document ends inside a value");
    }
    *c     = (unsigned)*s->v.p;
    s->v.p = &s->v.p[1];
    return CF_TRUE;
}

cf_bool cfi_bin_big(cfi_bin* s, size_t start, size_t n, cf_u64* bits) {
    cf_u64 v = 0u;

    if (!cfi_view_has(&s->v, n)) {
        return cfi_bin_fail(s, start, CF_REASON_TRUNCATED,
                            "the document ends inside a value");
    }
    if ((n != 0u) && (n <= 8u) && (cfi_view_left(&s->v) >= 8u)) {
        v = cfi_big_at(s->v.p, 8u) >> (64u - (8u * n));
    } else {
        size_t i;

        for (i = 0; i < n; ++i) {
            v = (v << 8) | (cf_u64)s->v.p[i];
        }
    }
    s->v.p = &s->v.p[n];
    *bits  = v;
    return CF_TRUE;
}

#if CF_WITH_BSON || CF_WITH_UBJSON || CF_WITH_SMILE || CF_WITH_ION || CF_WITH_AVRO ||  \
    CF_WITH_PROTOBUF || CF_WITH_THRIFT || CF_WITH_FLATBUFFERS || CF_WITH_CAPNP ||      \
    CF_WITH_PLIST
void* cfi_bin_work(const cfi_bin* s, size_t n) {
    const cf_doc_sink* out = s->out;

    return ((out->size >=
             (offsetof(cf_doc_sink, reserve_work) + sizeof out->reserve_work)) &&
            (out->reserve_work != NULL))
               ? out->reserve_work(out->ctx, n)
               : NULL;
}
#endif

void cfi_bin_raise(cfi_bin* s) {
    s->most = (int)cfi_doc_sink_depth(s->out);
}

#if CF_WITH_SMILE || CF_WITH_BENCODE
void* cfi_bin_room(cfi_bin* s, void* fixed, size_t each) {
    void* room;

    cfi_bin_raise(s);
    room =
        cfi_doc_sink_room(s->out, fixed, (size_t)CF_MAX_DEPTH, (size_t)s->most, each);
    if (room == NULL) {
        (void)cfi_bin_fail(s, 0u, CF_REASON_STORAGE,
                           "the document needs work storage of its sink, which lends "
                           "none");
    }
    return room;
}
#endif

#if CF_WITH_SMILE || CF_WITH_ION || CF_WITH_AVRO || CF_WITH_THRIFT
cf_bool cfi_bin_share(cfi_bin* s, size_t start, size_t n) {
    const size_t floor = (size_t)1 << 20;

    s->shared += n;
    if ((s->shared > floor) && (((s->shared - floor) / 64u) > cfi_view_at(&s->v))) {
        return cfi_bin_fail_u(s, start, CF_REASON_BUDGET,
                              "strings shared to more bytes than",
                              ((cf_u64)cfi_view_at(&s->v) * 64u) + (cf_u64)floor);
    }
    return CF_TRUE;
}
#endif

#if CF_WITH_BSON || CF_WITH_UBJSON || CF_WITH_ION || CF_WITH_PLIST
void* cfi_bin_levels(cfi_bin* s, size_t each) {
    void* room;

    cfi_bin_raise(s);
    room = cfi_bin_work(s, (size_t)s->most * each);

    if (room == NULL) {
        (void)cfi_bin_fail(s, 0u, CF_REASON_STORAGE,
                           "the document needs work storage of its sink, which lends "
                           "none");
    }
    return room;
}
#endif

#if CF_WITH_SMILE || CF_WITH_ION
/* Room for one string more of `n` bytes. */
static cf_bool seen_room(const cfi_bin* s, cfi_seen* t, size_t n) {
    if (t->n == t->cap) {
        const size_t cap  = (t->cap == 0u) ? 32u : (t->cap * 2u);
        cfi_seen_at* more = (cfi_seen_at*)cfi_bin_work(s, cap * sizeof *more);

        if (more == NULL) {
            return CF_FALSE;
        }
        if (t->n != 0u) {
            (void)memcpy(more, t->is, t->n * sizeof *more);
        }
        t->is  = more;
        t->cap = cap;
    }
    if (cfi_streamed(s->v.w) && ((t->pool.cap - t->used) < n)) {
        const size_t cap  = (t->pool.cap * 2u) + n + 512u;
        char*        more = (char*)cfi_bin_work(s, cap);

        if (more == NULL) {
            return CF_FALSE;
        }
        if (t->used != 0u) {
            (void)memcpy(more, t->pool.p, t->used);
        }
        t->pool.p   = more;
        t->pool.cap = cap;
    }
    return CF_TRUE;
}

void cfi_seen_keep(const cfi_bin* s, cfi_seen* t, const char* p, size_t n) {
    if (t->lost != CF_FALSE) {
        return;
    }
    if (!seen_room(s, t, n)) {
        t->lost = CF_TRUE;
        return;
    }
    if (cfi_streamed(s->v.w) != CF_FALSE) {
        if (n != 0u) {
            (void)memcpy(&t->pool.p[t->used], p, n);
        }
        t->is[t->n].at = t->used;
        t->used += n;
    } else {
        t->is[t->n].at = (size_t)((const unsigned char*)p - s->v.base);
    }
    t->is[t->n].n = n;
    ++t->n;
}

void cfi_seen_get(const cfi_bin* s, const cfi_seen* t, size_t i, const char** p,
                  size_t* n) {
    *n = t->is[i].n;
    if (cfi_streamed(s->v.w) != CF_FALSE) {
        /* no pool before the first text */
        *p = (t->pool.p != NULL) ? &t->pool.p[t->is[i].at] : "";
    } else {
        *p = (const char*)&s->v.base[t->is[i].at];
    }
}
#endif

cf_bool cfi_bin_end(cfi_bin* s) {
    if (cfi_view_has(&s->v, 1u) != CF_FALSE) {
        return cfi_bin_fail(s, cfi_view_at(&s->v), CF_REASON_TRAILING,
                            "data after the document");
    }
    return (!cfi_streamed(s->v.w) || !cfi_window_failed(s->v.w)) ? CF_TRUE : CF_FALSE;
}

#endif /* CFI_WITH_BINSCAN */
