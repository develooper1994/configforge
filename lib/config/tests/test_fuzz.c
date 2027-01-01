/*
 * test_fuzz.c - malformed input, systematically.
 *
 * There are a dozen hand-written refusal cases in the codec tests, and
 * they cover the mistakes someone thought of. This covers the ones
 * nobody did: take a valid document, corrupt it, and require that the
 * parser either succeeds or returns an error. Never a crash, never a
 * read past the end, never a hang.
 *
 * Deterministic on purpose. A fuzzer that uses rand() finds a different
 * bug on every machine and none of them twice; here the seed is the
 * bug report, and the generator is written out because rand() differs
 * between implementations and is not reproducible across platforms.
 *
 * The most valuable target is the binary image: it is the one reader
 * that dereferences offsets taken from the input, so a corrupt one is
 * the only input here that could reach memory that is not there.
 *
 * Under the sanitize preset this is also an AddressSanitizer run, which
 * is where it earns its place - the checks below would pass on a read
 * one byte past the end of a buffer, and ASan would not.
 */

#include "configforge/cf_dom.h"
#include <configforge/configforge.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_test.h"

/* xorshift64*, written out rather than taken from the C library: the
   sequence has to be the same on every platform for a failing seed to
   mean anything to the person who receives it. */
static cf_u64 g_state;

static void seed(cf_u64 s) {
    /* 88172645463325252 and, below, 2685821657736338717, as expressions:
       on a 32-bit long the literals are long longs, which C89 has not. */
    g_state = (s != 0) ? s : (((cf_u64)20529293U << 32) | (cf_u64)3418323524U);
}

static cf_u64 next(void) {
    g_state ^= g_state >> 12;
    g_state ^= g_state << 25;
    g_state ^= g_state >> 27;
    return g_state * (((cf_u64)625341585U << 32) | (cf_u64)1332534557U);
}

static size_t pick(size_t n) {
    return (n == 0) ? 0 : (size_t)(next() % (cf_u64)n);
}

/* ---------------------------------------------------------------- *
 * Mutation
 * ---------------------------------------------------------------- */

#define MAX_INPUT 8192

/* What a reader may spend on an input (H-4, D-82): four times what the
   library promises it makes of the key space, since the key space spends
   about 100 bytes on a key where the budget charges 64, and doubles its
   arrays as they grow; as much for the floor, and the cost of an empty input. A
   reader over it makes a multiple of its input, and that is a finding
   whether or not the reader stopped in time. The key space has the budget
   that a configuration's document gives it, since items that take no byte
   (UBJSON's "[$T#") are bounded by it before they are by their reader.

   FUZZ_COST_EMPTY: the largest was 5376 bytes, TOML's, on 2026-11-13 (gcc
   Debug, Linux); rounded up to a power of two and doubled. */
#define FUZZ_COST_EMPTY 16384u
#define FUZZ_COST_FACTOR (4u * CF_DECODE_FACTOR)
#define FUZZ_COST_FLOOR ((4u * CF_DECODE_FLOOR) + FUZZ_COST_EMPTY)

typedef struct blob {
    char   b[MAX_INPUT];
    size_t n;
} blob;

static void mutate(blob* v) {
    int kind = (int)pick(6);

    if (v->n == 0) {
        return;
    }
    switch (kind) {
    case 0: /* flip a bit */
        v->b[pick(v->n)] ^= (char)(1u << pick(8));
        break;
    case 1: /* set a byte, favouring the structural characters */ {
        static const char interesting[] = "{}[]\",:=\n\0\xff.0123456789";
        v->b[pick(v->n)]                = interesting[pick(sizeof interesting - 1)];
        break;
    }
    case 2: /* truncate: the commonest real corruption there is */
        v->n = pick(v->n);
        break;
    case 3: /* duplicate a run */ {
        size_t at  = pick(v->n);
        size_t len = pick(v->n - at) + 1;
        if (v->n + len < MAX_INPUT) {
            memmove(v->b + at + len, v->b + at, v->n - at);
            v->n += len;
        }
        break;
    }
    case 4: /* delete a run */ {
        size_t at  = pick(v->n);
        size_t len = pick(v->n - at) + 1;
        memmove(v->b + at, v->b + at + len, v->n - at - len);
        v->n -= len;
        break;
    }
    default: /* swap two bytes */ {
        size_t i = pick(v->n), j = pick(v->n);
        char   t = v->b[i];
        v->b[i]  = v->b[j];
        v->b[j]  = t;
        break;
    }
    }
}

static void load(blob* v, const char* text) {
    v->n = strlen(text);
    if (v->n > MAX_INPUT) {
        v->n = MAX_INPUT;
    }
    memcpy(v->b, text, v->n);
}

/* A corpus of bytes, which may hold a zero: a binary format's. */
static void load_bytes(blob* v, const unsigned char* p, size_t n) {
    v->n = (n > MAX_INPUT) ? MAX_INPUT : n;
    memcpy(v->b, p, v->n);
}

/* ---------------------------------------------------------------- *
 * Targets
 *
 * Every run uses a fresh fixed arena, so a parser that leaks or
 * over-allocates runs out rather than growing until the machine
 * notices.
 * ---------------------------------------------------------------- */

static char g_arena[1 << 16];

/* feed_codec's own arena, large enough that a costly input is measured
   rather than cut off: with inputs of at most MAX_INPUT bytes the largest
   cost allowed below is under 4 MiB, so an input over it either fits and
   is measured or exhausts the arena, and is then over it too. */
static char g_codec_arena[(size_t)1 << 22];

/* What a read of the bytes came to. */
typedef struct outcome {
    cf_bool ok;
    cf_u64  digest;
    int     reason;
    size_t  offset;
} outcome;

typedef struct pieces {
    const char* p;
    size_t      n;
    size_t      step;
} pieces;

static size_t give(void* ctx, char* buf, size_t cap, cf_error* err) {
    pieces* f = (pieces*)ctx;
    size_t  k = (f->step < cap) ? f->step : cap;

    (void)err;
    k = (k < f->n) ? k : f->n;
    memcpy(buf, f->p, k);
    f->p += k;
    f->n -= k;
    return k;
}

/* Whether a stream may refuse what the whole read came to otherwise: a TOML
   document with a [[ is read whole in two readings, so that an array of tables may
   be reopened, which a stream refuses; and the first of them finds a later fault
   before the sink is asked for an earlier key. */
static cf_bool read_twice(const cf_codec* codec, const blob* v, const cf_error* err,
                          const outcome* whole) {
    size_t i;

    if (strcmp(codec->name, "toml") != 0 ||
        (whole->ok ? (int)err->reason != (int)CF_REASON_STRUCTURE
                   : err->offset > whole->offset)) {
        return CF_FALSE;
    }
    for (i = 1; i < v->n; ++i) {
        if (v->b[i - 1u] == '[' && v->b[i] == '[') {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* Whether a stream of YAML may refuse at a later byte: the whole read looks ahead for
   the ':' that makes a key of a collection, and refuses it at its start; a stream meets
   a fault inside the collection first. */
static cf_bool inside_a_key(const cf_codec* codec, const cf_error* err,
                            const outcome* whole) {
    return (strcmp(codec->name, "yaml") == 0 && !whole->ok &&
            whole->reason == (int)CF_REASON_KEY && err->offset > whole->offset)
               ? CF_TRUE
               : CF_FALSE;
}

/* The bytes read again as a stream by a codec with a reader of its own for one
   (D-173): it reads the same key space, or refuses at the same byte. It may find
   another of several faults: one before a byte that is not UTF-8, and in a binary
   document longer than its window one inside the container that is the whole read's
   refusal. */
static void feed_streamed(const cf_codec* codec, const blob* v, const outcome* whole) {
    static const size_t steps[] = {1, 3, 100, MAX_INPUT};
    cf_arena*           ar;
    cf_keyspace         ks;
    static cf_flatten   fl;
    cf_feed             feed;
    pieces              f;
    cf_error            err = CF_ERROR_INIT;
    cf_bool             ok;

    if (codec->size < sizeof *codec || codec->decode_stream == NULL) {
        return;
    }
    ar = cf_arena_fixed(g_codec_arena, sizeof g_codec_arena);
    if (ar == NULL || !cf_ks_init(&ks, ar, 32)) {
        return;
    }
    f.p    = v->b;
    f.n    = v->n;
    f.step = steps[v->n % (sizeof steps / sizeof steps[0])];
    memset(&feed, 0, sizeof feed);
    feed.size = sizeof feed;
    feed.read = give;
    feed.ctx  = &f;
    feed.name = "fuzz";
    cf_flatten_init(&fl, &ks, 0);
    cf_flatten_budget(&fl, cf_decode_budget(v->n));
    ok = cf_codec_decode_stream(codec, &feed, cf_flatten_sink(&fl), &err);
    if (ok && whole->ok) {
        cf_ks_resolve(&ks);
        cf_ks_infer_untyped(&ks);
    }
    if (!ok &&
        (read_twice(codec, v, &err, whole) || inside_a_key(codec, &err, whole))) {
        return;
    }
    if (ok != whole->ok || (ok && cf_ks_digest(&ks) != whole->digest) ||
        (!ok && err.offset != whole->offset && whole->reason != (int)CF_REASON_UTF8 &&
         ((codec->caps & CF_CODEC_BINARY) == 0 || v->n <= (size_t)CF_STREAM_WINDOW))) {
        printf(
            "  %s, %lu bytes, %lu at a time: whole %d at %lu, stream %d at %lu: %s\n",
            codec->name, (unsigned long)v->n, (unsigned long)f.step, (int)whole->ok,
            (unsigned long)whole->offset, (int)ok, (unsigned long)err.offset,
            err.message);
        check(0, "a stream reads what the whole document reads");
    }
}

/* The bytes read through `codec`, by cf_codec_decode: a built-in one, or
   one made from a layout (feed_tlv). */
static void feed_through(const cf_codec* codec, const blob* v) {
    cf_arena*         ar;
    cf_keyspace       ks;
    static cf_flatten fl;
    cf_blob           b;
    cf_error          err = CF_ERROR_INIT;
    size_t            used;
    outcome           whole;

    if (codec == NULL) {
        return;
    }
    ar = cf_arena_fixed(g_codec_arena, sizeof g_codec_arena);
    if (ar == NULL || !cf_ks_init(&ks, ar, 32)) {
        return;
    }
    cf_blob_mem(&b, v->b, v->n, "fuzz");
    cf_flatten_init(&fl, &ks, 0);
    cf_flatten_budget(&fl, cf_decode_budget(v->n)); /* as cf_flatten_decode does */

    /* The only contract: it returns. Success and failure are both fine;
       a parser that refuses a corrupted document is doing its job, and
       one that accepts it has produced a configuration from garbage,
       which is also legal - the garbage was a valid document. */
    whole.digest = 0;
    whole.ok     = cf_codec_decode(codec, &b, cf_flatten_sink(&fl), &err);
    whole.reason = (int)err.reason;
    whole.offset = err.offset;
    if (whole.ok) {
        cf_ks_resolve(&ks);
        cf_ks_infer_untyped(&ks);
        /* Reading what it produced is part of the target: a key space
           built from nonsense must still be searchable. */
        (void)cf_ks_get(&ks, "a", 1);
        whole.digest = cf_ks_digest(&ks);
    } else {
        check(err.message[0] != '\0', "a refusal always says why");
    }
    used = cf_arena_used(ar);
    if (used > (size_t)FUZZ_COST_FACTOR * v->n + (size_t)FUZZ_COST_FLOOR) {
        printf("  %s: %lu bytes of input cost %lu bytes\n", codec->name,
               (unsigned long)v->n, (unsigned long)used);
        check(0, "no reader spends a multiple of its input");
    }
    feed_streamed(codec, v, &whole);
}

#if CF_WITH_DOM && CF_WITH_EMIT
/* What a codec that writes a whole document has read it writes, and what it wrote it
   reads again and writes to the same bytes. Avro may refuse what it read: the top's
   names are checked only when they are written, and a schema made anew can be a larger
   one. And what the offsets of a FlatBuffers buffer share is written each time. A Cap'n
   Proto list says a thousand structs of no bytes in a word, and each is written in the
   size that the schema has. A map of Protocol Buffers or Thrift may hold a key twice,
   which is read and is not written. */
static void feed_written(const cf_codec* c, const blob* v) {
    static char to[2][4u * MAX_INPUT];
    cf_error    err   = CF_ERROR_INIT;
    size_t      n     = 0u;
    cf_bool     own   = (c != NULL && (strcmp(c->name, "avro") == 0 ||
                                       strcmp(c->name, "fz-flatbuffers") == 0));
    cf_bool     grows = (c != NULL && strcmp(c->name, "fz-capnp") == 0);
    int         i;

    for (i = 0; c != NULL && i < 2; ++i) {
        cf_blob in;
        cf_dom* tree;
        cf_sink out;
        cf_bool made;

        memset(&in, 0, sizeof in);
        in.p    = (i == 0) ? (const char*)v->b : to[0];
        in.n    = (i == 0) ? v->n : n;
        in.name = "<written>";
        tree    = cf_dom_read(c, &in, NULL, &err);
        if (tree == NULL) {
            check(i == 0, err.message);
            break;
        }
        cf_sink_init(&out, to[i], sizeof to[i]);
        made = cf_dom_write(tree, c, &out, &err);
        cf_dom_free(tree);
        check(made ||
                  (own && i == 0 &&
                   (err.reason == CF_REASON_KEY || err.reason == CF_REASON_BUDGET)) ||
                  (i == 0 && err.reason == CF_REASON_DUPLICATE_KEY),
              err.message);
        check(own || grows || out.len < sizeof to[i],
              "a message is not written longer than it may be");
        if (!made || out.len >= sizeof to[i]) {
            break;
        }
        check(i == 0 || (out.len == n && memcmp(to[0], to[1], n) == 0),
              "written again, the same bytes");
        n = out.len;
    }
    cf_error_clear(&err);
}
#else
#define feed_written(c, v) ((void)0)
#endif

static void feed_codec(const char* format, const blob* v) {
    feed_through(cf_codec_by_name(format), v);
}

#define FZ_FREE 6 /* the layouts of fz_free */

#if CF_WITH_TLV
/* Two layouts of the fuzzer's own (D-93), each made into a codec once:
   one of fixed widths with a tag of each type, a list of nests among
   them, and unknown tags kept, so that every path of the reader has a
   way in; and a BER-TLV one with padding, a nest and BCD. */
static const cf_tlv_tag fz_server_tags[] = {
    {0x0001, "addr", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {0x0002, "port", CF_TLV_UINT, 2, 0, 0, NULL, 0, NULL}};

static const cf_tlv_tag fz_tlv_tags[] = {
    {0x0001, "name", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {0x0002, "net.port", CF_TLV_UINT, 2, 0, 0, NULL, 0, NULL},
    {0x0003, "net.dhcp", CF_TLV_BOOL, 1, 0, 0, NULL, 0, NULL},
    {0x0004, "offset", CF_TLV_INT, 4, CF_TLV_BIG, 0, NULL, 0, NULL},
#if CF_WITH_REAL
    {0x0005, "gain", CF_TLV_REAL, 4, 0, 0, NULL, 0, NULL},
#endif
    {0x0006, "amount", CF_TLV_BCD, 0, 0, 0, NULL, 0, NULL},
    {0x0007, "mac", CF_TLV_HEX, 0, 0, 0, NULL, 0, NULL},
    {0x0008, "servers", CF_TLV_NEST, 0, 0, CF_TLV_LIST, fz_server_tags, 2, NULL},
    {0x0010, NULL, CF_TLV_RECORD, 12, 0, CF_TLV_SKIP, NULL, 0, NULL},
    {0x0011, NULL, CF_TLV_RECORD, 8, 0, 0, NULL, 0, NULL}};

static const cf_tlv_tag fz_issuer_tags[] = {
    {0x50, "label", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL}};

static const cf_tlv_tag fz_record_tags[] = {
    {0x5A, "pan", CF_TLV_BCD, 0, 0, 0, NULL, 0, NULL},
    {0x5F24, "expiry", CF_TLV_BCD, 3, 0, 0, NULL, 0, NULL},
    {0x9F02, "amount", CF_TLV_BCD, 6, 0, 0, NULL, 0, NULL},
    {0xBF0C, "issuer", CF_TLV_NEST, 0, 0, 0, fz_issuer_tags, 1, NULL}};

static const cf_tlv_tag fz_ber_tags[] = {
    {0x70, "record", CF_TLV_NEST, 0, 0, 0, fz_record_tags, 4, NULL}};

/* X-12: a DER layout of universal tags, as X.690 writes them (EMV's
   9F02 and BF0C are not DER's shortest forms, so the record above would
   only be refused), with a tag number past 30 for the long form; and a
   SIMPLE-TLV layout with a nest. */
static const cf_tlv_tag fz_der_inner[] = {
    {0x01, "on", CF_TLV_BOOL, 1, 0, 0, NULL, 0, NULL},
    {0x02, "n", CF_TLV_UINT, 0, 0, 0, NULL, 0, NULL},
    {0x04, "raw", CF_TLV_HEX, 0, 0, 0, NULL, 0, NULL},
    {0x0C, "name", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {0x9F20, "ext", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL}};

static const cf_tlv_tag fz_der_tags[] = {
    {0x30, "seq", CF_TLV_NEST, 0, 0, 0, fz_der_inner, 5, NULL}};

static const cf_tlv_tag fz_simple_tags[] = {
    {0x01, "name", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {0x02, "port", CF_TLV_UINT, 2, CF_TLV_BIG, 0, NULL, 0, NULL},
    {0x03, "on", CF_TLV_BOOL, 1, 0, 0, NULL, 0, NULL},
    {0x07, "inner", CF_TLV_NEST, 0, 0, 0, fz_simple_tags, 3, NULL}};

static const cf_codec* fz_tlv(void) {
    static cf_tlv_layout l = CF_TLV_LAYOUT_INIT;
    static cf_codec      c;
    static int           made = 0;

    if (!made) {
        cf_error err   = CF_ERROR_INIT;
        l.name         = "fz-tlv";
        l.tag_width    = 2;
        l.length_width = 2;
        l.order        = CF_TLV_LITTLE;
        l.flags        = CF_TLV_END;
        l.end_tag      = 0xFFFFu;
        l.unknown      = CF_TLV_UNKNOWN_KEEP;
        l.tags         = fz_tlv_tags;
        l.ntags        = sizeof fz_tlv_tags / sizeof fz_tlv_tags[0];
        made           = cf_tlv_codec(&c, &l, &err) ? 1 : -1;
        check(made == 1, "the fuzzer's TLV layout makes a codec");
    }
    return (made == 1) ? &c : NULL;
}

static const cf_codec* fz_ber(void) {
    static cf_tlv_layout l = CF_TLV_LAYOUT_INIT;
    static cf_codec      c;
    static int           made = 0;

    if (!made) {
        cf_error err = CF_ERROR_INIT;
        l.name       = "fz-ber";
        l.kind       = CF_TLV_BER;
        l.flags      = CF_TLV_PADDING;
        l.tags       = fz_ber_tags;
        l.ntags      = 1;
        made         = cf_tlv_codec(&c, &l, &err) ? 1 : -1;
        check(made == 1, "the fuzzer's BER-TLV layout makes a codec");
    }
    return (made == 1) ? &c : NULL;
}

static const cf_codec* fz_der(void) {
    static cf_tlv_layout l = CF_TLV_LAYOUT_INIT;
    static cf_codec      c;
    static int           made = 0;

    if (!made) {
        cf_error err = CF_ERROR_INIT;
        l.name       = "fz-der";
        l.kind       = CF_TLV_BER;
        l.flags      = CF_TLV_DER;
        l.tags       = fz_der_tags;
        l.ntags      = 1;
        made         = cf_tlv_codec(&c, &l, &err) ? 1 : -1;
        check(made == 1, "the fuzzer's DER layout makes a codec");
    }
    return (made == 1) ? &c : NULL;
}

static const cf_codec* fz_simple(void) {
    static cf_tlv_layout l = CF_TLV_LAYOUT_INIT;
    static cf_codec      c;
    static int           made = 0;

    if (!made) {
        cf_error err = CF_ERROR_INIT;
        l.name       = "fz-simple";
        l.kind       = CF_TLV_SIMPLE;
        l.tags       = fz_simple_tags;
        l.ntags      = 4;
        made         = cf_tlv_codec(&c, &l, &err) ? 1 : -1;
        check(made == 1, "the fuzzer's SIMPLE-TLV layout makes a codec");
    }
    return (made == 1) ? &c : NULL;
}

/* X-13: what a fixed layout may say beyond its widths, a layout for each. */
static const cf_tlv_tag fz_wide_tags[] = {
    {0x01, "a", CF_TLV_UINT, 2, 0, 0, NULL, 0, NULL},
    {0x02, "b", CF_TLV_HEX, 5, 0, 0, NULL, 0, NULL},
    {0x03, "l", CF_TLV_INT, 1, 0, CF_TLV_LIST, NULL, 0, NULL},
    {0x04, NULL, CF_TLV_RECORD, 3, 0, CF_TLV_SKIP, NULL, 0, NULL}};

static const cf_tlv_tag fz_any_tags[] = {
    {0x01, "a", CF_TLV_UINT, 2, 0, 0, NULL, 0, NULL},
    {0x02, "t", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {0x05, "n", CF_TLV_NEST, 0, 0, CF_TLV_LIST, fz_wide_tags, 4, NULL}};

/* KLV: a value, a universal set and a local one, whose tags are the first four of
   fz_any_tags' kind. */
static const unsigned char fz_klv_k[3][16] = {
    {0x06, 0x0E, 0x2B, 0x34, 0x01, 0x01, 1, 1, 7, 2},
    {0x06, 0x0E, 0x2B, 0x34, 0x02, 0x01, 1, 1, 0x0E, 1},
    {0x06, 0x0E, 0x2B, 0x34, 0x02, 0x0B, 1, 1, 0x0E, 1}};
static const cf_tlv_tag_more fz_klv_more[3] = {CF_TLV_TAG_MORE_INIT(fz_klv_k[0]),
                                               CF_TLV_TAG_MORE_INIT(fz_klv_k[1]),
                                               CF_TLV_TAG_MORE_INIT(fz_klv_k[2])};
static const cf_tlv_tag      fz_klv_inner[] = {
    {0, "t", CF_TLV_TEXT, 0, 0, CF_TLV_LIST, NULL, 0, &fz_klv_more[0]}};
static const cf_tlv_tag fz_klv_tags[] = {
    {0, "h", CF_TLV_HEX, 0, 0, 0, NULL, 0, &fz_klv_more[0]},
    {0, "u", CF_TLV_NEST, 0, 0, 0, fz_klv_inner, 1, &fz_klv_more[1]},
    {0, "s", CF_TLV_NEST, 0, 0, CF_TLV_LIST, fz_any_tags, 3, &fz_klv_more[2]}};

static const cf_codec* fz_free(unsigned which) {
    static const char* const names[FZ_FREE] = {"fz-wide",    "fz-ltv",    "fz-tvl",
                                               "fz-implied", "fz-packed", "fz-klv"};
    static cf_tlv_layout     l[FZ_FREE];
    static cf_codec          c[FZ_FREE];
    static int               made = 0;
    int                      i;

    for (i = 0; !made && i < FZ_FREE; ++i) {
        const cf_tlv_layout init = CF_TLV_LAYOUT_INIT;
        cf_error            err  = CF_ERROR_INIT;

        l[i]              = init;
        l[i].name         = names[i];
        l[i].tag_width    = (i == 0) ? 3u : ((i == 4) ? 0u : 1u);
        l[i].length_width = (i == 0) ? 3u : ((i == 4) ? 0u : ((i == 2) ? 2u : 1u));
        l[i].order        = (i == 4) ? 0 : CF_TLV_LITTLE;
        l[i].tags         = (i == 2) ? fz_wide_tags : fz_any_tags;
        l[i].ntags        = (i == 2) ? 4u : 3u;
        l[i].flags        = (i == 1) ? (CF_TLV_END | CF_TLV_END_LENGTH)
                                     : ((i == 3) ? CF_TLV_IMPLIED_LENGTH : 0u);
        l[i].unknown = (i == 2 || i == 3) ? CF_TLV_UNKNOWN_REFUSE : CF_TLV_UNKNOWN_KEEP;
        l[i].field_order = (i == 1)   ? CF_TLV_ORDER_LTV
                           : (i == 2) ? CF_TLV_ORDER_TVL
                                      : CF_TLV_ORDER_TLV;
        l[i].tag_bits    = (i == 4) ? 3u : 0u;
        l[i].length_bits = (i == 4) ? 5u : 0u;
        if (i == 5) {
            l[i].kind         = CF_TLV_KLV;
            l[i].tag_width    = 0u;
            l[i].length_width = 0u;
            l[i].order        = 0;
            l[i].tags         = fz_klv_tags;
        }
        check(cf_tlv_codec(&c[i], &l[i], &err), err.message);
    }
    made = 1;
    return &c[which % FZ_FREE];
}
#else
static const cf_codec* fz_free(unsigned which) {
    (void)which;
    return NULL;
}

static const cf_codec* fz_tlv(void) {
    return NULL;
}

static const cf_codec* fz_ber(void) {
    return NULL;
}

static const cf_codec* fz_der(void) {
    return NULL;
}

static const cf_codec* fz_simple(void) {
    return NULL;
}
#endif

/* The bytes through a codec made from a layout. */
static void feed_tlv(const cf_codec* c, const blob* v) {
    feed_through(c, v);
}

/* The same, by the layout of fz_free that the first byte says. */
static void feed_free(const blob* v) {
    static blob rest;

    if (v->n == 0u) {
        return;
    }
    rest.n = v->n - 1u;
    memcpy(rest.b, &v->b[1], rest.n);
    feed_through(fz_free((unsigned char)v->b[0]), &rest);
}

/* Protocol Buffers by protobuf_vectors.h's schema, which refuses a field it does not
   have, or passes over it; the third is one with extensions (D-282). */
#if CF_WITH_PROTOBUF
#include "protobuf_vectors.h"

#define PV_VECTORS ((int)(sizeof pv_vectors / sizeof pv_vectors[0]))

static const cf_codec* fz_protobuf(int which) {
    static cf_codec_schema s[3];
    static cf_codec        c[3];
    static int             made = 0;
    int                    i;

    for (i = 0; i < 3 && !made; ++i) {
        const cf_codec_schema init = CF_CODEC_SCHEMA_INIT;
        cf_error              err  = CF_ERROR_INIT;

        s[i]         = init;
        s[i].kind    = CF_SCHEMA_PROTOBUF;
        s[i].name    = "fz-protobuf";
        s[i].bytes   = pv_schema;
        s[i].n       = sizeof pv_schema;
        s[i].message = "t.All";
        s[i].unknown = (i == 0) ? CF_SCHEMA_UNKNOWN_REFUSE : CF_SCHEMA_UNKNOWN_SKIP;
        if (i == 2) {
            s[i].bytes   = pv_ext_schema;
            s[i].n       = sizeof pv_ext_schema;
            s[i].message = "t.ext.Top";
            s[i].extend  = CF_SCHEMA_EXTEND_READ;
        }
        check(cf_schema_codec(&c[i], &s[i], &err), err.message);
    }
    made = 1;
    return &c[which];
}

/* The bytes as a schema, by which every vector is read, and the one with extensions. */
static void feed_schema_of(const blob* v, const char* message, size_t extend,
                           const pv_vector* docs, int n) {
    static blob           doc;
    static cf_codec       c;
    static cf_error       err;
    static const cf_error none = CF_ERROR_INIT;
    cf_codec_schema       s    = CF_CODEC_SCHEMA_INIT;
    int                   i;

    err       = none;
    s.kind    = CF_SCHEMA_PROTOBUF;
    s.name    = "fz-schema";
    s.bytes   = v->b;
    s.n       = v->n;
    s.message = message;
    s.extend  = extend;
    if (!cf_schema_codec(&c, &s, &err)) {
        check(err.message[0] != '\0', "a schema's refusal says why");
        return;
    }
    for (i = 0; i < n; ++i) {
        doc.n = docs[i].n;
        memcpy(doc.b, docs[i].p, doc.n);
        feed_through(&c, &doc);
    }
}

static const pv_vector pv_ext_vector = {pv_ext, sizeof pv_ext, pv_ext_is};

static void feed_schema(const blob* v) {
    feed_schema_of(v, "t.All", CF_SCHEMA_EXTEND_READ, pv_vectors, PV_VECTORS);
    feed_schema_of(v, "t.ext.Top", CF_SCHEMA_EXTEND_READ, &pv_ext_vector, 1);
}
#else
static const cf_codec* fz_protobuf(int which) {
    (void)which;
    return NULL;
}

static void feed_schema(const blob* v) {
    (void)v;
}
#endif

static void feed_protobuf(const blob* v) {
    int i;

    for (i = 0; i < 3; ++i) {
        feed_through(fz_protobuf(i), v);
        feed_written(fz_protobuf(i), v);
    }
}

/* Thrift by thrift_vectors.h's schema: the two protocols, each with the fields that it
   does not have refused, or passed over. */
#if CF_WITH_THRIFT
#include "thrift_vectors.h"

#define TV_VECTORS ((int)(sizeof tv_vectors / sizeof tv_vectors[0]))

static const cf_codec* fz_thrift(int which) {
    static cf_codec_schema s[4];
    static cf_codec        c[4];
    static int             made = 0;
    int                    i;

    for (i = 0; i < 4 && !made; ++i) {
        const cf_codec_schema init = CF_CODEC_SCHEMA_INIT;
        cf_error              err  = CF_ERROR_INIT;

        s[i]         = init;
        s[i].kind    = (i < 2) ? CF_SCHEMA_THRIFT_BINARY : CF_SCHEMA_THRIFT_COMPACT;
        s[i].name    = "fz-thrift";
        s[i].bytes   = tv_schema;
        s[i].n       = sizeof tv_schema;
        s[i].message = "All";
        s[i].unknown = (i % 2 == 0) ? CF_SCHEMA_UNKNOWN_REFUSE : CF_SCHEMA_UNKNOWN_SKIP;
        check(cf_schema_codec(&c[i], &s[i], &err), err.message);
    }
    made = 1;
    return &c[which];
}

/* The bytes as a schema, by which two of the vectors are read. */
static void feed_thrift_schema(const blob* v) {
    static blob           doc;
    static cf_codec       c;
    static cf_error       err;
    static const cf_error none = CF_ERROR_INIT;
    cf_codec_schema       s    = CF_CODEC_SCHEMA_INIT;

    err       = none;
    s.kind    = CF_SCHEMA_THRIFT_COMPACT;
    s.name    = "fz-schema";
    s.bytes   = v->b;
    s.n       = v->n;
    s.message = "All";
    if (!cf_schema_codec(&c, &s, &err)) {
        check(err.message[0] != '\0', "a schema's refusal says why");
        return;
    }
    doc.n = tv_vectors[2].ncompact;
    memcpy(doc.b, tv_vectors[2].compact, doc.n);
    feed_through(&c, &doc);
    doc.n = tv_vectors[3].ncompact;
    memcpy(doc.b, tv_vectors[3].compact, doc.n);
    feed_through(&c, &doc);
}
#else
static const cf_codec* fz_thrift(int which) {
    (void)which;
    return NULL;
}

static void feed_thrift_schema(const blob* v) {
    (void)v;
}
#endif

static void feed_thrift(const blob* v) {
    int i;

    for (i = 0; i < 4; ++i) {
        feed_through(fz_thrift(i), v);
    }
    /* Not where unknown fields are skipped: a union that has only such a one is read
       as empty, and no union is written so. */
    feed_written(fz_thrift(0), v);
    feed_written(fz_thrift(2), v);
}

/* FlatBuffers by flatbuffers_vectors.h's schema: the fields that it does not have
   refused, or passed over. */
#if CF_WITH_FLATBUFFERS
#include "flatbuffers_vectors.h"

#define FV_VECTORS ((int)(sizeof fv_vectors / sizeof fv_vectors[0]))

static const cf_codec* fz_flatbuffers(int skips) {
    static cf_codec_schema s[2];
    static cf_codec        c[2];
    static int             made = 0;
    int                    i;

    for (i = 0; i < 2 && !made; ++i) {
        const cf_codec_schema init = CF_CODEC_SCHEMA_INIT;
        cf_error              err  = CF_ERROR_INIT;

        s[i]         = init;
        s[i].kind    = CF_SCHEMA_FLATBUFFERS;
        s[i].name    = "fz-flatbuffers";
        s[i].bytes   = fv_schema;
        s[i].n       = sizeof fv_schema;
        s[i].message = "app.All";
        s[i].unknown = (i == 0) ? CF_SCHEMA_UNKNOWN_REFUSE : CF_SCHEMA_UNKNOWN_SKIP;
        check(cf_schema_codec(&c[i], &s[i], &err), err.message);
    }
    made = 1;
    return &c[skips];
}

/* The bytes as a schema, by which every vector is read. */
static void feed_flatbuffers_schema(const blob* v) {
    static blob           doc;
    static cf_codec       c;
    static cf_error       err;
    static const cf_error none = CF_ERROR_INIT;
    cf_codec_schema       s    = CF_CODEC_SCHEMA_INIT;
    int                   i;

    err       = none;
    s.kind    = CF_SCHEMA_FLATBUFFERS;
    s.name    = "fz-schema";
    s.bytes   = v->b;
    s.n       = v->n;
    s.message = "app.All";
    if (!cf_schema_codec(&c, &s, &err)) {
        check(err.message[0] != '\0', "a schema's refusal says why");
        return;
    }
    for (i = 0; i < FV_VECTORS; ++i) {
        doc.n = fv_vectors[i].n;
        memcpy(doc.b, fv_vectors[i].p, doc.n);
        feed_through(&c, &doc);
    }
}
#else
static const cf_codec* fz_flatbuffers(int skips) {
    (void)skips;
    return NULL;
}

static void feed_flatbuffers_schema(const blob* v) {
    (void)v;
}
#endif

static void feed_flatbuffers(const blob* v) {
    feed_through(fz_flatbuffers(0), v);
    feed_through(fz_flatbuffers(1), v);
    feed_written(fz_flatbuffers(0), v);
}

/* Cap'n Proto by capnp_vectors.h's schema: the fields that it does not have refused, or
   passed over; and the same for packed messages. */
#if CF_WITH_CAPNP
#include "capnp_vectors.h"

#define CV_VECTORS ((int)(sizeof cv_vectors / sizeof cv_vectors[0]))

static const cf_codec* fz_capnp(int which) {
    static cf_codec_schema s[4];
    static cf_codec        c[4];
    static int             made = 0;
    int                    i;

    for (i = 0; i < 4 && !made; ++i) {
        const cf_codec_schema init = CF_CODEC_SCHEMA_INIT;
        cf_error              err  = CF_ERROR_INIT;

        s[i]         = init;
        s[i].kind    = (i < 2) ? CF_SCHEMA_CAPNP : CF_SCHEMA_CAPNP_PACKED;
        s[i].name    = "fz-capnp";
        s[i].bytes   = cv_schema;
        s[i].n       = sizeof cv_schema;
        s[i].message = "All";
        s[i].unknown = (i % 2 == 0) ? CF_SCHEMA_UNKNOWN_REFUSE : CF_SCHEMA_UNKNOWN_SKIP;
        check(cf_schema_codec(&c[i], &s[i], &err), err.message);
    }
    made = 1;
    return &c[which];
}

/* The bytes as a schema, by which every vector is read. */
static void feed_capnp_schema(const blob* v) {
    static blob           doc;
    static cf_codec       c;
    static cf_error       err;
    static const cf_error none = CF_ERROR_INIT;
    cf_codec_schema       s    = CF_CODEC_SCHEMA_INIT;
    int                   i;

    err       = none;
    s.kind    = CF_SCHEMA_CAPNP;
    s.name    = "fz-schema";
    s.bytes   = v->b;
    s.n       = v->n;
    s.message = "All";
    if (!cf_schema_codec(&c, &s, &err)) {
        check(err.message[0] != '\0', "a schema's refusal says why");
        return;
    }
    for (i = 0; i < CV_VECTORS; ++i) {
        doc.n = cv_vectors[i].n;
        memcpy(doc.b, cv_vectors[i].p, doc.n);
        feed_through(&c, &doc);
    }
}
#else
static const cf_codec* fz_capnp(int skips) {
    (void)skips;
    return NULL;
}

static void feed_capnp_schema(const blob* v) {
    (void)v;
}
#endif

static void feed_capnp(const blob* v) {
    feed_through(fz_capnp(0), v);
    feed_through(fz_capnp(1), v);
    feed_through(fz_capnp(2), v);
    feed_through(fz_capnp(3), v);
    feed_written(fz_capnp(0), v);
    feed_written(fz_capnp(2), v);
}

/* The bytes as a contract's JSON Schema. What is read is written as a schema, and
   that one is read, with a definition for each that the first had. */
#if CF_WITH_SCHEMA && CF_WITH_JSON
static const char g_contract[] =
    "{\"$defs\":{\"S\":{\"type\":\"object\",\"required\":[\"p\"],"
    "\"properties\":{\"p\":{\"type\":\"integer\",\"multipleOf\":8},"
    "\"n\":{\"$ref\":\"#/$defs/T\",\"default\":\"a\"}}},"
    "\"T\":{\"enum\":[\"a\",\"b\"],\"type\":\"string\"}},\"type\":\"object\","
    "\"properties\":{\"s\":{\"$ref\":\"#/$defs/S\"},"
    "\"o\":{\"anyOf\":[{\"$ref\":\"#/$defs/S\"},{\"type\":\"null\"}],"
    "\"default\":null},\"l\":{\"type\":\"array\","
    "\"items\":{\"type\":\"integer\"},\"uniqueItems\":true},";
static const char g_contract_rest[] =
    "\"t\":{\"type\":\"array\",\"items\":{\"$ref\":\"#/$defs/S\"}},"
    "\"m\":{\"allOf\":[{\"$ref\":\"#/$defs/S\"}],\"default\":{\"n\":\"b\"}},"
    "\"x\":{\"type\":[\"number\",\"null\"],\"maximum\":2.5}},"
    "\"dependentRequired\":{\"x\":[\"l\"]}}";

/* Whether a key is a value and a table too, of which a schema says the table. */
static cf_bool contract_both(const cf_defset* ds) {
    size_t i;
    size_t j;

    for (i = 0; i < cf_defset_count(ds); ++i) {
        const char* key = cf_defset_at(ds, i)->key;
        size_t      n   = strlen(key);

        for (j = 0; j < ds->open_count; ++j) {
            if (strncmp(ds->open_prefixes[j], key, n) == 0) {
                return CF_TRUE;
            }
        }
        for (j = 0; j < cf_defset_count(ds); ++j) {
            const char* other = cf_defset_at(ds, j)->key;

            if (strncmp(other, key, n) == 0 && other[n] == '.') {
                return CF_TRUE;
            }
        }
    }
    return CF_FALSE;
}

static void feed_contract(const blob* v) {
    static char back[1u << 16];
    cf_arena*   ar  = cf_arena_new(NULL, 0);
    cf_error    err = CF_ERROR_INIT;
    cf_defset   ds;
    cf_defset   again;
    size_t      n;

    if (ar == NULL || !cf_defset_init(&ds, ar, 0) || !cf_defset_init(&again, ar, 0)) {
        cf_arena_free(ar);
        return;
    }
    if (!cf_defset_schema(&ds, v->b, v->n, "fuzz", &err)) {
        check(err.message[0] != '\0', "a contract's refusal says why");
    } else if (!contract_both(&ds)) {
        n = cf_schema_write(&ds, "fuzz", CF_TRUE, back, sizeof back, &err);
        if (n > 0u && n < sizeof back) {
            if (cf_defset_schema(&again, back, n, "back", &err)) {
                check(cf_defset_count(&again) == cf_defset_count(&ds),
                      "a written contract is read with each definition");
            } else {
                /* A schema nests twice for each segment of a key. */
                check(strstr(err.message, "nesting is too deep") != NULL,
                      "a written contract is read");
            }
        }
    }
    cf_arena_free(ar);
}
#else
static void feed_contract(const blob* v) {
    (void)v;
}
#endif

static void feed_dotenv(const blob* v) {
    cf_arena*   ar = cf_arena_fixed(g_arena, sizeof g_arena);
    cf_keyspace ks;
    cf_keysink  out;
    cf_keymap   map;
    cf_error    err = CF_ERROR_INIT;

    if (ar == NULL || !cf_ks_init(&ks, ar, 32)) {
        return;
    }
    cf_keysink_init(&out, &ks, 0);
    cf_keymap_init(&map, CF_KEYMAP_ENV, NULL);
    (void)cf_lex_dotenv(v->b, v->n, "fuzz", &map, cf_keysink_of(&out), &err);
}

/* The image is the one reader that dereferences offsets taken from the
   input, so a corrupt one is the only input here that could reach
   memory that is not there. */
static void feed_image(const blob* v) {
    cf_image img;
    cf_error err = CF_ERROR_INIT;
    size_t   i;

    /* Aligned, because an unaligned buffer is refused before anything
       is read and that would test nothing. */
    static union {
        cf_i64 align;
        char   b[MAX_INPUT];
    } aligned;

    memcpy(aligned.b, v->b, v->n);
    if (!cf_image_open(&img, aligned.b, v->n, &err)) {
        check(err.message[0] != '\0', "a refused image says why");
        return;
    }
    /* It opened, so every accessor has to survive whatever the header
       claimed about itself. */
    for (i = 0; i < cf_image_count(&img) && i < 64; ++i) {
        const char* key;
        size_t      klen;
        cf_value    val;
        (void)cf_image_at(&img, i, &key, &klen, &val);
    }
    {
        cf_value got;
        (void)cf_image_get(&img, "server.port", 11, &got);
    }
}

/* The flat lexers. argv and the environment are user input too, and a
   lexer that walks off the end of a malformed one is the same bug in a
   less interesting place. */
static void feed_argv(const blob* v) {
    static char  storage[MAX_INPUT + 1];
    static char* argv[64];
    int          argc = 1;
    size_t       at   = 0;
    cf_arena*    ar;
    cf_keyspace  ks;
    cf_keysink   out;
    cf_keymap    map;
    cf_error     err = CF_ERROR_INIT;

    /* The mutated blob, split on NUL and newline into arguments. */
    memcpy(storage, v->b, v->n);
    storage[v->n] = '\0';
    argv[0]       = storage;
    while (at < v->n && argc < 63) {
        if (storage[at] == '\0' || storage[at] == '\n') {
            storage[at] = '\0';
            if (at + 1 < v->n) {
                argv[argc++] = storage + at + 1;
            }
        }
        ++at;
    }
    argv[argc] = NULL;

    ar = cf_arena_fixed(g_arena, sizeof g_arena);
    if (ar == NULL || !cf_ks_init(&ks, ar, 32)) {
        return;
    }
    cf_keysink_init(&out, &ks, 0);
    cf_keymap_init(&map, CF_KEYMAP_DIRECT, NULL);
    (void)cf_lex_cli(argc, argv, &map, NULL, cf_keysink_of(&out), &err);

    /* And the same bytes read as an environment, where the prefix and
       the escape give the key mapping more to get wrong. */
    cf_keymap_init(&map, CF_KEYMAP_ENV, "MYAPP_");
    (void)cf_lex_env(argv, &map, cf_keysink_of(&out), &err);
}

/* A provenance report is untrusted input the moment it arrives from
   another machine, and replay reads a structure out of it rather than
   just a document. */
static void feed_replay(const blob* v) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b;
    FILE*       f = fopen("cf_fuzz_report.json", "wb");

    if (f == NULL) {
        return;
    }
    fwrite(v->b, 1, v->n, f);
    fclose(f);

    b = cf_build(NULL);
    cf_builder_replay(b, "replay", CF_RANK_ENV, "cf_fuzz_report.json", 0);
    {
        cf_config* c = cf_builder_create(b, &err);
        if (c != NULL) {
            /* It accepted the corrupted report, so everything built on
               top of it has to hold as well. */
            char buf[1024];
            (void)cf_inspect(c, buf, sizeof buf);
            (void)cf_digest(c);
            cf_config_free(c);
        } else {
            check(err.message[0] != '\0', "a refused replay says why");
        }
    }
}

/* Response files are read from disk and expanded into arguments. */
static void feed_response_file(const blob* v) {
    static char  a0[]   = "prog";
    static char  a1[]   = "@cf_fuzz_args.txt";
    static char* argv[] = {a0, a1, NULL};
    cf_arena*    ar;
    cf_error     err = CF_ERROR_INIT;
    int          n   = 0;
    char**       out = NULL;
    FILE*        f   = fopen("cf_fuzz_args.txt", "wb");

    if (f == NULL) {
        return;
    }
    fwrite(v->b, 1, v->n, f);
    fclose(f);

    ar = cf_arena_fixed(g_arena, sizeof g_arena);
    if (ar == NULL) {
        return;
    }
    (void)cf_cli_expand(2, argv, ar, &n, &out, &err);
}

/* ---------------------------------------------------------------- */

static const char* const g_json =
    "{\"server\":{\"port\":8080,\"host\":\"0.0.0.0\",\"tags\":[\"a\",\"b\"],"
    "\"tls\":{\"enabled\":true,\"ratio\":0.5}},\"n\":null,\"big\":-9007199254740993}";

/* Each thing JSON5 adds: comments, unquoted and single-quoted names,
   trailing commas, the escapes and a continuation, every number form,
   and white space past ASCII. */
static const char* const g_json5 =
    "// a comment\n"
    "{ server: { port: 0x1F90, host: '0.0.0.0', tags: ['a', \"b\",], },\n"
    "  /* block\n comment */ $id_1: +.5e1, n: null, inf: -Infinity, nan: NaN,\n"
    "  s: 'it\\'s \\x41\\u00e9\\v\\0 \\\n"
    "line', \xC2\xA0 big: 5., \\u0061b: 1,\n"
    "}\n";

static const char* const g_ini = "# a comment\n"
                                 "top = 1\n"
                                 "[server]\n"
                                 "port = 8080\n"
                                 "host = \"0.0.0.0\"\n"
                                 "[server.tls]\n"
                                 "enabled = true\n";

/* Every construct the TOML subset reads, so a mutation lands in each
   of them: headers, arrays of tables, inline tables, escapes, every
   integer base. */
static const char* const g_toml = "title = \"a\\u00e9\" # comment\n"
                                  "[server]\n"
                                  "port = 8_080\n"
                                  "host = '0.0.0.0'\n"
                                  "masks = [0x1F, 0o17, 0b1,]\n"
                                  "tls = { on = true, r = 0.5 }\n"
                                  "a.b.c = -1e3\n"
                                  "[[up]]\n"
                                  "h = \"x\"\n"
                                  "[up.t]\n"
                                  "k = 1\n";

static const char* const g_report =
    "{\"configforge_report\": 1, \"mode\": \"full\", \"profile\": \"p\","
    "\"application\": {\"name\": \"a\", \"version\": \"1\"},"
    "\"library\": {\"version\": \"0.2.0\", \"features\": [\"json\"]},"
    "\"generated\": \"now\", \"sources\": [{\"name\": \"cli\","
    "\"kind\": \"cli\", \"rank\": 0}], \"keys\": {\"server.port\": {"
    "\"definition\": {\"type\": \"int\", \"required\": false,"
    "\"sensitive\": false, \"deprecated\": false, \"default\": 8080},"
    "\"candidates\": [{\"source\": \"cli\", \"present\": true,"
    "\"value\": 9000, \"at\": \"argv[1]\"}],"
    "\"selected\": {\"source\": \"cli\", \"reason\": \"r\"}}}}";

/* Every construct the YAML reader takes, and two it refuses, so that a
   mutation reaches the refusals too. Skipped in a build without it. */
static const char* const g_yaml = "# comment\n"
                                  "server:\n"
                                  "  port: 8080\n"
                                  "  host: \"0.0.0.0\"\n"
                                  "  tls: {on: true, cert: 'c.pem'}\n"
                                  "  tags: [a, \"b\"]\n"
                                  "up:\n"
                                  "  - h: a\n"
                                  "  - h: b\n"
                                  "nothing: ~\n"
                                  "motd: |\n"
                                  "  two\n"
                                  "base: &b 1\n"
                                  "copy: *b\n";

/* Every construct the XML reader takes - attributes, text, a list of
   values and of tables, CDATA, an entity - and refusals for a mutation
   to reach: a DOCTYPE, a list whose elements are apart, mixed content. */
static const char* const g_xml =
    "<?xml version=\"1.0\"?>\n"
    "<c a=\"1\">\n"
    "  <s port=\"8080\"><h> x </h><t>a</t><t>b &amp; c</t></s>\n"
    "  <u><h>a</h></u><u><h>b</h></u>\n"
    "  <m><![CDATA[<raw>]]></m><e/>\n"
    "  <l>1</l><n>2</n><l>3</l>\n"
    "  <x>text<y>1</y></x>\n"
    "</c>\n"
    "<!DOCTYPE c>\n";

/* Every construct the .properties reader takes: both separators and
   whitespace, both comment marks, a continuation, the escapes, a
   surrogate pair, and a bad escape for a mutation to reach. */
static const char* const g_html =
    "<!DOCTYPE html>\n<!-- c --><title>a<b</title>\n"
    "<meta name=\"x\" content='&#65;&amp;'><META content=v name=y />\n"
    "<script type=\"application/json\" id=cfg>{\"a\": [1, "
    "\"<!--<script></script>-->\"]}"
    "</script>\n<script type=application/json>{\"port\": 80}</SCRIPT >\n"
    "<style>p>b{}</style><p class='>'>t</p>\n";
static const char* const g_jsonl      = "{\"n\":\"a\\u00e9\",\"p\":[1,-2.5e3]}\r\n"
                                        " {\"n\":null,\"t\":{\"x\":true}}\n\n";
static const char* const g_csv        = "name,\"port, \"\"n\"\"\",host\r\n"
                                        "web,8080,\"0.0.0.0\"\n"
                                        "\n"
                                        "\"two\r\nlines\",,\"\"\r\n"
                                        "caf\xC3\xA9,\t1,x y\n";
static const char* const g_tsv        = "name\tport\n"
                                        "C:\\web\t80,81\r\n"
                                        "\"a\tb\"\t\n";
static const char* const g_properties = "# comment\n"
                                        "! comment\n"
                                        "server.port = 8080\n"
                                        "server.host:0.0.0.0\n"
                                        "greeting hello world\n"
                                        "path=C:\\\\x\\tb\n"
                                        "long = a, \\\n"
                                        "       b\n"
                                        "emoji=\\"
                                        "ud83d\\"
                                        "ude00\n"
                                        "bad=\\"
                                        "u12\n";

/* One document for each family of escapes (A-7), so that the shared
   decoder is fuzzed from a seed that reaches it: a character above U+FFFF
   and a two-digit escape in JSON5, an eight-digit escape and \e in TOML,
   a two-digit escape, \N and \L in YAML, a character above U+FFFF and a
   tab in .properties, and an escape in a YAML tag. */
static const char* const g_esc_json5      = "{\"a\":\"\xF0\x9F\x98\x80\\x41\"}\n";
static const char* const g_esc_toml       = "a = \"\\U0001F600\\e\"\n";
static const char* const g_esc_yaml       = "a: \"\\x41\xC3\xA9\\N\\L\"\n";
static const char* const g_esc_properties = "a=\xF0\x9F\x98\x80\\t\n";
static const char* const g_esc_tag        = "a: !<t:%41> 1\n";

/* Each syntax's line breaks and comment markers (A-8). */
static const char g_space_json[]  = " \t{\r\n \"a\":\n1\r }\n";
static const char g_space_json5[] = "/* first\r\nsecond\rthird\nfourth\xE2\x80\xA8"
                                    "fifth\xE2\x80\xA9"
                                    " */ // last\xE2\x80\xA8"
                                    "{a:\v\f\xC2\xA0\xEF\xBB\xBF"
                                    "1}\n";
static const char g_space_ini[]   = "# first\r\n; second\n a\r = 1\n";
static const char g_space_toml[]  = "# first\r\na = [1,\n # second\r\n 2]\n";
static const char g_space_yaml[]  = "# first\r\n# second\ra: [1,\n # third\r\n 2]\r";
static const char g_space_properties[] = "# first\r\n! second\ra=1\n\fb=2\r\n";
static const char g_space_env[]        = "# first\r\nA=1\n# second\n";

/* CBOR: one indefinite-length map holding a member of each kind the
   reader takes - nested definite maps and arrays, a text in chunks, an
   indefinite array, a tag, every width of float - so that every branch
   of the reader has a seed to start from. */
static const unsigned char g_cbor[] = {
    0xBF, /* a map of indefinite length */
    /* "server": {"port": 8080, "hosts": ["a", "b"]} */
    0x66, 0x73, 0x65, 0x72, 0x76, 0x65, 0x72, 0xA2, 0x64, 0x70, 0x6F, 0x72, 0x74, 0x19,
    0x1F, 0x90, 0x65, 0x68, 0x6F, 0x73, 0x74, 0x73, 0x82, 0x61, 0x61, 0x61, 0x62,
    /* "a": "streaming", a text in two chunks */
    0x61, 0x61, 0x7F, 0x65, 0x73, 0x74, 0x72, 0x65, 0x61, 0x64, 0x6D, 0x69, 0x6E, 0x67,
    0xFF,
    /* "b": [1, 2], an array of indefinite length */
    0x61, 0x62, 0x9F, 0x01, 0x02, 0xFF,
    /* "t": tag 0, a date and time */
    0x61, 0x74, 0xC0, 0x74, 0x32, 0x30, 0x31, 0x33, 0x2D, 0x30, 0x33, 0x2D, 0x32, 0x31,
    0x54, 0x32, 0x30, 0x3A, 0x30, 0x34, 0x3A, 0x30, 0x30, 0x5A,
    /* "h": 1.5, half precision */
    0x61, 0x68, 0xF9, 0x3E, 0x00,
    /* "i": 100000.0, single precision */
    0x61, 0x69, 0xFA, 0x47, 0xC3, 0x50, 0x00,
    /* "j": 1.1, double precision */
    0x61, 0x6A, 0xFB, 0x3F, 0xF1, 0x99, 0x99, 0x99, 0x99, 0x99, 0x9A,
    /* "k": the smallest half-precision subnormal */
    0x61, 0x6B, 0xF9, 0x00, 0x01, 0xFF /* the map's end */
};

/* BSON: an element of each type the reader takes, in a document and an array. */
static const unsigned char g_bson[] = {
    0x57, 0x00, 0x00, 0x00, /* 87 bytes */
    /* "s": {"p": 8080, "h": ["a", "b"]} */
    0x03, 0x73, 0x00, 0x26, 0x00, 0x00, 0x00, 0x10, 0x70, 0x00, 0x90, 0x1F, 0x00, 0x00,
    0x04, 0x68, 0x00, 0x17, 0x00, 0x00, 0x00, 0x02, 0x30, 0x00, 0x02, 0x00, 0x00, 0x00,
    0x61, 0x00, 0x02, 0x31, 0x00, 0x02, 0x00, 0x00, 0x00, 0x62, 0x00, 0x00, 0x00,
    /* "n": null, "t": true, "r": 1.5 */
    0x0A, 0x6E, 0x00, 0x08, 0x74, 0x00, 0x01, 0x01, 0x72, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0xF8, 0x3F,
    /* "l": 2^32 as int64, "e": "" */
    0x12, 0x6C, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x65, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x00,
    /* "u": false */
    0x08, 0x75, 0x00, 0x00, 0x00};

/* UBJSON: each marker the reader takes, and both optimized containers. */
static const char g_ubjson[] =
    "{i\1s{i\1pI\x1f\x90i\1h[Si\1aSU\1b]}i\1nZi\1tTi\1fFi\1rd\x3f\xc0\0\0"
    "i\1RD\x3f\xf1\x99\x99\x99\x99\x99\x9ai\1cCxNi\1l"
    "l\xff\xff\0\0i\1L"
    "L\0\0\0\1\0\0\0\0i\1u[$U#i\3\1\2\xff"
    "i\1#[#i\2ZNFi\1o{$i#i\2i\1x\1i\1y\2i\1b[$T#U\2}";

/* Smile: each kind of token, a shared name and a shared text, and the end mark. */
static const char g_smile[] =
    ":)\n\3\xfa\x80s\xfa\x83port\x24\2\xbd\x90\x81hi\xf8\x40x\x80\xc3\xa9\1\xf9\xfb"
    "\x80n\x21\x80t\x23\x80"
    "f\x22\x80r\x28\3\x7d\0\0\0"
    "\x80"
    "d\x29\0\x3f\x78\x66\x33\x19\x4c\x66\x33\x1a"
    "\x80l\xe4long\xfc\x80L\x25\1\0\0\0\0\0\x80\x34name\xfc\xc5\xc0\xc3\xa9\x20"
    "\x80o\xfa\x40\2\xfb\xfb\xff";

/* Ion: a symbol table, a table that joins it, padding, annotations, each type. */
static const char g_ion[] =

    "\xe0\x01\x00\xea\xe9\x81\x83\xd6\x87\xb4\x81s\x81p\xe9\x81\x83\xd6\x86"
    "q\x03\x87\xb1\x8f\x01\xff\xde\xae\x8a\xd4\x8b\x22\x1f\x90\x84\xb6!\x01"
    "\x82hi\x11\x85\x31\x05\x86\x44\x3f\xc0\x00\x00\x87S\xc2\x84\xc9\x88"
    "q\x0b\x89\xe4\x81\x84!\x07\x81\x0f\x82\x00\x83\xd1\x82\x8a\x10";

/* And one of XML: each element, entities, CDATA, a comment, a document type. */
static const char g_plist[] =
    "<?xml version='1.0' encoding='UTF-8'?>\n<!DOCTYPE plist SYSTEM \"a\">\n"
    "<plist version='1.0'><!-- c --><dict>\n<key>s</key><string>a&lt;&#x41;"
    "<![CDATA[<b>]]>\r\n</string><key>n</key><array><integer>-0x1F</integer>"
    "<real>1.5e3</real><real>nan</real><true/><false></false></array>"
    "<key>d</key><dict/><key>s</key><string/></dict></plist>\n";

/* A binary property list, as Python's plistlib writes it. */
static const char g_bplist[] =
    "bplist00\xd4\x01\x02\x03\x04\x05\x0d\x0e\x01QsQrQnQa\xd2\x06\x07\x08"
    "\x0cQpQt\xa3\x09\x0a\x0b\x10P\x13\xff\xff\xff\xff\xff\xff\xff\xff\x13"
    "\x00\x00\x01\x00\x00\x00\x00\x00\x09#\x3f\xe0\x00\x00\x00\x00\x00\x00"
    "a\x00\xe9\x08\x11\x13\x15\x17\x19\x1e \x22&(1:;D\x00\x00\x00\x00\x00"
    "\x00\x01\x01\x00\x00\x00\x00\x00\x00\x00\x0f\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00G";

/* Bencode: each kind of value, keys out of order, and a key twice. */
static const char g_avro[] =
    "Obj\1\004\024avro.codec\010null\026avro.schema"
    "\372\004"
    "{\"type\":\"record\",\"name\":\"R\",\"fields\":[{\"name\":\"a\",\"type\":[\"n"
    "ull\",\"string\"]},{\"name\":\"m\",\"type\":{\"type\":\"map\",\"values\":{\""
    "type\":\"array\",\"items\":\"double\"}}},{\"name\":\"e\",\"type\":{\"type\""
    ":\"enum\",\"name\":\"E\",\"symbols\":[\"x\",\"y\\u00e9\"]}},{\"name\":\"r\","
    "\"type\""
    ":[\"null\",\"R\"]},{\"name\":\"b\",\"type\":\"boolean\"},{\"name\":\"i\",\"ty"
    "pe\":\"int\"}]}"
    "\0"
    "0123456789abcdef"
    "\2\116"
    "\002\004\150\151\001\050\002\153\004\000\000\000\000\000\000\340\077\000\000\000"
    "\000\000\000\340\077\000\000\002\002\002\002\161\000\002\000\000\124\001\015"
    "0123456789abcdef";

static const char g_bencode[] =
    "d4:name6:edge-15:ports"
    "li80ei-8443e0:e3:tlsd2:on4:truee4:deepllleee4:name1:xe";

/* HCL: attributes, labelled blocks, one on a line, a list, an object, both heredocs,
   the templates that are written as they are, and each comment. */
static const char g_hocon[] =
    "# c\nname = demo \"a\\u00e9\" 1.5 // c\nn = [1, -2.5e3, true\nnull,]\n"
    "a.b.\"c d\" : { x = 1 } { y : 2 }\na { b = 3 }\nt = \"\"\"x\"y\"\"\"\"\n"
    "l = [1] [2, {z = nullx}]\ns { a = 1 }, s = 1, s.b = truefalse\n";

static const char g_kdl[] =
    "/- kdl-version 2\n// c\nname demo 1.5 0x1F #true #null #inf /-off -0b1_0\n"
    "srv host=\"a\\u{e9}\\   b\" port=80 \\ // c\n  /-old=1 { tls; port-x +1e3; /-{} "
    "}\n"
    "t \"\"\"\n   x\\ty\n     z \\\n\n   \"\"\" #\"r\"q\"#\n/* a /* b */ */ a { b { c "
    "d=1 } } "
    "/-{ e }\na 1; a 2; a { x 1 }\nx-y ##\"\"\"\n\"\"\"#\n\"\"\"##\n/-n 1 { o }\n";

static const char g_hcl[] =
    "# c\nname = \"a\\n\\u00e9$${x}%%{y}\" // c\nn = [1, -2.5e3, true, null,]\n"
    "o = { a = 1, \"b\" : 2\n c = \"x\" }\nserver \"web\" edge {\n  port = 80\n"
    "  tls { on = true }\n}\nserver \"db\" {}\n/* c */\n"
    "t = <<-EOT\n    one\n      two\n    EOT\nu = <<E\nv\nE\n";

/* MessagePack: a map 16 holding a member of each kind the reader takes -
   nested fixmap and fixarray, str 8, nil, the booleans, int 8, uint 32,
   both floats, array 16, map 32 and a negative fixint (X-1). */
static const unsigned char g_msgpack[] = {
    0xDE, 0x00, 0x0B, /* a map 16 of 11 pairs */
    /* "server": {"port": 8080, "hosts": ["a", "b"]} */
    0xA6, 0x73, 0x65, 0x72, 0x76, 0x65, 0x72, 0x82, 0xA4, 0x70, 0x6F, 0x72, 0x74, 0xCD,
    0x1F, 0x90, 0xA5, 0x68, 0x6F, 0x73, 0x74, 0x73, 0x92, 0xA1, 0x61, 0xA1, 0x62,
    /* "s": "abc" as str 8 */
    0xA1, 0x73, 0xD9, 0x03, 0x61, 0x62, 0x63,
    /* "n": nil, "t": true, "f": false */
    0xA1, 0x6E, 0xC0, 0xA1, 0x74, 0xC3, 0xA1, 0x66, 0xC2,
    /* "i": -100 as int 8, "u": 65536 as uint 32 */
    0xA1, 0x69, 0xD0, 0x9C, 0xA1, 0x75, 0xCE, 0x00, 0x01, 0x00, 0x00,
    /* "r": 100000.0 as float 32, "d": 1.1 as float 64 */
    0xA1, 0x72, 0xCA, 0x47, 0xC3, 0x50, 0x00, 0xA1, 0x64, 0xCB, 0x3F, 0xF1, 0x99, 0x99,
    0x99, 0x99, 0x99, 0x9A,
    /* "a": [1] as array 16, "m": {"k": -1} as map 32 */
    0xA1, 0x61, 0xDC, 0x00, 0x01, 0x01, 0xA1, 0x6D, 0xDF, 0x00, 0x00, 0x00, 0x01, 0xA1,
    0x6B, 0xFF};

/* TLV under fz_tlv's layout: W4-T2's device document, then BCD, hex and
   a list of two nests, then the end tag. */
static const unsigned char g_tlv[] = {
    0x01, 0x00, 0x08, 0x00, 'u',  'n',  'i',  't',  '-',  '7',  0x00, 0x00, /* name   */
    0x02, 0x00, 0x02, 0x00, 0x90, 0x01,                                     /* port   */
    0x03, 0x00, 0x01, 0x00, 0x01,                                           /* dhcp   */
    0x04, 0x00, 0x04, 0x00, 0xFF, 0xFF, 0xFF, 0xFE,                         /* offset */
    0x05, 0x00, 0x04, 0x00, 0x00, 0x00, 0xC0, 0x3F,                         /* gain   */
    0x10, 0x00, 0x0C, 0x00, 1,    2,    3,    4,    5,    6,    7,    8,
    9,    10,   11,   12,                                       /* skipped */
    0x06, 0x00, 0x03, 0x00, 0x01, 0x23, 0x45,                   /* amount */
    0x07, 0x00, 0x06, 0x00, 0x00, 0x1A, 0x2B, 0x3C, 0x4D, 0x5E, /* mac    */
    0x08, 0x00, 0x12, 0x00, 0x01, 0x00, 0x08, 0x00, '1',  '0',  '.',  '0',
    '.',  '0',  '.',  '1',  0x02, 0x00, 0x02, 0x00, 0x90, 0x1F, /* server */
    0x08, 0x00, 0x12, 0x00, 0x01, 0x00, 0x08, 0x00, '1',  '0',  '.',  '0',
    '.',  '0',  '.',  '2',  0x02, 0x00, 0x02, 0x00, 0x91, 0x23, /* server */
    0xFF, 0xFF};                                                /* end    */

/* BER-TLV under fz_ber's layout: W4-T4's record, padding around it. */
static const unsigned char g_ber[] = {
    0x00, 0x00, 0x70, 0x81, 0x22,                               /* padding, record */
    0x5A, 0x08, 0x47, 0x61, 0x73, 0x90, 0x01, 0x01, 0x00, 0x10, /* pan             */
    0x5F, 0x24, 0x03, 0x25, 0x12, 0x31,                         /* expiry          */
    0x9F, 0x02, 0x06, 0x00, 0x00, 0x00, 0x01, 0x23, 0x45,       /* amount          */
    0xBF, 0x0C, 0x06, 0x50, 0x04, 'T',  'E',  'S',  'T',        /* issuer          */
    0xFF};                                                      /* padding         */

/* DER under fz_der's layout: every element in its shortest form, a
   boolean of FF and a long-form tag. */
static const unsigned char g_der[] = {0x30, 0x16,                       /* seq  */
                                      0x01, 0x01, 0xFF,                 /* on   */
                                      0x02, 0x02, 0x1F, 0x90,           /* n    */
                                      0x04, 0x02, 0xCA, 0xFE,           /* raw  */
                                      0x0C, 0x04, 'T',  'E',  'S', 'T', /* name */
                                      0x9F, 0x20, 0x02, 'o',  'k'};     /* ext  */

/* SIMPLE-TLV under fz_simple's layout: a length in the FF form, and a
   nest. */
static const unsigned char g_simple[] = {
    0x01, 0xFF, 0x00, 0x04, 'T',  'E',  'S',  'T', /* name  */
    0x02, 0x02, 0x1F, 0x90, 0x03, 0x01, 0x01,      /* port, on */
    0x07, 0x04, 0x01, 0x02, 'o',  'k'};            /* inner */

/* A document under each layout of fz_free, the layout's number first. */
static const unsigned char g_free[FZ_FREE][80] = {
    {0, 1, 0, 0, 2, 0, 0, 7, 1, 2, 0, 0, 1, 0, 0, 'x'},
    {1, 2, 1, 7, 1, 3, 2, 'a', 'b', 'c', 6, 5, 1, 3, 9, 1, 3, 8, 0, 0},
    {2, 1, 7, 1, 2, 0, 4, 1, 2, 3, 3, 0, 3, 9, 1, 0, 3, 8, 1, 0},
    {3, 1, 7, 1, 2, 3, 'a', 'b', 'c', 5, 7, 1, 7, 1, 3, 9, 3, 8},
    {4, 0x22, 1, 7, 0x43, 'a', 'b', 'c', 0xA7, 0x61, 9, 0x61, 8, 0x22, 1, 0},
    {5,    0x06, 0x0E, 0x2B, 0x34, 0x01, 0x01, 1,    1,    7,    2,    0,    0,
     0,    0,    0,    0,    1,    9,    0x06, 0x0E, 0x2B, 0x34, 0x02, 0x0B, 1,
     1,    0x0E, 1,    0,    0,    0,    0,    0,    0,    11,   1,    2,    1,
     0,    2,    3,    'a',  'b',  'c',  5,    0,    0x06, 0x0E, 0x2B, 0x34, 0x02,
     0x01, 1,    1,    0x0E, 1,    0,    0,    0,    0,    0,    0,    0x81, 0}};
static const size_t g_free_n[FZ_FREE] = {16u, 20u, 20u, 18u, 16u, 65u};

static const char* const g_env = "# comment\n"
                                 "export SERVER__PORT=8080\n"
                                 "SERVER__HOST=\"0.0.0.0\"\n"
                                 "EMPTY=\n";

#define ROUNDS g_rounds
/* An eighth of it under Valgrind, sixty times slower, and a quarter of it under
   MemorySanitizer: what is left out here is the fuzz targets'. */
static int g_rounds = 4000;
#define FILE_ROUNDS 400 /* these touch the disk, so fewer */

static void fuzz_text(const char* name, const char* corpus, int is_ini) {
    static blob v;
    int         i;

    for (i = 0; i < ROUNDS; ++i) {
        int m;
        load(&v, corpus);
        /* One to four mutations: a single change tests the edges of a
           valid document, several test whether the parser survives
           something that stopped resembling one. */
        for (m = (int)pick(4) + 1; m > 0; --m) {
            mutate(&v);
        }
        if (is_ini < 0) {
            feed_dotenv(&v);
        } else {
            feed_codec(name, &v);
        }
    }
}

/* fuzz_text for a binary format, whose corpus is bytes, read through
   `codec` (skipped when the build has none). */
static void fuzz_bytes(const cf_codec* codec, const unsigned char* corpus, size_t n) {
    static blob v;
    int         i;

    for (i = 0; i < ROUNDS; ++i) {
        int m;
        load_bytes(&v, corpus, n);
        for (m = (int)pick(4) + 1; m > 0; --m) {
            mutate(&v);
        }
        feed_through(codec, &v);
    }
}

/* Whether `corpus` reads through `codec`: a seed the reader refuses
   would fuzz the refusal and little else. */
static void seed_reads(const cf_codec* codec, const unsigned char* corpus, size_t n,
                       const char* what) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b;
    cf_config*  c;

    if (codec == NULL) {
        return;
    }
    b = cf_build(NULL);
    cf_builder_codec(b, codec);
    cf_builder_document(b, "seed.bin", CF_RANK_USER_FILE, (const char*)corpus, n,
                        codec->name, 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, what);
    if (c == NULL) {
        printf("  %s\n", err.message);
    }
    cf_config_free(c);
}

/* Bytes that were never a document. A mutation fuzzer starts from
   something valid and reaches this only by accident; a parser's first
   few branches are exactly where it is most likely to trust its
   input. */
static void fuzz_from_nothing(void) {
    static blob v;
    int         i;

    /* The cost of nothing, and of one byte, in every format below: what
       FUZZ_COST_EMPTY is measured from. */
    for (i = 0; i < 2; ++i) {
        v.n    = (size_t)i;
        v.b[0] = 'a';
        feed_codec("json", &v);
        feed_codec("json5", &v);
        feed_codec("ini", &v);
        feed_codec("toml", &v);
        feed_codec("yaml", &v);
        feed_codec("xml", &v);
        feed_codec("properties", &v);
        feed_codec("html", &v);
        feed_codec("csv", &v);
        feed_codec("tsv", &v);
        feed_codec("jsonl", &v);
        feed_codec("cbor", &v);
        feed_codec("msgpack", &v);
        feed_codec("bson", &v);
        feed_codec("ubjson", &v);
        feed_codec("smile", &v);
        feed_codec("ion", &v);
        feed_codec("bencode", &v);
        feed_codec("avro", &v);
        feed_written(cf_codec_by_name("avro"), &v);
        feed_codec("hcl", &v);
        feed_codec("hocon", &v);
        feed_codec("kdl", &v);
        feed_codec("bplist", &v);
        feed_codec("plist", &v);
        feed_tlv(fz_tlv(), &v);
        feed_tlv(fz_ber(), &v);
        feed_tlv(fz_der(), &v);
        feed_tlv(fz_simple(), &v);
        feed_free(&v);
        feed_protobuf(&v);
        feed_schema(&v);
        feed_thrift(&v);
        feed_thrift_schema(&v);
        feed_flatbuffers(&v);
        feed_flatbuffers_schema(&v);
        feed_capnp(&v);
        feed_capnp_schema(&v);
        feed_contract(&v);
    }
    for (i = 0; i < ROUNDS; ++i) {
        size_t j;
        v.n = pick(200) + 1;
        for (j = 0; j < v.n; ++j) {
            v.b[j] = (char)(next() & 0xFF);
        }
        feed_codec("json", &v);
        feed_codec("json5", &v);
        feed_codec("ini", &v);
        feed_codec("toml", &v); /* skipped in a build without it */
        feed_codec("yaml", &v); /* and this one too */
        feed_codec("xml", &v);  /* and this */
        feed_codec("properties", &v);
        feed_codec("cbor", &v);
        feed_codec("msgpack", &v);
        feed_codec("bson", &v);
        feed_codec("ubjson", &v);
        feed_codec("smile", &v);
        feed_codec("ion", &v);
        feed_codec("bencode", &v);
        feed_codec("avro", &v);
        feed_written(cf_codec_by_name("avro"), &v);
        feed_codec("hcl", &v);
        feed_codec("hocon", &v);
        feed_codec("kdl", &v);
        feed_codec("bplist", &v);
        feed_codec("plist", &v);
        feed_tlv(fz_tlv(), &v);
        feed_tlv(fz_ber(), &v);
        feed_tlv(fz_der(), &v);
        feed_tlv(fz_simple(), &v);
        feed_free(&v);
        feed_protobuf(&v);
        feed_schema(&v);
        feed_thrift(&v);
        feed_thrift_schema(&v);
        feed_flatbuffers(&v);
        feed_flatbuffers_schema(&v);
        feed_capnp(&v);
        feed_capnp_schema(&v);
        feed_contract(&v);
        feed_dotenv(&v);
        feed_argv(&v);
        feed_image(&v);
    }
}

#if CF_WITH_PROTOBUF
/* The schema with a few of its bytes changed, or cut short. */
static void fuzz_schema(const unsigned char* set, size_t n) {
    static blob v;
    int         i;

    for (i = 0; i < ROUNDS; ++i) {
        size_t k = pick(4) + 1u;

        v.n = n;
        memcpy(v.b, set, v.n);
        for (; k > 0u; --k) {
            v.b[pick(n)] = (char)(next() & 0xFF);
        }
        if (pick(8) == 0u) {
            v.n = pick(n);
        }
        feed_schema(&v);
    }
}
#endif

#if CF_WITH_THRIFT
static void fuzz_thrift_schema(void) {
    static blob v;
    int         i;

    for (i = 0; i < ROUNDS / 2; ++i) {
        size_t k = pick(4) + 1u;

        v.n = sizeof tv_schema;
        memcpy(v.b, tv_schema, v.n);
        for (; k > 0u; --k) {
            /* a byte of the text's own more often than any */
            v.b[pick(sizeof tv_schema)] = (pick(4) != 0u)
                                              ? (char)tv_schema[pick(sizeof tv_schema)]
                                              : (char)(next() & 0xFF);
        }
        feed_thrift_schema(&v);
    }
}
#endif

#if CF_WITH_FLATBUFFERS
static void fuzz_flatbuffers_schema(void) {
    static blob v;
    int         i;

    for (i = 0; i < ROUNDS; ++i) {
        size_t k = pick(4) + 1u;

        v.n = sizeof fv_schema;
        memcpy(v.b, fv_schema, v.n);
        for (; k > 0u; --k) {
            v.b[pick(sizeof fv_schema)] =
                (pick(2) != 0u) ? (char)(pick(16) * 4u) : (char)(next() & 0xFF);
        }
        feed_flatbuffers_schema(&v);
    }
}
#endif

#if CF_WITH_UBJSON
/* An array of 60000 times true, in twelve bytes. */
static void fuzz_bare_items(void) {
    static const char doc[] = {'{', 'i', '\1', 'a',    '[',    '$',
                               'T', '#', 'I',  '\xEA', '\x60', '}'};
    static blob       v;

    memcpy(v.b, doc, sizeof doc);
    v.n = sizeof doc;
    feed_codec("ubjson", &v);
}
#endif

#if CF_WITH_CAPNP
static void fuzz_capnp_schema(void) {
    static blob v;
    int         i;

    for (i = 0; i < ROUNDS; ++i) {
        size_t k = pick(4) + 1u;

        v.n = sizeof cv_schema;
        memcpy(v.b, cv_schema, v.n);
        for (; k > 0u; --k) {
            v.b[pick(sizeof cv_schema)] =
                (pick(2) != 0u) ? (char)(pick(16) * 4u) : (char)(next() & 0xFF);
        }
        feed_capnp_schema(&v);
    }
}
#endif

/* The words of a schema, some of them moved, cut or changed. */
#if CF_WITH_SCHEMA && CF_WITH_JSON
static void contract_seed(blob* v) {
    v->n = (sizeof g_contract - 1u) + (sizeof g_contract_rest - 1u);
    memcpy(v->b, g_contract, sizeof g_contract - 1u);
    memcpy(&v->b[sizeof g_contract - 1u], g_contract_rest, sizeof g_contract_rest - 1u);
}

static void fuzz_contract(void) {
    static blob v;
    int         i;

    contract_seed(&v);
    feed_contract(&v);
    for (i = 0; i < ROUNDS; ++i) {
        size_t k = pick(3) + 1u;

        contract_seed(&v);
        for (; k > 0u; --k) {
            size_t n = pick(24) + 1u;

            memcpy(&v.b[pick((unsigned)(v.n - n))], &g_contract[pick(200)], n);
        }
        feed_contract(&v);
    }
}
#endif

static void fuzz_files(const char* corpus) {
    static blob v;
    int         i;

    for (i = 0; i < FILE_ROUNDS; ++i) {
        int m;
        load(&v, corpus);
        for (m = (int)pick(4) + 1; m > 0; --m) {
            mutate(&v);
        }
        feed_replay(&v);
        feed_response_file(&v);
    }
    remove("cf_fuzz_report.json");
    remove("cf_fuzz_args.txt");
}

#if CF_WITH_IMAGE
/* A valid image with provenance, to corrupt: the image's corpus is
   written by the library rather than kept as bytes here. */
static size_t image_seed(char* out, size_t cap) {
    cf_error     err = CF_ERROR_INIT;
    cf_builder*  b;
    cf_config*   c;
    size_t       n;
    static char  a0[]   = "prog";
    static char  a1[]   = "--server.port=8080";
    static char  a2[]   = "--server.host=0.0.0.0";
    static char* argv[] = {a0, a1, a2, NULL};

    b = cf_build(NULL);
    cf_builder_cli(b, "cli", CF_RANK_CLI, 3, argv);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cf_builder_text(b, "server.host", "0.0.0.0", 0);
    c = cf_builder_create(b, &err);
    if (c == NULL) {
        return 0;
    }
    n = cf_image_write(cf_keys(c), NULL, CF_IMAGE_PROVENANCE, out, cap);
    cf_config_free(c);
    return (n <= cap) ? n : 0;
}

static void fuzz_image(void) {
    static blob v;
    static char written[MAX_INPUT];
    size_t      n = image_seed(written, sizeof written);
    int         i;

    if (n == 0) {
        check(0, "the image corpus builds and fits");
        return;
    }

    for (i = 0; i < ROUNDS; ++i) {
        int m;
        memcpy(v.b, written, n);
        v.n = n;
        for (m = (int)pick(3) + 1; m > 0; --m) {
            mutate(&v);
        }
        feed_image(&v);
    }
}
#endif

#if defined(CF_FUZZ_SEEDS)

/* The corpora above as files, one per reader, for libFuzzer's
   -seed_inputs: the coverage-guided harnesses (tests/fuzz) start from
   the same documents as this one, so there is one corpus, not two. */
static void write_seed(const char* name, const char* p, size_t n) {
    FILE* f = fopen(name, "wb");
    if (f == NULL) {
        printf("FAIL: cannot write %s\n", name);
        ++g_fail;
        return;
    }
    fwrite(p, 1, n, f);
    fclose(f);
}

/* The documents with a byte that is not UTF-8, one line each: the byte is
   0xE9, Latin-1's e acute, ending the text where a reader meets it. */
static const char g_bad_json[]       = "{\"name\": \"caf\xE9\"}\n";
static const char g_bad_json5[]      = "{name: 'caf\xE9', // a comment\n}\n";
static const char g_bad_ini[]        = "[server]\nname = caf\xE9\n";
static const char g_bad_toml[]       = "[server]\nname = \"caf\xE9\"\n";
static const char g_bad_yaml[]       = "server:\n  name: caf\xE9\n";
static const char g_bad_properties[] = "server.name = caf\xE9\n";
static const char g_bad_html[]       = "<meta name=a content='caf\xE9'>\n";
static const char g_bad_jsonl[]      = "{\"a\":\"caf\xE9\"}\n";
static const char g_bad_csv[]        = "name\ncaf\xE9\n";
static const char g_bad_hcl[]        = "name = \"caf\xE9\"\n";
static const char g_bad_hocon[]      = "name = caf\xE9\n";
static const char g_bad_kdl[]        = "name \"caf\xE9\"\n";
static const char g_bad_env[]        = "APP_NAME=caf\xE9\n";

int main(void) {
    int i;

    static const char argv_seed[] = "--server.port=8080 --no-tls -p 1 @none";

    write_seed("seed_json", g_json, strlen(g_json));
    write_seed("seed_json5", g_json5, strlen(g_json5));
    write_seed("seed_ini", g_ini, strlen(g_ini));
    write_seed("seed_toml", g_toml, strlen(g_toml));
    write_seed("seed_yaml", g_yaml, strlen(g_yaml));
    write_seed("seed_xml", g_xml, strlen(g_xml));
    write_seed("seed_properties", g_properties, strlen(g_properties));
    write_seed("seed_html", g_html, strlen(g_html));
    write_seed("seed_jsonl", g_jsonl, strlen(g_jsonl));
    write_seed("seed_csv", g_csv, strlen(g_csv));
    write_seed("seed_tsv", g_tsv, strlen(g_tsv));
    write_seed("seed_json5_esc", g_esc_json5, strlen(g_esc_json5));
    write_seed("seed_toml_esc", g_esc_toml, strlen(g_esc_toml));
    write_seed("seed_yaml_esc", g_esc_yaml, strlen(g_esc_yaml));
    write_seed("seed_properties_esc", g_esc_properties, strlen(g_esc_properties));
    write_seed("seed_yaml_tag", g_esc_tag, strlen(g_esc_tag));
    write_seed("seed_json_space", g_space_json, sizeof g_space_json - 1);
    write_seed("seed_json5_space", g_space_json5, sizeof g_space_json5 - 1);
    write_seed("seed_ini_space", g_space_ini, sizeof g_space_ini - 1);
    write_seed("seed_toml_space", g_space_toml, sizeof g_space_toml - 1);
    write_seed("seed_yaml_space", g_space_yaml, sizeof g_space_yaml - 1);
    write_seed("seed_properties_space", g_space_properties,
               sizeof g_space_properties - 1);
    write_seed("seed_dotenv_space", g_space_env, sizeof g_space_env - 1);
    write_seed("seed_cbor", (const char*)g_cbor, sizeof g_cbor);
    write_seed("seed_msgpack", (const char*)g_msgpack, sizeof g_msgpack);
    write_seed("seed_bson", (const char*)g_bson, sizeof g_bson);
    write_seed("seed_ubjson", g_ubjson, sizeof g_ubjson - 1u);
    write_seed("seed_smile", g_smile, sizeof g_smile - 1u);
    write_seed("seed_ion", g_ion, sizeof g_ion - 1u);
    write_seed("seed_bencode", g_bencode, sizeof g_bencode - 1u);
    write_seed("seed_avro", g_avro, sizeof g_avro - 1u);
    write_seed("seed_hcl", g_hcl, sizeof g_hcl - 1u);
    write_seed("seed_hocon", g_hocon, sizeof g_hocon - 1u);
    write_seed("seed_kdl", g_kdl, sizeof g_kdl - 1u);
    write_seed("seed_bplist", g_bplist, sizeof g_bplist - 1u);
    write_seed("seed_plist", g_plist, sizeof g_plist - 1u);
    write_seed("seed_tlv", (const char*)g_tlv, sizeof g_tlv);
    write_seed("seed_ber", (const char*)g_ber, sizeof g_ber);
    write_seed("seed_der", (const char*)g_der, sizeof g_der);
    write_seed("seed_simple", (const char*)g_simple, sizeof g_simple);
    for (i = 0; i < FZ_FREE; ++i) {
        char name[24];

        cf_fmt(name, sizeof name, "seed_free_%d", i);
        write_seed(name, (const char*)g_free[i], g_free_n[i]);
    }
#if CF_WITH_PROTOBUF
    write_seed("seed_protobuf_set", (const char*)pv_schema, sizeof pv_schema);
    write_seed("seed_protobuf_ext_set", (const char*)pv_ext_schema,
               sizeof pv_ext_schema);
    write_seed("seed_protobuf_ext", (const char*)pv_ext, sizeof pv_ext);
    for (i = 0; i < PV_VECTORS; ++i) {
        char name[24];

        cf_fmt(name, sizeof name, "seed_protobuf_%d", i);
        write_seed(name, (const char*)pv_vectors[i].p, pv_vectors[i].n);
    }
#endif
#if CF_WITH_THRIFT
    write_seed("seed_thrift_schema", (const char*)tv_schema, sizeof tv_schema);
    for (i = 0; i < TV_VECTORS; ++i) {
        char name[24];

        cf_fmt(name, sizeof name, "seed_thrift_%d", 2 * i);
        write_seed(name, (const char*)tv_vectors[i].binary, tv_vectors[i].nbinary);
        cf_fmt(name, sizeof name, "seed_thrift_%d", 2 * i + 1);
        write_seed(name, (const char*)tv_vectors[i].compact, tv_vectors[i].ncompact);
    }
#endif
#if CF_WITH_FLATBUFFERS
    write_seed("seed_flatbuffers_schema", (const char*)fv_schema, sizeof fv_schema);
    for (i = 0; i < FV_VECTORS; ++i) {
        char name[32];

        cf_fmt(name, sizeof name, "seed_flatbuffers_%d", i);
        write_seed(name, (const char*)fv_vectors[i].p, fv_vectors[i].n);
    }
#endif
#if CF_WITH_SCHEMA && CF_WITH_JSON
    {
        static blob v;

        contract_seed(&v);
        write_seed("seed_contract", v.b, v.n);
    }
#endif
#if CF_WITH_CAPNP
    write_seed("seed_capnp_schema", (const char*)cv_schema, sizeof cv_schema);
    for (i = 0; i < CV_VECTORS; ++i) {
        char name[32];

        cf_fmt(name, sizeof name, "seed_capnp_%d", i);
        write_seed(name, (const char*)cv_vectors[i].p, cv_vectors[i].n);
    }
#endif
    write_seed("seed_dotenv", g_env, strlen(g_env));
    write_seed("seed_replay", g_report, strlen(g_report));
    write_seed("seed_argv", argv_seed, sizeof argv_seed - 1);
    /* One document for each text reader with a byte that is not UTF-8
       (D-108), so the refusal and its place are fuzzed too: Latin-1's e
       acute where the text goes. */
    write_seed("seed_json_utf8", g_bad_json, strlen(g_bad_json));
    write_seed("seed_json5_utf8", g_bad_json5, strlen(g_bad_json5));
    write_seed("seed_ini_utf8", g_bad_ini, strlen(g_bad_ini));
    write_seed("seed_toml_utf8", g_bad_toml, strlen(g_bad_toml));
    write_seed("seed_yaml_utf8", g_bad_yaml, strlen(g_bad_yaml));
    write_seed("seed_properties_utf8", g_bad_properties, strlen(g_bad_properties));
    write_seed("seed_html_utf8", g_bad_html, strlen(g_bad_html));
    write_seed("seed_jsonl_utf8", g_bad_jsonl, strlen(g_bad_jsonl));
    write_seed("seed_csv_utf8", g_bad_csv, strlen(g_bad_csv));
    write_seed("seed_tsv_utf8", g_bad_csv, strlen(g_bad_csv));
    write_seed("seed_hcl_utf8", g_bad_hcl, strlen(g_bad_hcl));
    write_seed("seed_hocon_utf8", g_bad_hocon, strlen(g_bad_hocon));
    write_seed("seed_kdl_utf8", g_bad_kdl, strlen(g_bad_kdl));
    write_seed("seed_dotenv_utf8", g_bad_env, strlen(g_bad_env));
#if CF_WITH_IMAGE
    {
        static char img[MAX_INPUT];
        size_t      n = image_seed(img, sizeof img);
        write_seed("seed_image", img, n);
    }
#else
    write_seed("seed_image", "", 0);
#endif
    return cf_test_done();
}

#elif !defined(CF_LIBFUZZER)

int main(int argc, char** argv) {
    int i;

    cf_u64 s = 20260913;

    if (getenv("CF_UNDER_VALGRIND") != NULL) {
        g_rounds /= 8;
    } else if (getenv("CF_UNDER_MSAN") != NULL) {
        g_rounds /= 4;
    } else {
        /* all of them */
    }

    /* A failing seed is the bug report, so it can be given back. */
    if (argc > 1) {
        cf_i64 given = 0;
        if (cf_text_to_i64(argv[1], strlen(argv[1]), &given, NULL)) {
            s = (cf_u64)given;
        }
    }
    seed(s);
    printf("seed %u\n", (unsigned)s);

    fuzz_text("json", g_json, 0);
    fuzz_text("json5", g_json5, 0);
    fuzz_text("ini", g_ini, 1);
    fuzz_text("toml", g_toml, 0);
    fuzz_text("yaml", g_yaml, 0);
    fuzz_text("xml", g_xml, 0);
    fuzz_text("properties", g_properties, 0);
    fuzz_text("html", g_html, 0);
    fuzz_text("jsonl", g_jsonl, 0);
    fuzz_text("csv", g_csv, 0);
    fuzz_text("tsv", g_tsv, 0);
    fuzz_text("json5", g_esc_json5, 0);
    fuzz_text("toml", g_esc_toml, 0);
    fuzz_text("yaml", g_esc_yaml, 0);
    fuzz_text("properties", g_esc_properties, 0);
    fuzz_text("yaml", g_esc_tag, 0);
    fuzz_text("json", g_space_json, 0);
    fuzz_text("json5", g_space_json5, 0);
    fuzz_text("ini", g_space_ini, 1);
    fuzz_text("toml", g_space_toml, 0);
    fuzz_text("yaml", g_space_yaml, 0);
    fuzz_text("properties", g_space_properties, 0);
    fuzz_text(NULL, g_space_env, -1);
    fuzz_bytes(cf_codec_by_name("cbor"), g_cbor, sizeof g_cbor);
    fuzz_bytes(cf_codec_by_name("msgpack"), g_msgpack, sizeof g_msgpack);
    fuzz_bytes(cf_codec_by_name("bson"), g_bson, sizeof g_bson);
    fuzz_bytes(cf_codec_by_name("ubjson"), (const unsigned char*)g_ubjson,
               sizeof g_ubjson - 1u);
    fuzz_bytes(cf_codec_by_name("smile"), (const unsigned char*)g_smile,
               sizeof g_smile - 1u);
    fuzz_bytes(cf_codec_by_name("ion"), (const unsigned char*)g_ion, sizeof g_ion - 1u);
    fuzz_bytes(cf_codec_by_name("bencode"), (const unsigned char*)g_bencode,
               sizeof g_bencode - 1u);
    fuzz_bytes(cf_codec_by_name("avro"), (const unsigned char*)g_avro,
               sizeof g_avro - 1u);
    fuzz_bytes(cf_codec_by_name("hcl"), (const unsigned char*)g_hcl, sizeof g_hcl - 1u);
    fuzz_bytes(cf_codec_by_name("hocon"), (const unsigned char*)g_hocon,
               sizeof g_hocon - 1u);
    fuzz_bytes(cf_codec_by_name("kdl"), (const unsigned char*)g_kdl, sizeof g_kdl - 1u);
    fuzz_bytes(cf_codec_by_name("bplist"), (const unsigned char*)g_bplist,
               sizeof g_bplist - 1u);
    fuzz_bytes(cf_codec_by_name("plist"), (const unsigned char*)g_plist,
               sizeof g_plist - 1u);
    fuzz_bytes(fz_tlv(), g_tlv, sizeof g_tlv);
    fuzz_bytes(fz_ber(), g_ber, sizeof g_ber);
#if CF_WITH_AVRO && CF_WITH_REAL
    seed_reads(cf_codec_by_name("avro"), (const unsigned char*)g_avro,
               sizeof g_avro - 1u, "the Avro seed reads");
#endif
    seed_reads(fz_der(), g_der, sizeof g_der, "the DER seed reads");
    seed_reads(fz_simple(), g_simple, sizeof g_simple, "the SIMPLE-TLV seed reads");
    fuzz_bytes(fz_der(), g_der, sizeof g_der);
    fuzz_bytes(fz_simple(), g_simple, sizeof g_simple);
    for (i = 0; i < FZ_FREE; ++i) {
        seed_reads(fz_free((unsigned)i), &g_free[i][1], g_free_n[i] - 1u,
                   "a seed of the freedoms reads");
        fuzz_bytes(fz_free((unsigned)i), &g_free[i][1], g_free_n[i] - 1u);
    }
#if CF_WITH_PROTOBUF
    for (i = 0; i < PV_VECTORS; ++i) {
        fuzz_bytes(fz_protobuf(i % 2), pv_vectors[i].p, pv_vectors[i].n);
    }
    fuzz_bytes(fz_protobuf(2), pv_ext, sizeof pv_ext);
    fuzz_schema(pv_schema, sizeof pv_schema);
    fuzz_schema(pv_ext_schema, sizeof pv_ext_schema);
#endif
#if CF_WITH_THRIFT
    for (i = 0; i < TV_VECTORS; ++i) {
        fuzz_bytes(fz_thrift(i % 2), tv_vectors[i].binary, tv_vectors[i].nbinary);
        fuzz_bytes(fz_thrift(2 + i % 2), tv_vectors[i].compact, tv_vectors[i].ncompact);
    }
    fuzz_thrift_schema();
#endif
#if CF_WITH_FLATBUFFERS
    for (i = 0; i < FV_VECTORS; ++i) {
        fuzz_bytes(fz_flatbuffers(i % 2), fv_vectors[i].p, fv_vectors[i].n);
    }
    fuzz_flatbuffers_schema();
#endif
#if CF_WITH_UBJSON
    fuzz_bare_items();
#endif
#if CF_WITH_CAPNP
    for (i = 0; i < CV_VECTORS; ++i) {
        fuzz_bytes(fz_capnp(i % 2), cv_vectors[i].p, cv_vectors[i].n);
        fuzz_bytes(fz_capnp(2 + i % 2), cv_packed[i].p, cv_packed[i].n);
    }
    fuzz_capnp_schema();
#endif
#if CF_WITH_SCHEMA && CF_WITH_JSON
    fuzz_contract();
#endif
    fuzz_text(NULL, g_env, -1);
#if CF_WITH_IMAGE
    fuzz_image();
#endif
    fuzz_from_nothing();
    fuzz_files(g_report);

    return cf_test_done();
}

#endif /* CF_FUZZ_SEEDS, CF_LIBFUZZER */
