/*
 * test_bson.c - BSON (D-142), read: every kind the model takes, the places the values
 * are explained by, the refusals by name, the lengths that lie, and the build that
 * left it out; and written: the exact bytes, the lengths patched at each document's
 * end, a sink that only measures, and a literal ${.
 *
 * A document is written as hex, a `{` for four bytes of length and a `}` for the zero
 * byte that closes it, the length filled in there.
 */

#include <configforge/cf_numeric.h>
#include <configforge/cf_serialize.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_BSON

static int hexval(char c) {
    static const char digits[] = "0123456789abcdef";
    const char*       at       = (c != '\0') ? strchr(digits, c) : NULL;

    return (at != NULL) ? (int)(at - digits) : -1;
}

/* The bytes of `text`; how many. */
static size_t unhex(const char* text, unsigned char* out, size_t cap) {
    size_t open[CF_MAX_DEPTH + 4];
    size_t depth = 0, n = 0, i, k;

    for (i = 0; text[i] != '\0' && n + 5u < cap; ++i) {
        if (text[i] == '{' && depth < sizeof open / sizeof open[0]) {
            open[depth++] = n;
            memset(out + n, 0, 4);
            n += 4u;
        } else if (text[i] == '}' && depth != 0u) {
            const size_t from = open[--depth];

            out[n++] = 0;
            for (k = 0; k < 4u; ++k) {
                out[from + k] = (unsigned char)(((n - from) >> (8u * k)) & 0xFFu);
            }
        } else if (hexval(text[i]) >= 0) {
            out[n++] = (unsigned char)(hexval(text[i]) * 16 + hexval(text[i + 1]));
            ++i;
        }
    }
    return n;
}

static cf_config* read_bytes(const unsigned char* bytes, size_t n, cf_error* err) {
    cf_builder* b = cf_build(NULL);

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, (const char*)bytes, n, "bson", 0);
    return cf_builder_create(b, err);
}

static cf_config* read(const char* hex, cf_error* err) {
    static unsigned char bytes[4096];

    return read_bytes(bytes, unhex(hex, bytes, sizeof bytes), err);
}

/* One document that must be refused, and the words its message holds. */
static void refused(const char* hex, const char* words, const char* what) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = read(hex, &err);

    check(c == NULL, what);
    has(err.message, words, what);
    cf_config_free(c);
    cf_error_clear(&err);
}

/* ------------------------------------------------------------------ *
 * Reading
 * ------------------------------------------------------------------ */

static void test_values(void) {
    cf_error err = CF_ERROR_INIT;
    /* {a: null, b: true, c: false, d: 5, e: -3, f: "hi", g: "", h: int64s} */
    cf_config* c = read("{ 0a 61 00  08 62 00 01  08 63 00 00  10 64 00 05 00 00 00 "
                        "10 65 00 fd ff ff ff  02 66 00 03 00 00 00 68 69 00 "
                        "02 67 00 01 00 00 00 00 "
                        "12 68 00 ff ff ff ff ff ff ff 7f "
                        "12 69 00 00 00 00 00 00 00 00 80 "
                        "10 6a 00 00 00 00 80  10 6b 00 ff ff ff 7f }",
                        &err);

    check(c != NULL, err.message);
    if (c == NULL) {
        return;
    }
    check(cf_has(c, "a") && cf_type_of(c, "a") == CF_TYPE_NULL, "null");
    check(cf_get_bool(c, "b", CF_FALSE) && !cf_get_bool(c, "c", CF_TRUE), "booleans");
    check(cf_get_int(c, "d", 0) == 5 && cf_get_int(c, "e", 0) == -3, "int32");
    check_text(cf_get_text(c, "f", ""), "hi", "a string");
    check_text(cf_get_text(c, "g", "x"), "", "an empty one");
    check(cf_get_int(c, "h", 0) == CF_I64_MAX && cf_get_int(c, "i", 0) == CF_I64_MIN,
          "int64 at its ends");
    check(cf_get_int(c, "j", 0) == -2147483647 - 1 &&
              cf_get_int(c, "k", 0) == 2147483647,
          "int32 at its ends");
    cf_config_free(c);
}

static void test_containers(void) {
    cf_error    err = CF_ERROR_INIT;
    static char ex[512];
    /* {server: {port: 8080, hosts: ["a", "b"], none: {}, no: []}, server.port again} */
    cf_config* c = read("{ 03 73 00 { 10 70 00 90 1f 00 00 "
                        "04 68 00 { 02 30 00 02 00 00 00 61 00 "
                        "02 31 00 02 00 00 00 62 00 } "
                        "03 6e 00 { } 04 6f 00 { } } }",
                        &err);

    check(c != NULL, err.message);
    if (c != NULL) {
        check(cf_get_int(c, "s.p", 0) == 8080, "a document in a document");
        check(cf_array_count(c, "s.h") == 2, "an array");
        check_text(cf_get_text(c, "s.h.1", ""), "b", "its second element");
        check(cf_has(c, "s.o.count") && cf_array_count(c, "s.o") == 0, "an empty one");
        cf_explain(c, "s.p", ex, sizeof ex);
        has(ex, "doc, byte 11", "placed by its element's byte");
    }
    cf_config_free(c);

    c = read("{ 10 61 00 01 00 00 00  10 61 00 02 00 00 00 }", &err);
    check(c != NULL && cf_get_int(c, "a", 0) == 2, "of two of a name the later wins");
    if (c != NULL) {
        cf_explain(c, "a", ex, sizeof ex);
        has(ex, "doc, byte 4", "the earlier is shown");
        has(ex, "doc, byte 11", "and the later");
    }
    cf_config_free(c);
}

#if CF_WITH_REAL
static void test_reals(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = read("{ 01 61 00 00 00 00 00 00 00 f8 3f "
                          "01 62 00 00 00 00 00 00 00 f0 7f "
                          "01 63 00 00 00 00 00 00 00 f0 ff "
                          "01 64 00 00 00 00 00 00 00 f8 7f }",
                          &err);

    check(c != NULL, err.message);
    if (c != NULL) {
        check(cf_get_real(c, "a", 0.0) == 1.5, "a double");
        check_text(cf_get_text(c, "b", ""), "inf", "infinity is the text inf");
        check_text(cf_get_text(c, "c", ""), "-inf", "and -inf");
        check_text(cf_get_text(c, "d", ""), "nan", "NaN is the text nan");
    }
    cf_config_free(c);
}
#else
static void test_reals(void) {
    refused("{ 01 61 00 00 00 00 00 00 00 f8 3f }", "no floating point support",
            "a double without CF_WITH_REAL is refused by name");
}
#endif

static void test_kinds(void) {
    static const struct {
        const char* element;
        const char* says;
    } kinds[] = {{"05", "a byte string"},
                 {"06", "undefined"},
                 {"07", "an ObjectId"},
                 {"0b", "a regular expression"},
                 {"0c", "a DBPointer"},
                 {"0d", "JavaScript"},
                 {"0e", "a symbol"},
                 {"0f", "JavaScript with a scope"},
                 {"11", "a timestamp"},
                 {"13", "a Decimal128"},
                 {"ff", "a min key"},
                 {"7f", "a max key"},
                 {"14", "an unknown element type 20"}};
    char   hex[64];
    size_t i;

    for (i = 0; i < sizeof kinds / sizeof kinds[0]; ++i) {
        sprintf(hex, "{ %s 61 00 00 00 00 00 }", kinds[i].element);
        refused(hex, kinds[i].says, kinds[i].says);
    }
}

static void test_dates(void) {
    cf_error err = CF_ERROR_INIT;
    /* 2012-12-24T12:15:30.501Z, the epoch, a millisecond before it, and the last */
    cf_config* c =
        read("{ 09 61 00 c5 d8 d6 cc 3b 01 00 00  09 62 00 00 00 00 00 00 00 "
             "00 00  09 63 00 ff ff ff ff ff ff ff ff  "
             "09 64 00 ff db 1f d2 77 e6 00 00 }",
             &err);

    check(c != NULL, err.message);
    if (c != NULL) {
        check_text(cf_get_text(c, "a", ""), "2012-12-24T12:15:30.501Z", "a date");
        check_text(cf_get_text(c, "b", ""), "1970-01-01T00:00:00Z", "the epoch");
        check_text(cf_get_text(c, "c", ""), "1969-12-31T23:59:59.999Z", "before it");
        check_text(cf_get_text(c, "d", ""), "9999-12-31T23:59:59.999Z", "the last");
    }
    cf_config_free(c);
    refused("{ 09 61 00 00 dc 1f d2 77 e6 00 00 }",
            "a date outside the years 0 to 9999", "a millisecond later");
    refused("{ 09 61 00 00 00 }", "longer than its document", "a short one");
}

static void test_refusals(void) {
    refused("", "the document is empty", "an empty document");
    refused("05 00", "the document ends inside its length", "two bytes");
    refused("04 00 00 00 00", "a document of length 4", "too short to be one");
    refused("ff ff ff ff 00", "a document of length -1", "a length below zero");
    refused("06 00 00 00 00", "byte 4: a document that does not end where its length",
            "a length one too many");
    refused("0c 00 00 00 10 61 00 01 00 00 00",
            "byte 0: a length of 12 bytes, 11 bytes are left", "its last byte cut");
    refused("{ } 00", "byte 5: data after the document", "a byte after the document");
    refused("0d 00 00 00 10 61 00 01 00 00 00 00 00",
            "byte 11: a document that does not end where its length says",
            "a zero before the end");
    refused("0c 00 00 00 10 61 00 01 00 00 00 01",
            "byte 11: a document that does not end where its length says",
            "no zero at the end");
    refused("{ 08 61 00 02 }", "a boolean of 2", "a boolean that is neither");
    refused("{ 02 61 00 00 00 00 00 }", "a string of length 0", "with no zero byte");
    refused("{ 02 61 00 ff ff ff ff }", "a string of length -1", "below zero");
    refused("{ 02 61 00 03 00 00 00 68 00 }", "longer than its document",
            "a string past its document");
    refused("{ 02 61 00 02 00 00 00 68 69 00 }", "does not end where its length says",
            "a string whose length is short");
    refused("{ 02 61 00 03 00 00 00 ff fe 00 }", "a string that is not UTF-8", "ff fe");
    refused("{ 10 ff 00 01 00 00 00 }", "a name that is not UTF-8", "a name of ff");
    refused("{ 10 61 61 }", "the element's name has no end", "a name that runs on");
    refused("{ 10 61 00 01 }", "longer than its document", "an int32 cut short");
    refused("{ 12 61 00 01 00 00 00 }", "longer than its document", "an int64 of four");
    refused("{ 01 61 00 01 00 00 00 }", "longer than its document", "a double of four");
    refused("{ 03 61 00 ff 00 00 00 00 }", "longer than its document",
            "a document past the one around it");
    refused("{ 03 61 00 00 00 00 00 00 }", "a document of length 0", "of no length");
    refused("{ 04 61 00 { 0a 31 00 } }", "an array element named '1', expected 0",
            "an array that starts at one");
    refused("{ 04 61 00 { 0a 30 00 0a 32 00 } }",
            "an array element named '2', expected 1", "an array with a gap");
    refused("{ 04 61 00 { 0a 30 30 00 } }", "an array element named '00', expected 0",
            "a number with a zero before it");
}

/* A string holds a zero byte: its length says where it ends. */
static void test_nul(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c   = read("{ 02 61 00 04 00 00 00 78 00 79 00 }", &err);
    size_t      n   = 0;
    const char* p;

    check(c != NULL, err.message);
    if (c != NULL) {
        p = cf_get_text_n(c, "a", &n, "");
        check(n == 3 && memcmp(p, "x\0y", 3) == 0, "a zero byte inside a string");
    }
    cf_config_free(c);
}

/* An array of twelve: two digits in a name. */
static void test_long_array(void) {
    static char hex[512];
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c;
    size_t      n = (size_t)sprintf(hex, "{ 04 61 00 { ");
    int         i;

    for (i = 0; i < 12; ++i) {
        if (i >= 10) {
            n += (size_t)sprintf(hex + n, "10 31 3%d 00 0%x 00 00 00 ", i - 10, i);
        } else {
            n += (size_t)sprintf(hex + n, "10 3%d 00 0%x 00 00 00 ", i, i);
        }
    }
    sprintf(hex + n, "} }");
    c = read(hex, &err);
    check(c != NULL, err.message);
    check(c != NULL && cf_array_count(c, "a") == 12 && cf_get_int(c, "a.11", 0) == 11,
          "twelve elements");
    cf_config_free(c);
}

static void test_depth(void) {
    static char hex[16 * (CF_MAX_DEPTH + 2)];
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c;
    size_t      n;
    int         i, levels;

    for (levels = CF_MAX_DEPTH; levels <= CF_MAX_DEPTH + 1; ++levels) {
        n = (size_t)sprintf(hex, "{ ");
        for (i = 1; i < levels; ++i) {
            n += (size_t)sprintf(hex + n, "03 61 00 { ");
        }
        for (i = 0; i < levels; ++i) {
            n += (size_t)sprintf(hex + n, "}");
        }
        if (levels > CF_MAX_DEPTH) {
            refused(hex, "nests deeper than", "one level more is refused");
        } else {
            c = read(hex, &err);
            check(c != NULL, "a document of CF_MAX_DEPTH levels reads");
            cf_config_free(c);
        }
    }
}

/* ------------------------------------------------------------------ *
 * Writing
 * ------------------------------------------------------------------ */

#if CF_WITH_EMIT

static void same_bytes(const unsigned char* got, size_t n, const char* want,
                       const char* what) {
    static unsigned char expect[512];
    const size_t         m = unhex(want, expect, sizeof expect);

    check(n == m && memcmp(got, expect, m) == 0, what);
}

static cf_bool begin(cf_doc_sink* sink, cf_sink* out, void* state, char* buf,
                     size_t cap) {
    cf_sink_init(out, buf, cap);
    memset(sink, 0, sizeof *sink);
    return (cf_codec_by_name("bson")->encoder(out, state, sink) &&
            sink->begin_table(sink->ctx, NULL, 0))
               ? CF_TRUE
               : CF_FALSE;
}

typedef union enc_state {
    cf_i64 align;
    char   b[CF_ENCODER_STATE_MAX];
} enc_state;

/* {"a": 1, "b": [true, null]} into a sink of `cap` bytes; the length. */
static size_t write_ab(char* buf, size_t cap) {
    static enc_state state;
    cf_doc_sink      sink;
    cf_sink          out;
    cf_value         v;
    cf_bool          ok = begin(&sink, &out, state.b, buf, cap);

    cf_value_int(&v, 1);
    ok = ok && sink.scalar(sink.ctx, "a", 1, &v, CF_FALSE, NULL);
    ok = ok && sink.begin_array(sink.ctx, "b", 1);
    cf_value_bool(&v, CF_TRUE);
    ok = ok && sink.scalar(sink.ctx, NULL, 0, &v, CF_FALSE, NULL);
    cf_value_null(&v);
    ok = ok && sink.scalar(sink.ctx, NULL, 0, &v, CF_FALSE, NULL);
    ok = ok && sink.end(sink.ctx);
    ok = ok && sink.end(sink.ctx);
    check(ok, "the encoder takes every event");
    return out.len;
}

static void test_write(void) {
    static const char    want[] = "1b 00 00 00 10 61 00 01 00 00 00 04 62 00 "
                                  "0c 00 00 00 08 30 00 01 0a 31 00 00 00";
    static unsigned char buf[64];
    static enc_state     state;
    cf_doc_sink          sink;
    cf_sink              out;
    cf_value             v;
    size_t               n = write_ab((char*)buf, sizeof buf);

    same_bytes(buf, n, want, "{\"a\": 1, \"b\": [true, null]}, byte for byte");
    check(write_ab(NULL, 0) == n, "a sink that measures counts the same");
    memset(buf, 0x55, sizeof buf);
    check(write_ab((char*)buf, 8) == n && buf[8] == 0x55, "a short one is not overrun");

    check(begin(&sink, &out, state.b, (char*)buf, sizeof buf), "opens");
    cf_value_int(&v, 2147483647);
    check(sink.scalar(sink.ctx, "a", 1, &v, CF_FALSE, NULL), "the last int32");
    cf_value_int(&v, (cf_i64)2147483647 + 1);
    check(sink.scalar(sink.ctx, "b", 1, &v, CF_FALSE, NULL), "the first int64");
    cf_value_int(&v, -1);
    check(sink.scalar(sink.ctx, "c", 1, &v, CF_FALSE, NULL), "and -1");
    check(sink.end(sink.ctx), "closes");
    same_bytes(buf, out.len,
               "{ 10 61 00 ff ff ff 7f 12 62 00 00 00 00 80 00 00 00 00 "
               "10 63 00 ff ff ff ff }",
               "each integer in the narrower type that holds it");

    check(begin(&sink, &out, state.b, (char*)buf, sizeof buf), "opens");
    check(!sink.scalar(sink.ctx, "a\0b", 3, &v, CF_FALSE, NULL),
          "a name with a zero byte has no form");
    check(!sink.scalar(sink.ctx, "a", 1, &v, CFI_TEXTUAL_NUMBER, NULL),
          "nor has a number past 64 bits");
    check(sink.end(sink.ctx) && !sink.end(sink.ctx), "one end too many");
}

static void test_round(void) {
    static char          a[1024];
    static char          b[1024];
    cf_error             err     = CF_ERROR_INIT;
    cf_builder*          bl      = cf_build(NULL);
    static const cf_pair pairs[] = {
        {"a.b", "1"}, {"a.c.0", "x"}, {"a.c.count", "1"}, {"t", "$${x}"}};
    cf_config* c;
    cf_config* again;
    size_t     n;

    cf_builder_memory(bl, "m", CF_RANK_USER_FILE, pairs, 4);
    c = cf_builder_create(bl, &err);
    check(c != NULL, err.message);
    if (c == NULL) {
        return;
    }
    n = cf_emit(c, "bson", CF_EMIT_ALL, 0, a, sizeof a, &err);
    check(n > 0 && n < sizeof a, "written");
    again = read_bytes((const unsigned char*)a, n, &err);
    check(again != NULL, err.message);
    if (again != NULL) {
        check(cf_digest(c) == cf_digest(again), "read back the same");
        check_text(cf_get_text(again, "t", ""), "${x}", "a literal ${ kept");
        check(cf_emit(again, "bson", CF_EMIT_ALL, 0, b, sizeof b, &err) == n &&
                  memcmp(a, b, n) == 0,
              "and written the same");
    }
    cf_config_free(again);
    cf_config_free(c);
}

#endif /* CF_WITH_EMIT */

int main(void) {
    test_values();
    test_containers();
    test_reals();
    test_kinds();
    test_dates();
    test_refusals();
    test_nul();
    test_long_array();
    test_depth();
#if CF_WITH_EMIT
    test_write();
    test_round();
#endif
    return cf_test_done();
}

#else /* !CF_WITH_BSON */

int main(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, "\5\0\0\0", 5, "bson", 0);
    c = cf_builder_create(b, &err);
    check(c == NULL, "a build without BSON refuses it");
    has(err.message, "CF_WITH_BSON", "by the option's name");
    cf_config_free(c);
    cf_error_clear(&err);
    return cf_test_done();
}

#endif
