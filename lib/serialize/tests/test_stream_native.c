/*
 * test_stream_native.c - the readers that read a feed themselves (M-6): CBOR,
 * MessagePack and TLV. Each document is read whole and through feeds of 1, 7 and 4096
 * bytes a call, and the two must agree: the events with their places, or the
 * refusal's code, reason, words and byte. A short document is read so with
 * every byte changed and cut at every byte. A document longer than the window
 * may have given its events before a refusal that the whole read makes at
 * once, so there the refusal alone is compared. Last, what is held: a window
 * and the longest value, however long the document.
 */

#include <configforge/cf_error.h>
#include <configforge/cf_serialize.h>
#include <configforge/cf_build_options.h>

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_CBOR || CF_WITH_MSGPACK || CF_WITH_TLV

#define WINDOW ((size_t)CF_STREAM_WINDOW)
#define ROOM (WINDOW * 24u + 65536u)

/* ------------------------------------------------------------------ *
 * A document made by hand
 * ------------------------------------------------------------------ */

typedef struct bytes {
    unsigned char* p;
    size_t         n;
} bytes;

static void put(bytes* b, const char* p, size_t n) {
    if (b->n + n <= ROOM) {
        memcpy(b->p + b->n, p, n);
        b->n += n;
    }
}

static void byte(bytes* b, unsigned v) {
    const char c = (char)(unsigned char)v;

    put(b, &c, 1u);
}

/* `width` bytes of `v`, the first the most significant. */
static void number(bytes* b, size_t v, unsigned width) {
    while (width > 0) {
        --width;
        byte(b, (width < sizeof v) ? (unsigned)((v >> (8u * width)) & 0xffu) : 0u);
    }
}

static void fill(bytes* b, const char* unit, size_t n) {
    const size_t k = strlen(unit);
    size_t       i;

    for (i = 0; i < n; ++i) {
        byte(b, (unsigned char)unit[i % k]);
    }
}

/* ------------------------------------------------------------------ *
 * What a read said, folded into one number, and what it took
 * ------------------------------------------------------------------ */

typedef struct heard {
    cf_bool  ok;
    cf_u64   events; /* FNV-1a */
    int      code;
    int      reason;
    size_t   offset;
    char     words[256];
    size_t   work;
    unsigned scalars;
} heard;

static void fold(heard* h, const void* p, size_t n) {
    const unsigned char* c = (const unsigned char*)p;
    size_t               i;

    for (i = 0; i < n; ++i) {
        h->events = (h->events ^ c[i]) * (((cf_u64)0x100u << 32) + 0x1b3u);
    }
}

static cf_bool on_table(void* ctx, const char* name, size_t n) {
    fold((heard*)ctx, "{", 1u);
    fold((heard*)ctx, name, n);
    return CF_TRUE;
}

static cf_bool on_array(void* ctx, const char* name, size_t n) {
    fold((heard*)ctx, "[", 1u);
    fold((heard*)ctx, name, n);
    return CF_TRUE;
}

static cf_bool on_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* at) {
    heard* h = (heard*)ctx;

    fold(h, textual ? "t" : ".", 1u);
    fold(h, name, n);
    fold(h, &v->type, sizeof v->type);
    if (v->type == CF_TYPE_TEXT) {
        fold(h, v->u.t.p, v->u.t.n);
    } else if (v->type == CF_TYPE_INT) {
        fold(h, &v->u.i, sizeof v->u.i);
    } else if (v->type == CF_TYPE_BOOL) {
        fold(h, v->u.b ? "1" : "0", 1u);
#if CF_WITH_REAL
    } else if (v->type == CF_TYPE_REAL) {
        fold(h, &v->u.r, sizeof v->u.r);
#endif
    }
    fold(h, at->file, strlen(at->file));
    ++h->scalars;
    return CF_TRUE;
}

static cf_bool on_end(void* ctx) {
    fold((heard*)ctx, "}", 1u);
    return CF_TRUE;
}

static char* g_text;
static char* g_work;

static char* text_room(void* ctx, size_t n) {
    (void)ctx;
    return (n <= ROOM) ? g_text : NULL;
}

static void* work_room(void* ctx, size_t n) {
    heard* h = (heard*)ctx;
    void*  p = g_work + h->work;

    n = (n + 15u) & ~(size_t)15u;
    if (n > ROOM - h->work) {
        return NULL;
    }
    h->work += n;
    return p;
}

static void listen(cf_doc_sink* s, heard* h) {
    memset(s, 0, sizeof *s);
    memset(h, 0, sizeof *h);
    s->size         = sizeof *s;
    s->begin_table  = on_table;
    s->begin_array  = on_array;
    s->scalar       = on_scalar;
    s->end          = on_end;
    s->ctx          = h;
    s->reserve_text = text_room;
    s->reserve_work = work_room;
}

static void conclude(heard* h, cf_bool ok, cf_error* err) {
    h->ok = ok;
    if (!ok) {
        const size_t n = strlen(err->message);

        h->code   = (int)err->code;
        h->reason = (int)err->reason;
        h->offset = err->offset;
        memcpy(h->words, err->message,
               (n < sizeof h->words) ? n : sizeof h->words - 1u);
    }
    cf_error_clear(err);
}

/* ------------------------------------------------------------------ *
 * Whole against pieces
 * ------------------------------------------------------------------ */

typedef struct pieces {
    cf_feed              feed;
    const unsigned char* p;
    size_t               n;
    size_t               step;
    size_t               fail_after; /* bytes given before a read fails; 0: none */
} pieces;

static size_t give(void* ctx, char* buf, size_t cap, cf_error* err) {
    pieces* f = (pieces*)ctx;
    size_t  k = (f->step < cap) ? f->step : cap;

    if (f->fail_after != 0) {
        if (f->fail_after == 1u) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, "doc", "the disk went away");
            return (size_t)-1;
        }
        k = (k < f->fail_after - 1u) ? k : f->fail_after - 1u;
        f->fail_after -= k;
    }
    k = (k < f->n) ? k : f->n;
    memcpy(buf, f->p, k);
    f->p += k;
    f->n -= k;
    return k;
}

static void read_whole(const cf_codec* c, const unsigned char* p, size_t n, heard* h) {
    cf_doc_sink s;
    cf_blob     b;
    cf_error    err = CF_ERROR_INIT;

    listen(&s, h);
    cf_blob_mem(&b, (const char*)p, n, "doc");
    conclude(h, cf_codec_decode(c, &b, &s, &err), &err);
}

static void read_pieces(const cf_codec* c, const unsigned char* p, size_t n,
                        size_t step, size_t fail_after, heard* h) {
    cf_doc_sink s;
    pieces      f;
    cf_error    err = CF_ERROR_INIT;

    memset(&f, 0, sizeof f);
    f.feed.size  = sizeof f.feed;
    f.feed.read  = give;
    f.feed.ctx   = &f;
    f.feed.name  = "doc";
    f.p          = p;
    f.n          = n;
    f.step       = step;
    f.fail_after = fail_after;
    listen(&s, h);
    conclude(h, cf_codec_decode_stream(c, &f.feed, &s, &err), &err);
}

static cf_bool agree(const heard* a, const heard* b, cf_bool events) {
    if (a->ok != b->ok || ((a->ok || events) && a->events != b->events)) {
        return CF_FALSE;
    }
    return (cf_bool)(a->code == b->code && a->reason == b->reason &&
                     a->offset == b->offset && strcmp(a->words, b->words) == 0);
}

static const size_t g_steps[] = {1, 7, 4096};

/* One document, read each way: how many ways disagreed. */
static int differs(const cf_codec* c, const unsigned char* p, size_t n, heard* whole) {
    static heard piece;
    size_t       i;
    int          bad = 0;

    read_whole(c, p, n, whole);
    for (i = 0; i < sizeof g_steps / sizeof g_steps[0]; ++i) {
        read_pieces(c, p, n, g_steps[i], 0u, &piece);
        if (!agree(whole, &piece, (cf_bool)(n <= WINDOW))) {
            if (bad == 0) {
                printf(
                    "  %lu bytes, %lu a read:\n    whole:  %d %s\n    pieces: %d %s\n",
                    (unsigned long)n, (unsigned long)g_steps[i], (int)whole->ok,
                    whole->words, (int)piece.ok, piece.words);
            }
            ++bad;
        }
    }
    return bad;
}

static void same(const cf_codec* c, const bytes* b, const char* says,
                 const char* what) {
    static heard whole;

    check(differs(c, b->p, b->n, &whole) == 0, what);
    if (says == NULL) {
        check(whole.ok, what);
    } else {
        check(!whole.ok, what);
        has(whole.words, says, what);
    }
}

/* Every byte changed four ways, and a cut at every byte. */
static void every_change(const cf_codec* c, const bytes* b, const char* what) {
    static const unsigned flips[] = {0x01u, 0x20u, 0x80u, 0xffu};
    static heard          whole;
    int                   bad = 0;
    size_t                i, k;

    for (i = 0; i < b->n; ++i) {
        const unsigned char was = b->p[i];

        for (k = 0; k < sizeof flips / sizeof flips[0]; ++k) {
            b->p[i] = (unsigned char)(was ^ flips[k]);
            bad += differs(c, b->p, b->n, &whole);
        }
        b->p[i] = was;
        bad += differs(c, b->p, i, &whole);
    }
    check(bad == 0, what);
}

/* A read that fails anywhere is refused in its own words. */
static void every_failure(const cf_codec* c, const bytes* b, const char* what) {
    static heard h;
    int          bad = 0;
    size_t       i;

    for (i = 0; i <= b->n; ++i) {
        read_pieces(c, b->p, b->n, 5u, i + 1u, &h);
        bad += (h.ok || strcmp(h.words, "the disk went away") != 0) ? 1 : 0;
    }
    check(bad == 0, what);
}

/* A long document cut near its start, at each window's edge and at its end. */
static void cuts(const cf_codec* c, const bytes* b, const char* what) {
    static heard whole;
    int          bad = 0;
    size_t       at, k;

    for (at = 0; at <= b->n + 16u; at += WINDOW) {
        for (k = 0; k < 32u; ++k) {
            const size_t n = at + k;

            if (n >= 16u && n - 16u < b->n) {
                bad += differs(c, b->p, n - 16u, &whole);
            }
        }
    }
    for (k = 1; k < 20u && k < b->n; ++k) {
        bad += differs(c, b->p, b->n - k, &whole);
    }
    check(bad == 0, what);
}

/* What a stream holds at most for `b`. */
static size_t held(const cf_codec* c, const bytes* b, const char* what) {
    static heard h;

    read_pieces(c, b->p, b->n, 4096u, 0u, &h);
    check(h.ok, what);
    return h.work;
}

#endif

#if CF_WITH_CBOR

/* ------------------------------------------------------------------ *
 * CBOR
 * ------------------------------------------------------------------ */

static void head(bytes* b, unsigned major, size_t n) {
    if (n < 24u) {
        byte(b, (major << 5) | (unsigned)n);
    } else if (n < 65536u) {
        byte(b, (major << 5) | 25u);
        number(b, n, 2u);
    } else {
        byte(b, (major << 5) | 26u);
        number(b, n, 4u);
    }
}

static void word(bytes* b, const char* s) {
    head(b, 3u, strlen(s));
    put(b, s, strlen(s));
}

static void test_cbor_short(bytes* b) {
    static const char more[] =
        "\x7f\x62\x61\x62\x61\x63\xff\x18\x2a"         /* "ab" "c": 42 */
        "\x61n\xf6\x61y\xf5"                           /* n: null, y: true */
        "\x61t\xc1\x1a\x5a\x5b\x5c\x5d"                /* t: 1(a time) */
        "\x61u\xd8\x20\x63\x61:b"                      /* u: 32("a:b") */
        "\x61z\x39\x01\x00\x61s\x7f\x61x\x60\x61y\xff" /* z: -257, s: "x" "" "y" */
        "\x61\x65\x7f\xff";                            /* e: a string of no chunks */
    const cf_codec* c = cf_codec_by_name("cbor");

    b->n = 0;
    put(b, "\xd9\xd9\xf7", 3u); /* CBOR's own mark */
    head(b, 5u, 11u);
    word(b, "list");
    head(b, 4u, 3u);
    byte(b, 1u);
    head(b, 4u, 0u);
    byte(b, 0xbfu); /* a map to a break */
    word(b, "in");
    byte(b, 0x9fu); /* an array to a break */
    word(b, "\xf0\x9d\x84\x9e");
    byte(b, 0xffu);
    byte(b, 0xffu);
    word(b, "r");
    put(b, "\xf9\x3e\x00", 3u);
    word(b, "inf");
    put(b, "\xfa\x7f\x80\x00\x00", 5u);
    put(b, more, sizeof more - 1u);
#if CF_WITH_REAL
    same(c, b, NULL, "cbor: every kind of item");
#endif
    every_change(c, b, "cbor: each byte changed, and a cut at each");
    every_failure(c, b, "cbor: a read that fails at each byte");
    byte(b, 0u);
#if CF_WITH_REAL
    same(c, b, "bytes after the document", "cbor: a byte more");
#endif
    b->n = 0;
    same(c, b, "the document is empty", "cbor: nothing");
}

static void test_cbor_long(bytes* b) {
    const cf_codec* c = cf_codec_by_name("cbor");
    char            key[8];
    size_t          at, i;

    /* A text of three windows and five bytes, its four-byte characters cut
       differently by a window's edge each time. */
    for (at = 0; at < 4u; ++at) {
        b->n = 0;
        head(b, 5u, 2u);
        memset(key, 'k', sizeof key);
        key[at + 1u] = '\0';
        word(b, key);
        head(b, 3u, WINDOW * 3u + 5u - (WINDOW * 3u + 5u) % 4u);
        fill(b, "\xf0\x9d\x84\x9e", WINDOW * 3u + 5u - (WINDOW * 3u + 5u) % 4u);
        word(b, "z");
        byte(b, 7u);
        same(c, b, NULL, "cbor: a text longer than the window");
        cuts(c, b, "cbor: and cut");
    }
    b->p[b->n - WINDOW] ^= 0x40u;
    same(c, b, "not UTF-8", "cbor: a long text that is not UTF-8");

    /* A key and a value of chunks, both longer than the window. */
    b->n = 0;
    head(b, 5u, 1u);
    for (at = 0; at < 2u; ++at) {
        byte(b, 0x7fu);
        for (i = 0; i < 3u; ++i) {
            head(b, 3u, WINDOW / 2u + 1u);
            fill(b, "abc", WINDOW / 2u + 1u);
        }
        byte(b, 0xffu);
    }
    same(c, b, NULL, "cbor: chunks past the window");
    cuts(c, b, "cbor: and cut");

    /* A document that ends inside containers whose counts it cannot hold: the
       outermost is the one refused. */
    b->n = 0;
    head(b, 5u, 2u);
    word(b, "outer");
    head(b, 4u, WINDOW * 4u);
    head(b, 4u, WINDOW * 3u);
    fill(b, "\x01", WINDOW * 2u);
    same(c, b, "an array of", "cbor: more items than bytes, past the window");
    b->n = 0;
    head(b, 5u, WINDOW * 4u);
    for (i = 0; i < WINDOW; ++i) {
        put(b, "\x61k\x01", 3u);
    }
    same(c, b, "a map of", "cbor: more pairs than bytes, past the window");
}

static void items(bytes* b, size_t n) {
    size_t i;

    b->n = 0;
    head(b, 5u, 1u);
    word(b, "a");
    head(b, 4u, n);
    for (i = 0; i < n; ++i) {
        head(b, 5u, 1u);
        word(b, "key");
        byte(b, 1u);
    }
}

static void test_cbor_held(bytes* b) {
    size_t few;

    items(b, 200u);
    few = held(cf_codec_by_name("cbor"), b, "cbor: 200 items");
    items(b, WINDOW * 3u);
    check(held(cf_codec_by_name("cbor"), b, "cbor: three windows of items") <=
              few + 256u,
          "cbor: more items hold no more");
}

static void test_cbor(bytes* b) {
    test_cbor_short(b);
    test_cbor_long(b);
    test_cbor_held(b);
}

#endif /* CF_WITH_CBOR */

#if CF_WITH_MSGPACK

/* ------------------------------------------------------------------ *
 * MessagePack
 * ------------------------------------------------------------------ */

static void mp_str(bytes* b, const char* unit, size_t n) {
    byte(b, 0xdbu);
    number(b, n, 4u);
    fill(b, unit, n);
}

static void test_msgpack_short(bytes* b) {
    static const char doc[] =
        "\x8b\xa1"
        "a\x93\x01\x90\x81\xa2in\x91\xa4\xf0\x9d\x84\x9e" /* lists */
        "\xa1r\xca\x3f\x00\x00\x00\xa1i\xcb\x7f\xf0\x00\x00\x00\x00\x00\x00"
        "\xa1n\xc0\xa1y\xc3\xa1u\xcd\x01\x00\xa1s\xd1\xff\x00\xa1m\xe0"
        "\xa1t\xd9\x03xyz\xa1w\xde\x00\x01\xa1k\xda\x00\x01v\xa1z\xdc\x00\x01\x05";
    const cf_codec* c = cf_codec_by_name("msgpack");

    b->n = 0;
    put(b, doc, sizeof doc - 1u);
#if CF_WITH_REAL
    same(c, b, NULL, "msgpack: every kind of item");
#endif
    every_change(c, b, "msgpack: each byte changed, and a cut at each");
    every_failure(c, b, "msgpack: a read that fails at each byte");
    byte(b, 0u);
#if CF_WITH_REAL
    same(c, b, "data after the document", "msgpack: a byte more");
#endif
    b->n = 0;
    same(c, b, "the document is empty", "msgpack: nothing");
}

static void test_msgpack_long(bytes* b) {
    const cf_codec* c = cf_codec_by_name("msgpack");
    const size_t    n = WINDOW * 3u + 4u - (WINDOW * 3u) % 4u;
    size_t          at, i, few;

    for (at = 0; at < 4u; ++at) {
        b->n = 0;
        byte(b, 0x82u);
        mp_str(b, "k", at + 1u);
        mp_str(b, "\xf0\x9d\x84\x9e", n);
        mp_str(b, "key", WINDOW + 7u);
        byte(b, 7u);
        same(c, b, NULL, "msgpack: a string and a key longer than the window");
        cuts(c, b, "msgpack: and cut");
    }
    b->n = 0;
    byte(b, 0x82u);
    mp_str(b, "outer", 5u);
    for (i = 0; i < 2u; ++i) {
        byte(b, 0xddu);
        number(b, WINDOW * (4u - i), 4u);
    }
    fill(b, "\x01", WINDOW * 2u);
    same(c, b, "items", "msgpack: more items than bytes, past the window");
    b->n = 0;
    byte(b, 0xdfu);
    number(b, WINDOW * 4u, 4u);
    fill(b, "\xa1k\x01", WINDOW * 3u);
    same(c, b, "pairs", "msgpack: more pairs than bytes, past the window");

    few = 0;
    for (at = 200u; at <= WINDOW * 3u; at += WINDOW * 3u - 200u) {
        size_t took;

        b->n = 0;
        byte(b, 0x81u);
        mp_str(b, "a", 1u);
        byte(b, 0xddu);
        number(b, at, 4u);
        fill(b, "\x81\xa1k\x01", at * 4u);
        took = held(c, b, "msgpack: an array of maps");
        few  = (few == 0) ? took : few;
        check(took <= few + 256u, "msgpack: more items hold no more");
    }
}

static void test_msgpack(bytes* b) {
    test_msgpack_short(b);
    test_msgpack_long(b);
}

#endif /* CF_WITH_MSGPACK */

#if CF_WITH_TLV

/* ------------------------------------------------------------------ *
 * TLV
 * ------------------------------------------------------------------ */

static const cf_tlv_tag g_inner[] = {
    {0x01, "host", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {0x02, "ports", CF_TLV_UINT, 2, 0, CF_TLV_LIST, NULL, 0, NULL},
    {0x03, "names", CF_TLV_TEXT, 0, 0, CF_TLV_LIST, NULL, 0, NULL}};
static const cf_tlv_tag g_tags[] = {
    {0x01, "name", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {0x02, "n", CF_TLV_INT, 0, 0, 0, NULL, 0, NULL},
    {0x03, "on", CF_TLV_BOOL, 1, 0, 0, NULL, 0, NULL},
    {0x04, "id", CF_TLV_HEX, 0, 0, 0, NULL, 0, NULL},
    {0x05, "amount", CF_TLV_BCD, 0, 0, 0, NULL, 0, NULL},
    {0x06, NULL, CF_TLV_RECORD, 0, 0, CF_TLV_SKIP, NULL, 0, NULL},
    {0x07, NULL, CF_TLV_RECORD, 0, 0, 0, NULL, 0, NULL},
    {0x21, "nets", CF_TLV_NEST, 0, 0, CF_TLV_LIST, g_inner, 3, NULL},
    {0x22, "net", CF_TLV_NEST, 0, 0, 0, g_inner, 3, NULL}};

/* FIXED: a byte of tag and four of length, ended by FE 00000000. */
static cf_bool fixed_codec(cf_codec* c, cf_tlv_layout* l) {
    const cf_tlv_layout init = CF_TLV_LAYOUT_INIT;
    cf_error            err  = CF_ERROR_INIT;

    *l              = init;
    l->name         = "fixed";
    l->tag_width    = 1;
    l->length_width = 4;
    l->order        = CF_TLV_BIG;
    l->flags        = CF_TLV_END | CF_TLV_END_LENGTH;
    l->end_tag      = 0xFE;
    l->tags         = g_tags;
    l->ntags        = sizeof g_tags / sizeof g_tags[0];
    return cf_tlv_codec(c, l, &err);
}

/* BER with padding, what it does not name kept or passed over. */
static cf_bool ber_codec(cf_codec* c, cf_tlv_layout* l, int unknown) {
    const cf_tlv_layout init = CF_TLV_LAYOUT_INIT;
    cf_error            err  = CF_ERROR_INIT;

    *l         = init;
    l->name    = "ber";
    l->kind    = CF_TLV_BER;
    l->flags   = CF_TLV_PADDING;
    l->unknown = unknown;
    l->tags    = g_tags;
    l->ntags   = sizeof g_tags / sizeof g_tags[0];
    return cf_tlv_codec(c, l, &err);
}

static void tl(bytes* b, unsigned tag, size_t n) {
    byte(b, tag);
    number(b, n, 4u);
}

static void tlv(bytes* b, unsigned tag, const char* v) {
    tl(b, tag, strlen(v));
    put(b, v, strlen(v));
}

static void test_tlv_short(bytes* b) {
    static const char ber[] =
        "\x00\xff\x01\x02hi\x00\x00\x02\x82\x00\x01\x05" /* name, padding, n */
        "\x21\x08\x01\x01x\x00\x02\x02\x1f\x90"          /* nets[0] */
        "\x21\x00\x22\x0a\x02\x02\x00\x01\x02\x02\x00\x02\xff\xff" /* nets[1], net */
        "\x9f\x33\x02\xab\xcd\x3f\x40\x05\xc1\x01z\x00\x00"        /* two not named */
        "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x03\x01\x01\x00";
    cf_tlv_layout l;
    cf_codec      c;

    if (!fixed_codec(&c, &l)) {
        check(0, "tlv: the fixed layout");
        return;
    }
    check(c.decode_stream != NULL, "tlv: reads a feed itself");
    b->n = 0;
    tlv(b, 1u, "ab");
    tlv(b, 2u, "\xff\xfe");
    tlv(b, 3u, "\x01");
    tlv(b, 4u, "\xde\xad");
    tlv(b, 5u, "\x12\x34");
    tlv(b, 6u, "skipped");
    tl(b, 0x21u, 14u);
    tlv(b, 2u, "\x1f\x90");
    tlv(b, 2u, "\x1f\x91");
    tl(b, 0x21u, 6u);
    tlv(b, 1u, "h");
    tl(b, 0xfeu, 0u);
    same(&c, b, NULL, "tlv: every type");
    every_change(&c, b, "tlv: each byte changed, and a cut at each");
    every_failure(&c, b, "tlv: a read that fails at each byte");
    byte(b, 1u);
    same(&c, b, "1 bytes after the end tag", "tlv: a byte more");
    b->n = 0;
    same(&c, b, "the document is empty", "tlv: nothing");

    /* A list that goes on after another tag, in a level and past a nest. */
    b->n = 0;
    tl(b, 0x22u, 25u);
    tlv(b, 2u, "\x01\x01");
    tlv(b, 3u, "a");
    tlv(b, 1u, "h");
    tlv(b, 3u, "b");
    same(&c, b, "continues a list that ended at byte 18", "tlv: a list again");
    b->n = 0;
    tl(b, 0x21u, 14u);
    tlv(b, 2u, "\x01\x01");
    tlv(b, 2u, "\x01\x02");
    tlv(b, 1u, "h");
    tl(b, 0x21u, 0u);
    same(&c, b, "continues a list that ended at byte 19", "tlv: a list after a nest");

    if (!ber_codec(&c, &l, CF_TLV_UNKNOWN_KEEP)) {
        check(0, "tlv: the BER layout");
        return;
    }
    b->n = 0;
    put(b, ber, sizeof ber - 1u);
    same(&c, b, NULL, "tlv: BER, padded");
    every_change(&c, b, "tlv: BER, each byte changed, and a cut at each");
    every_failure(&c, b, "tlv: BER, a read that fails at each byte");
    if (ber_codec(&c, &l, CF_TLV_UNKNOWN_SKIP)) {
        every_change(&c, b, "tlv: BER, the unknown passed over");
    }
    if (ber_codec(&c, &l, CF_TLV_UNKNOWN_REFUSE)) {
        every_change(&c, b, "tlv: BER, the unknown refused");
    }
}

static void test_tlv_long(bytes* b) {
    static const unsigned values[] = {1u, 4u, 6u};
    static const unsigned wrong[]  = {2u, 3u, 5u, 7u, 0x40u};
    const size_t          n        = WINDOW * 3u + 4u - (WINDOW * 3u) % 4u;
    cf_tlv_layout         l;
    cf_codec              c;
    size_t                i;

    if (!fixed_codec(&c, &l)) {
        return;
    }
    for (i = 0; i < sizeof values / sizeof values[0]; ++i) {
        b->n = 0;
        tlv(b, 2u, "\x05");
        tl(b, values[i], n);
        fill(b, "\xf0\x9d\x84\x9e", n);
        tlv(b, 3u, "\x01");
        tl(b, 0xfeu, 0u);
        same(&c, b, NULL, "tlv: a value longer than the window");
        cuts(&c, b, "tlv: and cut");
    }
    for (i = 0; i < sizeof wrong / sizeof wrong[0]; ++i) {
        b->n = 0;
        tl(b, wrong[i], n);
        fill(b, "\x01", n);
        tl(b, 0xfeu, 0u);
        same(&c, b, "tag 0x", "tlv: a long value that its type refuses");
        cuts(&c, b, "tlv: and cut");
    }
    /* A nest of more than a window, of small elements. */
    b->n = 0;
    tl(b, 0x22u, WINDOW * 7u);
    for (i = 0; i < WINDOW; ++i) {
        tl(b, 2u, 2u);
        number(b, i & 0xffffu, 2u);
    }
    tl(b, 0xfeu, 0u);
    same(&c, b, NULL, "tlv: a nest longer than the window");
    cuts(&c, b, "tlv: and cut");
}

static void nests(bytes* b, size_t n) {
    size_t i;

    b->n = 0;
    for (i = 0; i < n; ++i) {
        tl(b, 0x21u, 7u);
        tl(b, 2u, 2u);
        number(b, 80u, 2u);
    }
    tl(b, 0xfeu, 0u);
}

static void test_tlv_held(bytes* b) {
    cf_tlv_layout l;
    cf_codec      c;
    size_t        few;

    if (!fixed_codec(&c, &l)) {
        return;
    }
    nests(b, 200u);
    few = held(&c, b, "tlv: 200 nests");
    nests(b, WINDOW);
    check(held(&c, b, "tlv: a window of nests") <= few + 256u,
          "tlv: more nests hold no more");
}

static void test_tlv(bytes* b) {
    test_tlv_short(b);
    test_tlv_long(b);
    test_tlv_held(b);
}

#endif /* CF_WITH_TLV */

int main(void) {
#if CF_WITH_CBOR || CF_WITH_MSGPACK || CF_WITH_TLV
    bytes b;

    b.p    = (unsigned char*)malloc(ROOM);
    b.n    = 0;
    g_text = (char*)malloc(ROOM);
    g_work = (char*)malloc(ROOM);
    if (b.p == NULL || g_text == NULL || g_work == NULL) {
        check(0, "room for the documents");
    } else {
#if CF_WITH_CBOR
        test_cbor(&b);
#endif
#if CF_WITH_MSGPACK
        test_msgpack(&b);
#endif
#if CF_WITH_TLV
        test_tlv(&b);
#endif
    }
    free(b.p);
    free(g_text);
    free(g_work);
#endif
    return cf_test_done();
}
