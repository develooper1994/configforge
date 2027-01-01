/*
 * test_stream_native.c - the readers that read a feed themselves (M-6 to M-9): CBOR,
 * MessagePack, TLV, JSON, JSON5 and .properties. Each document is read whole and
 * through feeds of 1, 7 and 4096 bytes a call, and the two must agree: the events with
 * their places, or the refusal's code, reason, words and byte. A short document is read
 * so with every byte changed and cut at every byte. A document longer than the window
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

#if CF_WITH_STREAM &&                                                                  \
    (CF_WITH_CBOR || CF_WITH_MSGPACK || CF_WITH_TLV || CF_WITH_JSON ||                 \
     CF_WITH_PROPERTIES || CF_WITH_CSV || CF_WITH_INI || CF_WITH_TOML ||               \
     CF_WITH_YAML || CF_WITH_BSON || CF_WITH_UBJSON || CF_WITH_SMILE || CF_WITH_ION || \
     CF_WITH_AVRO || CF_WITH_BENCODE)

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

#if CF_WITH_CBOR || CF_WITH_MSGPACK || CF_WITH_UBJSON || CF_WITH_TLV
/* `width` bytes of `v`, the first the most significant. */
static void number(bytes* b, size_t v, unsigned width) {
    while (width > 0) {
        --width;
        byte(b, (width < sizeof v) ? (unsigned)((v >> (8u * width)) & 0xffu) : 0u);
    }
}
#endif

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
    cf_u64   events; /* a checksum of what was heard */
    int      code;
    int      reason;
    size_t   offset;
    char     words[256];
    size_t   work;
    unsigned scalars;
} heard;

static void fold(heard* h, const void* p, size_t n) {
    const unsigned char* c  = (const unsigned char*)p;
    cf_u64               lo = h->events & 0xFFFFFFFFu;
    cf_u64               hi = h->events >> 32;
    size_t               i  = 0;

    /* Two sums under 2^32, as Adler has them, so that nothing wraps: a part of
       4096 bytes adds less than 2^46 to one. */
    while (i < n) {
        const size_t end = (n - i > 4096u) ? i + 4096u : n;

        for (; i < end; ++i) {
            lo += c[i] + 1u;
            hi += lo;
        }
        lo %= 4294967291u;
        hi %= 4294967291u;
    }
    h->events = (hi << 32) | lo;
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
    fold(h, &at->line, sizeof at->line);
    fold(h, &at->col, sizeof at->col);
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

static void hear(cf_doc_sink* s, heard* h) {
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

    hear(&s, h);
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
    hear(&s, h);
    conclude(h, cf_codec_decode_stream(c, &f.feed, &s, &err), &err);
}

static cf_bool agree(const heard* a, const heard* b, cf_bool events) {
    if (a->ok != b->ok || ((a->ok || events) && a->events != b->events)) {
        return CF_FALSE;
    }
    /* The whole read goes on to guess the encoding from all of the text. */
    if (a->reason == (int)CF_REASON_UTF8 && strstr(a->words, "; it may be ") != NULL) {
        const size_t n = (size_t)(strstr(a->words, "; it may be ") - a->words);

        return (cf_bool)(b->reason == a->reason && b->offset == a->offset &&
                         strlen(b->words) == n && memcmp(a->words, b->words, n) == 0);
    }
    return (cf_bool)(a->code == b->code && a->reason == b->reason &&
                     a->offset == b->offset && strcmp(a->words, b->words) == 0);
}

/* A TOML document with a [[ is read whole in two readings, and one the first
   refuses gives no event at all; a stream has given what came before. */
static cf_bool planned(const cf_codec* c, const unsigned char* p, size_t n) {
    size_t i;

    for (i = 1; i < n; ++i) {
        if (p[i - 1u] == (unsigned char)'[' && p[i] == (unsigned char)'[') {
            return (cf_bool)(strcmp(c->name, "toml") == 0);
        }
    }
    return CF_FALSE;
}

static const size_t g_steps[] = {1, 7, 4096};

/* One document, read each way from g_steps[first] on: how many ways disagreed. */
static int differs_from(const cf_codec* c, const unsigned char* p, size_t n,
                        size_t first, heard* whole) {
    static heard piece;
    size_t       i;
    int          bad = 0;

    read_whole(c, p, n, whole);
    for (i = first; i < sizeof g_steps / sizeof g_steps[0]; ++i) {
        read_pieces(c, p, n, g_steps[i], 0u, &piece);
        if (!agree(whole, &piece,
                   (cf_bool)(n <= WINDOW && whole->reason != (int)CF_REASON_UTF8 &&
                             !planned(c, p, n)))) {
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

static int differs(const cf_codec* c, const unsigned char* p, size_t n, heard* whole) {
    return differs_from(c, p, n, 0u, whole);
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

#if CF_WITH_JSON || CF_WITH_TOML || CF_WITH_YAML || CF_WITH_CBOR || CF_WITH_MSGPACK || \
    CF_WITH_TLV || CF_WITH_BSON || CF_WITH_UBJSON || CF_WITH_SMILE || CF_WITH_ION ||   \
    CF_WITH_AVRO || CF_WITH_BENCODE
/* A long document cut near its start, at each window's edge and at its end. Not a
   byte a read, which same() has done and which is most of what this test costs. */
static void cuts(const cf_codec* c, const bytes* b, const char* what) {
    static heard whole;
    int          bad = 0;
    size_t       at, k;

    for (at = 0; at <= b->n + 16u; at += WINDOW) {
        for (k = 0; k < 32u; ++k) {
            const size_t n = at + k;

            if (n >= 16u && n - 16u < b->n) {
                bad += differs_from(c, b->p, n - 16u, 1u, &whole);
            }
        }
    }
    for (k = 1; k < 20u && k < b->n; ++k) {
        bad += differs_from(c, b->p, b->n - k, 1u, &whole);
    }
    check(bad == 0, what);
}
#endif

/* What a stream holds at most for `b`. */
static size_t held(const cf_codec* c, const bytes* b, const char* what) {
    static heard h;

    read_pieces(c, b->p, b->n, 4096u, 0u, &h);
    check(h.ok, what);
    return h.work;
}

#endif

#if CF_WITH_STREAM && (CF_WITH_JSON || CF_WITH_PROPERTIES || CF_WITH_INI ||            \
                       CF_WITH_TOML || CF_WITH_YAML)

/* `doc` after so many `unit`s that the window ends before it, at each of its bytes
   and after it: every item and every look ahead is cut everywhere. */
static void slid(const cf_codec* c, bytes* b, const char* unit, const char* doc,
                 const char* what) {
    static heard whole;
    const size_t n   = strlen(doc);
    int          bad = 0;
    size_t       k;

    for (k = 0; k <= n + 20u; ++k) {
        b->n = 0;
        fill(b, unit, WINDOW + 20u - k);
        put(b, doc, n);
        bad += differs(c, b->p, b->n, &whole);
    }
    check(bad == 0, what);
}

static void text(bytes* b, const char* s) {
    put(b, s, strlen(s));
}

#endif

#if CF_WITH_STREAM && CF_WITH_JSON

/* ------------------------------------------------------------------ *
 * JSON and JSON5
 * ------------------------------------------------------------------ */

static const char g_json[] =
    "{\"a\": [1, -2, {\"in\": [\"\\ud834\\udd1e \\\"\\\\ \\n\"]}, []],\r\n"
    " \"i\": 12345678901,\n\"t\": true, \"f\": false, \"n\": null,"
    "\"\xc3\xa7\": \"\xf0\x9d\x84\x9e\"}\n ";

static const char g_json5[] =
    "\xef\xbb\xbf// one\r\n/* two\r\n * ** / */{a: +0x1F, 'b\\\r\nc':\xc2\xa0"
    "'x\\\ny\\x41', \xe2\x80\xa8$d_1: Infinity,"
    "\\u0061b: [NaN, -5,],/**/}// end";

static void test_json_short(bytes* b) {
    const cf_codec* c  = cf_codec_by_name("json");
    const cf_codec* c5 = cf_codec_by_name("json5");

    b->n = 0;
    text(b, g_json);
    same(c, b, NULL, "json: every kind of item");
    every_change(c, b, "json: each byte changed, and a cut at each");
    every_failure(c, b, "json: a read that fails at each byte");
    slid(c, b, " ", g_json, "json: the window ends at each byte");
    slid(c, b, " \r\n", g_json, "json: and after many lines");
    b->n = 0;
    same(c, b, "the document is empty", "json: nothing");
    put(b, "\xff\xfe{\0}\0", 6u);
    same(c, b, "0xFF is not valid UTF-8", "json: UTF-16");

    b->n = 0;
    text(b, g_json5);
    same(c5, b, NULL, "json5: every kind of item");
    every_change(c5, b, "json5: each byte changed, and a cut at each");
    every_failure(c5, b, "json5: a read that fails at each byte");
    slid(c5, b, "/**/\r\n", g_json5 + 3, "json5: the window ends at each byte");
    slid(c5, b, "\xe2\x80\xa8", g_json5 + 3, "json5: and after wide breaks");
    slid(c5, b, " ", "{a: 1} /* open", "json5: a comment that is not closed");
}

/* An item longer than the window, wherever the window ends in it. */
static void json_long(const cf_codec* c, bytes* b, const char* before, const char* unit,
                      size_t n, const char* after, const char* says, const char* what) {
    size_t at;

    for (at = 0; at < 4u; ++at) {
        b->n = 0;
        fill(b, " ", at);
        text(b, before);
        fill(b, unit, n - n % strlen(unit));
        text(b, after);
        same(c, b, says, what);
        cuts(c, b, what);
    }
}

static void test_json_long(bytes* b) {
    const cf_codec* c  = cf_codec_by_name("json");
    const cf_codec* c5 = cf_codec_by_name("json5");
    const size_t    n  = WINDOW * 2u + 9u;
    size_t          at, few = 0;

    json_long(c, b, "{\"a\": \"", "xyz\xf0\x9d\x84\x9e", n, "\", \"b\": 1}", NULL,
              "json: a long string");
    json_long(c, b, "{\"a\": \"", "\\n\\u00e7\\\"", n, "\", \"b\": 1}", NULL,
              "json: a long string of escapes");
    json_long(c, b, "{\"a\": \"", "x", n, "\n\", \"b\": 1}", "raw newline",
              "json: a long string that a line ends in");
    json_long(c, b, "{\"a\": 0.", "0", n, "1, \"b\": 1}",
#if CF_WITH_REAL
              "out of a real's range",
#else
              "no floating point",
#endif
              "json: a long number");
    json_long(c, b, "{\"a\": 1.0", "0", n, "x, \"b\": 1}",
#if CF_WITH_REAL
              "expected ','",
#else
              "no floating point",
#endif
              "json: a long number and a letter");
    json_long(c, b, "{\"", "k", n, "\": 1}", "string is too long", "json: a long name");
    json_long(c5, b, "{", "k\xc3\xa7", n, "\xc2\xa0: 1}", "string is too long",
              "json5: a long name");
    json_long(c5, b, "{a: '", "ab\\\r\n", n, "', b: x}", "expected a value",
              "json5: a long string over lines");
    json_long(c5, b, "/*", "*\r\n", n, "*/{a: x}", "expected a value",
              "json5: a long comment");
    json_long(c5, b, "//", "\xc3\xa7", n, "\n{a: x}", "expected a value",
              "json5: a long line of comment");

    for (at = 200u; at <= WINDOW * 2u; at += WINDOW * 2u - 200u) {
        size_t took;

        b->n = 0;
        text(b, "{\"a\": [0");
        fill(b, ",{\"k\":1}", at * 8u);
        text(b, "]}");
        took = held(c, b, "json: an array of objects");
        few  = (few == 0) ? took : few;
        check(took <= few + 256u, "json: more items hold no more");
    }
}

static void test_json(bytes* b) {
    test_json_short(b);
    test_json_long(b);
}

#endif /* CF_WITH_JSON */

#if CF_WITH_STREAM && CF_WITH_PROPERTIES

/* ------------------------------------------------------------------ *
 * .properties
 * ------------------------------------------------------------------ */

static const char g_properties[] =
    "# one\r\n! two\r\n\r\n a.b = 1\ra\\u00e7: x\\\\\nlong\\\r\n  er \\\n\t v\\\r"
    " w\\ud834\\udd1e\n\f=\n\n k\\=y\\tz\n#\xc3\xa7\nlast=\\";

static void test_properties(bytes* b) {
    const cf_codec* c = cf_codec_by_name("properties");
    static heard    whole;
    size_t          at, few = 0;

    b->n = 0;
    text(b,
         "# one\r\n! two\r\n\r\n a.b = 1\rlong\\\r\n  er \\\n\t v\\\r w\\u00e7\nk\n");
    same(c, b, NULL, "properties: every kind of line");
    every_change(c, b, "properties: each byte changed, and a cut at each");
    every_failure(c, b, "properties: a read that fails at each byte");
    b->n = 0;
    text(b, g_properties);
    same(c, b, "empty key", "properties: a line without a key");
    slid(c, b, "#\r\n", g_properties, "properties: the window ends at each byte");
    slid(c, b, " ", "k=v\\\r\n w\r\n#\r\nl = \\", "properties: in blanks");
    slid(c, b, "#", "\r\nk=v", "properties: in a comment");

    for (at = 0; at < 4u; ++at) {
        b->n = 0;
        fill(b, "\n", at);
        text(b, "a=1\nb=");
        fill(b, "\\\r\n ", WINDOW * 2u);
        text(b, "2\nc=");
        fill(b, "x", WINDOW * 2u);
        check(differs(c, b->p, b->n, &whole) == 0,
              "properties: a line longer than the window");
        check(whole.ok, "properties: a value of any length, as it lies there");
        text(b, "\\t\n");
        check(differs(c, b->p, b->n, &whole) == 0,
              "properties: a long value with an escape");
        check(whole.ok || strstr(whole.words, "too long") != NULL,
              "properties: read where the sink lends room, else too long");
    }
    for (at = 200u; at <= WINDOW * 2u; at += WINDOW * 2u - 200u) {
        size_t took;

        b->n = 0;
        fill(b, "k.a = 1\n", at * 8u);
        took = held(c, b, "properties: many lines");
        few  = (few == 0) ? took : few;
        check(took <= few, "properties: more lines hold no more");
    }
}

#endif /* CF_WITH_PROPERTIES */

#if CF_WITH_STREAM && CF_WITH_CSV

/* ------------------------------------------------------------------ *
 * CSV and TSV
 * ------------------------------------------------------------------ */

static const char g_csv[] =
    "a,\"b,\"\"\",c\r\n\r\n1,,\"\"\n\"x\ny\",\"\"\"\",\xc3\xa9\n"
    "\t ,'q',\"r\r\ns,\"\r\n,,";

static void test_csv(bytes* b) {
    const cf_codec* c = cf_codec_by_name("csv");
    size_t          at, few = 0;

    b->n = 0;
    text(b, g_csv);
    same(c, b, NULL, "csv: every kind of field");
    every_change(c, b, "csv: each byte changed, and a cut at each");
    every_failure(c, b, "csv: a read that fails at each byte");
    slid(c, b, "a\r\n", "\"x\ny\"\r\n\n\"\"\"\"\nz",
         "csv: the window ends at each byte");
    b->n = 0;
    text(b, "a\tb\r\n1\t\"x\t\"\n,\t\n");
    same(cf_codec_by_name("tsv"), b, NULL, "tsv: every kind of field");
    every_change(cf_codec_by_name("tsv"), b, "tsv: each byte changed");

    for (at = 0; at < 4u; ++at) {
        b->n = 0;
        text(b, "a,b\n");
        fill(b, "\n", at);
        text(b, "1,\"");
        fill(b, "x\"\"\n", WINDOW * 2u);
        text(b, "\"\n2,3\n");
        same(c, b, NULL, "csv: a record longer than the window");
        text(b, "4,\"");
        same(c, b, "is not closed", "csv: a quote that is not closed");
    }
    for (at = WINDOW; at <= WINDOW * 4u; at += WINDOW * 3u) {
        size_t took;

        b->n = 0;
        text(b, "a,b\n");
        fill(b, "1,\"2\"\n", at * 6u); /* whole records */
        took = held(c, b, "csv: many records");
        few  = (few == 0) ? took : few;
        check(took <= few, "csv: more records hold no more");
    }
}

#endif /* CF_WITH_CSV */

#if CF_WITH_STREAM && CF_WITH_JSONL

/* ------------------------------------------------------------------ *
 * JSON Lines
 * ------------------------------------------------------------------ */

static void test_jsonl(bytes* b) {
    const cf_codec* c = cf_codec_by_name("jsonl");
    size_t          at, few = 0;

    b->n = 0;
    text(b, "{\"a\":[1,{}],\"b\":\"\\n\xc3\xa9\"}\r\n { } \n{\"a\":-15}\n \n\t");
    same(c, b, NULL, "jsonl: every kind of line");
    every_change(c, b, "jsonl: each byte changed, and a cut at each");
    every_failure(c, b, "jsonl: a read that fails at each byte");
    slid(c, b, " ", "{\"a\":1}\r\n{\"a\":[2,3]}\n\n",
         "jsonl: the window ends at each byte");
    for (at = 0; at < 4u; ++at) {
        b->n = 0;
        text(b, "{\"a\":1}\n{\"a\":\"");
        fill(b, "xyz", WINDOW * 2u + at);
        text(b, "\"}\n{}\n");
        same(c, b, NULL, "jsonl: a line longer than the window");
        text(b, "{\"a\":[\n1]}\n");
        same(c, b, "end on its line", "jsonl: an object on two lines");
        b->n = 0;
        text(b, "{}\n");
        fill(b, " ", WINDOW * 2u + at);
        text(b, "\n{}\n");
        same(c, b, "an empty line", "jsonl: an empty line longer than the window");
    }
    for (at = WINDOW; at <= WINDOW * 4u; at += WINDOW * 3u) {
        size_t took;

        b->n = 0;
        fill(b, "{\"a\":1}\n", at * 8u); /* whole lines */
        took = held(c, b, "jsonl: many lines");
        few  = (few == 0) ? took : few;
        check(took <= few, "jsonl: more lines hold no more");
    }
}

#endif /* CF_WITH_JSONL */

#if CF_WITH_STREAM && CF_WITH_INI

/* ------------------------------------------------------------------ *
 * INI
 * ------------------------------------------------------------------ */

static const char g_ini[] =
    "; one\r\n# two\r\n top = \" x \"\r\n[ s.t ] ; three\n a[] = 1\na[] = 2\n"
    "b[1] = q\r\n\n[u]\na[] = \xc3\xa7\nc = a=b\r\r\n a [] = 3";

static void test_ini(bytes* b) {
    const cf_codec* c = cf_codec_by_name("ini");
    static heard    whole;
    size_t          at, few = 0;

    b->n = 0;
    text(b, g_ini);
    same(c, b, NULL, "ini: every kind of line");
    every_change(c, b, "ini: each byte changed, and a cut at each");
    every_failure(c, b, "ini: a read that fails at each byte");
    slid(c, b, "#\r\n", g_ini, "ini: the window ends at each byte");
    slid(c, b, " ", "[s] # c", "ini: in blanks");
    slid(c, b, ";", "\r\nk=v\n", "ini: in a comment");

    /* An array's earlier lines are gone from the window when its name comes
       again, and forgotten with their section. */
    b->n = 0;
    text(b, "[s]\nab[] = 1\nb[] = 1\nc[] = 1\n");
    fill(b, "x = 1\n", WINDOW * 2u - (WINDOW * 2u) % 6u);
    at = b->n;
    text(b, "[t]\nab[] = 1\n[s]\nab[] = 1\n");
    same(c, b, NULL, "ini: an array of the same name in another section");
    b->n = at;
    text(b, "b[] = 2\n");
    same(c, b, "'b[]' again after line 3", "ini: an array again, windows later");

    for (at = 0; at < 4u; ++at) {
        b->n = 0;
        fill(b, "\n", at);
        text(b, "a[] = ");
        fill(b, "xy", WINDOW * 2u);
        text(b, "\na[] = 1\nlonger");
        fill(b, "k", WINDOW);
        text(b, "[] = 1\na[] = 2\n");
        check(differs(c, b->p, b->n, &whole) == 0, "ini: lines longer than the window");
        check(!whole.ok, "ini: a key that is too long");
    }
    for (at = 200u; at <= WINDOW * 2u; at += WINDOW * 2u - 200u) {
        size_t took;

        b->n = 0;
        fill(b, "k.a[] = 1\n", at * 10u);
        took = held(c, b, "ini: many lines");
        few  = (few == 0) ? took : few;
        check(took <= few, "ini: more lines hold no more");
    }
}

#endif /* CF_WITH_INI */

#if CF_WITH_STREAM && CF_WITH_TOML

/* ------------------------------------------------------------------ *
 * TOML
 * ------------------------------------------------------------------ */

static const char g_toml[] =
    "# one\r\ntitle = \"a\\u00e7\\\"\" # two\n\"q=]\" . 'r' = +1_000\r\n"
    "[ s . \"t]\" ]#x\nd = 1979-05-27 07:32:00Z\ne = 1979-05-27 # day\n"
    "f = -inf\ng = ''\nh = \"\"\n[[a.b]]\r\nm = \"\"\"\r\nx \\\r\n  "
    "y\"\"\\\"z\"\"\"\"\"\n"
    "n = '''\n'q'\\'''\n[[a.b]]\no = [1, [0x1F,\n# in\n], {p.q = true, "
    "r=\"\xc3\xa7\"},]\nz = {\n i = 07:32:00.5, }";

static void toml_long(const cf_codec* c, bytes* b, const char* before, const char* unit,
                      size_t n, const char* after, const char* says, const char* what) {
    size_t at;

    for (at = 0; at < 4u; ++at) {
        b->n = 0;
        fill(b, "\n", at);
        text(b, before);
        fill(b, unit, n - n % strlen(unit));
        text(b, after);
        same(c, b, says, what);
        cuts(c, b, what);
    }
}

static void test_toml_long(const cf_codec* c, bytes* b) {
    const size_t n = WINDOW * 2u + 9u;

    toml_long(c, b, "a = \"", "xyz\xc3\xa7\\n", n, "\"\nb = 1\n", NULL,
              "toml: a long string");
    toml_long(c, b, "a = '", "xyz", n, "\nb = 1\n", "not closed on its line",
              "toml: a long string that a line ends in");
    toml_long(c, b, "a = \"\"\"", "x\"\"\\\r\n \\\"", n, "\"\"\"\"\"\nb = x\n",
              "expected a value", "toml: a long string of many lines");
    toml_long(c, b, "a = '''", "''\n", n, "''''''\n", "more than two quotes",
              "toml: a long string and too many quotes");
    toml_long(c, b, "a = 1", "_0", n, "\n", "", "toml: a long number");
    toml_long(c, b, "a.'", "k", n, "' = 1\n", "too long", "toml: a long key");
    toml_long(c, b, "[a.\"", "\\\\]", n, "\"]\n", "too long", "toml: a long header");
    toml_long(c, b, "a = [ #", "\xc3\xa7", n, "\n, 1]\n", "expected a value",
              "toml: a long comment");
    toml_long(c, b, "k = 1", " ", n, "x", "expected the end of the line",
              "toml: long blanks");
}

static void test_toml(bytes* b) {
    const cf_codec* c = cf_codec_by_name("toml");
    static heard    piece;
    size_t          at, few = 0;

    b->n = 0;
    text(b, g_toml);
    same(c, b, NULL, "toml: every kind of item");
    every_change(c, b, "toml: each byte changed, and a cut at each");
    every_failure(c, b, "toml: a read that fails at each byte");
    slid(c, b, "#\r\n", g_toml, "toml: the window ends at each byte");
    slid(c, b, " ", "k = 1\r\n", "toml: in blanks");
    slid(c, b, "#", "\r\nk = 1", "toml: in a comment");
    slid(c, b, "#", "x\r", "toml: in a comment that ends in CR");
    slid(c, b, "\n", "k = \"\"\"a\"\"", "toml: in a string that is not closed");
    test_toml_long(c, b);

    /* What a stream cannot go back for. */
    b->n = 0;
    text(b, "[[a]]\nx = 1\n[b]\n[[a]]\nx = 2\n");
    read_whole(c, b->p, b->n, &piece);
    check(piece.ok, "toml: an array of tables reopened is read whole");
    read_pieces(c, b->p, b->n, 7u, 0u, &piece);
    check(!piece.ok && piece.reason == (int)CF_REASON_STRUCTURE && piece.offset == 16u,
          "toml: and refused in a stream, where it is reopened");
    has(piece.words, "keep its [[blocks]] together", "toml: in these words");

    for (at = 200u; at <= WINDOW * 2u; at += WINDOW * 2u - 200u) {
        size_t took;

        b->n = 0;
        text(b, "a = [0");
        fill(b, ", 'x'", at * 5u);
        text(b, "]\n");
        took = held(c, b, "toml: a long array");
        few  = (few == 0) ? took : few;
        check(took <= few, "toml: more elements hold no more");
    }
}

#endif /* CF_WITH_TOML */

#if CF_WITH_STREAM && CF_WITH_YAML

/* ------------------------------------------------------------------ *
 * YAML
 * ------------------------------------------------------------------ */

static const char g_yaml[] =
    "%YAML 1.2\r\n%TAG !e! tag:yaml.org,2002:\n# one\n--- # two\n"
    "a: &x\n  b: plain  text\r\n   goes\n\n\n    on # no more\n  c: !e!str 12\n"
    "\"d\\x41\" : \"q\\\n   \\\"r\\L \n\n  s\"\n? 'e''f'\n: 'g\n  h'\n"
    "i: |2-\n   j\n\n  k\n\nl: >+ # m\n   n\n   o\n\n    p\n\n"
    "q: 1\r";

static const char g_yaml_flow[] =
    "s:\n- - 1\n  - &a\n    t\n-\n- *a\n- { u: [1, 2 , \"v\": w ], ? x : y,\n"
    "   z: 'a\n    b', c, }\n- &b !!map\n  k: ~\n- *b\n-\t2 \n"
    "\xef\xbb\xbf# past the end\n\n# of it\n";

/* Entries of one word each side, which a whole document's reader hands over in one step
   (D-307) and a stream's does not. */
static const char g_yaml_pairs[] =
    "port: 80\nhost: a.b/c\nnone: null\ntilde: ~\nneg: -5\nr: 1.5e3\nyes: true\n"
    "in:\n  x: 1\n  y: two\n  z: null\n  w: 3\nkept: &k\n  p: 1\n  q: 2\n  s: 3\n  t: "
    "4\n"
    "again: *k\nlist:\n- a: 1\n  b: 2\n- c: 3\nlast: 9\nend: x\n";

static void yaml_long(const cf_codec* c, bytes* b, const char* before, const char* unit,
                      size_t n, const char* after, const char* says, const char* what) {
    size_t at;

    for (at = 0; at < 4u; ++at) {
        b->n = 0;
        fill(b, "\n", at);
        text(b, before);
        fill(b, unit, n - n % strlen(unit));
        text(b, after);
        same(c, b, says, what);
        cuts(c, b, what);
    }
}

static void test_yaml(bytes* b) {
    const cf_codec* c = cf_codec_by_name("yaml");
    const size_t    n = WINDOW * 2u + 9u;
    size_t          at, few = 0;

    b->n = 0;
    text(b, g_yaml);
    text(b, "\n\xef\xbb\xbfr: 1\n");
    same(c, b, "a byte order mark may stand only", "yaml: a mark inside a block");
    b->n = 0;
    text(b, g_yaml);
    same(c, b, NULL, "yaml: every kind of block");
    every_change(c, b, "yaml: each byte changed, and a cut at each");
    every_failure(c, b, "yaml: a read that fails at each byte");
    slid(c, b, "#\r\n", g_yaml_flow, "yaml: the window ends at each byte");
    b->n = 0;
    text(b, g_yaml_pairs);
    same(c, b, NULL, "yaml: entries of one word each side");
    every_change(c, b, "yaml: each byte of such entries changed, and a cut at each");
    b->n = 0;
    text(b, g_yaml_flow);
    same(c, b, NULL, "yaml: every kind of flow");
    every_change(c, b, "yaml: each byte of flow changed, and a cut at each");
    slid(c, b, "a: 1\n", "b: c\n\n\n d\n", "yaml: in a plain scalar");
    slid(c, b, "a: 1\n", "b: c\n \t \t", "yaml: in blanks that no line's end follows");
    slid(c, b, "a: 1\n", "\xef\xbb\xbf# b\n\n---\n", "yaml: in what follows a mark");

    yaml_long(c, b, "a: ", "xyz\xc3\xa7 ", n, "\nb: 1\n", NULL, "yaml: a long line");
    yaml_long(c, b, "a: x\n", " y\n\n", n, "b: [\n", "not closed",
              "yaml: a long plain scalar");
    yaml_long(c, b, "a: x\n", "\n", n, "b: 1\n", NULL, "yaml: many empty lines");
    yaml_long(c, b, "a: x\n", "\n", n, " y\nb: }", "", "yaml: many empty lines inside");
    yaml_long(c, b, "a: \"", "\\L\n  ", n, "\"\n", NULL, "yaml: a long quoted scalar");
    yaml_long(c, b, "a: \"", "x", n, "\"\n", NULL, "yaml: a quoted scalar in one line");
    yaml_long(c, b, "a: '", "x y", n, "'\n", NULL, "yaml: and one in single quotes");
    yaml_long(c, b, "a: |\n  ", "xyz", n, "\n", NULL,
              "yaml: a block scalar's long line");
    b->n = 0; /* looked through once, not at each byte */
    text(b, "a: \"");
    fill(b, "x", ROOM / 8u);
    text(b, "\"\n");
    same(c, b, NULL, "yaml: a quoted scalar of an eighth of the room");
    yaml_long(c, b, "a: >\n", "  b\n\n", n, " c\n", "", "yaml: a long block scalar");
    yaml_long(c, b, "a: &", "k", n, " 1\nb: *k", "not defined",
              "yaml: a long anchor's name");
    yaml_long(c, b, "a: 1 # ", "\xc3\xa7", n, "\x01\n", "does not print",
              "yaml: a long comment");
    yaml_long(c, b, "", "k", n, ": 1\n", "", "yaml: a long key");
    yaml_long(c, b, "a: {", "k: v, ", n, "\n }\n", NULL, "yaml: a long flow line");

    for (at = 200u; at <= WINDOW * 2u; at += WINDOW * 2u - 200u) {
        size_t took;

        b->n = 0;
        text(b, "a:\n");
        fill(b, "- 'x' # y\n# z\n\n", at * 5u);
        took = held(c, b, "yaml: a long sequence");
        few  = (few == 0) ? took : few;
        check(took <= few, "yaml: more entries hold no more");
    }
}

#endif /* CF_WITH_YAML */

#if CF_WITH_STREAM && CF_WITH_CBOR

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
    /* Without CF_WITH_REAL the document's real is refused first. */
    every_failure(c, b, "cbor: a read that fails at each byte");
#endif
    every_change(c, b, "cbor: each byte changed, and a cut at each");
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

#if CF_WITH_STREAM && CF_WITH_MSGPACK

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
    /* Without CF_WITH_REAL the document's real is refused first. */
    every_failure(c, b, "msgpack: a read that fails at each byte");
#endif
    every_change(c, b, "msgpack: each byte changed, and a cut at each");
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

#if CF_WITH_STREAM && CF_WITH_BSON

/* ------------------------------------------------------------------ *
 * BSON
 * ------------------------------------------------------------------ */

/* `v` in four bytes at `at`, the low one first. */
static void bson_length(bytes* b, size_t at, size_t v) {
    size_t i;

    for (i = 0; i < 4u; ++i) {
        b->p[at + i] = (unsigned char)((v >> (8u * i)) & 0xFFu);
    }
}

/* An element's type and name, and room for a length; where the length is. */
static size_t bson_open(bytes* b, unsigned type, const char* name) {
    const size_t at = b->n + ((type != 0u) ? strlen(name) + 2u : 0u);

    if (type != 0u) {
        byte(b, type);
        put(b, name, strlen(name) + 1u);
    }
    put(b, "\0\0\0\0", 4u);
    return at;
}

static void bson_close(bytes* b, size_t at) {
    byte(b, 0u);
    bson_length(b, at, b->n - at);
}

static void bson_text(bytes* b, const char* name, const char* unit, size_t n) {
    const size_t at = bson_open(b, 2u, name);

    fill(b, unit, n);
    byte(b, 0u);
    bson_length(b, at, n + 1u);
}

static void test_bson_short(bytes* b) {
    const cf_codec* c = cf_codec_by_name("bson");
    size_t          doc, in, list;

    b->n = 0;
    doc  = bson_open(b, 0u, NULL);
    in   = bson_open(b, 3u, "s");
    put(b, "\x10p\0\x90\x1f\0\0", 7u);
    list = bson_open(b, 4u, "h");
    bson_text(b, "0", "\xf0\x9d\x84\x9e", 4u);
    put(b, "\x0a\x31\0", 3u);
    bson_close(b, list);
    bson_close(b, in);
    put(b, "\x08t\0\1", 4u);
#if CF_WITH_REAL
    put(b, "\x01r\0\0\0\0\0\0\0\xf8\x3f", 11u);
#endif
    put(b, "\x12l\0\0\0\0\0\1\0\0\0", 11u);
    bson_close(b, doc);
    same(c, b, NULL, "bson: every kind of element");
    every_failure(c, b, "bson: a read that fails at each byte");
    every_change(c, b, "bson: each byte changed, and a cut at each");
    byte(b, 0u);
    same(c, b, "data after the document", "bson: a byte more");
    b->n = 0;
    same(c, b, "the document is empty", "bson: nothing");
}

static void test_bson_long(bytes* b) {
    const cf_codec* c = cf_codec_by_name("bson");
    const size_t    n = WINDOW * 3u + 4u - (WINDOW * 3u) % 4u;
    size_t          at, doc, few = 0;

    for (at = 1u; at <= 4u; ++at) {
        b->n = 0;
        doc  = bson_open(b, 0u, NULL);
        bson_text(b, &"kkkk"[4u - at], "\xf0\x9d\x84\x9e", n);
        byte(b, 0x10u);
        fill(b, "key", WINDOW + 7u);
        put(b, "\0\7\0\0\0", 5u);
        bson_close(b, doc);
        same(c, b, NULL, "bson: a string and a name longer than the window");
        cuts(c, b, "bson: and cut");
    }
    b->n = 0;
    doc  = bson_open(b, 0u, NULL);
    at   = bson_open(b, 2u, "k");
    fill(b, "x", WINDOW * 2u);
    bson_length(b, at, WINDOW * 4u);
    bson_close(b, doc);
    same(c, b, "longer than its document", "bson: a string past it, past the window");

    for (at = 200u; at <= WINDOW * 3u; at += WINDOW * 3u - 200u) {
        size_t list, i, took;
        char   name[24];

        b->n = 0;
        doc  = bson_open(b, 0u, NULL);
        list = bson_open(b, 4u, "a");
        for (i = 0; i < at; ++i) {
            sprintf(name, "%lu", (unsigned long)i);
            byte(b, 8u);
            put(b, name, strlen(name) + 1u);
            byte(b, 1u);
        }
        bson_close(b, list);
        bson_close(b, doc);
        took = held(c, b, "bson: an array of booleans");
        few  = (few == 0) ? took : few;
        check(took <= few + 256u, "bson: more elements hold no more");
    }
}

static void test_bson(bytes* b) {
    test_bson_short(b);
    test_bson_long(b);
}

#endif /* CF_WITH_BSON */

#if CF_WITH_STREAM && CF_WITH_UBJSON

/* ------------------------------------------------------------------ *
 * UBJSON
 * ------------------------------------------------------------------ */

static void ub_str(bytes* b, const char* unit, size_t n) {
    byte(b, (unsigned)'l');
    number(b, n, 4u);
    fill(b, unit, n);
}

static void test_ubjson_short(bytes* b) {
    static const char doc[] =
        "{i\1s{i\1pI\x1f\x90i\1h[Si\1aSU\4\xf0\x9d\x84\x9e]}i\1nZi\1tTNi\1c"
        "Cxi\1l"
        "l\xff\xff\0\0i\1u[$U#i\3\1\2\xffi\1#[#i\2ZNFi\1o{$i#i\2i\1x\1i\1y\2"
        "i\1b[$T#U\2}";
    const cf_codec* c = cf_codec_by_name("ubjson");

    b->n = 0;
    put(b, doc, sizeof doc - 1u);
    same(c, b, NULL, "ubjson: every kind of value");
    every_failure(c, b, "ubjson: a read that fails at each byte");
    every_change(c, b, "ubjson: each byte changed, and a cut at each");
    byte(b, (unsigned)'}');
    same(c, b, "data after the document", "ubjson: a byte more");
    b->n = 0;
    same(c, b, "the document is empty", "ubjson: nothing");
}

static void test_ubjson_long(bytes* b) {
    const cf_codec* c = cf_codec_by_name("ubjson");
    const size_t    n = WINDOW * 3u + 4u - (WINDOW * 3u) % 4u;
    size_t          at, few = 0;

    for (at = 1u; at <= 4u; ++at) {
        b->n = 0;
        byte(b, (unsigned)'{');
        ub_str(b, "k", at);
        byte(b, (unsigned)'S');
        ub_str(b, "\xf0\x9d\x84\x9e", n);
        ub_str(b, "key", WINDOW + 7u);
        put(b, "i\7}", 3u);
        same(c, b, NULL, "ubjson: a string and a key longer than the window");
        cuts(c, b, "ubjson: and cut");
    }
    b->n = 0;
    put(b, "{i\1a[#l", 7u);
    number(b, WINDOW * 4u, 4u);
    put(b, "[$i#l", 5u);
    number(b, WINDOW * 3u, 4u);
    fill(b, "\1", WINDOW * 2u);
    same(c, b, "items", "ubjson: more items than bytes, past the window");
    b->n = 0;
    put(b, "{$i#l", 5u);
    number(b, WINDOW * 4u, 4u);
    fill(b, "i\1k\1", WINDOW * 3u);
    same(c, b, "items", "ubjson: more pairs than bytes, past the window");
    for (at = 200u; at <= WINDOW * 3u; at += WINDOW * 3u - 200u) {
        size_t took;

        b->n = 0;
        put(b, "{i\1a[", 5u);
        fill(b, "{i\1kT}", at * 6u);
        put(b, "]}", 2u);
        took = held(c, b, "ubjson: an array of objects");
        few  = (few == 0) ? took : few;
        check(took <= few + 256u, "ubjson: more items hold no more");
    }
}

static void test_ubjson(bytes* b) {
    test_ubjson_short(b);
    test_ubjson_long(b);
}

#endif /* CF_WITH_UBJSON */

#if CF_WITH_STREAM && CF_WITH_SMILE

/* ------------------------------------------------------------------ *
 * Smile
 * ------------------------------------------------------------------ */

static void test_smile_short(bytes* b) {
    static const char doc[] =
        ":)\n\3\xfa\x80s\xfa\x83port\x24\2\xbd\x81hi\xf8\x40x\x80\xc3\xa9\1\xf9"
        "\xfb\x80n\x21\x80t\x23\x80l\xe4long\xfc\x80L\x25\1\0\0\0\0\0\x80\x34name"
        "\xfc\xc5\x80o\xfa\x40\2\x41\x42zzz\xfb\xfb\xff";
    const cf_codec* c = cf_codec_by_name("smile");

    b->n = 0;
    put(b, doc, sizeof doc - 1u);
    same(c, b, NULL, "smile: every kind of value");
    every_failure(c, b, "smile: a read that fails at each byte");
    every_change(c, b, "smile: each byte changed, and a cut at each");
    byte(b, 0xFFu);
    same(c, b, "data after the document", "smile: a byte more");
    b->n = 0;
    same(c, b, "the document is empty", "smile: nothing");
}

static void test_smile_long(bytes* b) {
    const cf_codec* c = cf_codec_by_name("smile");
    const size_t    n = WINDOW * 3u + 4u - (WINDOW * 3u) % 4u;
    size_t          at, few = 0, i;

    for (at = 1u; at <= 4u; ++at) {
        b->n = 0;
        put(b, ":)\n\3\xfa", 5u);
        byte(b, 0x80u + ((unsigned)at - 1u));
        fill(b, "k", at);
        byte(b, 0xE4u);
        fill(b, "\xf0\x9d\x84\x9e", n);
        put(b, "\xfc\x34", 2u);
        fill(b, "key", WINDOW + 7u);
        put(b, "\xfc\xc2\xfb", 3u);
        same(c, b, NULL, "smile: a string and a name longer than the window");
        cuts(c, b, "smile: and cut");
    }
    /* Shared strings outlive the windows they came in. */
    b->n = 0;
    put(b, ":)\n\3\xfa\x80k\xf8", 8u);
    for (i = 0; i < 31u; ++i) {
        put(b, "\x43shr", 4u);
        byte(b, (unsigned)'a' + (unsigned)(i % 26u));
    }
    for (i = 0; i < WINDOW * 2u; ++i) {
        byte(b, 1u + (unsigned)(i % 31u));
    }
    put(b, "\xf9\xfb", 2u);
    same(c, b, NULL, "smile: texts by their numbers, windows later");
    cuts(c, b, "smile: and those cut");
    for (at = 200u; at <= WINDOW * 3u; at += WINDOW * 3u - 200u) {
        size_t took;

        b->n = 0;
        put(b, ":)\n\3\xfa\x80k\xf8\xfa\x81kk\x41vv\xfb", 16u);
        fill(b, "\xfa\x41\1\xfb", at * 4u);
        put(b, "\xf9\xfb", 2u);
        took = held(c, b, "smile: an array of objects of one shared name");
        few  = (few == 0) ? took : few;
        check(took <= few + 256u, "smile: more items hold no more");
    }
}

static void test_smile(bytes* b) {
    test_smile_short(b);
    test_smile_long(b);
}

#endif /* CF_WITH_SMILE */

#if CF_WITH_STREAM && CF_WITH_ION

/* ------------------------------------------------------------------ *
 * Ion
 * ------------------------------------------------------------------ */

/* A length in five bytes of seven bits. */
static void ion_length(bytes* b, size_t n) {
    int i;

    for (i = 4; i > 0; --i) {
        byte(b, (unsigned)((n >> (7 * i)) & 0x7Fu));
    }
    byte(b, 0x80u | (unsigned)(n & 0x7Fu));
}

static void test_ion_short(bytes* b) {
    static const char doc[] =

        "\xe0\x01\x00\xea\xe9\x81\x83\xd6\x87\xb4\x81s\x81p\xe9\x81\x83\xd6\x86"
        "q\x03\x87\xb1\x8f\x01\xff\xde\xa3\x8a\xd4\x8b\x22\x1f\x90\x84\xb6!\x01"
        "\x82hi\x11\x85\x31\x05\x88q\x0b\x89\xe4\x81\x84!\x07\x81\x0f\x82\x00"
        "\x83\xd1\x82\x8a\x10\x00";
    const cf_codec* c = cf_codec_by_name("ion");

    b->n = 0;
    put(b, doc, sizeof doc - 1u);
    same(c, b, NULL, "ion: every kind of value");
    every_failure(c, b, "ion: a read that fails at each byte");
    every_change(c, b, "ion: each byte changed, and a cut at each");
    byte(b, 0xD0u);
    same(c, b, "data after the document", "ion: a struct more");
    b->n = 0;
    same(c, b, "the document is empty", "ion: nothing");
}

/* A struct of `n` bytes at the top, its own name table before it. */
static void ion_begin(bytes* b, size_t n) {
    b->n = 0;
    put(b, "\xe0\1\0\xea\xe7\x81\x83\xd4\x87\xb2\x81k\xde", 13u);
    ion_length(b, n);
}

static void test_ion_long(bytes* b) {
    const cf_codec* c = cf_codec_by_name("ion");
    const size_t    n = WINDOW * 3u + 4u - (WINDOW * 3u) % 4u;
    size_t          at, few = 0;

    for (at = 1u; at <= 4u; ++at) {
        ion_begin(b, 1u + 6u + n + 1u + 6u + at);
        put(b, "\x8a\x8e", 2u);
        ion_length(b, n);
        fill(b, "\xf0\x9d\x84\x9e", n);
        put(b, "\x84\x8e", 2u);
        ion_length(b, at);
        fill(b, "x", at);
        same(c, b, NULL, "ion: a string longer than the window");
        cuts(c, b, "ion: and cut");
    }
    /* A symbol of its own that is longer than the window, windows before its use. */
    b->n = 0;
    put(b, "\xe0\1\0\xea\xee", 5u);
    ion_length(b, 2u + 6u + 1u + 6u + 6u + WINDOW + 7u);
    put(b, "\x81\x83\xde", 3u);
    ion_length(b, 1u + 6u + 6u + WINDOW + 7u);
    put(b, "\x87\xbe", 2u);
    ion_length(b, 6u + WINDOW + 7u);
    byte(b, 0x8Eu);
    ion_length(b, WINDOW + 7u);
    fill(b, "key", WINDOW + 7u);
    byte(b, 0xDEu);
    ion_length(b, 1u + 6u + WINDOW * 2u + 2u);
    put(b, "\x84\x0e", 2u); /* padding longer than the window */
    ion_length(b, WINDOW * 2u);
    fill(b, "\xff", WINDOW * 2u);
    put(b, "\x8a\x11", 2u);
    same(c, b, NULL, "ion: a name of a window before");
    cuts(c, b, "ion: and that cut");
    for (at = 200u; at <= WINDOW * 3u; at += WINDOW * 3u - 200u) {
        size_t took;

        ion_begin(b, 1u + 6u + at * 4u);
        put(b, "\x8a\xbe", 2u);
        ion_length(b, at * 4u);
        fill(b, "\xd3\x8a\x71\x0a", at * 4u);
        took = held(c, b, "ion: a list of structs");
        few  = (few == 0) ? took : few;
        check(took <= few + 256u, "ion: more items hold no more");
    }
}

static void test_ion(bytes* b) {
    test_ion_short(b);
    test_ion_long(b);
}

#endif /* CF_WITH_ION */

#if CF_WITH_STREAM && CF_WITH_AVRO

/* ------------------------------------------------------------------ *
 * Avro
 * ------------------------------------------------------------------ */

static void av_number(bytes* b, size_t n) {
    size_t z = n * 2u;

    for (; z >= 0x80u; z >>= 7) {
        byte(b, (unsigned)((z & 0x7Fu) | 0x80u));
    }
    byte(b, (unsigned)z);
}

static void av_text(bytes* b, const char* s) {
    av_number(b, strlen(s));
    put(b, s, strlen(s));
}

/* A file whose record has a string, a list of maps and a bool; `doc` bytes that no
   reader needs are in the schema, and as many in an entry of the header. */
static void av_file(bytes* b, size_t doc, size_t n, size_t maps) {
    static const char head[] = "{\"type\":\"record\",\"name\":\"R\",\"doc\":\"";
    static const char tail[] =
        "\",\"fields\":[{\"name\":\"s\",\"type\":\"string\"},{\"name\":\"l\",\"type\":{"
        "\"type\":\"array\",\"items\":{\"type\":\"map\",\"values\":[\"null\",\"int\"]}}"
        "},"
        "{\"name\":\"b\",\"type\":\"boolean\"}]}";
    static unsigned char store[WINDOW * 10u];
    bytes                data;
    size_t               i;

    data.p = store;
    data.n = 0;
    av_number(&data, n);
    fill(&data, "\xf0\x9d\x84\x9e", n);
    av_number(&data, maps);
    for (i = 0; i < maps; ++i) {
        put(&data, "\2\2k\2\6\0", 6u); /* one key, the union's int, no more */
    }
    put(&data, "\0\1", 2u);

    b->n = 0;
    put(b, "Obj\1\4", 5u);
    av_text(b, "other");
    av_number(b, doc);
    fill(b, "\xff", doc);
    av_text(b, "avro.schema");
    av_number(b, sizeof head - 1u + doc + sizeof tail - 1u);
    put(b, head, sizeof head - 1u);
    fill(b, "d", doc);
    put(b, tail, sizeof tail - 1u);
    put(b,
        "\0"
        "0123456789abcdef"
        "\2",
        18u);
    av_number(b, data.n);
    put(b, (const char*)data.p, data.n);
    put(b, "0123456789abcdef", 16u);
}

static void test_avro(bytes* b) {
    const cf_codec* c = cf_codec_by_name("avro");
    size_t          at, few = 0;

    av_file(b, 5u, 4u, 2u);
    same(c, b, NULL, "avro: every kind of container");
    every_failure(c, b, "avro: a read that fails at each byte");
    every_change(c, b, "avro: each byte changed, and a cut at each");
    byte(b, 'x');
    same(c, b, "the document ends inside a value", "avro: a byte more");
    b->n = 0;
    same(c, b, "the document is empty", "avro: nothing");
    av_file(b, WINDOW * 2u + 9u, WINDOW * 3u - (WINDOW * 3u) % 4u, 3u);
    same(c, b, NULL, "avro: a schema and a string longer than the window");
    cuts(c, b, "avro: and cut");
    for (at = 100u; at <= WINDOW; at += WINDOW - 100u) {
        size_t took;

        av_file(b, 5u, 4u, at);
        took = held(c, b, "avro: an array of maps");
        few  = (few == 0) ? took : few;
        check(took <= few + 256u, "avro: more items hold no more");
    }
}

#endif /* CF_WITH_AVRO */

#if CF_WITH_STREAM && CF_WITH_BENCODE

/* ------------------------------------------------------------------ *
 * Bencode
 * ------------------------------------------------------------------ */

static void be_length(bytes* b, size_t n) {
    char digits[32];

    sprintf(digits, "%lu:", (unsigned long)n);
    put(b, digits, strlen(digits));
}

static void test_bencode(bytes* b) {
    static const char doc[] = "d4:name6:edge-15:ports"
                              "li80ei-8443e0:e3:tlsd2:on4:truee4:deepllleee4:name1:xe";
    const cf_codec*   c     = cf_codec_by_name("bencode");
    size_t            at, few = 0;

    b->n = 0;
    put(b, doc, sizeof doc - 1u);
    same(c, b, NULL, "bencode: every kind of value");
    every_failure(c, b, "bencode: a read that fails at each byte");
    every_change(c, b, "bencode: each byte changed, and a cut at each");
    byte(b, 'd');
    same(c, b, "data after the document", "bencode: a dictionary more");
    b->n = 0;
    same(c, b, "the document is empty", "bencode: nothing");
    for (at = 1u; at <= 4u; ++at) {
        const size_t n = WINDOW * 3u + 4u - (WINDOW * 3u) % 4u;

        b->n = 0;
        byte(b, 'd');
        be_length(b, at);
        fill(b, "k", at);
        be_length(b, n);
        fill(b, "\xf0\x9d\x84\x9e", n);
        be_length(b, WINDOW + 7u); /* a key of a window */
        fill(b, "key", WINDOW + 7u);
        put(b, "i1ee", 4u);
        same(c, b, NULL, "bencode: strings longer than the window");
        cuts(c, b, "bencode: and cut");
    }
    for (at = 200u; at <= WINDOW * 3u; at += WINDOW * 3u - 200u) {
        size_t took;

        b->n = 0;
        put(b, "d1:kl", 5u);
        fill(b, "d1:ai1ee", at * 8u);
        put(b, "ee", 2u);
        took = held(c, b, "bencode: a list of dictionaries");
        few  = (few == 0) ? took : few;
        check(took <= few + 256u, "bencode: more items hold no more");
    }
}

#endif /* CF_WITH_BENCODE */

#if CF_WITH_STREAM && CF_WITH_TLV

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
#if CF_WITH_STREAM &&                                                                  \
    (CF_WITH_CBOR || CF_WITH_MSGPACK || CF_WITH_TLV || CF_WITH_JSON ||                 \
     CF_WITH_PROPERTIES || CF_WITH_CSV || CF_WITH_INI || CF_WITH_TOML ||               \
     CF_WITH_YAML || CF_WITH_BSON || CF_WITH_UBJSON || CF_WITH_SMILE || CF_WITH_ION || \
     CF_WITH_AVRO || CF_WITH_BENCODE)
    bytes b;

    b.p    = (unsigned char*)malloc(ROOM);
    b.n    = 0;
    g_text = (char*)malloc(ROOM);
    g_work = (char*)malloc(ROOM);
    if (b.p == NULL || g_text == NULL || g_work == NULL) {
        check(0, "room for the documents");
    } else {
#if CF_WITH_JSON
        test_json(&b);
#endif
#if CF_WITH_PROPERTIES
        test_properties(&b);
#endif
#if CF_WITH_CSV
        test_csv(&b);
#endif
#if CF_WITH_JSONL
        test_jsonl(&b);
#endif
#if CF_WITH_INI
        test_ini(&b);
#endif
#if CF_WITH_TOML
        test_toml(&b);
#endif
#if CF_WITH_YAML
        if (cf_codec_by_name("yaml")->decode_stream != NULL) {
            test_yaml(&b);
        }
#endif
#if CF_WITH_CBOR
        test_cbor(&b);
#endif
#if CF_WITH_MSGPACK
        test_msgpack(&b);
#endif
#if CF_WITH_BSON
        test_bson(&b);
#endif
#if CF_WITH_UBJSON
        test_ubjson(&b);
#endif
#if CF_WITH_SMILE
        test_smile(&b);
#endif
#if CF_WITH_ION
        test_ion(&b);
#endif
#if CF_WITH_BENCODE
        test_bencode(&b);
#endif
#if CF_WITH_AVRO
        test_avro(&b);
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
