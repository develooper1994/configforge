/*
 * test_msgpack.c - MessagePack, read: every kind the model takes, the
 * places the values are explained by, the refusals by name, and the
 * build that left it out; and written: the exact bytes, the counts patched
 * at each container's end, a sink that only measures, and a literal ${.
 * Documents are written as hex, the way the specification shows them.
 */

#include <configforge/cf_numeric.h>
#include <configforge/cf_serialize.h>
#include <configforge/configforge.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#define FILE_NAME "cf_msgpack_test.msgpack"

#if CF_WITH_MSGPACK

static int hexval(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

/* "81 a1 61 01" as bytes; the count. */
static size_t unhex(const char* hex, unsigned char* out, size_t cap) {
    size_t n  = 0;
    int    hi = -1, v;

    for (; *hex != '\0'; ++hex) {
        v = hexval(*hex);
        if (v < 0) {
            continue;
        }
        if (hi < 0) {
            hi = v;
        } else if (n < cap) {
            out[n++] = (unsigned char)(hi * 16 + v);
            hi       = -1;
        }
    }
    return n;
}

static cf_config* read_bytes(const unsigned char* bytes, size_t n, cf_error* err) {
    cf_builder* b = cf_build(NULL);

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, (const char*)bytes, n, "msgpack",
                        0);
    return cf_builder_create(b, err);
}

static cf_config* read(const char* hex, cf_error* err) {
    static unsigned char bytes[4096];
    size_t               n = unhex(hex, bytes, sizeof bytes);

    return read_bytes(bytes, n, err);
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

static void test_scalars(void) {
    cf_error err = CF_ERROR_INIT;
    /* {a: nil, b: true, c: false, d: 5, e: -3, f: "hi"} */
    cf_config* c =
        read("86 a1 61 c0 a1 62 c3 a1 63 c2 a1 64 05 a1 65 fd a1 66 a2 68 69", &err);

    check(c != NULL, "nil, the booleans, fixints of both signs and a fixstr read");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(cf_has(c, "a") && cf_type_of(c, "a") == CF_TYPE_NULL, "nil is null");
    check(cf_get_bool(c, "b", CF_FALSE) == CF_TRUE, "true");
    check(cf_get_bool(c, "c", CF_TRUE) == CF_FALSE, "false");
    check(cf_get_int(c, "d", 0) == 5, "a positive fixint");
    check(cf_get_int(c, "e", 0) == -3, "a negative fixint");
    check_text(cf_get_text(c, "f", ""), "hi", "a fixstr");
    cf_config_free(c);
}

static void test_integers(void) {
    cf_error err = CF_ERROR_INIT;
    /* uint 8/16/32/64, int 8/16/32/64 at their extremes */
    cf_config* c = read("88 a1 61 cc ff a1 62 cd ff ff a1 63 ce ff ff ff ff "
                        "a1 64 cf 7f ff ff ff ff ff ff ff "
                        "a1 65 d0 80 a1 66 d1 80 00 a1 67 d2 80 00 00 00 "
                        "a1 68 d3 80 00 00 00 00 00 00 00",
                        &err);

    check(c != NULL, "every integer width reads");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(cf_get_int(c, "a", 0) == 255, "uint 8");
    check(cf_get_int(c, "b", 0) == 65535, "uint 16");
    check(cf_get_int(c, "c", 0) == (cf_i64)4294967295u, "uint 32");
    check(cf_get_int(c, "d", 0) == CF_I64_MAX, "uint 64 at the signed maximum");
    check(cf_get_int(c, "e", 0) == -128, "int 8");
    check(cf_get_int(c, "f", 0) == -32768, "int 16");
    check(cf_get_int(c, "g", 0) == -2147483647 - 1, "int 32");
    check(cf_get_int(c, "h", 0) == CF_I64_MIN, "int 64 at its minimum");
    cf_config_free(c);

    /* a value in a longer form than it needs is well-formed */
    c = read("82 a1 61 cf 00 00 00 00 00 00 00 01 a1 62 d3 ff ff ff ff ff ff ff ff",
             &err);
    check(c != NULL, "a non-minimal integer reads");
    if (c != NULL) {
        check(cf_get_int(c, "a", 0) == 1, "1 in eight bytes");
        check(cf_get_int(c, "b", 0) == -1, "-1 in eight bytes");
    }
    cf_config_free(c);
}

static void test_strings(void) {
    static char hex[3 * 70000];
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c;
    size_t      n = 0, i;

    /* str 8 ("abc"), str 16 (300 x), str 32 ("z") */
    n += (size_t)sprintf(hex + n, "83 a1 61 d9 03 61 62 63 a1 62 da 01 2c ");
    for (i = 0; i < 300; ++i) {
        n += (size_t)sprintf(hex + n, "78 ");
    }
    sprintf(hex + n, "a1 63 db 00 00 00 01 7a");
    c = read(hex, &err);
    check(c != NULL, "str 8, 16 and 32 read");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check_text(cf_get_text(c, "a", ""), "abc", "str 8");
    check(strlen(cf_get_text(c, "b", "")) == 300, "str 16, 300 bytes");
    check_text(cf_get_text(c, "c", ""), "z", "str 32");
    cf_config_free(c);
}

static void test_containers(void) {
    cf_error    err = CF_ERROR_INIT;
    static char ex[512];
    /* {server: {port: 8080, hosts: ["a", "b"]}, l16: [1], m32: {k: 2}} */
    cf_config* c = read("83 a6 73 65 72 76 65 72 82 a4 70 6f 72 74 cd 1f 90 "
                        "a5 68 6f 73 74 73 92 a1 61 a1 62 "
                        "a3 6c 31 36 dc 00 01 01 "
                        "a3 6d 33 32 df 00 00 00 01 a1 6b 02",
                        &err);

    check(c != NULL, "fixmap, fixarray, array 16 and map 32 read");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(cf_get_int(c, "server.port", 0) == 8080, "a nested map");
    cf_explain(c, "server.port", ex, sizeof ex);
    has(ex, "doc, byte 14", "explain names the byte the value starts at");
    check(cf_get_int(c, "server.hosts.count", 0) == 2, "an array has its count");
    check_text(cf_get_text(c, "server.hosts.1", ""), "b", "an element");
    cf_explain(c, "server.hosts.1", ex, sizeof ex);
    has(ex, "doc, byte 26", "an element's byte");
    check(cf_get_int(c, "l16.0", 0) == 1, "array 16");
    check(cf_get_int(c, "m32.k", 0) == 2, "map 32");
    cf_config_free(c);

    c = read("81 a1 61 de 00 01 a1 62 dd 00 00 00 01 03", &err);
    check(c != NULL && cf_get_int(c, "a.b.0", 0) == 3, "map 16 and array 32");
    cf_config_free(c);
}

#if CF_WITH_REAL

static void test_floats(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = read("85 a1 61 ca 47 c3 50 00 a1 62 cb 3f f1 99 99 99 99 99 9a "
                          "a1 63 ca 7f 80 00 00 a1 64 cb ff f0 00 00 00 00 00 00 "
                          "a1 65 ca 7f c0 00 00",
                          &err);
    const volatile double binary64 = 1.1;

    check(c != NULL, "float 32 and float 64 read");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(cf_get_real(c, "a", 0.0) == 100000.0, "float 32");
    check(cf_get_real(c, "b", 0.0) == binary64, "float 64");
    check_text(cf_get_text(c, "c", ""), "inf", "infinity is the text inf");
    check_text(cf_get_text(c, "d", ""), "-inf", "and -inf");
    check_text(cf_get_text(c, "e", ""), "nan", "NaN is the text nan");
    cf_config_free(c);
}

#else

static void test_no_real(void) {
    refused("81 a1 61 ca 3f 80 00 00", "no floating point support",
            "a float without CF_WITH_REAL is refused by name");
}

#endif

static void test_duplicates(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c   = read("82 a1 61 01 a1 61 02", &err);
    static char ex[512];

    check(c != NULL, "duplicate keys read");
    if (c != NULL) {
        check(cf_get_int(c, "a", 0) == 2, "the later wins");
        cf_explain(c, "a", ex, sizeof ex);
        has(ex, "doc, byte 3", "the earlier is shown");
        has(ex, "doc, byte 6", "and the later");
    }
    cf_config_free(c);
}

/* The timestamp's three lengths (D-326). */
static void test_dates(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = read("84 a1 61 d6 ff 6b 30 bc 3e "
                          "a1 62 d7 ff 77 35 94 00 6b 30 bc 3e "
                          "a1 63 c7 0c ff 3b 9a c9 ff ff ff ff ff ff ff ff ff "
                          "a1 64 d6 ff 00 00 00 00",
                          &err);

    check(c != NULL, err.message);
    if (c != NULL) {
        check_text(cf_get_text(c, "a", ""), "2026-12-27T07:20:30Z", "of 4 bytes");
        check_text(cf_get_text(c, "b", ""), "2026-12-27T07:20:30.5Z", "of 8");
        check_text(cf_get_text(c, "c", ""), "1969-12-31T23:59:59.999999999Z", "of 12");
        check_text(cf_get_text(c, "d", ""), "1970-01-01T00:00:00Z", "the epoch");
    }
    cf_config_free(c);
}

static void test_refusals(void) {
    refused("", "the document is empty", "an empty document");
    refused("92 01 02", "a map at the top, and this is an array",
            "an array at the top");
    refused("a1 61", "a map at the top, and this is a string", "a string at the top");
    refused("81 a1 61 c4 01 00", "a byte string, which a configuration has no type for",
            "bin 8");
    refused("81 a1 61 c5 00 01 00", "a byte string", "bin 16");
    refused("81 a1 61 c6 00 00 00 01 00", "a byte string", "bin 32");
    refused("81 a1 61 d5 ff 00 00", "an extension type -1", "a timestamp of two bytes");
    refused("81 a1 61 d7 ff ff ff ff ff 00 00 00 00", "nanoseconds and more",
            "a timestamp of too many");
    refused("81 a1 61 d6 ff 00 00", "ends inside", "one cut short");
    refused("81 a1 61 c7 0c ff 00 00 00 00 7f ff ff ff ff ff ff ff",
            "a date outside the years 0 to 9999", "one far away");
    refused("81 a1 61 d4 05 00", "an extension type 5", "fixext 1");
    refused("81 a1 61 c7 01 07 00", "an extension type 7", "ext 8");
    refused("81 a1 61 c8 00 01 07 00", "an extension type 7", "ext 16");
    refused("81 a1 61 c9 00 00 00 01 07 00", "an extension type 7", "ext 32");
    refused("81 a1 61 d8 7f 00", "an extension type 127",
            "fixext 16, its type read first");
    refused("81 a1 61 c1", "byte 3: a byte MessagePack never uses", "the byte c1");
    refused("81 01 02", "byte 1: a key that is an integer",
            "a key that is not a string");
    refused("81 c0 02", "a key that is nil", "a nil key");
    refused("81 a1 61 cf 80 00 00 00 00 00 00 00", "an integer past 64 bits signed",
            "uint 64 past the signed range");
    refused("81 a1 61 01 00", "byte 4: data after the document",
            "a byte after the map");
    refused("81 a1 61 d9 05 61", "byte 3: a length of 5 bytes, 1 bytes are left",
            "a str 8 cut short");
    refused("81 a1 61 dd ff ff ff ff", "a length of 4294967295 items",
            "an array 32 of four billion items and no bytes");
    refused("81 a1 61 de ff ff", "a length of 65535 pairs", "a map 16 past the bytes");
    refused("82 a1 61 01 a1 62", "the document ends after a key, before its value",
            "a map cut after a key");
    refused("81 a1 61 cd 01", "the document ends inside an item",
            "a uint 16 cut short");
    refused("81 a1 61 a2 ff fe", "a string that is not UTF-8", "a str of ff fe");
    refused("81 a2 ff fe 01", "a string that is not UTF-8", "a key that is not UTF-8");
}

/* Nesting: CF_MAX_DEPTH levels with the document's own read, one past it
   refused. */
static void test_depth(void) {
    /* "81 a1 61 " is 9 characters a level, CF_MAX_DEPTH + 1 levels at
       most, then "01" and the terminator. */
    static char hex[9 * (CF_MAX_DEPTH + 1) + 3];
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c;
    size_t      n = 0;
    int         i;

    for (i = 0; i < CF_MAX_DEPTH - 1; ++i) {
        n += (size_t)sprintf(hex + n, "81 a1 61 ");
    }
    n += (size_t)sprintf(hex + n, "81 a1 61 01");
    c = read(hex, &err);
    check(c != NULL, "a document of CF_MAX_DEPTH levels reads");
    if (c == NULL) {
        printf("  %s\n", err.message);
    }
    cf_config_free(c);

    n = 0;
    for (i = 0; i < CF_MAX_DEPTH; ++i) {
        n += (size_t)sprintf(hex + n, "81 a1 61 ");
    }
    sprintf(hex + n, "81 a1 61 01");
    refused(hex, "nests deeper than", "one level more is refused");
}

/* ------------------------------------------------------------------ *
 * Writing
 * ------------------------------------------------------------------ */

#if CF_WITH_EMIT

static void tohex(char* out, size_t cap, const unsigned char* p, size_t n) {
    static const char digits[] = "0123456789abcdef";
    size_t            i, o = 0;

    for (i = 0; i < n && o + 4 < cap; ++i) {
        out[o++] = digits[p[i] >> 4];
        out[o++] = digits[p[i] & 15u];
        out[o++] = ' ';
    }
    out[o] = '\0';
}

static void same_bytes(const unsigned char* got, size_t n, const char* want,
                       const char* what) {
    static unsigned char expect[512];
    static char          shown[1600];
    size_t               m = unhex(want, expect, sizeof expect);

    check(n == m && memcmp(got, expect, m) == 0, what);
    if (n != m || memcmp(got, expect, m) != 0) {
        tohex(shown, sizeof shown, got, n);
        printf("  got  %s\n  want %s\n", shown, want);
    }
}

/* {"a": 1, "b": [true, null]} through the encoder's events, into a sink
   of `cap` bytes (NULL: a sink that only measures); the length. */
static size_t write_ab(char* buf, size_t cap) {
    static union {
        cf_i64 align;
        char   b[CF_ENCODER_STATE_MAX];
    } state;
    const cf_codec* mp = cf_codec_by_name("msgpack");
    cf_doc_sink     sink;
    cf_sink         out;
    cf_value        v;
    cf_bool         ok;

    cf_sink_init(&out, buf, cap);
    memset(&sink, 0, sizeof sink);
    ok = mp->encoder(&out, state.b, &sink);
    ok = ok && sink.begin_table(sink.ctx, NULL, 0);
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

/* {"x": v} through the encoder: the bytes, compared with `want`. */
static void write_one(const cf_value* v, const char* want, const char* what) {
    static union {
        cf_i64 align;
        char   b[CF_ENCODER_STATE_MAX];
    } state;
    static unsigned char buf[64];
    const cf_codec*      mp = cf_codec_by_name("msgpack");
    cf_doc_sink          sink;
    cf_sink              out;
    cf_bool              ok;

    cf_sink_init(&out, (char*)buf, sizeof buf);
    memset(&sink, 0, sizeof sink);
    ok = mp->encoder(&out, state.b, &sink) && sink.begin_table(sink.ctx, NULL, 0) &&
         sink.scalar(sink.ctx, "x", 1, v, CF_FALSE, NULL) && sink.end(sink.ctx);
    check(ok, what);
    same_bytes(buf, out.len, want, what);
}

static void test_write_shortest(void) {
    static const struct {
        cf_i64      i;
        const char* bytes;
    } ints[] = {{0, "00"},
                {127, "7f"},
                {128, "cc 80"},
                {255, "cc ff"},
                {256, "cd 01 00"},
                {65536, "ce 00 01 00 00"},
                {(cf_i64)65536 * 65536, "cf 00 00 00 01 00 00 00 00"},
                {-1, "ff"},
                {-32, "e0"},
                {-33, "d0 df"},
                {-128, "d0 80"},
                {-129, "d1 ff 7f"},
                {-32769, "d2 ff ff 7f ff"},
                {CF_I64_MIN, "d3 80 00 00 00 00 00 00 00"}};
    char     want[64];
    char     what[96];
    cf_value v;
    size_t   i;

    for (i = 0; i < sizeof ints / sizeof ints[0]; ++i) {
        cf_value_int(&v, ints[i].i);
        sprintf(want, "df 00 00 00 01 a1 78 %s", ints[i].bytes);
        sprintf(what, "the integer %ld in its shortest form", (long)ints[i].i);
        write_one(&v, want, what);
    }
    cf_value_text(&v, "abc", 3);
    write_one(&v, "df 00 00 00 01 a1 78 a3 61 62 63", "a fixstr");
#if CF_WITH_REAL
    cf_value_real(&v, 1.5);
    write_one(&v, "df 00 00 00 01 a1 78 ca 3f c0 00 00",
              "a real a float holds is float 32");
    cf_value_real(&v, 1.1);
    write_one(&v, "df 00 00 00 01 a1 78 cb 3f f1 99 99 99 99 99 9a",
              "and one it does not, float 64");
    {
        static const struct {
            double      d;
            const char* bytes;
        } edges[] = {
            {0.0, "ca 00 00 00 00"},
            {-2.5, "ca c0 20 00 00"},
            /* a single's most, and what is one bit of a double past it */
            {340282346638528859811704183484516925440.0, "ca 7f 7f ff ff"},
            {340282346638528897590636046441678635008.0, "cb 47 ef ff ff e0 00 00 01"},
            {680564693277057719623408366969033850880.0, "cb 47 ff ff ff e0 00 00 00"},
            /* 2^-126, the least normal one; 2^-149, the least; 2^-150 */
            {1.1754943508222875e-38, "ca 00 80 00 00"},
            {1.401298464324817e-45, "ca 00 00 00 01"},
            {7.006492321624085e-46, "cb 36 90 00 00 00 00 00 00"},
            /* 3 * 2^-149 and 3 * 2^-150 */
            {4.203895392974451e-45, "ca 00 00 00 03"},
            {2.1019476964872256e-45, "cb 36 a8 00 00 00 00 00 00"}};

        for (i = 0; i < sizeof edges / sizeof edges[0]; ++i) {
            cf_value_real(&v, edges[i].d);
            sprintf(want, "df 00 00 00 01 a1 78 %s", edges[i].bytes);
            sprintf(what, "the real %.17g as a single that holds it, or whole",
                    edges[i].d);
            write_one(&v, want, what);
        }
    }
#endif
}

static void test_write_bytes(void) {
    static unsigned char buf[64];
    size_t               n;
    const cf_codec*      mp = cf_codec_by_name("msgpack");

    check(mp != NULL && mp->encoder != NULL, "the MessagePack codec writes");
    if (mp == NULL || mp->encoder == NULL) {
        return;
    }
    n = write_ab((char*)buf, sizeof buf);
    same_bytes(buf, n, "df 00 00 00 02 a1 61 01 a1 62 dd 00 00 00 02 c3 c0",
               "each container's head is the 32-bit form, its count patched");
    check(write_ab(NULL, 0) == n, "a sink that only measures gives the same length");
    /* A sink too small for the outer count's patch is not written past. */
    memset(buf, 0xEE, sizeof buf);
    (void)write_ab((char*)buf, 4);
    check(buf[4] == 0xEE && buf[5] == 0xEE, "a count whose bytes were not stored is "
                                            "not patched past the sink");
}

/* Numbers and text in their shortest forms, written by cf_emit and read
   back. */
static void test_write_values(void) {
    static const cf_pair pairs[] = {{"t", "a$${b}"},
                                    {"i.pos", "127"},
                                    {"i.u8", "200"},
                                    {"i.neg", "-32"},
                                    {"i.i8", "-100"},
                                    {"i.i32", "-100000"},
                                    {"i.min", "-9223372036854775808"},
                                    {"i.max", "9223372036854775807"}};
    static char          buf[256];
    cf_error             err = CF_ERROR_INIT;
    cf_builder*          b   = cf_build(NULL);
    cf_config*           c;
    cf_config*           back;
    size_t               n;

    cf_builder_memory(b, "m", CF_RANK_USER_FILE, pairs, sizeof pairs / sizeof pairs[0]);
    cf_builder_int(b, "i.pos", 127, CF_I64_MIN, CF_I64_MAX, 0);
    cf_builder_int(b, "i.u8", 200, CF_I64_MIN, CF_I64_MAX, 0);
    cf_builder_int(b, "i.neg", -32, CF_I64_MIN, CF_I64_MAX, 0);
    cf_builder_int(b, "i.i8", -100, CF_I64_MIN, CF_I64_MAX, 0);
    cf_builder_int(b, "i.i32", -100000, CF_I64_MIN, CF_I64_MAX, 0);
    cf_builder_int(b, "i.min", CF_I64_MIN, CF_I64_MIN, CF_I64_MAX, 0);
    cf_builder_int(b, "i.max", CF_I64_MAX, CF_I64_MIN, CF_I64_MAX, 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, "a configuration to write builds");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    n = cf_emit(c, "msgpack", CF_EMIT_CONFIGURED, 0, buf, sizeof buf, &err);
    check(n > 0 && n < sizeof buf, "cf_emit writes it");
    check(cf_emit(c, "msgpack", CF_EMIT_CONFIGURED, 0, NULL, 0, &err) == n,
          "measured without a buffer, the same length");
    back = read_bytes((const unsigned char*)buf, n, &err);
    check(back != NULL, "what was written reads");
    if (back != NULL) {
        check_text(cf_get_text(back, "t", ""), "a${b}",
                   "a literal ${ reads back as it was");
        check(cf_get_int(back, "i.pos", 0) == 127, "a positive fixint");
        check(cf_get_int(back, "i.u8", 0) == 200, "uint 8");
        check(cf_get_int(back, "i.neg", 0) == -32, "a negative fixint");
        check(cf_get_int(back, "i.i8", 0) == -100, "int 8");
        check(cf_get_int(back, "i.i32", 0) == -100000, "int 32");
        check(cf_get_int(back, "i.min", 0) == CF_I64_MIN, "int 64 at its minimum");
        check(cf_get_int(back, "i.max", 0) == CF_I64_MAX,
              "uint 64 at the signed maximum");
    } else {
        printf("  %s\n", err.message);
    }
    cf_config_free(back);
    cf_config_free(c);
}

#endif /* CF_WITH_EMIT */

#else /* !CF_WITH_MSGPACK */

static void test_off(void) {
    cf_error                   err = CF_ERROR_INIT;
    cf_builder*                b   = cf_build(NULL);
    cf_config*                 c;
    FILE*                      f;
    static const unsigned char doc[] = {0x80};

    check(cf_codec_by_name("msgpack") == NULL, "no codec");
    check(strcmp(cf_format_option("msgpack"), "CF_WITH_MSGPACK") == 0,
          "the option is named");
    f = fopen(FILE_NAME, "wb");
    if (f != NULL) {
        fwrite(doc, 1, sizeof doc, f);
        fclose(f);
    }
    cf_builder_file(b, "file", CF_RANK_USER_FILE, FILE_NAME, NULL, 0);
    c = cf_builder_create(b, &err);
    check(c == NULL, "a .msgpack file is refused without CF_WITH_MSGPACK");
    has(err.message, "CF_WITH_MSGPACK", "and the error names the option");
    cf_config_free(c);
    remove(FILE_NAME);
}

#endif /* CF_WITH_MSGPACK */

#if CF_WITH_MSGPACK && CF_WITH_STREAM
/* Values far apart: each is explained by the byte it begins at, whatever carries in
   that number and however many digits it has, and each width of an integer is read, up
   to the document's last byte. The document is made as it is asked for: 101 million
   bytes, so that the ninth digit comes. */
#define FAR_BYTES 101000000u

typedef struct far_doc {
    size_t   made;  /* the bytes handed out */
    size_t   at;    /* where the item that is being handed out begins */
    size_t   left;  /* its bytes still to come */
    unsigned step;  /* which item it is */
    size_t   heard; /* where the next value must begin */
    unsigned heard_step;
    unsigned wrong;
} far_doc;

/* The bytes of item `step`: integers of each width, then a text that jumps. */
static size_t far_size(unsigned step) {
    static const size_t jump[] = {0, 1, 37, 99, 255, 1000, 65535, 9, 10, 4096};
    const unsigned      kind   = step % 10u;

    if (kind < 2u) {
        return 1u;
    }
    if (kind < 9u) {
        return (size_t)1u + ((size_t)1u << ((kind - 2u) % 4u));
    }
    return 3u + jump[(step / 10u) % 10u];
}

static unsigned far_byte(unsigned step, size_t i) {
    const unsigned kind = step % 10u;

    if (kind == 0u) {
        return 0x7Fu;
    }
    if (kind == 1u) {
        return 0xE0u;
    }
    if (kind < 6u) {
        return (i == 0u) ? (0xCCu + (kind - 2u)) : (unsigned)i;
    }
    if (kind < 9u) {
        return (i == 0u) ? (0xD0u + (kind - 6u)) : (0xF0u + (unsigned)i);
    }
    if (i < 3u) {
        const size_t n = far_size(step) - 3u;

        return (i == 0u) ? 0xDAu : (unsigned)((i == 1u) ? (n >> 8) : (n & 0xFFu));
    }
    return 0x61u;
}

static cf_i64 far_int(unsigned step) {
    const size_t width = far_size(step) - 1u;
    cf_i64       v     = 0;
    size_t       i;

    if ((step % 10u) < 2u) {
        return ((step % 10u) == 0u) ? 127 : -32;
    }
    for (i = 1u; i <= width; ++i) {
        const unsigned b = far_byte(step, i);

        v = (v * 256) + (((step % 10u) >= 6u) ? ((cf_i64)b - 255) : (cf_i64)b);
    }
    return ((step % 10u) >= 6u) ? (v - 1) : v;
}

static size_t far_read(void* ctx, char* buf, size_t cap, cf_error* err) {
    far_doc* const d = (far_doc*)ctx;
    size_t         n = 0u;

    (void)err;
    if (d->made == 0u) {
        (void)memcpy(buf,
                     "\x81\xA1"
                     "a\xDD\xFF\xFF\xFF\xFF",
                     8u);
        n = 8u;
    }
    while (n < cap) {
        const size_t size = far_size(d->step);

        if (d->left == 0u) {
            d->left = size;
        }
        if ((d->step % 10u) == 9u && (d->left < size - 2u)) {
            const size_t some = (d->left < (cap - n)) ? d->left : (cap - n);

            (void)memset(&buf[n], 'a', some);
            n += some;
            d->left -= some;
        } else {
            buf[n++] = (char)(unsigned char)far_byte(d->step, size - d->left);
            --d->left;
        }
        d->step += (d->left == 0u) ? 1u : 0u;
    }
    d->made += n;
    return n;
}

static cf_bool far_open(void* ctx, const char* name, size_t n) {
    (void)ctx;
    (void)name;
    (void)n;
    return CF_TRUE;
}
static cf_bool far_end(void* ctx) {
    (void)ctx;
    return CF_TRUE;
}
static cf_bool far_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                          cf_bool textual, const cf_loc* at) {
    far_doc* const d = (far_doc*)ctx;
    char           want[64];
    const size_t   size = far_size(d->heard_step);

    (void)name;
    (void)n;
    (void)textual;
    (void)sprintf(want, "far, byte %lu", (unsigned long)d->heard);
    if (strcmp(at->file, want) != 0) {
        ++d->wrong;
    }
    if ((d->heard_step % 10u) == 9u) {
        d->wrong += ((v->type != CF_TYPE_TEXT) || (v->u.t.n != size - 3u)) ? 1u : 0u;
    } else {
        d->wrong +=
            ((v->type != CF_TYPE_INT) || (v->u.i != far_int(d->heard_step))) ? 1u : 0u;
    }
    d->heard += size;
    ++d->heard_step;
    return (d->heard < FAR_BYTES) ? CF_TRUE : CF_FALSE; /* far enough */
}
static char* far_text(void* ctx, size_t n) {
    static char room[70000];

    (void)ctx;
    return (n <= sizeof room) ? room : NULL;
}
/* Each call another place: what was lent before is still in use. */
static void* far_work(void* ctx, size_t n) {
    static union {
        double align;
        char   room[1048576];
    } w;
    static size_t used;
    char* const   p = &w.room[used];

    (void)ctx;
    n = (n + 15u) & ~(size_t)15u;
    if (n > (sizeof w.room - used)) {
        return NULL;
    }
    used += n;
    return p;
}

static void test_far(void) {
    static far_doc d;
    cf_doc_sink    s;
    cf_feed        f;
    cf_error       err = CF_ERROR_INIT;

    memset(&s, 0, sizeof s);
    memset(&f, 0, sizeof f);
    s.size         = sizeof s;
    s.ctx          = &d;
    s.begin_table  = far_open;
    s.begin_array  = far_open;
    s.end          = far_end;
    s.scalar       = far_scalar;
    s.reserve_text = far_text;
    s.reserve_work = far_work;
    f.size         = sizeof f;
    f.read         = far_read;
    f.ctx          = &d;
    f.name         = "far";
    d.heard        = 8u;
    check(cf_codec_decode_stream(cf_codec_by_name("msgpack"), &f, &s, &err) == CF_FALSE,
          "the sink stops it past a hundred million");
    check(d.heard >= FAR_BYTES, "and it got that far");
    check(d.wrong == 0u, "every value and its place, a digit more each tenfold");
}
#endif

int main(void) {
#if CF_WITH_MSGPACK
    test_scalars();
    test_integers();
    test_strings();
    test_containers();
#if CF_WITH_STREAM
    test_far();
#endif
#if CF_WITH_REAL
    test_floats();
#else
    test_no_real();
#endif
    test_duplicates();
    test_dates();
    test_refusals();
    test_depth();
#if CF_WITH_EMIT
    test_write_bytes();
    test_write_shortest();
    test_write_values();
#endif
#else
    test_off();
#endif
    return cf_test_done();
}
