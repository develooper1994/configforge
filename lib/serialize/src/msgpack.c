/*
 * msgpack.c - MessagePack, read and written. C89.
 *
 * The JSON data model in binary, as CBOR's (D-91, D-141). A configuration
 * is a map with string keys at the top; inside it maps, arrays, integers,
 * float 32 and float 64, strings, false, true and nil (null).
 *
 * What a configuration cannot hold is refused by name, never guessed at:
 * bin 8/16/32 (a byte string), every ext and fixext type but the
 * timestamp (-1), which is its text (D-326), the byte 0xc1 that MessagePack never uses,
 * a map key that is not a string, and a uint 64 past the 64-bit signed range. An
 * integer is read from its shortest form or a longer one, as CBOR's heads are. Infinity
 * and NaN are the text "inf", "-inf" and "nan", typed by the contract as TOML's are
 * (D-62). A later duplicate key wins.
 *
 * Every value is placed by the byte it starts at, "<name>, byte <n>",
 * counted from 0. Strings and keys are slices of the document.
 *
 * Read as a stream (M-6), the scan's bytes are a window over the feed, as
 * CBOR's are: a key and a string longer than the window are gathered, and a
 * count that says more than the window can show is believed until the input
 * ends, and then refused where the whole read refuses it.
 *
 * Written, every container's head is the 32-bit form (array 32, map 32):
 * the events do not say how many members a container has until its end,
 * and MessagePack has no indefinite length, so the count is written as
 * zero and patched at the end, when its four bytes were stored. A sink
 * that only measures keeps the length and needs no patch.
 */

#include "codecs_internal.h"
#include "configforge/cf_numeric.h"
#include "binscan_internal.h"
#include "msgpack_internal.h"
#include "window_internal.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_MSGPACK

typedef struct mp_scan {
    cfi_bin b;
    int     depth;
} mp_scan;

static size_t mp_at(const mp_scan* s) {
    return cfi_view_at(&s->b.v);
}

/* What an item that starts with byte b is, for the messages that say
   what was found. */
static const char* mp_kind(unsigned b) {
    if ((b <= 0x7Fu) || (b >= 0xE0u) || ((b >= 0xCCu) && (b <= 0xD3u))) {
        return "an integer";
    }
    if ((b <= 0x8Fu) || (b == 0xDEu) || (b == 0xDFu)) {
        return "a map";
    }
    if ((b <= 0x9Fu) || (b == 0xDCu) || (b == 0xDDu)) {
        return "an array";
    }
    if ((b <= 0xBFu) || ((b >= 0xD9u) && (b <= 0xDBu))) {
        return "a string";
    }
    switch (b) {
    case 0xC0u:
        return "nil";
    case 0xC2u:
    case 0xC3u:
        return "a boolean";
    case 0xC4u:
    case 0xC5u:
    case 0xC6u:
        return "a byte string";
    case 0xCAu:
    case 0xCBu:
        return "a float";
    case 0xC1u:
        return "the byte 0xc1";
    default:
        break;
    }
    return "an extension type";
}

/* n bytes, 1, 2, 4 or 8, big-endian after the byte at s->b.v.p, s->b.v.p left past
   them; false, with the refusal, when the document ends first. */
static cf_bool mp_arg(mp_scan* s, size_t start, size_t n, cf_u64* arg) {
    if (!cfi_view_has(&s->b.v, n)) {
        /* false in sight of the caller, for a compiler that asks what *arg is */
        (void)cfi_bin_fail(&s->b, start, CF_REASON_TRUNCATED,
                           "the document ends inside an item");
        return CF_FALSE;
    }
    *arg = cfi_big_at(s->b.v.p, n);
    s->b.v.p += n;
    return CF_TRUE;
}

/* A container that was refused, its items beginning at `body`: when a stream
   ended inside it and it counted more than there was, that is the refusal, as
   the whole read has it. */
static cf_bool mp_recount(mp_scan* s, size_t start, size_t body, cf_u64 n, size_t unit,
                          const char* of) {
    if (s->b.v.cut && (n > (cf_u64)((s->b.v.total - body) / unit))) {
        (void)cfi_bin_over(&s->b, start, n, of, s->b.v.total - body);
    }
    return CF_FALSE;
}

/* A string's length from its first byte b, read past: fixstr, str 8, 16
   or 32. CF_FALSE with nothing set when b starts no string. */
static cf_bool mp_str_len(mp_scan* s, size_t start, unsigned b, cf_u64* n,
                          cf_bool* failed) {
    *failed = CF_FALSE;
    if ((b >= 0xA0u) && (b <= 0xBFu)) {
        *n = b;
        *n &= 0x1Fu;
        return CF_TRUE;
    }
    if ((b >= 0xD9u) && (b <= 0xDBu)) {
        static const size_t widths[] = {1, 2, 4};

        if (!mp_arg(s, start, widths[b - 0xD9u], n)) {
            *failed = CF_TRUE;
            return CF_FALSE;
        }
        return CF_TRUE;
    }
    return CF_FALSE;
}

#if CF_WITH_REAL

static cf_bool mp_float(mp_scan* s, size_t start, unsigned b, const char* name,
                        size_t nlen) {
    cf_u64 bits;

    if (!mp_arg(s, start, (b == 0xCAu) ? 4u : 8u, &bits)) {
        return CF_FALSE;
    }
    return cfi_bin_real(&s->b, start,
                        (b == 0xCAu) ? cf_f64_from_f32_bits((cf_u32)bits)
                                     : cf_f64_from_bits(bits),
                        name, nlen);
}

#endif /* CF_WITH_REAL */

/* From this byte to 0xD3 the lowest two bits say how wide a number is. */
#if CF_WITH_REAL
#define MP_NEAR_FIRST 0xCBu
#else
#define MP_NEAR_FIRST 0xCCu
#endif

/* The number that begins at the cursor, and past it: where it began in *at. False, with
   nothing done, for what is none, a float of four bytes, and one near the document's
   end or past what a value holds, which mp_item reads or refuses. */
CF_INLINE cf_bool mp_near(mp_scan* s, size_t* at, cf_value* v) {
    const unsigned char* const p = s->b.v.p;
    cf_u64                     arg;
    unsigned                   b;
    size_t                     w;

    if (cfi_view_left(&s->b.v) < 9u) {
        return CF_FALSE;
    }
    b = *p;
    if ((b <= 0x7Fu) || (b >= 0xE0u)) {
        *at      = mp_at(s);
        v->type  = CF_TYPE_INT;
        v->u.i   = (b <= 0x7Fu) ? (cf_i64)b : ((cf_i64)b - 256);
        s->b.v.p = &p[1];
        return CF_TRUE;
    }
    if ((b < MP_NEAR_FIRST) || (b > 0xD3u)) {
        return CF_FALSE;
    }
    /* Eight bytes whatever its width is, which only moves them. */
    w   = (size_t)1 << (b & 3u);
    arg = cfi_big_at(&p[1], 8u) >> (64u - (8u * w));
#if CF_WITH_REAL
    if (b == 0xCBu) {
        if (((arg >> 52) & 0x7FFu) == 0x7FFu) {
            return CF_FALSE; /* not finite: a text, or refused */
        }
        *at = mp_at(s);
        cfi_value_bits(v, arg);
        s->b.v.p = &p[9];
        return CF_TRUE;
    }
#endif
    if (b == 0xCFu) {
        if (arg > (cf_u64)CF_I64_MAX) {
            return CF_FALSE;
        }
    } else {
        /* The sign of w bytes, over all eight: asked of no branch, for which are signed
           and which are under zero is what a processor cannot guess. */
        const unsigned below = (b >> 4) & 1u;
        const cf_u64   top   = (cf_u64)below << ((8u * w) - 1u);

        arg = (arg ^ top) - top;
    }
    (void)memcpy(&v->u.i, &arg, sizeof arg);
    *at      = mp_at(s);
    v->type  = CF_TYPE_INT;
    s->b.v.p = &p[1u + w];
    return CF_TRUE;
}

static cf_bool mp_item(mp_scan* s, const char* name, size_t nlen);

static cf_bool mp_enter(mp_scan* s, size_t start) {
    return (++s->depth > s->b.most) ? cfi_bin_deep(&s->b, start) : CF_TRUE;
}

static cf_bool mp_close(mp_scan* s) {
    --s->depth;
    return s->b.out->end(s->b.out->ctx) ? CF_TRUE : cfi_bin_unrecorded(&s->b);
}

/* A map key: a string, a slice of the document; anything else is refused
   by what it is. */
static cf_bool mp_key(mp_scan* s, const char** key, size_t* klen) {
    size_t   start = mp_at(s);
    unsigned b;
    cf_u64   n;
    cf_bool  failed;

    if (!cfi_view_has(&s->b.v, 1u)) {
        return cfi_bin_fail(&s->b, start, CF_REASON_TRUNCATED,
                            "the document ends inside a map");
    }
    b = *s->b.v.p++;
    if (mp_str_len(s, start, b, &n, &failed) != CF_FALSE) {
        return cfi_bin_text(&s->b, start, n, &s->b.key, CF_TRUE, key, klen);
    }
    if (failed != CF_FALSE) {
        return CF_FALSE;
    }
    (void)cf_error_set(
        s->b.err, CF_E_SOURCE, NULL, s->b.name,
        "%s, byte %zu: a key that is %s, which a configuration does not hold",
        s->b.name, start, mp_kind(b));
    cf_error_place_at(s->b.err, CF_REASON_KEY, 0, 0, start);
    return CF_FALSE;
}

static cf_bool mp_map(mp_scan* s, size_t start, cf_u64 pairs, const char* name,
                      size_t nlen) {
    cf_bool      root = (s->depth == 0) ? CF_TRUE : CF_FALSE;
    const size_t body = mp_at(s);
    cf_u64       left = pairs;
    cf_value     v;

    if (!cfi_bin_fits(&s->b, start, pairs, 2, "pairs")) {
        return CF_FALSE;
    }
    if (!mp_enter(s, start)) {
        return CF_FALSE;
    }
    if (!s->b.out->begin_table(s->b.out->ctx, name, nlen)) {
        if (root != CF_FALSE) {
            (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                               "%s: sink refused", s->b.name);
            cf_error_place(s->b.err, CF_REASON_STORAGE, 0, 0);
            return CF_FALSE;
        }
        return cfi_bin_refused(&s->b, start, name, nlen);
    }
    while (left > 0u) {
        const char* key  = NULL;
        size_t      klen = 0;
        size_t      at;
        cf_bool     ok;

        if (!mp_key(s, &key, &klen)) {
            return mp_recount(s, start, body, pairs, 2u, "pairs");
        }
        if (!cfi_view_has(&s->b.v, 1u)) {
            (void)cfi_bin_fail(&s->b, mp_at(s), CF_REASON_TRUNCATED,
                               "the document ends after a key, before its value");
            return mp_recount(s, start, body, pairs, 2u, "pairs");
        }
        if (mp_near(s, &at, &v)) {
            ok = cfi_bin_give(&s->b, at, key, klen, &v, CF_FALSE);
        } else {
            ok = mp_item(s, key, klen);
        }
        if (!ok) {
            return mp_recount(s, start, body, pairs, 2u, "pairs");
        }
        --left;
    }
    return mp_close(s);
}

static cf_bool mp_array(mp_scan* s, size_t start, cf_u64 items, const char* name,
                        size_t nlen) {
    const size_t body = mp_at(s);
    cf_u64       left = items;
    cf_value     v;

    if (!cfi_bin_fits(&s->b, start, items, 1, "items")) {
        return CF_FALSE;
    }
    if (!mp_enter(s, start)) {
        return CF_FALSE;
    }
    if (!s->b.out->begin_array(s->b.out->ctx, name, nlen)) {
        return cfi_bin_refused(&s->b, start, name, nlen);
    }
    while (left > 0u) {
        cf_bool ok;
        size_t  at;

        if (mp_near(s, &at, &v)) {
            ok = cfi_bin_give(&s->b, at, NULL, 0u, &v, CF_FALSE);
        } else {
            ok = mp_item(s, NULL, 0);
        }
        if (!ok) {
            return mp_recount(s, start, body, items, 1u, "items");
        }
        --left;
    }
    return mp_close(s);
}

/* The extension that the specification has itself: seconds in 4 bytes, nanoseconds in
   30 bits before seconds in 34, or 4 bytes of the one and 8 of the other. */
static cf_bool mp_timestamp(mp_scan* s, size_t start, size_t len, const char* name,
                            size_t nlen) {
    cf_u64 ns      = 0u;
    cf_u64 seconds = 0u;

    if ((len == 12u) && !cfi_bin_big(&s->b, start, 4u, &ns)) {
        return CF_FALSE;
    }
    if (!cfi_bin_big(&s->b, start, (len == 4u) ? 4u : 8u, &seconds)) {
        return CF_FALSE;
    }
    if (len == 8u) {
        ns      = seconds >> 34;
        seconds = seconds & (((cf_u64)1u << 34) - 1u);
    }
    if (ns > 999999999u) {
        return cfi_bin_fail(&s->b, start, CF_REASON_SYNTAX,
                            "a timestamp of a second's nanoseconds and more");
    }
    return cfi_bin_datetime(&s->b, start,
                            ((seconds >> 63) != 0u) ? (-(cf_i64)(~seconds) - 1)
                                                    : (cf_i64)seconds,
                            (cf_u32)ns, name, nlen);
}

/* An extension (ext 8/16/32, fixext 1 to 16): the timestamp, or refused by its type,
   which is read first, so the message names it. */
static cf_bool mp_ext(mp_scan* s, size_t start, unsigned b, const char* name,
                      size_t nlen) {
    cf_u64 len  = 0u;
    cf_u64 type = 0u;

    if ((b >= 0xC7u) && (b <= 0xC9u)) {
        static const size_t widths[] = {1, 2, 4};

        if (!mp_arg(s, start, widths[b - 0xC7u], &len)) {
            return CF_FALSE;
        }
    } else {
        /* d4 to d8 alone come here; the mask says it to an analyzer. */
        static const cf_u64 lengths[8] = {1u, 2u, 4u, 8u, 16u, 0u, 0u, 0u};

        len = lengths[(b - 0xD4u) & 7u];
    }
    if (!mp_arg(s, start, 1, &type)) {
        return CF_FALSE;
    }
    if ((type == 0xFFu) && ((len == 4u) || (len == 8u) || (len == 12u))) {
        return mp_timestamp(s, start, (size_t)len, name, nlen);
    }
    (void)cf_error_set(
        s->b.err, CF_E_SOURCE, NULL, s->b.name,
        "%s, byte %zu: an extension type %d, which a configuration does not "
        "hold",
        s->b.name, start, (int)(signed char)(unsigned char)type);
    cf_error_place_at(s->b.err, CF_REASON_UNSUPPORTED, 0, 0, start);
    return CF_FALSE;
}

static cf_bool mp_item(mp_scan* s, const char* name, size_t nlen) {
    size_t   start = mp_at(s);
    unsigned b;
    cf_u64   arg = 0;
    cf_value v;
    cf_bool  failed;

    if (!cfi_view_has(&s->b.v, 1u)) {
        return cfi_bin_fail(&s->b, start, CF_REASON_TRUNCATED,
                            "the document ends inside an item");
    }
    b = *s->b.v.p++;
    if (b <= 0x7Fu) {
        v.type = CF_TYPE_INT; /* cf_value_int, without the call */
        v.u.i  = (cf_i64)b;
        return cfi_bin_emit(&s->b, start, name, nlen, &v, CF_FALSE);
    }
    if (b >= 0xE0u) {
        v.type = CF_TYPE_INT; /* cf_value_int, without the call */
        v.u.i  = (cf_i64)b - 256;
        return cfi_bin_emit(&s->b, start, name, nlen, &v, CF_FALSE);
    }
    if (b <= 0x8Fu) {
        return mp_map(s, start, b & 0x0Fu, name, nlen);
    }
    if (b <= 0x9Fu) {
        return mp_array(s, start, b & 0x0Fu, name, nlen);
    }
    if (mp_str_len(s, start, b, &arg, &failed) != CF_FALSE) {
        const char* p   = NULL;
        size_t      len = 0;

        if (!cfi_bin_text(&s->b, start, arg, &s->b.text, CF_FALSE, &p, &len)) {
            return CF_FALSE;
        }
        cf_value_text(&v, p, len);
        return cfi_bin_emit(&s->b, start, name, nlen, &v, CF_FALSE);
    }
    if (failed != CF_FALSE) {
        return CF_FALSE;
    }
    switch (b) {
    case 0xC0u:
        cf_value_null(&v);
        return cfi_bin_emit(&s->b, start, name, nlen, &v, CF_FALSE);
    case 0xC1u:
        return cfi_bin_fail(&s->b, start, CF_REASON_SYNTAX,
                            "a byte MessagePack never uses");
    case 0xC2u:
    case 0xC3u:
        cf_value_bool(&v, (b == 0xC3u) ? CF_TRUE : CF_FALSE);
        return cfi_bin_emit(&s->b, start, name, nlen, &v, CF_FALSE);
    case 0xC4u:
    case 0xC5u:
    case 0xC6u:
        return cfi_bin_fail(&s->b, start, CF_REASON_UNSUPPORTED,
                            "a byte string, which a configuration has no type for");
    case 0xCAu:
    case 0xCBu:
#if CF_WITH_REAL
        return mp_float(s, start, b, name, nlen);
#else
        return cfi_bin_fail(&s->b, start, CF_REASON_UNSUPPORTED,
                            "this build has no floating point support");
#endif
    case 0xCCu:
    case 0xCDu:
    case 0xCEu:
    case 0xCFu:
        if (!mp_arg(s, start, (size_t)1 << ((size_t)b - 0xCCu), &arg)) {
            return CF_FALSE;
        }
        if (arg > (cf_u64)CF_I64_MAX) {
            return cfi_bin_fail(&s->b, start, CF_REASON_NUMBER_RANGE,
                                "an integer past 64 bits signed, which a configuration "
                                "does not hold");
        }
        cf_value_int(&v, (cf_i64)arg);
        return cfi_bin_emit(&s->b, start, name, nlen, &v, CF_FALSE);
    case 0xD0u:
    case 0xD1u:
    case 0xD2u:
    case 0xD3u: {
        size_t w = (size_t)1 << ((size_t)b - 0xD0u);
        cf_i64 i;

        if (!mp_arg(s, start, w, &arg)) {
            return CF_FALSE;
        }
        /* Two's complement of w bytes: a negative one is -(its complement
           in w bytes) - 1, with no conversion of a value past the signed
           range and no shift of a negative number. */
        if ((arg >> ((8u * w) - 1u)) != 0u) {
            cf_u64 mask = (w == 8u) ? ~(cf_u64)0 : (((cf_u64)1 << (8u * w)) - 1u);

            i = -(cf_i64)(~arg & mask) - 1;
        } else {
            i = (cf_i64)arg;
        }
        cf_value_int(&v, i);
        return cfi_bin_emit(&s->b, start, name, nlen, &v, CF_FALSE);
    }
    case 0xDCu:
    case 0xDDu:
        if (!mp_arg(s, start, (b == 0xDCu) ? 2u : 4u, &arg)) {
            return CF_FALSE;
        }
        return mp_array(s, start, arg, name, nlen);
    case 0xDEu:
    case 0xDFu:
        if (!mp_arg(s, start, (b == 0xDEu) ? 2u : 4u, &arg)) {
            return CF_FALSE;
        }
        return mp_map(s, start, arg, name, nlen);
    default:
        break;
    }
    return mp_ext(s, start, b, name, nlen); /* c7 to c9, d4 to d8: what is left */
}

/* The document, its bytes at s->b.v.p. */
static cf_bool mp_document(mp_scan* s) {
    unsigned b;
    cf_u64   pairs;

    cfi_bin_raise(&s->b);

    if (!cfi_view_has(&s->b.v, 1u)) {
        if (!cfi_view_ended(&s->b.v)) {
            return CF_FALSE;
        }
        (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                           "%s: the document is empty", s->b.name);
        cf_error_place_at(s->b.err, CF_REASON_EMPTY, 0, 0, 0);
        return CF_FALSE;
    }
    /* The top: a map. MessagePack has no byte order mark and no tag that
       says what the bytes are, so nothing is skipped. */
    b = *s->b.v.p++;
    if ((b >= 0x80u) && (b <= 0x8Fu)) {
        pairs = b & 0x0Fu;
    } else if ((b == 0xDEu) || (b == 0xDFu)) {
        if (!mp_arg(s, 0, (b == 0xDEu) ? 2u : 4u, &pairs)) {
            return CF_FALSE;
        }
    } else {
        (void)cf_error_set(
            s->b.err, CF_E_SOURCE, NULL, s->b.name,
            "%s, byte 0: a configuration is a map at the top, and this is %s",
            s->b.name, mp_kind(b));
        cf_error_place_at(s->b.err, CF_REASON_TOP_LEVEL, 0, 0, 0);
        return CF_FALSE;
    }
    if (!mp_map(s, 0, pairs, NULL, 0)) {
        return CF_FALSE;
    }
    return cfi_bin_end(&s->b);
}

static cf_bool mp_decode_with(const cf_blob* in, const cf_doc_sink* out,
                              cf_bool writeback, cf_error* err) {
    mp_scan s;

    cfi_bin_blob(&s.b, in, out, "MessagePack", "<msgpack>", err);
    s.b.writeback = writeback;
    s.depth       = 0;
    return mp_document(&s);
}

#if CF_WITH_STREAM
/* The same document from a feed. */
static cf_bool mp_decode_stream(const cf_codec* self, cf_feed* in,
                                const cf_doc_sink* out, cf_error* err) {
    cfi_window w;
    mp_scan    s;

    (void)self;
    if (!cfi_bin_feed(&s.b, &w, in, out, "MessagePack", err)) {
        return CF_FALSE;
    }
    s.depth = 0;
    return mp_document(&s);
}
#define MP_STREAM mp_decode_stream
#else
#define MP_STREAM NULL
#endif

static cf_bool mp_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    return mp_decode_with(in, out, CF_FALSE, err);
}

#if CF_WITH_EMIT
cf_bool cfi_msgpack_decode_writeback(const cf_blob* in, const cf_doc_sink* out,
                                     cf_error* err) {
    return mp_decode_with(in, out, CF_TRUE, err);
}
#endif

#if CF_WITH_EMIT

const cf_codec cf_codec_msgpack = {sizeof(cf_codec),
                                   "msgpack",
                                   ".msgpack;.mpk",
                                   CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_TYPED |
                                       CF_CODEC_ARRAYS | CF_CODEC_BINARY,
                                   mp_decode,
                                   cfi_msgpack_encoder,
                                   sizeof(mp_enc),
                                   NULL,
                                   NULL,
                                   MP_STREAM,
                                   NULL};

#else /* !CF_WITH_EMIT: read only */

const cf_codec cf_codec_msgpack = {sizeof(cf_codec),
                                   "msgpack",
                                   ".msgpack;.mpk",
                                   CF_CODEC_READ | CF_CODEC_TYPED | CF_CODEC_ARRAYS |
                                       CF_CODEC_BINARY,
                                   mp_decode,
                                   NULL,
                                   0,
                                   NULL,
                                   NULL,
                                   MP_STREAM,
                                   NULL};

#endif /* CF_WITH_EMIT */

#endif /* CF_WITH_MSGPACK */
