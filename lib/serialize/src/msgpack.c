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

#include "configforge/cf_numeric.h"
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
    cfi_view           v;
    const char*        name;
    const cf_doc_sink* out;
    cf_error*          err;
    int                depth;
    cf_bool            writeback;
    cfi_gather         text; /* a stream's string longer than its window */
    cfi_gather         key;  /* and its keys */
    size_t placed; /* how much of `where` every place has, 0 before the first */
    char   where[CF_PATH_MAX + 32];
} mp_scan;

static size_t mp_left(const mp_scan* s) {
    return cfi_view_left(&s->v);
}

static size_t mp_at(const mp_scan* s) {
    return cfi_view_at(&s->v);
}

/* "<name>, byte <n>: <what>" */
static cf_bool mp_fail(mp_scan* s, size_t off, int reason, const char* what) {
    if (reason == CF_REASON_TRUNCATED && !cfi_view_ended(&s->v)) {
        return CF_FALSE;
    }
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

/* n bytes big-endian after the byte at s->v.p, s->v.p left past them; false,
   with the refusal, when the document ends first. */
static cf_bool mp_arg(mp_scan* s, size_t start, size_t n, cf_u64* arg) {
    size_t i;
    cf_u64 v = 0;

    if (!cfi_view_has(&s->v, n)) {
        return mp_fail(s, start, CF_REASON_TRUNCATED,
                       "the document ends inside an item");
    }
    for (i = 0; i < n; ++i) {
        v = (v << 8) | (cf_u64)s->v.p[i];
    }
    s->v.p += n;
    *arg = v;
    return CF_TRUE;
}

/* What a length of `n` units says too much of, with `left` bytes there. */
static cf_bool mp_over(mp_scan* s, size_t start, cf_u64 n, const char* of,
                       size_t left) {
    cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                 "%s, byte %zu: a length of %U %s, %zu bytes are left", s->name, start,
                 n, of, left);
    cf_error_place_at(s->err, CF_REASON_TRUNCATED, 0, 0, start);
    return CF_FALSE;
}

/* A count or a length of `n` units, each `unit` bytes at least, held to
   the bytes that are left before anything is read. A stream shows what a
   window holds: a count of more is mp_recount's when the input ends. */
static cf_bool mp_fits(mp_scan* s, size_t start, cf_u64 n, size_t unit,
                       const char* of) {
    if (n <= (cf_u64)(mp_left(s) / unit)) {
        return CF_TRUE;
    }
    if (cfi_streamed(s->v.w)) {
        cfi_view_fill(&s->v, n * (cf_u64)unit);
        if (n <= (cf_u64)(mp_left(s) / unit) ||
            mp_left(s) >= (size_t)CF_STREAM_WINDOW) {
            return CF_TRUE;
        }
    }
    return cfi_view_ended(&s->v) ? mp_over(s, start, n, of, mp_left(s)) : CF_FALSE;
}

/* A container that was refused, its items beginning at `body`: when a stream
   ended inside it and it counted more than there was, that is the refusal, as
   the whole read has it. */
static cf_bool mp_recount(mp_scan* s, size_t start, size_t body, cf_u64 n, size_t unit,
                          const char* of) {
    if (s->v.cut && n > (cf_u64)((s->v.total - body) / unit)) {
        (void)mp_over(s, start, n, of, s->v.total - body);
    }
    return CF_FALSE;
}

static void mp_place(mp_scan* s, size_t off, cf_loc* at) {
    if (s->placed == 0) {
        /* What every place begins with, written once. */
        static const char tail[] = ", byte ";
        size_t            room   = sizeof s->where - 1u - (sizeof tail - 1u) - 20u;
        size_t            n      = strlen(s->name);

        if (n > room) {
            n = room;
        }
        memcpy(s->where, s->name, n);
        memcpy(s->where + n, tail, sizeof tail - 1u);
        s->placed = n + sizeof tail - 1u;
    }
    cf_u64_to_text((cf_u64)off, s->where + s->placed, sizeof s->where - s->placed);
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

/* A stream's string that a slice of the window cannot be. */
static cf_bool mp_gather(mp_scan* s, size_t start, cf_u64 n, cfi_gather* g) {
    cf_bool      whole = CF_FALSE;
    const size_t got   = cfi_view_gather(&s->v, s->out, g, 0u, n, &whole);

    if (whole) {
        return cf_error_set(s->err, CF_E_MEMORY, NULL, s->name,
                            "no room to decode a MessagePack string");
    }
    if ((cf_u64)got == n) {
        return CF_TRUE;
    }
    return cfi_view_ended(&s->v) ? mp_over(s, start, n, "bytes", got) : CF_FALSE;
}

/* The bytes of a string whose length is read, UTF-8: a slice of the document;
   of a stream, a slice of the window, or gathered in `g` when it is longer or
   `kept` for longer. */
static cf_bool mp_str_bytes(mp_scan* s, size_t start, cf_u64 n, cfi_gather* g,
                            cf_bool kept, const char** p, size_t* len) {
    if (cfi_streamed(s->v.w) && (kept || n > (cf_u64)CF_STREAM_WINDOW)) {
        if (!mp_gather(s, start, n, g)) {
            return CF_FALSE;
        }
        *p   = g->p;
        *len = (size_t)n;
    } else {
        if (!mp_fits(s, start, n, 1, "bytes")) {
            return CF_FALSE;
        }
        *p   = (const char*)s->v.p;
        *len = (size_t)n;
        s->v.p += *len;
    }
    if (!cf_text_is_utf8(*p, *len)) {
        return mp_fail(s, start, CF_REASON_UTF8, "a string that is not UTF-8");
    }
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

    if (!cfi_view_has(&s->v, 1u)) {
        return mp_fail(s, start, CF_REASON_TRUNCATED, "the document ends inside a map");
    }
    b = *s->v.p++;
    if (mp_str_len(s, start, b, &n, &failed)) {
        return mp_str_bytes(s, start, n, &s->key, CF_TRUE, key, klen);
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
    cf_bool      root = (s->depth == 0) ? CF_TRUE : CF_FALSE;
    const size_t body = mp_at(s);
    cf_u64       left = pairs;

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
            return mp_recount(s, start, body, pairs, 2u, "pairs");
        }
        if (!cfi_view_has(&s->v, 1u)) {
            (void)mp_fail(s, mp_at(s), CF_REASON_TRUNCATED,
                          "the document ends after a key, before its value");
            return mp_recount(s, start, body, pairs, 2u, "pairs");
        }
        if (!mp_item(s, key, klen)) {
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
            return mp_recount(s, start, body, items, 1u, "items");
        }
        --left;
    }
    return mp_close(s);
}

/* An extension (ext 8/16/32, fixext 1 to 16): refused by its type, which
   is read first, so the message names it. */
static cf_bool mp_ext(mp_scan* s, size_t start, unsigned b) {
    cf_u64 len;
    cf_u64 type = 0u;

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
    cf_u64   arg = 0;
    cf_value v;
    cf_bool  failed;

    if (!cfi_view_has(&s->v, 1u)) {
        return mp_fail(s, start, CF_REASON_TRUNCATED,
                       "the document ends inside an item");
    }
    b = *s->v.p++;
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

        if (!mp_str_bytes(s, start, arg, &s->text, CF_FALSE, &p, &len)) {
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

/* The document, its bytes at s->v.p. */
static cf_bool mp_document(mp_scan* s) {
    unsigned b;
    cf_u64   pairs;

    if (!cfi_view_has(&s->v, 1u)) {
        if (!cfi_view_ended(&s->v)) {
            return CF_FALSE;
        }
        cf_error_set(s->err, CF_E_SOURCE, NULL, s->name, "%s: the document is empty",
                     s->name);
        cf_error_place_at(s->err, CF_REASON_EMPTY, 0, 0, 0);
        return CF_FALSE;
    }
    /* The top: a map. MessagePack has no byte order mark and no tag that
       says what the bytes are, so nothing is skipped. */
    b = *s->v.p++;
    if (b >= 0x80u && b <= 0x8Fu) {
        pairs = b & 0x0Fu;
    } else if (b == 0xDEu || b == 0xDFu) {
        if (!mp_arg(s, 0, (b == 0xDEu) ? 2u : 4u, &pairs)) {
            return CF_FALSE;
        }
    } else {
        cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                     "%s, byte 0: a configuration is a map at the top, and this is %s",
                     s->name, mp_kind(b));
        cf_error_place_at(s->err, CF_REASON_TOP_LEVEL, 0, 0, 0);
        return CF_FALSE;
    }
    if (!mp_map(s, 0, pairs, NULL, 0)) {
        return CF_FALSE;
    }
    if (cfi_view_has(&s->v, 1u)) {
        return mp_fail(s, mp_at(s), CF_REASON_TRAILING, "data after the document");
    }
    return (!cfi_streamed(s->v.w) || !cfi_window_failed(s->v.w)) ? CF_TRUE : CF_FALSE;
}

static cf_bool mp_decode_with(const cf_blob* in, const cf_doc_sink* out,
                              cf_bool writeback, cf_error* err) {
    mp_scan s;

    memset(&s, 0, offsetof(mp_scan, where));
    s.v.base    = (const unsigned char*)in->p;
    s.v.p       = s.v.base;
    s.v.end     = s.v.base + ((in->p != NULL) ? in->n : 0);
    s.name      = (in->name != NULL) ? in->name : "<msgpack>";
    s.out       = out;
    s.err       = err;
    s.writeback = writeback;
    return mp_document(&s);
}

#if CF_WITH_STREAM
/* The same document from a feed. */
static cf_bool mp_decode_stream(const cf_codec* self, cf_feed* in,
                                const cf_doc_sink* out, cf_error* err) {
    cfi_window w;
    mp_scan    s;

    (void)self;
    if (!cfi_window_sink(&w, in, out, err)) {
        return CF_FALSE;
    }
    memset(&s, 0, offsetof(mp_scan, where));
    s.v.base = (const unsigned char*)w.buf;
    s.v.p    = s.v.base;
    s.v.end  = s.v.base;
    s.v.w    = &w;
    s.name   = (in->name != NULL) ? in->name : "<feed>";
    s.out    = out;
    s.err    = err;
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
                                   MP_STREAM};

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
                                   MP_STREAM};

#endif /* CF_WITH_EMIT */

#endif /* CF_WITH_MSGPACK */
