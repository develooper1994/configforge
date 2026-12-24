/*
 * test_ubjson.c - UBJSON (D-142), read: every marker, the optimized containers, the
 * no-op, the places, the refusals by name, the counts that lie; and written: the exact
 * bytes. The examples are those of draft 12 (ubjson.org), typed here as text: a marker
 * is its letter, `\n` in a count or a number is its byte.
 */

#include <configforge/cf_numeric.h>
#include <configforge/cf_serialize.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_UBJSON

static cf_config* read_bytes(const char* bytes, size_t n, cf_error* err) {
    cf_builder* b = cf_build(NULL);

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, bytes, n, "ubjson", 0);
    return cf_builder_create(b, err);
}

#define READ(text, err) read_bytes(text, sizeof(text) - 1u, err)

static void refused_bytes(const char* bytes, size_t n, const char* words,
                          const char* what) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = read_bytes(bytes, n, &err);

    check(c == NULL, what);
    has(err.message, words, what);
    cf_config_free(c);
    cf_error_clear(&err);
}

#define REFUSED(text, words, what) refused_bytes(text, sizeof(text) - 1u, words, what)

static void test_values(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = READ("{i\4nullZi\4trueTi\5falseF"
                          "i\1ii\x7fi\1ji\x80i\1kU\xffi\1lI\x80\0i\1ml\x7f\xff\xff\xff"
                          "i\1nL\x80\0\0\0\0\0\0\0i\1oL\x7f\xff\xff\xff\xff\xff\xff\xff"
                          "i\1cCai\1sSi\5helloi\1eSi\0i\1hSI\0\2hi}",
                          &err);

    check(c != NULL, err.message);
    if (c == NULL) {
        return;
    }
    check(cf_type_of(c, "null") == CF_TYPE_NULL, "Z");
    check(cf_get_bool(c, "true", CF_FALSE) && !cf_get_bool(c, "false", CF_TRUE),
          "T and F");
    check(cf_get_int(c, "i", 0) == 127 && cf_get_int(c, "j", 0) == -128, "int8");
    check(cf_get_int(c, "k", 0) == 255, "uint8");
    check(cf_get_int(c, "l", 0) == -32768, "int16");
    check(cf_get_int(c, "m", 0) == 2147483647, "int32");
    check(cf_get_int(c, "n", 0) == CF_I64_MIN && cf_get_int(c, "o", 0) == CF_I64_MAX,
          "int64 at its ends");
    check_text(cf_get_text(c, "c", ""), "a", "a char is a text of one");
    check_text(cf_get_text(c, "s", ""), "hello", "a string");
    check_text(cf_get_text(c, "e", "x"), "", "an empty one");
    check_text(cf_get_text(c, "h", ""), "hi", "its length in any integer");
    cf_config_free(c);
}

#if CF_WITH_REAL
static void test_reals(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c = READ("{i\1ad\x3f\xc0\0\0i\1bD\x3f\xf1\x99\x99\x99\x99\x99\x9a"
                        "i\1cd\x7f\x80\0\0i\1dD\xff\xf0\0\0\0\0\0\0i\1ed\x7f\xc0\0\0}",
                        &err);

    check(c != NULL, err.message);
    if (c != NULL) {
        const volatile double b = 1.1;

        check(cf_get_real(c, "a", 0.0) == 1.5, "float32");
        check(cf_get_real(c, "b", 0.0) == b, "float64");
        check_text(cf_get_text(c, "c", ""), "inf", "infinity is the text inf");
        check_text(cf_get_text(c, "d", ""), "-inf", "and -inf");
        check_text(cf_get_text(c, "e", ""), "nan", "NaN is the text nan");
    }
    cf_config_free(c);
}
#else
static void test_reals(void) {
    REFUSED("{i\1ad\x3f\xc0\0\0}", "no floating point support",
            "a float without CF_WITH_REAL is refused by name");
}
#endif

static void test_containers(void) {
    cf_error    err = CF_ERROR_INIT;
    static char ex[512];
    cf_config*  c = READ("{i\1s{i\1pI\x1f\x90}"
                         "i\1a[i\1i\2i\3]"         /* a plain array */
                         "i\1b[#i\3i\4i\5i\6"      /* with a count */
                         "i\1c[$i#i\3\7\x08\x09"   /* with a type and a count */
                         "i\1d{$i#i\2i\1x\1i\1y\2" /* an object so */
                         "i\1e[$[#i\2$U#i\1\xff]"  /* arrays in one */
                         "i\1f[]i\1g{}i\1h[$S#i\0"
                         "i\1t[$T#i\2i\1z{$Z#i\1i\1w}",
                         &err);

    check(c != NULL, err.message);
    if (c != NULL) {
        check(cf_get_int(c, "s.p", 0) == 8080, "an object in an object");
        cf_explain(c, "s.p", ex, sizeof ex);
        has(ex, "doc, byte 8", "a value is placed by its marker");
        check(cf_array_count(c, "a") == 3 && cf_get_int(c, "a.2", 0) == 3, "an array");
        check(cf_array_count(c, "b") == 3 && cf_get_int(c, "b.2", 0) == 6,
              "one that says its count");
        check(cf_array_count(c, "c") == 3 && cf_get_int(c, "c.2", 0) == 9,
              "and its type");
        check(cf_get_int(c, "d.x", 0) == 1 && cf_get_int(c, "d.y", 0) == 2,
              "an object that does");
        check(cf_get_int(c, "e.0.0", 0) == 255 && cf_array_count(c, "e") == 2 &&
                  cf_array_count(c, "e.1") == 0,
              "arrays, each saying its own type or none");
        check(cf_array_count(c, "f") == 0 && cf_array_count(c, "h") == 0, "empty ones");
        check(cf_get_bool(c, "t.1", CF_FALSE) && cf_type_of(c, "z.w") == CF_TYPE_NULL,
              "items that take no byte");
    }
    cf_config_free(c);

    c = READ("NN{Ni\1aNi\1Ni\1b[Ni\1NNi\2N]i\1c[#i\2Ni\1NZN}", &err);
    check(c != NULL, err.message);
    check(c != NULL && cf_get_int(c, "a", 0) == 1 && cf_array_count(c, "b") == 2 &&
              cf_array_count(c, "c") == 2,
          "a no-op is read past, and no item of a count");
    cf_config_free(c);

    c = READ("{i\1ai\1i\1ai\2}", &err);
    check(c != NULL && cf_get_int(c, "a", 0) == 2, "of two of a key the later wins");
    cf_config_free(c);
}

static void test_refusals(void) {
    REFUSED("", "the document is empty", "an empty document");
    REFUSED("NNN", "the document is empty", "one of no-ops");
    REFUSED("[i\1]", "an object at the top, and this begins with '['", "an array");
    REFUSED("{}}", "byte 2: data after the document", "a byte after it");
    REFUSED("{i\1aH", "a high-precision number, which a configuration has no type for",
            "H");
    REFUSED("{i\1a[$H#i\1", "high-precision numbers", "an array of them");
    REFUSED("{i\1a?}", "byte 4: an unknown marker '?'", "a marker of none");
    REFUSED("{i\1a\1}", "an unknown marker of byte 1", "nor a letter");
    REFUSED("{i\xff", "byte 1: a negative length", "a key's length below zero");
    REFUSED("{i\1aSi\xff", "byte 5: a negative length", "a string's");
    REFUSED("{i\1a[#i\xff", "a negative length", "a count's");
    REFUSED("{Si\1ai\1}", "a length that is no integer, but 'S'", "a key as a string");
    REFUSED("{i\1a[#d\0\0\0\0]", "a length that is no integer, but 'd'",
            "a count as a float");
    REFUSED("{i\1a[$ii\1\1", "a container type without a count", "$ without #");
    REFUSED("{i\1a[$N#i\1", "a container of an unknown type 'N'", "$ of the no-op");
    REFUSED("{i\1a[$]#i\1", "a container of an unknown type ']'", "$ of an end");
    REFUSED("{i\1aSi\5abc", "byte 4: a length of 5 bytes, 3 bytes are left",
            "a string cut");
    REFUSED("{i\1aSi\2\xff\xfe}", "a string that is not UTF-8", "ff fe");
    REFUSED("{i\1\xffi\1}", "a string that is not UTF-8", "a key of ff");
    REFUSED("{i\1aC\xff}", "a string that is not UTF-8", "a char of ff");
    REFUSED("{i\1a", "the document ends inside a value", "cut after a key");
    REFUSED("{i\1al\0\0", "the document ends inside a value", "a number cut");
    REFUSED("{i\1a[i\1", "byte 4: the document ends inside a container",
            "an array with no end");
    REFUSED("{", "byte 0: the document ends inside a container", "an object with none");
    REFUSED("{i\1a[#l\x7f\xff\xff\xff", "a length of 2147483647 items, 0 bytes",
            "a count of two billion");
    REFUSED("{i\1a[$D#i\2\0\0\0\0\0\0\0\0", "a length of 2 items, 8 bytes",
            "two doubles in eight bytes");
    REFUSED("{i\1a[$Z#l\0\1\0\1}", "a count of 65537 items that take no byte",
            "nulls out of nothing");
}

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

/* The work storage that a reader asks of its sink. */
static void* lend_work(void* ctx, size_t n) {
    static union {
        cf_i64 align;
        char   b[64 * CF_MAX_DEPTH];
    } room;

    (void)ctx;
    return (n <= sizeof room) ? room.b : NULL;
}

/* Items that take no byte: as many as said, to the bound that a whole document has. */
static void test_bare(void) {
    static const char full[] = "{i\1a[$Z#l\0\1\0\0}";
    static const char more[] = "{i\1a[$Z#l\0\1\0\0i\1b[$T#i\1}";
    unsigned long     heard  = 0;
    cf_error          err    = CF_ERROR_INIT;
    cf_config*        c      = READ("{i\1a[$T#l\0\0\1\0}", &err);
    cf_doc_sink       sink;
    cf_blob           blob;

    check(c != NULL && cf_array_count(c, "a") == 256, "256 booleans in no byte");
    cf_config_free(c);

    memset(&sink, 0, sizeof sink);
    sink.size        = sizeof sink;
    sink.begin_table = hear_open;
    sink.begin_array = hear_open;
    sink.scalar      = hear_scalar;
    sink.end         = hear_end;
    sink.ctx         = &heard;
    cf_blob_mem(&blob, full, sizeof full - 1u, "doc");
    check(!cf_codec_decode(cf_codec_by_name("ubjson"), &blob, &sink, &err),
          "a sink that lends no work storage");
    has(err.message, "needs work storage of its sink", "is told so");
    cf_error_clear(&err);
    sink.reserve_work = lend_work;
    check(cf_codec_decode(cf_codec_by_name("ubjson"), &blob, &sink, &err) &&
              heard == 65536ul + 4ul,
          "65536 nulls in a document");
    cf_blob_mem(&blob, more, sizeof more - 1u, "doc");
    check(!cf_codec_decode(cf_codec_by_name("ubjson"), &blob, &sink, &err),
          "and not one more, in another array");
    has(err.message, "a count of 1 items that take no byte", "by its count");
    cf_error_clear(&err);
}

static void test_depth(void) {
    static char doc[5 * (CF_MAX_DEPTH + 2)];
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c;
    size_t      n;
    int         i, levels;

    for (levels = CF_MAX_DEPTH; levels <= CF_MAX_DEPTH + 1; ++levels) {
        n = 0;
        for (i = 1; i < levels; ++i) {
            memcpy(doc + n, "{i\1a", 4u);
            n += 4u;
        }
        doc[n++] = '{';
        for (i = 0; i < levels; ++i) {
            doc[n++] = '}';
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
    static char      buf[64];
    cf_doc_sink      sink;
    cf_sink          out;

    cf_sink_init(&out, buf, sizeof buf);
    memset(&sink, 0, sizeof sink);
    check(cf_codec_by_name("ubjson")->encoder(&out, state.b, &sink) &&
              sink.begin_table(sink.ctx, NULL, 0) &&
              sink.scalar(sink.ctx, "x", 1, v, CF_FALSE, NULL) && sink.end(sink.ctx),
          what);
    check(out.len == n + 5u && memcmp(buf, "{i\1x", 4u) == 0 &&
              memcmp(buf + 4, want, n) == 0 && buf[n + 4u] == '}',
          what);
    check(!sink.end(sink.ctx), "one end too many");
}

#define WRITTEN(v, text, what) write_one(v, text, sizeof(text) - 1u, what)

static void test_write(void) {
    cf_value v;

    cf_value_null(&v);
    WRITTEN(&v, "Z", "null");
    cf_value_bool(&v, CF_TRUE);
    WRITTEN(&v, "T", "true");
    cf_value_bool(&v, CF_FALSE);
    WRITTEN(&v, "F", "false");
    cf_value_int(&v, 127);
    WRITTEN(&v, "i\x7f", "127 as int8");
    cf_value_int(&v, -128);
    WRITTEN(&v, "i\x80", "-128");
    cf_value_int(&v, 128);
    WRITTEN(&v, "U\x80", "128 as uint8");
    cf_value_int(&v, 255);
    WRITTEN(&v, "U\xff", "255");
    cf_value_int(&v, 256);
    WRITTEN(&v, "I\1\0", "256 as int16");
    cf_value_int(&v, -129);
    WRITTEN(&v, "I\xff\x7f", "-129");
    cf_value_int(&v, 32768);
    WRITTEN(&v, "l\0\0\x80\0", "32768 as int32");
    cf_value_int(&v, -32769);
    WRITTEN(&v, "l\xff\xff\x7f\xff", "-32769");
    cf_value_int(&v, (cf_i64)2147483647 + 1);
    WRITTEN(&v, "L\0\0\0\0\x80\0\0\0", "2^31 as int64");
    cf_value_int(&v, CF_I64_MIN);
    WRITTEN(&v, "L\x80\0\0\0\0\0\0\0", "the least");
    cf_value_text(&v, "hello", 5);
    WRITTEN(&v, "Si\5hello", "a string");
    cf_value_text(&v, "", 0);
    WRITTEN(&v, "Si\0", "an empty one");
#if CF_WITH_REAL
    cf_value_real(&v, 1.5);
    WRITTEN(&v, "d\x3f\xc0\0\0", "1.5 as float32");
    cf_value_real(&v, 0.1);
    WRITTEN(&v, "D\x3f\xb9\x99\x99\x99\x99\x99\x9a", "0.1 as float64");
    {
        static enc_state state;
        cf_doc_sink      sink;
        cf_sink          out;

        cf_sink_init(&out, NULL, 0);
        memset(&sink, 0, sizeof sink);
        cf_value_real(&v, cf_f64_from_bits((cf_u64)0x7FF << 52));
        check(cf_codec_by_name("ubjson")->encoder(&out, state.b, &sink) &&
                  sink.begin_table(sink.ctx, NULL, 0) &&
                  !sink.scalar(sink.ctx, "x", 1, &v, CF_FALSE, NULL) && out.len == 1,
              "infinity has no form, and is not written as null");
    }
#endif
}

static void test_round(void) {
    static char          a[512];
    static char          b[512];
    static const cf_pair pairs[] = {
        {"a.b", "1"}, {"a.c.0", "x"}, {"a.c.count", "1"}, {"t", "$${x}"}};
    cf_error    err = CF_ERROR_INIT;
    cf_builder* bl  = cf_build(NULL);
    cf_config*  c;
    cf_config*  again;
    size_t      n;

    cf_builder_memory(bl, "m", CF_RANK_USER_FILE, pairs, 4);
    c = cf_builder_create(bl, &err);
    check(c != NULL, err.message);
    if (c == NULL) {
        return;
    }
    n = cf_emit(c, "ubjson", CF_EMIT_ALL, 0, a, sizeof a, &err);
    check(n > 0 && n < sizeof a, "written");
    again = read_bytes(a, n, &err);
    check(again != NULL, err.message);
    if (again != NULL) {
        check(cf_digest(c) == cf_digest(again), "read back the same");
        check_text(cf_get_text(again, "t", ""), "${x}", "a literal ${ kept");
        check(cf_emit(again, "ubjson", CF_EMIT_ALL, 0, b, sizeof b, &err) == n &&
                  memcmp(a, b, n) == 0,
              "and written the same");
    }
    cf_config_free(again);
    cf_config_free(c);
}

#endif /* CF_WITH_EMIT */

int main(void) {
    test_values();
    test_reals();
    test_containers();
    test_refusals();
    test_bare();
    test_depth();
#if CF_WITH_EMIT
    test_write();
    test_round();
#endif
    return cf_test_done();
}

#else /* !CF_WITH_UBJSON */

int main(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, "{}", 2, "ubjson", 0);
    c = cf_builder_create(b, &err);
    check(c == NULL, "a build without UBJSON refuses it");
    has(err.message, "CF_WITH_UBJSON", "by the option's name");
    cf_config_free(c);
    cf_error_clear(&err);
    return cf_test_done();
}

#endif
