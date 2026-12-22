/*
 * msgpack.c - MessagePack, read and written. C89.
 *
 * The JSON data model in binary, as CBOR's (D-91, D-141). A configuration
 * is a map with string keys at the top; inside it maps, arrays, integers,
 * float 32 and float 64, strings, false, true and nil (null).
 *
 * What a configuration cannot hold is refused by name, never guessed at:
 * bin 8/16/32 (a byte string), every ext and fixext type with the
 * timestamp (-1) among them, the byte 0xc1 that MessagePack never uses, a
 * map key that is not a string, and a uint 64 past the 64-bit signed
 * range. An integer is read from its shortest form or a longer one, as
 * CBOR's heads are. Infinity and NaN are the text "inf", "-inf" and "nan",
 * typed by the contract as TOML's are (D-62). A later duplicate key wins.
 *
 * Every value is placed by the byte it starts at, "<name>, byte <n>",
 * counted from 0. Strings and keys are slices of the document.
 *
 * Written, every container's head is the 32-bit form (array 32, map 32):
 * the events do not say how many members a container has until its end,
 * and MessagePack has no indefinite length, so the count is written as
 * zero and patched at the end, when its four bytes were stored. A sink
 * that only measures keeps the length and needs no patch.
 */

#include "configforge/cf_numeric.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include <float.h>
#include <stddef.h>
#include <string.h>

#if CF_WITH_MSGPACK

typedef struct mp_scan {
    const unsigned char* base;
    const unsigned char* p;
    const unsigned char* end;
    const char*          name;
    const cf_doc_sink*   out;
    cf_error*            err;
    int                  depth;
    cf_bool              writeback;
    char                 where[CF_PATH_MAX + 32];
} mp_scan;

static size_t mp_left(const mp_scan* s) {
    return (size_t)(s->end - s->p);
}

static size_t mp_at(const mp_scan* s) {
    return (size_t)(s->p - s->base);
}

/* "<name>, byte <n>: <what>" */
static cf_bool mp_fail(mp_scan* s, size_t off, int reason, const char* what) {
    cf_error_set(s->err, CF_E_SOURCE, NULL, s->name, "%s, byte %zu: %s", s->name, off,
                 what);
    cf_error_place_at(s->err, reason, 0, 0, off);
    return CF_FALSE;
}

/* What an item that starts with byte b is, for the messages that say
   what was found. */
static const char* mp_kind(unsigned b) {
    if (b <= 0x7Fu || b >= 0xE0u || (b >= 0xCCu && b <= 0xD3u)) {
        return "an integer";
    }
    if (b <= 0x8Fu || b == 0xDEu || b == 0xDFu) {
        return "a map";
    }
    if (b <= 0x9Fu || b == 0xDCu || b == 0xDDu) {
        return "an array";
    }
    if (b <= 0xBFu || (b >= 0xD9u && b <= 0xDBu)) {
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

/* n bytes big-endian after the byte at s->p, s->p left past them; false,
   with the refusal, when the document ends first. */
static cf_bool mp_arg(mp_scan* s, size_t start, size_t n, cf_u64* arg) {
    size_t i;
    cf_u64 v = 0;

    if (mp_left(s) < n) {
        return mp_fail(s, start, CF_REASON_TRUNCATED,
                       "the document ends inside an item");
    }
    for (i = 0; i < n; ++i) {
        v = (v << 8) | (cf_u64)s->p[i];
    }
    s->p += n;
    *arg = v;
    return CF_TRUE;
}

/* A count or a length of `n` units, each `unit` bytes at least, held to
   the bytes that are left before anything is read. */
static cf_bool mp_fits(mp_scan* s, size_t start, cf_u64 n, size_t unit,
                       const char* of) {
    if (n > (cf_u64)(mp_left(s) / unit)) {
        cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                     "%s, byte %zu: a length of %U %s, %zu bytes are left", s->name,
                     start, n, of, mp_left(s));
        cf_error_place_at(s->err, CF_REASON_TRUNCATED, 0, 0, start);
        return CF_FALSE;
    }
    return CF_TRUE;
}

static void mp_place(mp_scan* s, size_t off, cf_loc* at) {
    static const char tail[] = ", byte ";
    size_t            room   = sizeof s->where - 1u - (sizeof tail - 1u) - 20u;
    size_t            n      = strlen(s->name);
    size_t            k;

    if (n > room) {
        n = room;
    }
    memcpy(s->where, s->name, n);
    memcpy(s->where + n, tail, sizeof tail - 1u);
    k = n + sizeof tail - 1u;
    cf_u64_to_text((cf_u64)off, s->where + k, sizeof s->where - k);
    at->file = s->where;
    at->line = 0;
    at->col  = 0;
}

/* The sink refused something named, or not named. */
static cf_bool mp_refused(mp_scan* s, size_t off, const char* name, size_t nlen) {
    if (name == NULL) {
        return mp_fail(s, off, CF_REASON_STORAGE, "the value could not be recorded");
    }
    cf_error_set(s->err, CF_E_KEY, NULL, s->name,
                 "%s, byte %zu: '%S' is not a valid key", s->name, off, name, nlen);
    cf_error_place_at(s->err, CF_REASON_KEY, 0, 0, off);
    return CF_FALSE;
}

static cf_bool mp_emit(mp_scan* s, size_t start, const char* name, size_t nlen,
                       const cf_value* v, cf_bool textual) {
    cf_loc at;

    mp_place(s, start, &at);
    if (!s->out->scalar(s->out->ctx, name, nlen, v, textual, &at)) {
        return mp_refused(s, start, name, nlen);
    }
    return CF_TRUE;
}

/* The bytes of a string whose length is read: a slice of the document,
   UTF-8. */
static cf_bool mp_str_bytes(mp_scan* s, size_t start, cf_u64 n, const char** p,
                            size_t* len) {
    if (!mp_fits(s, start, n, 1, "bytes")) {
        return CF_FALSE;
    }
    *p   = (const char*)s->p;
    *len = (size_t)n;
    if (!cf_text_is_utf8(*p, *len)) {
        return mp_fail(s, start, CF_REASON_UTF8, "a string that is not UTF-8");
    }
    s->p += *len;
    return CF_TRUE;
}

/* A string's length from its first byte b, read past: fixstr, str 8, 16
   or 32. CF_FALSE with nothing set when b starts no string. */
static cf_bool mp_str_len(mp_scan* s, size_t start, unsigned b, cf_u64* n,
                          cf_bool* failed) {
    *failed = CF_FALSE;
    if (b >= 0xA0u && b <= 0xBFu) {
        *n = b;
        *n &= 0x1Fu;
        return CF_TRUE;
    }
    if (b >= 0xD9u && b <= 0xDBu) {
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
    double   d;
    cf_u64   bits;
    cf_value v;

    if (!mp_arg(s, start, (b == 0xCAu) ? 4u : 8u, &bits)) {
        return CF_FALSE;
    }
    d    = (b == 0xCAu) ? cf_f64_from_f32_bits((cf_u32)bits) : cf_f64_from_bits(bits);
    bits = cf_f64_bits(d);
    if (((bits >> 52) & 0x7FFu) == 0x7FFu) {
        const char* t = "nan";

        if (s->writeback) {
            cf_error_set(
                s->err, CF_E_CAPABILITY, NULL, s->name,
                "%s, byte %zu: cannot write back a non-finite MessagePack number",
                s->name, start);
            cf_error_place_at(s->err, CF_REASON_UNSUPPORTED, 0, 0, start);
            return CF_FALSE;
        }
        if ((bits & (((cf_u64)1 << 52) - 1u)) == 0) {
            t = ((bits >> 63) != 0) ? "-inf" : "inf";
        }
        cf_value_text(&v, t, strlen(t));
        return mp_emit(s, start, name, nlen, &v, CF_TRUE);
    }
    cf_value_real(&v, d);
    return mp_emit(s, start, name, nlen, &v, CF_FALSE);
}

#endif /* CF_WITH_REAL */

static cf_bool mp_item(mp_scan* s, const char* name, size_t nlen);

static cf_bool mp_enter(mp_scan* s, size_t start) {
    if (++s->depth > CF_MAX_DEPTH) {
        cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                     "%s, byte %zu: nests deeper than %d levels", s->name, start,
                     (int)CF_MAX_DEPTH);
        cf_error_place_at(s->err, CF_REASON_DEPTH, 0, 0, start);
        return CF_FALSE;
    }
    return CF_TRUE;
}

static cf_bool mp_close(mp_scan* s) {
    --s->depth;
    if (!s->out->end(s->out->ctx)) {
        cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                     "%s: the document could not be recorded", s->name);
        cf_error_place(s->err, CF_REASON_STORAGE, 0, 0);
        return CF_FALSE;
    }
    return CF_TRUE;
}

/* A map key: a string, a slice of the document; anything else is refused
   by what it is. */
static cf_bool mp_key(mp_scan* s, const char** key, size_t* klen) {
    size_t   start = mp_at(s);
    unsigned b;
    cf_u64   n;
    cf_bool  failed;

    if (s->p >= s->end) {
        return mp_fail(s, start, CF_REASON_TRUNCATED, "the document ends inside a map");
    }
    b = *s->p++;
    if (mp_str_len(s, start, b, &n, &failed)) {
        return mp_str_bytes(s, start, n, key, klen);
    }
    if (failed) {
        return CF_FALSE;
    }
    cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                 "%s, byte %zu: a key that is %s, which a configuration does not hold",
                 s->name, start, mp_kind(b));
    cf_error_place_at(s->err, CF_REASON_KEY, 0, 0, start);
    return CF_FALSE;
}

static cf_bool mp_map(mp_scan* s, size_t start, cf_u64 pairs, const char* name,
                      size_t nlen) {
    cf_bool root = (s->depth == 0) ? CF_TRUE : CF_FALSE;
    cf_u64  left = pairs;

    if (!mp_fits(s, start, pairs, 2, "pairs")) {
        return CF_FALSE;
    }
    if (!mp_enter(s, start)) {
        return CF_FALSE;
    }
    if (!s->out->begin_table(s->out->ctx, name, nlen)) {
        if (root) {
            cf_error_set(s->err, CF_E_SOURCE, NULL, s->name, "%s: sink refused",
                         s->name);
            cf_error_place(s->err, CF_REASON_STORAGE, 0, 0);
            return CF_FALSE;
        }
        return mp_refused(s, start, name, nlen);
    }
    while (left > 0) {
        const char* key  = NULL;
        size_t      klen = 0;

        if (!mp_key(s, &key, &klen)) {
            return CF_FALSE;
        }
        if (s->p >= s->end) {
            return mp_fail(s, mp_at(s), CF_REASON_TRUNCATED,
                           "the document ends after a key, before its value");
        }
        if (!mp_item(s, key, klen)) {
            return CF_FALSE;
        }
        --left;
    }
    return mp_close(s);
}

static cf_bool mp_array(mp_scan* s, size_t start, cf_u64 items, const char* name,
                        size_t nlen) {
    cf_u64 left = items;

    if (!mp_fits(s, start, items, 1, "items")) {
        return CF_FALSE;
    }
    if (!mp_enter(s, start)) {
        return CF_FALSE;
    }
    if (!s->out->begin_array(s->out->ctx, name, nlen)) {
        return mp_refused(s, start, name, nlen);
    }
    while (left > 0) {
        if (!mp_item(s, NULL, 0)) {
            return CF_FALSE;
        }
        --left;
    }
    return mp_close(s);
}

/* An extension (ext 8/16/32, fixext 1 to 16): refused by its type, which
   is read first, so the message names it. */
static cf_bool mp_ext(mp_scan* s, size_t start, unsigned b) {
    cf_u64 len, type;

    if (b >= 0xC7u && b <= 0xC9u) {
        static const size_t widths[] = {1, 2, 4};

        if (!mp_arg(s, start, widths[b - 0xC7u], &len)) {
            return CF_FALSE;
        }
    }
    if (!mp_arg(s, start, 1, &type)) {
        return CF_FALSE;
    }
    cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                 "%s, byte %zu: an extension type %d, which a configuration does not "
                 "hold",
                 s->name, start, (int)(signed char)(unsigned char)type);
    cf_error_place_at(s->err, CF_REASON_UNSUPPORTED, 0, 0, start);
    return CF_FALSE;
}

static cf_bool mp_item(mp_scan* s, const char* name, size_t nlen) {
    size_t   start = mp_at(s);
    unsigned b;
    cf_u64   arg;
    cf_value v;
    cf_bool  failed;

    if (s->p >= s->end) {
        return mp_fail(s, start, CF_REASON_TRUNCATED,
                       "the document ends inside an item");
    }
    b = *s->p++;
    if (b <= 0x7Fu) {
        cf_value_int(&v, (cf_i64)b);
        return mp_emit(s, start, name, nlen, &v, CF_FALSE);
    }
    if (b >= 0xE0u) {
        cf_value_int(&v, (cf_i64)b - 256);
        return mp_emit(s, start, name, nlen, &v, CF_FALSE);
    }
    if (b <= 0x8Fu) {
        return mp_map(s, start, b & 0x0Fu, name, nlen);
    }
    if (b <= 0x9Fu) {
        return mp_array(s, start, b & 0x0Fu, name, nlen);
    }
    if (mp_str_len(s, start, b, &arg, &failed)) {
        const char* p   = NULL;
        size_t      len = 0;

        if (!mp_str_bytes(s, start, arg, &p, &len)) {
            return CF_FALSE;
        }
        cf_value_text(&v, p, len);
        return mp_emit(s, start, name, nlen, &v, CF_FALSE);
    }
    if (failed) {
        return CF_FALSE;
    }
    switch (b) {
    case 0xC0u:
        cf_value_null(&v);
        return mp_emit(s, start, name, nlen, &v, CF_FALSE);
    case 0xC1u:
        return mp_fail(s, start, CF_REASON_SYNTAX, "a byte MessagePack never uses");
    case 0xC2u:
    case 0xC3u:
        cf_value_bool(&v, (b == 0xC3u) ? CF_TRUE : CF_FALSE);
        return mp_emit(s, start, name, nlen, &v, CF_FALSE);
    case 0xC4u:
    case 0xC5u:
    case 0xC6u:
        return mp_fail(s, start, CF_REASON_UNSUPPORTED,
                       "a byte string, which a configuration has no type for");
    case 0xCAu:
    case 0xCBu:
#if CF_WITH_REAL
        return mp_float(s, start, b, name, nlen);
#else
        return mp_fail(s, start, CF_REASON_UNSUPPORTED,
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
            return mp_fail(s, start, CF_REASON_NUMBER_RANGE,
                           "an integer past 64 bits signed, which a configuration "
                           "does not hold");
        }
        cf_value_int(&v, (cf_i64)arg);
        return mp_emit(s, start, name, nlen, &v, CF_FALSE);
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
        if ((arg >> (8u * w - 1u)) != 0) {
            cf_u64 mask = (w == 8u) ? ~(cf_u64)0 : (((cf_u64)1 << (8u * w)) - 1u);

            i = -(cf_i64)(~arg & mask) - 1;
        } else {
            i = (cf_i64)arg;
        }
        cf_value_int(&v, i);
        return mp_emit(s, start, name, nlen, &v, CF_FALSE);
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
    return mp_ext(s, start, b); /* c7 to c9, d4 to d8: what is left */
}

static cf_bool mp_decode_with(const cf_blob* in, const cf_doc_sink* out,
                              cf_bool writeback, cf_error* err) {
    mp_scan  s;
    unsigned b;
    cf_u64   pairs;

    s.base      = (const unsigned char*)in->p;
    s.p         = s.base;
    s.end       = s.base + ((in->p != NULL) ? in->n : 0);
    s.name      = (in->name != NULL) ? in->name : "<msgpack>";
    s.out       = out;
    s.err       = err;
    s.depth     = 0;
    s.writeback = writeback;

    if (s.p == s.end) {
        cf_error_set(err, CF_E_SOURCE, NULL, s.name, "%s: the document is empty",
                     s.name);
        cf_error_place_at(err, CF_REASON_EMPTY, 0, 0, 0);
        return CF_FALSE;
    }
    /* The top: a map. MessagePack has no byte order mark and no tag that
       says what the bytes are, so nothing is skipped. */
    b = *s.p++;
    if (b >= 0x80u && b <= 0x8Fu) {
        pairs = b & 0x0Fu;
    } else if (b == 0xDEu || b == 0xDFu) {
        if (!mp_arg(&s, 0, (b == 0xDEu) ? 2u : 4u, &pairs)) {
            return CF_FALSE;
        }
    } else {
        cf_error_set(err, CF_E_SOURCE, NULL, s.name,
                     "%s, byte 0: a configuration is a map at the top, and this is %s",
                     s.name, mp_kind(b));
        cf_error_place_at(err, CF_REASON_TOP_LEVEL, 0, 0, 0);
        return CF_FALSE;
    }
    if (!mp_map(&s, 0, pairs, NULL, 0)) {
        return CF_FALSE;
    }
    if (s.p != s.end) {
        return mp_fail(&s, mp_at(&s), CF_REASON_TRAILING, "data after the document");
    }
    return CF_TRUE;
}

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

/* ================================================================== *
 * Writing
 * ================================================================== */

/* For each open container, where its four count bytes are and how many
   members it has so far: 32-bit both, so the state fits whatever
   CF_MAX_DEPTH is (an offset past 4 GiB is refused where it is stored). */
typedef struct mp_open {
    cf_u32 at;
    cf_u32 n;
} mp_open;

typedef struct mp_enc {
    cf_encoder_head head; /* first: cf_emit sets CF_ENCODE_ESCAPE_REFS */
    cf_sink*        out;
    int             depth;
    mp_open         open[CF_MAX_DEPTH];
} mp_enc;

/* cf_emit keeps this on its own frame, in CF_ENCODER_STATE_MAX bytes. */
typedef char mp_enc_fits[(sizeof(mp_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];

/* A first byte and the n bytes of `arg` after it, big-endian. */
static void mp_put(cf_sink* out, unsigned first, cf_u64 arg, size_t n) {
    unsigned char b[9];
    size_t        i;

    b[0] = (unsigned char)first;
    for (i = 0; i < n; ++i) {
        b[1 + i] = (unsigned char)((arg >> (8u * (unsigned)(n - 1 - i))) & 0xFFu);
    }
    cf_sink_write(out, (const char*)b, n + 1);
}

/* A string's head in its shortest form; false past 32 bits. */
static cf_bool mp_put_str_head(cf_sink* out, cf_u64 n) {
    if (n < 32u) {
        mp_put(out, 0xA0u | (unsigned)n, 0, 0);
    } else if (n <= 0xFFu) {
        mp_put(out, 0xD9u, n, 1);
    } else if (n <= 0xFFFFu) {
        mp_put(out, 0xDAu, n, 2);
    } else if (n <= 0xFFFFFFFFu) {
        mp_put(out, 0xDBu, n, 4);
    } else {
        return CF_FALSE;
    }
    return CF_TRUE;
}

/* A string; with `escape`, each ${ as $${, which the length counts. */
static cf_bool mp_put_text(cf_sink* out, const char* p, size_t n, cf_bool escape) {
    size_t from = 0, extra = 0;

    if (escape) {
        extra = cf_text_ref_count(p, n);
    }
    if (!mp_put_str_head(out, (cf_u64)n + (cf_u64)extra)) {
        return CF_FALSE;
    }
    if (extra != 0) {
        size_t i;
        for (i = cf_text_ref_next(p, n, 0); i < n; i = cf_text_ref_next(p, n, i + 1)) {
            cf_sink_write(out, p + from, i + 1 - from);
            cf_sink_putc(out, '$');
            from = i + 1;
        }
    }
    cf_sink_write(out, p + from, n - from);
    return CF_TRUE;
}

/* An integer in its shortest form. */
static void mp_put_int(cf_sink* out, cf_i64 i) {
    if (i >= 0) {
        cf_u64 u = (cf_u64)i;

        if (u <= 0x7Fu) {
            mp_put(out, (unsigned)u, 0, 0);
        } else if (u <= 0xFFu) {
            mp_put(out, 0xCCu, u, 1);
        } else if (u <= 0xFFFFu) {
            mp_put(out, 0xCDu, u, 2);
        } else if (u <= 0xFFFFFFFFu) {
            mp_put(out, 0xCEu, u, 4);
        } else {
            mp_put(out, 0xCFu, u, 8);
        }
        return;
    }
    /* Two's complement: (cf_u64)i is i modulo 2^64, and mp_put writes its
       low n bytes. */
    if (i >= -32) {
        mp_put(out, (unsigned)(i + 256), 0, 0);
    } else if (i >= -128) {
        mp_put(out, 0xD0u, (cf_u64)i, 1);
    } else if (i >= -32768) {
        mp_put(out, 0xD1u, (cf_u64)i, 2);
    } else if (i >= -2147483647L - 1) {
        mp_put(out, 0xD2u, (cf_u64)i, 4);
    } else {
        mp_put(out, 0xD3u, (cf_u64)i, 8);
    }
}

#if CF_WITH_REAL

typedef char mp_float_is_32[(sizeof(float) == 4) ? 1 : -1];

/* A real as float 32 when that holds it exactly, else float 64; NaN and
   the infinities as float 32. */
static void mp_put_real(cf_sink* out, double d) {
    cf_u64 bits = cf_f64_bits(d);
    cf_u32 single;
    float  f;

    if (((bits >> 52) & 0x7FFu) == 0x7FFu) {
        if ((bits & (((cf_u64)1 << 52) - 1u)) != 0) {
            single = 0x7FC00000u;
        } else {
            single = ((bits >> 63) != 0) ? 0xFF800000u : 0x7F800000u;
        }
        mp_put(out, 0xCAu, single, 4);
        return;
    }
    /* A double past FLT_MAX is not converted: that is undefined. The
       single is judged by its stored bits. */
    if (d <= (double)FLT_MAX && d >= -(double)FLT_MAX) {
        f = (float)d;
        memcpy(&single, &f, sizeof single);
        if (cf_f64_from_f32_bits(single) == d) {
            mp_put(out, 0xCAu, single, 4);
            return;
        }
    }
    mp_put(out, 0xCBu, bits, 8);
}

#endif /* CF_WITH_REAL */

/* One member more in the container open at the encoder's depth. */
static cf_bool mp_enc_member(mp_enc* e) {
    if (e->depth >= 0) {
        if (e->open[e->depth].n == 0xFFFFFFFFu) {
            return CF_FALSE;
        }
        ++e->open[e->depth].n;
    }
    return CF_TRUE;
}

/* A map or an array: its key in the container around it, its head with
   a count of zero, and the place of the count. */
static cf_bool mp_enc_open(mp_enc* e, const char* name, size_t n, unsigned head) {
    size_t at;

    if (e->depth < -1 || e->depth >= CF_MAX_DEPTH - 1) {
        return CF_FALSE;
    }
    if (!mp_enc_member(e)) {
        return CF_FALSE;
    }
    if (e->depth >= 0 && name != NULL && !mp_put_text(e->out, name, n, CF_FALSE)) {
        return CF_FALSE;
    }
    at = e->out->len + 1u;
    if (at > 0xFFFFFFFFu && e->out->buf != NULL && at + 4u < e->out->cap) {
        return CF_FALSE; /* a count stored where 32 bits cannot say */
    }
    mp_put(e->out, head, 0, 4);
    ++e->depth;
    e->open[e->depth].at = (cf_u32)at;
    e->open[e->depth].n  = 0;
    return CF_TRUE;
}

static cf_bool mp_enc_table(void* ctx, const char* name, size_t n) {
    return mp_enc_open((mp_enc*)ctx, name, n, 0xDFu);
}

static cf_bool mp_enc_array(void* ctx, const char* name, size_t n) {
    return mp_enc_open((mp_enc*)ctx, name, n, 0xDDu);
}

static cf_bool mp_enc_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                             cf_bool textual, const cf_loc* at) {
    mp_enc* e = (mp_enc*)ctx;

    (void)textual;
    (void)at;
    if (!mp_enc_member(e)) {
        return CF_FALSE;
    }
    /* A key holds no $, so there is nothing in it to double. */
    if (name != NULL && !mp_put_text(e->out, name, n, CF_FALSE)) {
        return CF_FALSE;
    }
    switch (v->type) {
    case CF_TYPE_TEXT:
        return mp_put_text(e->out, v->u.t.p, v->u.t.n,
                           ((e->head.flags & CF_ENCODE_ESCAPE_REFS) != 0) ? CF_TRUE
                                                                          : CF_FALSE);
    case CF_TYPE_NULL:
        mp_put(e->out, 0xC0u, 0, 0);
        break;
    case CF_TYPE_BOOL:
        mp_put(e->out, v->u.b ? 0xC3u : 0xC2u, 0, 0);
        break;
    case CF_TYPE_INT:
        mp_put_int(e->out, v->u.i);
        break;
    case CF_TYPE_REAL:
#if CF_WITH_REAL
        mp_put_real(e->out, v->u.r);
        break;
#else
        return CF_FALSE;
#endif
    }
    return CF_TRUE;
}

/* A container closes: its count is written into the four bytes kept for
   it, when the sink stored them (a measuring sink stores nothing). */
static cf_bool mp_enc_end(void* ctx) {
    mp_enc*  e = (mp_enc*)ctx;
    cf_sink* out;
    size_t   at;
    cf_u32   n;

    if (e->depth < 0) {
        return CF_FALSE;
    }
    out = e->out;
    at  = e->open[e->depth].at;
    n   = e->open[e->depth].n;
    --e->depth;
    /* As cf_sink_write: a byte at `at` is stored when at + 1 < cap. */
    if (out->buf != NULL && at + 4u < out->cap) {
        out->buf[at]      = (char)(unsigned char)((n >> 24) & 0xFFu);
        out->buf[at + 1u] = (char)(unsigned char)((n >> 16) & 0xFFu);
        out->buf[at + 2u] = (char)(unsigned char)((n >> 8) & 0xFFu);
        out->buf[at + 3u] = (char)(unsigned char)(n & 0xFFu);
    }
    return CF_TRUE;
}

static cf_bool mp_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    mp_enc* e = (mp_enc*)state;

    if (e == NULL || sink == NULL) {
        return CF_FALSE;
    }
    memset(e, 0, sizeof *e);
    e->out   = out;
    e->depth = -1;

    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = mp_enc_table;
    sink->begin_array = mp_enc_array;
    sink->scalar      = mp_enc_scalar;
    sink->end         = mp_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

const cf_codec cf_codec_msgpack = {sizeof(cf_codec),
                                   "msgpack",
                                   ".msgpack;.mpk",
                                   CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_TYPED |
                                       CF_CODEC_ARRAYS | CF_CODEC_BINARY,
                                   mp_decode,
                                   mp_encoder,
                                   sizeof(mp_enc),
                                   NULL,
                                   NULL,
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
                                   NULL};

#endif /* CF_WITH_EMIT */

#endif /* CF_WITH_MSGPACK */
