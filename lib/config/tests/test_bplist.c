/*
 * test_bplist.c - Apple's binary property list (D-143), read: a document of
 * Python's plistlib, each object put in by hand, the trailer's claims one by one, what
 * is shared and what holds itself, and the refusals by name.
 */

#include <configforge/cf_serialize.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_PLIST

static unsigned char g_doc[8192];
static size_t        g_len;

static void add(const char* hex) {
    static const char digits[] = "0123456789abcdef";
    int               high     = -1;

    for (; *hex != '\0'; ++hex) {
        const char* at = strchr(digits, *hex);

        if (at == NULL) {
            continue;
        }
        if (high < 0) {
            high = (int)(at - digits);
        } else {
            g_doc[g_len++] = (unsigned char)(high * 16 + (int)(at - digits));
            high           = -1;
        }
    }
}

/* The objects, each in hex, with offsets of two bytes and references of one. */
static void make(const char* const* objects, size_t n) {
    size_t at[64] = {0};
    size_t i, table;

    g_len = 0;
    add("62706c6973743030");
    for (i = 0; i < n; ++i) {
        at[i] = g_len;
        add(objects[i]);
    }
    table = g_len;
    for (i = 0; i < n; ++i) {
        g_doc[g_len++] = (unsigned char)(at[i] >> 8);
        g_doc[g_len++] = (unsigned char)(at[i] & 0xFFu);
    }
    memset(g_doc + g_len, 0, 32u);
    g_doc[g_len + 6u]  = 2;
    g_doc[g_len + 7u]  = 1;
    g_doc[g_len + 15u] = (unsigned char)n;
    g_doc[g_len + 30u] = (unsigned char)(table >> 8);
    g_doc[g_len + 31u] = (unsigned char)(table & 0xFFu);
    g_len += 32u;
}

static cf_config* read_doc(cf_error* err) {
    cf_builder* b = cf_build(NULL);

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, (const char*)g_doc, g_len,
                        "bplist", 0);
    return cf_builder_create(b, err);
}

static cf_config* reads(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = read_doc(&err);

    check(c != NULL, err.message);
    cf_error_clear(&err);
    return c;
}

static void refused(const char* words) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = read_doc(&err);

    check(c == NULL, words);
    has(err.message, words, words);
    cf_config_free(c);
    cf_error_clear(&err);
}

/* {a: <the object>} */
static void one(const char* object) {
    const char* objects[3];

    objects[0] = "d1 01 02";
    objects[1] = "51 61";
    objects[2] = object;
    make(objects, 3u);
}

static void one_refused(const char* object, const char* words) {
    one(object);
    refused(words);
}

static void one_int(const char* object, cf_i64 want, const char* what) {
    cf_config* c;

    one(object);
    c = reads();
    check(c != NULL && cf_type_of(c, "a") == CF_TYPE_INT &&
              cf_get_int(c, "a", 7) == want,
          what);
    cf_config_free(c);
}

static void one_text(const char* object, const char* want, const char* what) {
    cf_config* c;

    one(object);
    c = reads();
    check(c != NULL, what);
    check_text(cf_get_text(c, "a", "?"), want, what);
    cf_config_free(c);
}

/* What Python's plistlib wrote. */
static void plistlib(void) {
    g_len = 0;
    add("62706c6973743030da0102030405060708090a0b141516171811191a1b56736572766572557261"
        "74"
        "696f546e616d65536e656755656d707479557461626c6555616761696e53626967536f66665474"
        "657874d30c0d0e0f101354706f727455686f73747353746c73111f90a211125161516209233fe0"
        "0000000000006a006700f6006b007900fc007a00fc0020d834dd1e");
    add("13fffffffffffeee90a0d0130000010000000000085f1014787878787878787878787878787878"
        "7878"
        "787878081d242a2f33393f45494d52595e64686b6e7072737c919a9b9ca5a60000000000000101"
        "000000000000001c000000000000000000000000000000bd");
}

#if CF_WITH_REAL
static void test_plistlib(void) {
    static char ex[256];
    cf_config*  c;

    plistlib();
    c = reads();
    if (c == NULL) {
        return;
    }
    check(cf_get_int(c, "server.port", 0) == 8080, "a dictionary in one");
    check_text(cf_get_text(c, "server.hosts.1", ""), "b", "an array");
    check(cf_get_bool(c, "server.tls", CF_FALSE) && !cf_get_bool(c, "off", CF_TRUE),
          "true and false");
    check_text(cf_get_text(c, "name", ""),
               "g\xc3\xb6"
               "ky\xc3\xbcz\xc3\xbc \xf0\x9d\x84\x9e",
               "a string of UTF-16, a pair of surrogates in it");
    check(cf_get_int(c, "neg", 0) == -70000, "a negative integer");
    check(cf_get_int(c, "big", 0) == (cf_i64)1 << 40, "2^40");
    check_text(cf_get_text(c, "again", ""), "a", "an object that two share");
    check_text(cf_get_text(c, "text", ""), "xxxxxxxxxxxxxxxxxxxx",
               "a count past 14, an integer of its own");
    cf_explain(c, "server.port", ex, sizeof ex);
    has(ex, "doc, byte 104", "a value is placed by its object");
    check(cf_get_real(c, "ratio", 0.0) == 0.5, "a real");
    cf_config_free(c);
}
#else
static void test_plistlib(void) {
    plistlib();
    refused("no floating point support");
}
#endif

static void test_objects(void) {
    cf_config* c;

    one_int("10 ff", 255, "one byte has no sign");
    one_int("11 ff ff", 65535, "nor two");
    one_int("12 ff ff ff ff", (cf_i64)1 * 4294967295LU, "nor four");
    one_int("13 80 00 00 00 00 00 00 00", CF_I64_MIN, "eight have");
    one_int("14 00 00 00 00 00 00 00 00 7f ff ff ff ff ff ff ff", CF_I64_MAX,
            "sixteen that eight would hold");
    one_int("14 ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff fe", -2,
            "and with a sign");
    one_refused("14 00 00 00 00 00 00 00 00 80 00 00 00 00 00 00 00",
                "an integer past 64 bits signed");
    one_refused("14 ff ff ff ff ff ff ff ff 7f 00 00 00 00 00 00 00",
                "an integer past 64 bits signed");
    one_text("50", "", "an empty string");
    one_text("5f 10 02 68 69", "hi", "a short one with a long count");
    one_text("60", "", "an empty one of UTF-16");
    one_text("61 20 ac", "\xe2\x82\xac", "U+20AC");
    one_refused("51 80", "a string of ASCII with a byte that is not");
    one_refused("61 d8 00", "a string that is not UTF-16");
    one_refused("52 61", "a length of 2 bytes, 1 bytes are left");
    one_refused("62 00 61", "a length of 2 units of two bytes, 2 bytes are left");
    one_refused("5f 51 61", "a count that is no integer");
    one_refused("5f 13 ff ff ff ff ff ff ff ff", "a length of 18446744073709551615");
    one_text("33 00 00 00 00 00 00 00 00", "2001-01-01T00:00:00Z", "a date");
    one_text("33 41 c0 00 00 00 00 00 00", "2018-01-05T18:48:32Z", "2^29 seconds on");
    one_text("33 bf e0 00 00 00 00 00 00", "2000-12-31T23:59:59.5Z", "half before");
    one_text("33 bf f0 00 00 00 00 00 00", "2000-12-31T23:59:59Z", "one before");
    one_text("33 3f ef ff ff ff ff ff ff", "2001-01-01T00:00:01Z", "nearly a second");
    one_text("33 bf ef ff ff ff ff ff ff", "2000-12-31T23:59:59Z", "and before");
    one_text("33 00 00 00 00 00 00 00 01", "2001-01-01T00:00:00Z", "nearly none");
    one_refused("33 7f f8 00 00 00 00 00 00", "a date outside the years 0 to 9999");
    one_refused("33 42 80 00 00 00 00 00 00", "a date outside the years 0 to 9999");
    one_refused("33 42 60 00 00 00 00 00 00", "a date outside the years 0 to 9999");
    one_refused("33 00 00", "ends inside");
    one_refused("41 00", "data, which a configuration has no type for");
    one_refused("80 01", "a UID, which a configuration has no type for");
    one_refused("c1 01", "a set, which a configuration has no type for");
    one_refused("0f", "an unused marker, 15");
    one_refused("15", "an unused marker, 21");
    one_refused("21 00 00", "an unused marker, 33");
    one_refused("70", "an unused marker, 112");
    one_refused("11 01", "the document ends inside a value");
    one_refused("a1 03", "a reference to an object that is not there, number 3");
    one_refused("a2 01", "a length of 2 items, 1 bytes are left");
    one("00");
    c = reads();
    check(c != NULL && cf_type_of(c, "a") == CF_TYPE_NULL, "null");
    cf_config_free(c);
#if CF_WITH_REAL
    one("22 3f c0 00 00");
    c = reads();
    check(c != NULL && cf_get_real(c, "a", 0.0) == 1.5, "a real of four bytes");
    cf_config_free(c);
    one_text("22 7f 80 00 00", "inf", "infinity is the text inf");
#else
    one_refused("22 3f c0 00 00", "no floating point support");
#endif
}

static void test_graph(void) {
    static const char* const integer_key[] = {"d1 01 01", "10 01"};
    static const char* const itself[]      = {"d1 01 00", "51 61"};
    static const char* const around[]      = {"d1 01 02", "51 61", "a1 03", "a1 02"};
    static const char* const array_top[]   = {"a0"};
    static const char* const twice[] = {"d2 01 02 03 03", "51 61", "51 62", "a1 01"};
    static const char* const same_name[] = {"d2 01 01 02 03", "51 61", "10 01",
                                            "10 02"};
    /* Ten arrays, each of ten times the next: 10^10 values in a few bytes. */
    static const char* const laughs[] = {
        "d1 01 02",
        "51 61",
        "aa 03 03 03 03 03 03 03 03 03 03",
        "aa 04 04 04 04 04 04 04 04 04 04",
        "aa 05 05 05 05 05 05 05 05 05 05",
        "aa 06 06 06 06 06 06 06 06 06 06",
        "aa 07 07 07 07 07 07 07 07 07 07",
        "aa 08 08 08 08 08 08 08 08 08 08",
        "aa 09 09 09 09 09 09 09 09 09 09",
        "a1 01",
    };
    cf_config* c;

    make(integer_key, 2u);
    refused("a dictionary's key that is not a string");
    make(itself, 2u);
    refused("a property list with an object inside itself");
    make(around, 4u);
    refused("a property list with an object inside itself");
    make(array_top, 1u);
    refused("a configuration is a dictionary at the top, and this is another value");
    make(twice, 4u);
    c = reads();
    if (c != NULL) {
        check_text(cf_get_text(c, "a.0", ""), "a", "an array that two share");
        check_text(cf_get_text(c, "b.0", ""), "a", "is read for each");
    }
    cf_config_free(c);
    make(same_name, 4u);
    c = reads();
    check(c != NULL && cf_get_int(c, "a", 0) == 2, "of two of a name the later wins");
    cf_config_free(c);
    make(laughs, 10u);
    refused("objects that share each other more than");
}

static cf_bool hear_open(void* ctx, const char* name, size_t n) {
    (void)ctx;
    (void)name;
    (void)n;
    return CF_TRUE;
}

static cf_bool hear_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                           cf_bool textual, const cf_loc* at) {
    (void)ctx;
    (void)name;
    (void)n;
    (void)v;
    (void)textual;
    (void)at;
    return CF_TRUE;
}

static cf_bool hear_end(void* ctx) {
    (void)ctx;
    return CF_TRUE;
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

/* A string of a few kilobytes that a few thousand share. */
static void test_shared_bytes(void) {
    size_t      i, table;
    cf_error    err = CF_ERROR_INIT;
    cf_doc_sink sink;
    cf_blob     blob;

    g_len = 0;
    add("62706c6973743030 d1 01 02 51 61 af 11 03 e8");
    for (i = 0; i < 1000u; ++i) {
        add("03");
    }
    table = g_len;
    add("5f 11 17 70");
    memset(g_doc + g_len, 'x', 6000u);
    g_len += 6000u;
    i = g_len;
    add("0008 000b 000d");
    g_doc[g_len++] = (unsigned char)(table >> 8);
    g_doc[g_len++] = (unsigned char)(table & 0xFFu);
    add("000000000000 02 01 0000000000000004 0000000000000000 000000000000");
    g_doc[g_len++] = (unsigned char)(i >> 8);
    g_doc[g_len++] = (unsigned char)(i & 0xFFu);
    /* The configuration has a limit of its own, which is met first. */
    refused("a document may make 64 times its size");
    memset(&sink, 0, sizeof sink);
    sink.size        = sizeof sink;
    sink.begin_table = hear_open;
    sink.begin_array = hear_open;
    sink.scalar      = hear_scalar;
    sink.end         = hear_end;
    cf_blob_mem(&blob, (const char*)g_doc, g_len, "doc");
    check(!cf_codec_decode(cf_codec_by_name("bplist"), &blob, &sink, &err),
          "a sink that lends no work storage");
    has(err.message, "needs work storage of its sink", "is told so");
    sink.reserve_work = lend_work;
    check(!cf_codec_decode(cf_codec_by_name("bplist"), &blob, &sink, &err),
          "6 MB of strings out of 7 KB");
    has(err.message, "strings shared to more bytes than", "said by the reader");
    cf_error_clear(&err);
}

static void test_trailer(void) {
    size_t n;

    one("10 01");
    n             = g_len - 32u;
    g_doc[n + 6u] = 0;
    refused("a property list with a bad trailer: an offset is 1 to 8 bytes");
    g_doc[n + 6u] = 9;
    refused("an offset is 1 to 8 bytes");
    g_doc[n + 6u] = 2;
    g_doc[n + 7u] = 0;
    refused("a reference is 1 to 8 bytes");
    g_doc[n + 7u]  = 1;
    g_doc[n + 15u] = 4;
    refused("more objects than its table has room for");
    g_doc[n + 8u] = 0xFF;
    refused("more objects than its table has room for");
    g_doc[n + 8u]  = 0;
    g_doc[n + 15u] = 3;
    g_doc[n + 23u] = 3;
    refused("its top is no object of it");
    g_doc[n + 23u] = 0;
    g_doc[n + 31u] = (unsigned char)(g_doc[n + 31u] + 7u);
    refused("its table of offsets is outside of it");
    g_doc[n + 31u] = 7;
    refused("its table of offsets is outside of it");
    one("10 01");
    g_doc[n - 1u] = (unsigned char)(n - 6u);
    refused("an object outside of the document, at");
    g_doc[n - 1u] = 7;
    refused("an object outside of the document, at 7");
    g_len = 39u;
    refused("a property list cut before its trailer");
    g_doc[7] = '1';
    refused("a version of the binary property list that is not 00");
    g_doc[0] = 'B';
    refused("a binary property list begins with bplist00, and this does not");
    g_len = 0;
    refused("the document is empty");
}

/* Each byte of a document changed, and a cut at each: refused or read, never more. */
static void test_changes(void) {
    static unsigned char kept[256];
    size_t               n, i;
    int                  to;

    one("a3 01 02 01");
    one("af 10 03 01 01 01");
    n = g_len;
    memcpy(kept, g_doc, n);
    for (i = 0; i < n; ++i) {
        for (to = 0; to < 256; to += 5) {
            cf_error err = CF_ERROR_INIT;

            g_doc[i] = (unsigned char)to;
            cf_config_free(read_doc(&err));
            cf_error_clear(&err);
        }
        g_doc[i] = kept[i];
    }
    for (g_len = 0; g_len < n; ++g_len) {
        cf_error   err = CF_ERROR_INIT;
        cf_config* c   = read_doc(&err);

        check(c == NULL, "a document that was cut is refused");
        cf_config_free(c);
        cf_error_clear(&err);
    }
}

int main(void) {
    test_plistlib();
    test_objects();
    test_graph();
    test_shared_bytes();
    test_trailer();
    test_changes();
    return cf_test_done();
}

#else /* !CF_WITH_PLIST */

int main(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, "bplist00", 8, "bplist", 0);
    c = cf_builder_create(b, &err);
    check(c == NULL, "a build without property lists refuses one");
    has(err.message, "CF_WITH_PLIST", "by the option's name");
    cf_config_free(c);
    cf_error_clear(&err);
    return cf_test_done();
}

#endif
