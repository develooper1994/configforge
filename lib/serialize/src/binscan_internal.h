/*
 * binscan_internal.h - what the readers of the binary formats share: the document or
 * a stream's window under a cursor, the refusals placed by their byte, and the values
 * handed to the sink (D-141's pattern, D-142). Private to lib/serialize/src: not
 * CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_BINSCAN_INTERNAL_H
#define CONFIGFORGE_BINSCAN_INTERNAL_H

#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"
#include "window_internal.h"

#define CFI_WITH_BINSCAN                                                               \
    (CF_WITH_MSGPACK || CF_WITH_BSON || CF_WITH_UBJSON || CF_WITH_SMILE ||             \
     CF_WITH_ION || CF_WITH_BENCODE || CF_WITH_AVRO || CF_WITH_PROTOBUF ||             \
     CF_WITH_THRIFT || CF_WITH_FLATBUFFERS || CF_WITH_CAPNP || CF_WITH_PLIST)

#if CFI_WITH_BINSCAN

typedef struct cfi_bin {
    cfi_view           v;
    const char*        name;
    const char*        format; /* "BSON", for the messages */
    const cf_doc_sink* out;
    cf_error*          err;
    cf_bool            writeback; /* for a file that is written back */
    cfi_gather         text;      /* a stream's string longer than its window */
    cfi_gather         key;       /* and its keys */
    size_t             shared;    /* what cfi_bin_share has counted */
    int                most;      /* the levels it allows, the document the first */
    cfi_place          place;
} cfi_bin;

/* Over a whole document; `unnamed` is what a blob with no name is called. */
void cfi_bin_blob(cfi_bin* s, const cf_blob* in, const cf_doc_sink* out,
                  const char* format, const char* unnamed, cf_error* err);

#if CF_WITH_STREAM
/* Over a feed, by the window `w`. CF_FALSE when the sink lends none. */
CF_NODISCARD cf_bool cfi_bin_feed(cfi_bin* s, cfi_window* w, cf_feed* in,
                                  const cf_doc_sink* out, const char* format,
                                  cf_error* err);
#endif

/* For a reader whose depth a program may raise (D-331): s->most is what its sink
   asks for, where without the call it is the build's CF_MAX_DEPTH. */
void cfi_bin_raise(cfi_bin* s);
/* The same, with the room of the levels: `fixed`, of CF_MAX_DEPTH entries of `each`
   bytes, or a block of the sink's; NULL, with the error, when it has none. */
CF_NODISCARD void* cfi_bin_room(cfi_bin* s, void* fixed, size_t each);

/* The refusals: each returns CF_FALSE, with the error, and leaves a failed feed's
   own error as it is.
   "<name>, byte <n>: <what>" */
cf_bool cfi_bin_fail(cfi_bin* s, size_t off, int reason, const char* what);
/* "a length of <n> <of>, <left> bytes are left" */
cf_bool cfi_bin_over(cfi_bin* s, size_t start, cf_u64 n, const char* of, size_t left);
/* "<what> <x>" */
cf_bool cfi_bin_fail_u(cfi_bin* s, size_t start, int reason, const char* what,
                       cf_u64 x);
/* "<what> 'x'", for a byte that has no place where it is. */
cf_bool cfi_bin_marker(cfi_bin* s, size_t start, const char* what, char marker);
/* The nesting is past CF_MAX_DEPTH. */
cf_bool cfi_bin_deep(cfi_bin* s, size_t start);
/* The sink refused a value: its name is no key, or there was no room. */
cf_bool cfi_bin_refused(cfi_bin* s, size_t off, const char* name, size_t nlen);
/* The sink refused a container's end. */
cf_bool cfi_bin_unrecorded(cfi_bin* s);

/* Whether `n` units of `unit` bytes can be there: held to the bytes that are left. A
   stream shows what a window holds. */
CF_NODISCARD cf_bool cfi_bin_fits_not(cfi_bin* s, size_t start, cf_u64 n, size_t unit,
                                      const char* of);
CF_INLINE cf_bool    cfi_bin_fits(cfi_bin* s, size_t start, cf_u64 n, size_t unit,
                                  const char* of) {
    return ((n <= (cf_u64)(cfi_view_left(&s->v) / unit)) ||
            cfi_bin_fits_not(s, start, n, unit, of))
               ? CF_TRUE
               : CF_FALSE;
}

/* The next `n` bytes, UTF-8: a slice of the document; of a stream, a slice of the
   window, or gathered in `g` when they are more or `kept` for longer. */
CF_NODISCARD cf_bool cfi_bin_text(cfi_bin* s, size_t start, cf_u64 n, cfi_gather* g,
                                  cf_bool kept, const char** p, size_t* len);

/* A value to the sink, placed at `start`. */
CF_NODISCARD cf_bool cfi_bin_emit(cfi_bin* s, size_t start, const char* name,
                                  size_t nlen, const cf_value* v, cf_bool textual);

#if CF_WITH_REAL
/* cf_value_real(v, cf_f64_from_bits(bits)), without the two calls. */
CF_INLINE void cfi_value_bits(cf_value* v, cf_u64 bits) {
    v->type = CF_TYPE_REAL;
    (void)memcpy(&v->u.r, &bits, sizeof bits);
}
#endif

/* The number at p of seven bits in each byte, the low ones first, which ends within the
   eight bytes that are there: how many it takes. 0 for a longer one. */
CF_INLINE size_t cfi_varint_near(const unsigned char* p, cf_u64* u) {
#if CF_WORD_LITTLE
    const cf_u64 ones = ((cf_u64)0x01010101u << 32) | (cf_u64)0x01010101u;
    const cf_u64 two  = ((cf_u64)0x007F007Fu << 32) | (cf_u64)0x007F007Fu;
    const cf_u64 four = ((cf_u64)0x00003FFFu << 32) | (cf_u64)0x00003FFFu;
    cf_u64       w;
    cf_u64       last;

    (void)memcpy(&w, p, sizeof w);
    last = ~w & (ones * 0x80u); /* the top bit of the bytes that none comes after */
    if (last == 0u) {
        return 0u;
    }
    w &= (last ^ (last - 1u)) & (ones * 0x7Fu); /* up to the first of them */
    /* neighbours pushed together: bytes, then pairs, then halves */
    w  = (w & two) | ((w >> 1) & (two << 7));
    w  = (w & four) | ((w >> 2) & (four << 14));
    *u = (w & 0x0FFFFFFFu) | ((w >> 4) & ((cf_u64)0x0FFFFFFFu << 28));
    return ((size_t)__builtin_ctzll(last) / 8u) + 1u;
#else
    cf_u64 x = 0u;
    size_t n;

    for (n = 0u; n < 8u; ++n) {
        x |= (cf_u64)(p[n] & 0x7Fu) << (7u * n);
        if (p[n] < 0x80u) {
            *u = x;
            return n + 1u;
        }
    }
    return 0u;
#endif
}

/* The same, in the loop that asks: for the values an array or a table has most of,
   whose reading is not much more than a call. */
CF_IN_PLACE cf_bool cfi_bin_give(cfi_bin* s, size_t start, const char* name,
                                 size_t nlen, const cf_value* v, cf_bool textual) {
    return (s->out->scalar(s->out->ctx, name, nlen, v, textual,
                           cfi_place_at(&s->place, s->name, start)) != CF_FALSE)
               ? CF_TRUE
               : cfi_bin_refused(s, start, name, nlen);
}

#if CF_WITH_REAL
/* A real; an infinity and a NaN as their text (D-62), and refused where the document
   is written back. */
CF_NODISCARD cf_bool cfi_bin_real(cfi_bin* s, size_t start, double d, const char* name,
                                  size_t nlen);

/* The number whose bits are `bits`: a finite one without cfi_bin_real. */
CF_INLINE cf_bool cfi_bin_bits(cfi_bin* s, size_t start, cf_u64 bits, const char* name,
                               size_t nlen) {
    cf_value v;

    if (((bits >> 52) & 0x7FFu) == 0x7FFu) {
        return cfi_bin_real(s, start, cf_f64_from_bits(bits), name, nlen);
    }
    cfi_value_bits(&v, bits);
    return cfi_bin_give(s, start, name, nlen, &v, CF_FALSE);
}
#endif

#if CF_WITH_MSGPACK || CF_WITH_BSON || CF_WITH_ION || CF_WITH_PLIST
/* A date as its text (D-326), and refused where the document is written back: from the
   seconds since 1970 in UTC, or the `n` bytes at `t` that say it. */
CF_NODISCARD cf_bool cfi_bin_datetime(cfi_bin* s, size_t start, cf_i64 seconds,
                                      cf_u32 nanosecond, const char* name, size_t nlen);
CF_NODISCARD cf_bool cfi_bin_date(cfi_bin* s, size_t start, const char* t, size_t n,
                                  const char* name, size_t nlen);
#endif

#if CF_WITH_THRIFT || CF_WITH_FLATBUFFERS || CF_WITH_CAPNP
/* What the numbers of a list are that a schema gives one size. */
typedef enum cfi_row_of {
    CFI_ROW_SIGNED = 0,
    CFI_ROW_UNSIGNED,
    CFI_ROW_REAL
} cfi_row_of;

/* A list of numbers that one loop may read: no; the next step is that loop; or the
   loop stopped, and the next number is read by itself. */
typedef enum cfi_row_next {
    CFI_ROW_NONE = 0,
    CFI_ROW_NEXT,
    CFI_ROW_ALONE
} cfi_row_next;

typedef struct cfi_row {
    const unsigned char* p;     /* the first, and `left` of them are there */
    size_t               at;    /* the place it is told by */
    size_t               step;  /* from one to the next */
    cf_u64               left;  /* counted down as they are given */
    unsigned             width; /* 1, 2, 4 or 8 bytes; of a real 4 or 8 */
    cf_bool              big;   /* the high byte first */
    cfi_row_of           of;
} cfi_row;

/* The numbers of a list in one loop, which asks nothing of a value but its bits: up to
   one past 63 bits or not finite, which the reader's own way has words for. CF_FALSE
   when the sink refused one. */
CF_NODISCARD cf_bool cfi_bin_row(cfi_bin* s, cfi_row* r);
#endif

/* The next byte, and the next `n`, at most 8, as a big-endian number: read past. */
CF_NODISCARD cf_bool cfi_bin_next_far(cfi_bin* s, size_t start, unsigned* c);

CF_NODISCARD CF_INLINE cf_bool cfi_bin_next(cfi_bin* s, size_t start, unsigned* c) {
    cf_bool ok = CF_TRUE;

    if (cfi_view_left(&s->v) != 0u) {
        *c     = (unsigned)*s->v.p;
        s->v.p = &s->v.p[1];
    } else {
        ok = cfi_bin_next_far(s, start, c);
    }
    return ok;
}

CF_NODISCARD cf_bool cfi_bin_big_far(cfi_bin* s, size_t start, size_t n, cf_u64* bits);

CF_NODISCARD CF_INLINE cf_bool cfi_bin_big(cfi_bin* s, size_t start, size_t n,
                                           cf_u64* bits) {
    cf_bool ok = CF_TRUE;

    if ((n != 0u) && (n <= 8u) && (cfi_view_left(&s->v) >= 8u)) {
        *bits  = cfi_big_at(s->v.p, 8u) >> (64u - (8u * n));
        s->v.p = &s->v.p[n];
    } else {
        ok = cfi_bin_big_far(s, start, n, bits);
    }
    return ok;
}

#if CF_WITH_BSON || CF_WITH_UBJSON || CF_WITH_SMILE || CF_WITH_ION || CF_WITH_AVRO ||  \
    CF_WITH_PROTOBUF || CF_WITH_THRIFT || CF_WITH_FLATBUFFERS || CF_WITH_CAPNP ||      \
    CF_WITH_PLIST
/* `n` bytes of the sink's work storage; NULL when it lends none. */
void* cfi_bin_work(const cfi_bin* s, size_t n);
#endif

#if CF_WITH_BSON || CF_WITH_UBJSON || CF_WITH_ION || CF_WITH_PLIST
/* Room there for what is open, `each` bytes a container, so that no reader's frame
   holds it; NULL with the error set when the sink lends none. */
void* cfi_bin_levels(cfi_bin* s, size_t each);
#endif

#if CF_WITH_SMILE || CF_WITH_ION || CF_WITH_AVRO || CF_WITH_THRIFT
/* `n` bytes of a string that the document has once and names again by a number: they
   are 64 times the bytes that are read by then and 1 MiB at most, as a configuration's
   are (D-82), so that no tree that a reader fills is made of a few bytes. */
CF_NODISCARD cf_bool cfi_bin_share(cfi_bin* s, size_t start, size_t n);
#endif

#if CF_WITH_SMILE || CF_WITH_ION
/* The strings of a document that its bytes name by a number later: where each is in
   the document, or in the pool of a stream's, whose window does not keep them. They
   are in the sink's work storage, which grows as they arrive. */
typedef struct cfi_seen_at {
    size_t at;
    size_t n;
} cfi_seen_at;

typedef struct cfi_seen {
    cfi_seen_at* is;
    size_t       n;
    size_t       cap;
    cfi_gather   pool;
    size_t       used;
    cf_bool      lost; /* the sink lends nothing to keep them in */
} cfi_seen;

/* A string joins: a slice of the document, or of a stream's bytes in hand. */
void cfi_seen_keep(const cfi_bin* s, cfi_seen* t, const char* p, size_t n);

/* The string of number `i`, below t->n. */
void cfi_seen_get(const cfi_bin* s, const cfi_seen* t, size_t i, const char** p,
                  size_t* n);
#endif

/* The end of a read that went well: nothing may follow. */
CF_NODISCARD cf_bool cfi_bin_end(cfi_bin* s);

#endif /* CFI_WITH_BINSCAN */

#endif /* CONFIGFORGE_BINSCAN_INTERNAL_H */
