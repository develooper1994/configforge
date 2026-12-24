/*
 * test_smile.c - Smile (D-142), read: documents that Jackson wrote (smile_docs.h and
 * tests/fixtures/smile), every byte that can begin a value and a name, the two tables
 * of shared strings, the places, the refusals by name; and written: the exact bytes.
 */

#include <configforge/cf_numeric.h>
#include <configforge/cf_serialize.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_SMILE

#include "smile_docs.h"

#define X16 "0123456789abcdef"
#define X64 X16 X16 X16 X16
#define E1 "\xc3\xa9"

static cf_config* read_bytes(const void* bytes, size_t n, cf_error* err) {
    cf_builder* b = cf_build(NULL);

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, (const char*)bytes, n, "smile", 0);
    return cf_builder_create(b, err);
}

static cf_config* jackson(const unsigned char* bytes, size_t n, const char* what) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = read_bytes(bytes, n, &err);

    check(c != NULL, what);
    check(c != NULL, err.message);
    cf_error_clear(&err);
    return c;
}

static void refused_bytes(const void* bytes, size_t n, const char* words,
                          const char* what) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = read_bytes(bytes, n, &err);

    check(c == NULL, what);
    has(err.message, words, what);
    cf_config_free(c);
    cf_error_clear(&err);
}

#define REFUSED(text, words, what) refused_bytes(text, sizeof(text) - 1u, words, what)

/* ------------------------------------------------------------------ *
 * What Jackson wrote
 * ------------------------------------------------------------------ */

#if CF_WITH_REAL
static void test_ints(const cf_config* c) {
    static const cf_i64 want[] = {0,
                                  -1,
                                  15,
                                  -16,
                                  16,
                                  -17,
                                  63,
                                  64,
                                  8191,
                                  8192,
                                  -8193,
                                  2147483647,
                                  (cf_i64)-2147483647 - 1};
    static char         path[32];
    size_t              i;

    for (i = 0; i < sizeof want / sizeof want[0]; ++i) {
        (void)sprintf(path, "ints.%u", (unsigned)i);
        check(cf_get_int(c, path, 7) == want[i], path);
    }
    check(cf_get_int(c, "ints.13", 0) == (cf_i64)2147483647 + 1, "2^31");
    check(cf_get_int(c, "ints.14", 0) == (cf_i64)-2147483647 - 2, "-2^31-1");
    check(cf_get_int(c, "ints.15", 0) == (cf_i64)1 << 40, "2^40");
    check(cf_get_int(c, "ints.16", 0) == CF_I64_MAX, "the most");
    check(cf_get_int(c, "ints.17", 0) == CF_I64_MIN, "the least");
    check(cf_array_count(c, "ints") == 18, "and no more");
}

static void test_scalars(void) {
    static char ex[256];
    cf_config*  c = jackson(sm_scalars, sizeof sm_scalars, "Jackson: scalars");
    if (c == NULL) {
        return;
    }
    check(cf_type_of(c, "null") == CF_TYPE_NULL, "null");
    check(cf_get_bool(c, "true", CF_FALSE) && !cf_get_bool(c, "false", CF_TRUE),
          "true and false");
    check_text(cf_get_text(c, "empty", "x"), "", "the empty text");
    test_ints(c);
    {
        const volatile double d = -29.9510;

        check(cf_get_real(c, "double", 0.0) == d, "a float 64");
        check(cf_get_real(c, "float", 0.0) == cf_f64_from_f32_bits(0x41EF9BA6u),
              "a float 32, the specification's own");
    }
    check_text(cf_get_text(c, "inf", ""), "inf", "infinity is the text inf");
    check_text(cf_get_text(c, "nan", ""), "nan", "and NaN nan");
    cf_explain(c, "null", ex, sizeof ex);
    has(ex, "doc, byte 10", "a value is placed by its token");
    cf_config_free(c);
}
#else
static void test_scalars(void) {
    refused_bytes(sm_scalars, sizeof sm_scalars, "no floating point support",
                  "a float without CF_WITH_REAL is refused by name");
}
#endif

static void test_texts(void) {
    cf_config* c = jackson(sm_texts, sizeof sm_texts, "Jackson: texts, an end mark");
    if (c == NULL) {
        return;
    }
    check_text(cf_get_text(c, "a1", ""), "0", "one byte");
    check_text(cf_get_text(c, "a32", ""), X16 X16, "32");
    check_text(cf_get_text(c, "a33", ""), X16 X16 "0", "33");
    check_text(cf_get_text(c, "a64", ""), X64, "64");
    check_text(cf_get_text(c, "a65", ""), X64 "0", "65, long");
    check_text(cf_get_text(c, "a200", ""), X64 X64 X64 "01234567", "200");
    check_text(cf_get_text(c, "u2", ""), E1, "a letter of two bytes");
    check(strlen(cf_get_text(c, "u33", "")) == 33u, "33 bytes");
    check(strlen(cf_get_text(c, "u34", "")) == 34u, "3");
    check(strlen(cf_get_text(c, "u65", "")) == 65u, "65");
    check_text(cf_get_text(c, "u66", ""), E1 X64, "66, long");
    cf_config_free(c);
}

#if CF_KEY_MAX > 96 /* its longest name has 80 bytes, in a list */
static void test_keys(void) {
    cf_config* c = jackson(sm_keys, sizeof sm_keys, "Jackson: names");
    if (c == NULL) {
        return;
    }
    check(cf_get_int(c, "0", -1) == 0, "a name of 1 byte");
    check(cf_get_int(c, X64, -1) == 4, "64");
    check(cf_get_int(c, X64 "0", -1) == 5, "65, long");
    check(cf_get_int(c, "last", -1) == 6, "and the next");
    cf_config_free(c);
}
#endif

static void test_shared(void) {
    static char path[96];
    static char want[16];
    cf_config*  c = NULL;
    int         i;

#if CF_KEY_MAX > 96 /* its longest name has 80 bytes, in a list */
    c = jackson(sm_shared_names, sizeof sm_shared_names, "shared names");
#endif
    for (i = 0; c != NULL && i < 4; ++i) {
        (void)sprintf(path, "servers.%d.host", i);
        (void)sprintf(want, "h%d", i);
        check_text(cf_get_text(c, path, ""), want, path);
        (void)sprintf(path, "servers.%d.port", i);
        check(cf_get_int(c, path, 0) == 80 + i, path);
        (void)sprintf(path, "servers.%d." X64 X16, i);
        check(cf_get_int(c, path, -1) == i, "a long name is shared too");
        (void)sprintf(path, "servers.%d.after", i);
        check(cf_get_int(c, path, -1) == i, "the name after it");
    }
    cf_config_free(c);

    c = jackson(sm_shared_texts, sizeof sm_shared_texts, "shared texts");
    for (i = 0; c != NULL && i < 80; ++i) {
        (void)sprintf(path, "a.%d", i);
        (void)sprintf(want, "t%d", i % 40);
        check_text(cf_get_text(c, path, ""), want, path);
    }
    if (c != NULL) {
        check_text(cf_get_text(c, "a.81", ""), X64, "a text of 64 is shared");
        check_text(cf_get_text(c, "a.84", ""), "after", "one of 80 joins no table");
    }
    cf_config_free(c);

    c = jackson(sm_none_shared, sizeof sm_none_shared, "nothing shared");
    if (c != NULL) {
        check_text(cf_get_text(c, "t1.k", ""), "v", "a name again, in full");
    }
    cf_config_free(c);
}

/* 1030 names and texts, twice: each table fills and is emptied. */
static void test_many(void) {
    static char path[32];
    static char want[16];
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;
    int         r, i;

    cf_builder_file(b, "many", CF_RANK_USER_FILE, CF_TEST_SMILE_MANY, NULL, 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, err.message);
    for (r = 0; c != NULL && r < 2; ++r) {
        for (i = 0; i < 1030; ++i) {
            (void)sprintf(path, "r%d.k%d", r, i);
            (void)sprintf(want, "v%d", i);
            check_text(cf_get_text(c, path, ""), want, path);
        }
    }
    if (c != NULL) {
        check_text(cf_get_text(c, "again.k1029", ""), "v1029", "and a third time");
    }
    cf_config_free(c);
    cf_error_clear(&err);
}

/* ------------------------------------------------------------------ *
 * Every byte
 * ------------------------------------------------------------------ */

/* Whether the format says a value, or a name, begins with this byte. */
static cf_bool begins_value(unsigned b) {
    return ((b >= 0x01u && b <= 0x1Fu) || (b >= 0x20u && b <= 0x2Au && b != 0x27u) ||
            (b >= 0x40u && b <= 0xE0u) || b == 0xE4u || b == 0xE8u ||
            (b >= 0xECu && b <= 0xEFu) || b == 0xF8u || b == 0xFAu || b == 0xFDu)
               ? CF_TRUE
               : CF_FALSE;
}

static cf_bool begins_name(unsigned b) {
    return (b == 0x20u || (b >= 0x30u && b <= 0x34u) || (b >= 0x40u && b <= 0xF7u) ||
            b == 0xFBu)
               ? CF_TRUE
               : CF_FALSE;
}

static void one_byte(const char* head, size_t n, unsigned b, cf_bool begins) {
    static const char unused[] = "a byte that begins nothing here";
    static char       doc[32];
    static char       what[40];
    cf_error          err = CF_ERROR_INIT;
    cf_config*        c;

    memcpy(doc, head, n);
    doc[n] = (char)(unsigned char)b;
    c      = read_bytes(doc, n + 1u, &err);
    (void)sprintf(what, "byte %02x after %u", b, (unsigned)n);
    if (begins) {
        check(c == NULL || b == 0xFBu, what);
        lacks(err.message, unused, what);
    } else {
        check(c == NULL, what);
        has(err.message, unused, what);
    }
    cf_config_free(c);
    cf_error_clear(&err);
}

static void test_bytes(void) {
    unsigned b;

    for (b = 0; b <= 0xFFu; ++b) {
        one_byte(":)\n\0\xfa\x80k", 7u, b, begins_value(b));
        one_byte(":)\n\0\xfa", 5u, b, begins_name(b));
        /* In an array the end mark f9 is one more. */
        one_byte(":)\n\0\xfa\x80k\xf8", 8u, b,
                 (begins_value(b) || b == 0xF9u) ? CF_TRUE : CF_FALSE);
    }
}

/* ------------------------------------------------------------------ *
 * Refusals
 * ------------------------------------------------------------------ */

static void test_kinds(void) {
    refused_bytes(sm_big_integer, sizeof sm_big_integer, "byte 7: a big integer",
                  "Jackson's BigInteger");
    refused_bytes(sm_big_decimal, sizeof sm_big_decimal,
                  "a big decimal, which a configuration has no type for", "BigDecimal");
    refused_bytes(sm_bytes, sizeof sm_bytes,
                  "a byte string, which a configuration has no type for", "bytes");
    REFUSED(":)\n\4\xfa\x80k\xfd\x83"
            "abc\xfb",
            "a byte string", "and raw ones");
}

static void test_refusals(void) {
    REFUSED("", "the document is empty", "an empty document");
    REFUSED(":)\n", "begins with 3a 29 0a", "a header cut");
    REFUSED("{\"a\":1}", "byte 0: a Smile document begins with 3a 29 0a", "JSON");
    REFUSED(":)\n\x11\xfa\xfb", "a Smile version of 1", "a version to come");
    REFUSED(":)\n\x08\xfa\xfb", "a flag that has no meaning", "the reserved flag");
    REFUSED(":)\n\0", "byte 4: the document ends inside a value", "no value");
    REFUSED(":)\n\0\xf8\xf9", "at the top, and this is an array", "an array");
    REFUSED(":)\n\0\x21", "at the top, and this is another value", "null");
    REFUSED(":)\n\0\xfa\xfb\xfb", "byte 6: data after the document", "a byte after it");
    REFUSED(":)\n\0\xfa\xfb\xff\xff", "byte 7: data after the document",
            "a byte after the end mark");
    REFUSED(":)\n\0\xfa", "the document ends inside a value", "an object with no end");
    REFUSED(":)\n\0\xfa\x80k", "the document ends inside a value", "a name alone");
    REFUSED(":)\n\0\xfa\x80k\x44"
            "abc",
            "byte 7: a length of 5 bytes, 3 bytes are left", "a text cut");
    REFUSED(":)\n\0\xfa\x80k\xe0"
            "abc",
            "byte 7: the document ends inside a string", "a long text with no end");
    REFUSED(":)\n\0\xfa\x80k\x81\xff\xfe\xc3\xfb", "a string that is not UTF-8", "ff");
    REFUSED(":)\n\0\xfa\x80k\xe4\xff\xfc\xfb", "a string that is not UTF-8",
            "and in a long one");
    REFUSED(":)\n\0\xfa\x80k\x24\1", "the document ends inside a value",
            "an integer cut");
    REFUSED(":)\n\0\xfa\x80k\x24\1\0\0\0\0\x80\xfb", "an integer longer than its type",
            "32 bits in six bytes");
    REFUSED(":)\n\0\xfa\x80k\x24\x20\0\0\0\x80\xfb", "an integer longer than its type",
            "33 bits as 32");
    REFUSED(":)\n\0\xfa\x80k\x25\4\0\0\0\0\0\0\0\0\x80\xfb",
            "an integer longer than its type", "65 bits as 64");
}

static void test_references(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c;

    REFUSED(":)\n\1\xfa\x40\x21\xfb", "a name that has not been seen, number 0",
            "a name's number before any");
    REFUSED(":)\n\1\xfa\x80k\x21\x41\x21\xfb", "byte 8: a reference to a name",
            "and one past them");
    REFUSED(":)\n\0\xfa\x80k\x21\x40\x21\xfb", "a name that has not been seen",
            "names not said to be shared");
    REFUSED(":)\n\1\xfa\x80k\x40x\x80m\1\xfb",
            "a text that has not been seen, number 0", "texts not said to be");
    REFUSED(":)\n\3\xfa\x80k\xed\0\xfb", "a text that has not been seen, number 256",
            "a long reference");
    REFUSED(":)\n\3\xfa\x80k\xec\5\xfb", "that has a form in one, number 5",
            "a long one to a low number");
    REFUSED(":)\n\1\xfa\x30\x3f\x21\xfb", "that has a form in one, number 63",
            "and of a name");
    REFUSED(":)\n\1\xfa\x30", "the document ends inside a value", "a reference cut");
    c = read_bytes(":)\n\3\xfa\x80k\x40x\x80m\1\xfb", 13u, &err);
    check(c != NULL, err.message);
    if (c != NULL) {
        check_text(cf_get_text(c, "m", ""), "x", "the first text, by its number");
    }
    cf_config_free(c);
    cf_error_clear(&err);
}

/* A sink that lends no work storage: a document is read to its first reference. */
static cf_bool hear_open(void* ctx, const char* name, size_t n) {
    (void)name;
    (void)n;
    ++*(unsigned long*)ctx;
    return CF_TRUE;
}

static cf_bool hear_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                           cf_bool textual, const cf_loc* at) {
    (void)v;
    (void)textual;
    (void)at;
    return hear_open(ctx, name, n);
}

static cf_bool hear_end(void* ctx) {
    return hear_open(ctx, NULL, 0);
}

static void test_no_storage(void) {
    static const char plain[]  = ":)\n\1\xfa\x80k\x21\x80m\x21\xfb";
    static const char shared[] = ":)\n\1\xfa\x80k\xfa\x40\x21\xfb\xfb";
    unsigned long     heard    = 0;
    cf_error          err      = CF_ERROR_INIT;
    cf_doc_sink       sink;
    cf_blob           blob;

    memset(&sink, 0, sizeof sink);
    sink.size        = sizeof sink;
    sink.begin_table = hear_open;
    sink.begin_array = hear_open;
    sink.scalar      = hear_scalar;
    sink.end         = hear_end;
    sink.ctx         = &heard;
    cf_blob_mem(&blob, plain, sizeof plain - 1u, "doc");
    check(cf_codec_decode(cf_codec_by_name("smile"), &blob, &sink, &err) &&
              heard == 4ul,
          "a sink without work storage reads what refers to nothing");
    cf_blob_mem(&blob, shared, sizeof shared - 1u, "doc");
    check(!cf_codec_decode(cf_codec_by_name("smile"), &blob, &sink, &err),
          "and refuses a reference");
    has(err.message, "needs work storage of its sink", "saying why");
    cf_error_clear(&err);
}

/* Names past ASCII and the empty one, which no configuration has a key for: heard. */
static char   g_heard[512];
static size_t g_heard_n;

static cf_bool names_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                            cf_bool textual, const cf_loc* at) {
    (void)ctx;
    (void)textual;
    (void)at;
    if (g_heard_n + n + 2u < sizeof g_heard) {
        memcpy(g_heard + g_heard_n, name, n);
        g_heard_n += n;
        g_heard[g_heard_n++] = (char)('0' + (int)v->u.i);
        g_heard[g_heard_n]   = '\0';
    }
    return CF_TRUE;
}

/* Work storage out of a buffer. */
static cf_i64* g_next;
static size_t  g_left;

static void* lend(void* ctx, size_t n) {
    cf_i64*      p     = g_next;
    const size_t units = (n + sizeof *p - 1u) / sizeof *p;

    (void)ctx;
    if (units * sizeof *p > g_left) {
        return NULL;
    }
    g_next += units;
    g_left -= units * sizeof *p;
    return p;
}

static void test_unicode_names(void) {
    static cf_i64     room[1024];
    static const char want[] = "4" E1 "1" E1 X16 X16 X16 "0123456"
                               "2" E1 X16        X16 X16 "01234567"
                               "3";
    unsigned long heard      = 0;
    cf_error      err        = CF_ERROR_INIT;
    cf_doc_sink   sink;
    cf_blob       blob;

    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = hear_open;
    sink.begin_array  = hear_open;
    sink.scalar       = names_scalar;
    sink.end          = hear_end;
    sink.ctx          = &heard;
    sink.reserve_work = lend;
    g_next            = room;
    g_left            = sizeof room;
    cf_blob_mem(&blob, (const char*)sm_unicode_keys, sizeof sm_unicode_keys, "doc");
    check(cf_codec_decode(cf_codec_by_name("smile"), &blob, &sink, &err), err.message);
    check(g_heard_n == 2u * (sizeof want - 1u) &&
              memcmp(g_heard, want, sizeof want - 1u) == 0 &&
              memcmp(g_heard + sizeof want - 1u, want, sizeof want - 1u) == 0,
          "the names in full, and by their numbers");
    cf_error_clear(&err);
}

static void test_depth(void) {
    static char doc[4 + 4 * (CF_MAX_DEPTH + 2)];
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c;
    size_t      n;
    int         i, levels;

    for (levels = CF_MAX_DEPTH; levels <= CF_MAX_DEPTH + 1; ++levels) {
        memcpy(doc, ":)\n\0", 4u);
        n = 4u;
        for (i = 1; i < levels; ++i) {
            memcpy(doc + n, "\xfa\x80k", 3u);
            n += 3u;
        }
        doc[n++] = '\xfa';
        for (i = 0; i < levels; ++i) {
            doc[n++] = '\xfb';
        }
        if (levels > CF_MAX_DEPTH) {
            refused_bytes(doc, n, "nests deeper than", "one level more is refused");
        } else {
            c = read_bytes(doc, n, &err);
            check(c != NULL, "a document of CF_MAX_DEPTH levels reads");
            cf_config_free(c);
        }
    }
}

/* ------------------------------------------------------------------ *
 * Writing
 * ------------------------------------------------------------------ */

#if CF_WITH_EMIT

typedef union enc_state {
    cf_i64 align;
    char   b[CF_ENCODER_STATE_MAX];
} enc_state;

static void write_one(const cf_value* v, const char* want, size_t n, const char* what) {
    static enc_state state;
    static char      buf[256];
    cf_doc_sink      sink;
    cf_sink          out;

    cf_sink_init(&out, buf, sizeof buf);
    memset(&sink, 0, sizeof sink);
    check(cf_codec_by_name("smile")->encoder(&out, state.b, &sink) &&
              sink.begin_table(sink.ctx, NULL, 0) &&
              sink.scalar(sink.ctx, "x", 1, v, CF_FALSE, NULL) && sink.end(sink.ctx),
          what);
    check(out.len == n + 8u && memcmp(buf, ":)\n\0\xfa\x80x", 7u) == 0 &&
              memcmp(buf + 7, want, n) == 0 && buf[n + 7u] == '\xfb',
          what);
    check(!sink.end(sink.ctx), "one end too many");
}

#define WRITTEN(v, text, what) write_one(v, text, sizeof(text) - 1u, what)

static void test_write(void) {
    cf_value v;

    cf_value_null(&v);
    WRITTEN(&v, "\x21", "null");
    cf_value_bool(&v, CF_TRUE);
    WRITTEN(&v, "\x23", "true");
    cf_value_bool(&v, CF_FALSE);
    WRITTEN(&v, "\x22", "false");
    cf_value_int(&v, 15);
    WRITTEN(&v, "\xde", "15 in one byte");
    cf_value_int(&v, -16);
    WRITTEN(&v, "\xdf", "-16");
    cf_value_int(&v, 16);
    WRITTEN(&v, "\x24\xa0", "16");
    cf_value_int(&v, -17);
    WRITTEN(&v, "\x24\xa1", "-17");
    cf_value_int(&v, (cf_i64)-2147483647 - 1);
    WRITTEN(&v, "\x24\x1f\x7f\x7f\x7f\xbf", "the least of 32 bits");
    cf_value_int(&v, (cf_i64)2147483647 + 1);
    WRITTEN(&v, "\x25\x20\0\0\0\x80", "2^31 as 64");
    cf_value_int(&v, CF_I64_MAX);
    WRITTEN(&v, "\x25\3\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\xbe", "the most");
    cf_value_int(&v, CF_I64_MIN);
    WRITTEN(&v, "\x25\3\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\xbf", "the least");
    cf_value_text(&v, "", 0);
    WRITTEN(&v, "\x20", "the empty text");
    cf_value_text(&v, X16 X16, 32);
    WRITTEN(&v, "\x5f" X16 X16, "32 bytes");
    cf_value_text(&v, X16 X16 "0", 33);
    WRITTEN(&v, "\x60" X16 X16 "0", "33");
    cf_value_text(&v, X64, 64);
    WRITTEN(&v, "\x7f" X64, "64");
    cf_value_text(&v, X64 "0", 65);
    WRITTEN(&v, "\xe0" X64 "0\xfc", "65 with an end mark");
    cf_value_text(&v, E1, 2);
    WRITTEN(&v, "\x80" E1, "a letter of two bytes");
    cf_value_text(&v, E1 X64, 66);
    WRITTEN(&v, "\xe4" E1 X64 "\xfc", "66 with an end mark");
#if CF_WITH_REAL
    {
        const volatile double d = -29.9510;

        cf_value_real(&v, d);
        WRITTEN(&v, "\x29\1\x40\x1e\x7c\x6e\x4b\x63\x29\x7d\x7a",
                "the specification's own float 64");
    }
#endif
}

/* What Jackson wrote, written by this writer: the same values, whatever is shared. */
static void again(const unsigned char* bytes, size_t n, const char* what) {
    static char out[4096];
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c   = read_bytes(bytes, n, &err);
    cf_config*  d   = NULL;
    size_t      len;

    if (c == NULL) {
        check(0, what);
        return;
    }
    len = cf_emit(c, "smile", CF_EMIT_ALL, 0, out, sizeof out, &err);
    check(len > 0 && len < sizeof out, what);
    if (len > 0 && len < sizeof out) {
        d = read_bytes(out, len, &err);
    }
    check(d != NULL && cf_digest(c) == cf_digest(d), what);
    cf_config_free(d);
    cf_config_free(c);
    cf_error_clear(&err);
}

static void test_round(void) {
#if CF_WITH_REAL
    again(sm_scalars, sizeof sm_scalars, "scalars again");
#endif
    again(sm_texts, sizeof sm_texts, "texts again");
#if CF_KEY_MAX > 96
    again(sm_keys, sizeof sm_keys, "names again");
    again(sm_shared_names, sizeof sm_shared_names, "shared names again, in full");
#endif
    again(sm_shared_texts, sizeof sm_shared_texts, "shared texts again");
}

#endif /* CF_WITH_EMIT */

int main(void) {
    test_scalars();
    test_texts();
#if CF_KEY_MAX > 96
    test_keys();
#endif
    test_shared();
    test_many();
    test_bytes();
    test_kinds();
    test_refusals();
    test_references();
    test_no_storage();
    test_unicode_names();
    test_depth();
#if CF_WITH_EMIT
    test_write();
    test_round();
#endif
    return cf_test_done();
}

#else /* !CF_WITH_SMILE */

int main(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, ":)\n", 3, "smile", 0);
    c = cf_builder_create(b, &err);
    check(c == NULL, "a build without Smile refuses it");
    has(err.message, "CF_WITH_SMILE", "by the option's name");
    cf_config_free(c);
    cf_error_clear(&err);
    return cf_test_done();
}

#endif
