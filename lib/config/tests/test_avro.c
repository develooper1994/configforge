/*
 * test_avro.c - Avro's container file (D-148): files made here, a schema and the
 * bytes of a record at a time; a schema's names, places and limits; the refusals by
 * name; and what a hostile file may cost. What fastavro writes is held to by
 * scripts/check/conformance.py.
 */

#include <configforge/cf_build_options.h>
#if CF_WITH_DOM
#include <configforge/cf_dom.h>
#endif
#include <configforge/cf_numeric.h>
#include <configforge/cf_serialize.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_AVRO

#define SYNC "0123456789abcdef"

static unsigned char g_doc[40000];
static size_t        g_n;

static void put(const void* p, size_t n) {
    memcpy(&g_doc[g_n], p, n);
    g_n += n;
}

/* A number of no more than 62 bits, zigzag. */
static void number(long i) {
    unsigned long z =
        (i < 0) ? ((unsigned long)(-(i + 1)) * 2u + 1u) : ((unsigned long)i * 2u);

    while (z >= 0x80u) {
        g_doc[g_n++] = (unsigned char)((z & 0x7Fu) | 0x80u);
        z >>= 7;
    }
    g_doc[g_n++] = (unsigned char)z;
}

static void text(const char* s) {
    number((long)strlen(s));
    put(s, strlen(s));
}

/* A file's header, to its sync marker. */
static void header(const char* schema) {
    g_n = 0;
    put("Obj\1", 4u);
    number(1);
    text("avro.schema");
    text(schema);
    number(0);
    put(SYNC, 16u);
}

static void block(const void* data, size_t n) {
    number(1);
    number((long)n);
    put(data, n);
    put(SYNC, 16u);
}

static cf_config* read_doc(cf_error* err) {
    cf_builder* b = cf_build(NULL);

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, (const char*)g_doc, g_n, "avro",
                        0);
    return cf_builder_create(b, err);
}

/* What is in g_doc is refused with `words`. */
static void refused(const char* words) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = read_doc(&err);

    check(c == NULL, words);
    has(err.message, words, words);
    cf_config_free(c);
    cf_error_clear(&err);
}

static cf_config* read_file(const char* schema, const void* data, size_t n) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c;

    header(schema);
    block(data, n);
    c = read_doc(&err);
    check(c != NULL, err.message);
    cf_error_clear(&err);
    return c;
}

#define READ(schema, data) read_file(schema, data, sizeof(data) - 1u)

static void refused_file(const char* schema, const void* data, size_t n,
                         const char* words) {
    header(schema);
    block(data, n);
    refused(words);
}

#define REFUSED(schema, data, words)                                                   \
    refused_file(schema, data, sizeof(data) - 1u, words)

/* A record of one field `a`, of the type `t`. */
#define ONE(t)                                                                         \
    "{\"type\":\"record\",\"name\":\"R\",\"fields\":[{\"name\":\"a\",\"type\":" t "}]" \
    "}"
#define FIELD(n, t) "{\"name\":\"" n "\",\"type\":" t "}"
#define RECORD(n, f) "{\"type\":\"record\",\"name\":\"" n "\",\"fields\":[" f "]}"

/* ------------------------------------------------------------------ *
 * Values
 * ------------------------------------------------------------------ */

static void test_scalars(void) {
    static char ex[256];
    cf_config*  c = READ(
        RECORD(
            "R",
            FIELD("n", "\"null\"") "," FIELD("yes", "\"boolean\"") "," FIELD(
                "no",
                "{\""
                "typ"
                "e\""
                ":\""
                "boo"
                "lea"
                "n\""
                "}") "," FIELD("i",
                               "\"int\"") "," FIELD("l",
                                                    "{\"type\":\"long\","
                                                    "\"logicalType\":\"timestamp-"
                                                    "millis\"}") "," FIELD("t",
                                                                           "\"string"
                                                                           "\"") "," FIELD("e",
                                                                                           "\""
                                                                                           "st"
                                                                                           "ri"
                                                                                           "ng"
                                                                                           "\"")),
        "\1\0\x01\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\1\6abc\0");

    if (c == NULL) {
        return;
    }
    check(cf_type_of(c, "n") == CF_TYPE_NULL, "null takes no byte");
    check(cf_get_bool(c, "yes", CF_FALSE) && !cf_get_bool(c, "no", CF_TRUE),
          "booleans");
    check(cf_get_int(c, "i", 0) == -1, "an int");
    check(cf_get_int(c, "l", 0) == CF_I64_MIN, "the least long, of a logical type");
    check_text(cf_get_text(c, "t", ""), "abc", "a string");
    check_text(cf_get_text(c, "e", "x"), "", "an empty one");
    cf_explain(c, "t", ex, sizeof ex);
    {
        char want[64];

        /* The block's count and size are a byte each; the values before it 13. */
        (void)sprintf(want, "doc, byte %lu", (unsigned long)(g_n - 16u - 18u + 13u));
        has(ex, want, "a value is placed by its first byte");
    }
    cf_config_free(c);
}

static void test_reals(void) {
#if CF_WITH_REAL
    cf_config* c =
        READ(RECORD("R", FIELD("f", "\"float\"") "," FIELD("d", "\"double\"") "," FIELD(
                             "i", "\"double\"") "," FIELD("n", "\"float\"")),
             "\0\0\xC0\x3F\0\0\0\0\0\0\4\xC0\0\0\0\0\0\0\xF0\xFF\0\0\xC0\x7F");

    if (c != NULL) {
        check(cf_get_real(c, "f", 0.0) == 1.5, "a float");
        check(cf_get_real(c, "d", 0.0) == -2.5, "a double");
        check_text(cf_get_text(c, "i", ""), "-inf", "an infinity is its text");
        check_text(cf_get_text(c, "n", ""), "nan", "and no number too");
    }
    cf_config_free(c);
    REFUSED(ONE("\"double\""), "\0\0\0", "a block whose values do not end");
#else
    REFUSED(ONE("\"double\""), "\0\0\0\0\0\0\0\0", "no floating point support");
#endif
}

static void test_containers(void) {
    cf_config* c;

    c = READ(ONE("{\"type\":\"array\",\"items\":\"int\"}"), "\4\2\4\3\4\6\10\0");
    if (c != NULL) {
        check(cf_array_count(c, "a") == 4 && cf_get_int(c, "a.0", 0) == 1 &&
                  cf_get_int(c, "a.2", 0) == 3,
              "an array in two blocks, one with its size");
    }
    cf_config_free(c);
    c = READ(ONE("{\"type\":\"array\",\"items\":\"int\"}"), "\0");
    check(cf_array_count(c, "a") == 0, "an array of none");
    cf_config_free(c);
    c = READ(ONE("{\"values\":[\"null\",\"string\"],\"type\":\"map\"}"),
             "\1\x0A\2k\2\2v\4\4k2\0\2k\2\2w\0");
    if (c != NULL) {
        check_text(cf_get_text(c, "a.k", ""), "w", "a map: of one key the later wins");
        check(cf_type_of(c, "a.k2") == CF_TYPE_NULL, "a union's null");
    }
    cf_config_free(c);
    c = READ(ONE("{\"type\":\"enum\",\"name\":\"E\",\"symbols\":[\"red\",\"blue\"]}"),
             "\2");
    check_text(cf_get_text(c, "a", ""), "blue", "an enum is its symbol");
    cf_config_free(c);
    c = READ("{\"fields\":[],\"name\":\"R\",\"type\":\"record\"}", "");
    check(!cf_has(c, "a"), "a record of no fields");
    cf_config_free(c);
}

/* Names: a type again by its name, in its namespace, inside itself. */
static void test_names(void) {
    cf_config* c;

    c = READ(
        "{\"type\":\"record\",\"name\":\"R\",\"namespace\":\"x.y\",\"doc\":{\"a\":[1,{}"
        "]},"
        "\"fields\":[" FIELD("a", RECORD("P", FIELD("n", "\"int\""))) "," FIELD(
            "b", "\"P\"") "," FIELD("c",
                                    "\"x.y.P\"") "," FIELD("d",
                                                           "{\"type\":\"P\"}") "]}",
        "\2\4\6\10");
    if (c != NULL) {
        check(cf_get_int(c, "a.n", 0) == 1 && cf_get_int(c, "b.n", 0) == 2 &&
                  cf_get_int(c, "c.n", 0) == 3 && cf_get_int(c, "d.n", 0) == 4,
              "a type by its name, by its full name, and in an object");
    }
    cf_config_free(c);
    c = READ(
        RECORD("Node", FIELD("v", "\"int\"") "," FIELD("next", "[\"null\",\"Node\"]")),
        "\2\2\4\2\6\0");
    if (c != NULL) {
        check(cf_get_int(c, "next.next.v", 0) == 3 &&
                  cf_type_of(c, "next.next.next") == CF_TYPE_NULL,
              "a record of itself");
    }
    cf_config_free(c);
    /* Two names of two namespaces are two. */
    REFUSED(
        RECORD("p.R",
               FIELD("a", "{\"type\":\"fixed\",\"name\":\"q.F\",\"size\":2}") "," FIELD(
                   "b", "{\"type\":\"enum\",\"namespace\":\"\","
                        "\"name\":\"F\",\"symbols\":[\"s\"]}")),
        "", "a fixed, which a configuration has no type for");
    REFUSED(ONE("\"P\""), "\2", "an Avro schema that does not define 'P'");
    REFUSED(ONE("\"record\""), "\2", "does not define 'record'");
    REFUSED(
        "{\"type\":\"record\",\"name\":\"R\",\"namespace\":\"x\",\"fields\":[" FIELD(
            "a", "{\"type\":\"record\",\"namespace\":\"y\",\"name\":\"P\",\"fields\":[]"
                 "}") "," FIELD("b", "\"P\"") "]}",
        "", "does not define 'P'");
    REFUSED(ONE("{\"type\":\"enum\",\"name\":\"R\",\"symbols\":[]}"), "",
            "defines a name twice");
}

/* ------------------------------------------------------------------ *
 * Refusals
 * ------------------------------------------------------------------ */

static void test_schema_refusals(void) {
    REFUSED("{\"type\":\"record\",\"name\":}", "", "doc, the schema:1:");
    REFUSED("\"string\"", "\2a", "schema");
    REFUSED("{\"type\":\"array\",\"items\":\"int\"}", "\0", "top is not a record");
    REFUSED("{}", "", "top is not a record");
    REFUSED(ONE("{}"), "", "no type where one has to be");
    REFUSED(ONE("7"), "", "an attribute of the wrong kind");
    REFUSED("{\"type\":\"record\",\"name\":\"R\",\"fields\":[7]}", "",
            "the wrong kind");
    REFUSED("{\"type\":\"record\",\"name\":\"R\",\"fields\":{}}", "", "the wrong kind");
    REFUSED("{\"type\":[\"record\"],\"name\":\"R\",\"fields\":[]}", "",
            "the wrong kind");
    REFUSED(ONE("[\"int\",[\"null\"]]"), "", "a union immediately inside a union");
    REFUSED("{\"type\":\"record\",\"fields\":[]}", "", "without its name, fields");
    REFUSED("{\"type\":\"record\",\"name\":\"R\"}", "", "without its name, fields");
    REFUSED("{\"type\":\"record\",\"name\":\"R\",\"fields\":[{\"type\":\"int\"}]}",
            "\2", "without its name, fields");
    REFUSED(ONE("{\"type\":\"map\"}"), "\0", "symbols, items or values");
    REFUSED("{\"type\":\"record\",\"name\":\"R\",\"fields\":[],\"fields\":[]}", "",
            "says an attribute of a type twice");
    /* a list of another kind's was counted with the type's own */
    REFUSED("{\"type\":\"record\",\"name\":\"R\",\"symbols\":[\"\",\"\"],\"fields\":["
            "{\"name\":\"a\",\"type\":\"int\"}]}",
            "\2\2\2", "or with another kind's");
    REFUSED(ONE("{\"type\":\"enum\",\"name\":\"E\",\"symbols\":[\"x\"],\"fields\":["
                "{\"name\":\"q\",\"type\":\"int\"}]}"),
            "\2", "or with another kind's");
    REFUSED(ONE("{\"type\":\"enum\",\"name\":\"E\",\"symbols\":[\"x\"],"
                "\"items\":\"int\"}"),
            "\0", "or with another kind's");
    REFUSED(
        "{\"type\":\"record\",\"name\":\"R\",\"fields\":[" FIELD(
            "a", "\"int\"") "," FIELD("b", "\"int\"") "," FIELD("a", "\"int\"") "]}",
        "\2\2\2", "two fields of one name");
}

static void test_value_refusals(void) {
    REFUSED(ONE("\"bytes\""), "\2a", "bytes, which a configuration has no type for");
    REFUSED(ONE("{\"type\":\"fixed\",\"name\":\"F\",\"size\":1}"), "a",
            "a fixed, which a configuration has no type for");
    REFUSED(ONE("\"boolean\""), "\2", "a boolean of 2");
    REFUSED(ONE("\"int\""), "\x80\x80\x80\x80\x10", "an int past 32 bits");
    REFUSED(ONE("\"long\""), "\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\2",
            "a number past 64 bits");
    REFUSED(ONE("\"string\""), "\1", "a negative size");
    REFUSED(ONE("\"string\""), "\2\xFF", "a string that is not UTF-8");
    REFUSED(ONE("\"string\""), "\x80\x80\x80\x80\x80\x80\1", "bytes are left");
    REFUSED(ONE("[\"null\",\"int\"]"), "\4", "past its branches, which are 2");
    REFUSED(ONE("[\"null\",\"int\"]"), "\1", "past its branches, which are 2");
    REFUSED(ONE("[]"), "\0", "past its branches, which are 0");
    REFUSED(ONE("{\"type\":\"enum\",\"name\":\"E\",\"symbols\":[\"s\"]}"), "\2",
            "past its symbols, which are 1");
    REFUSED(ONE("{\"type\":\"array\",\"items\":\"int\"}"), "\1\4\2\0",
            "a block whose values do not end where it says");
    REFUSED(ONE("{\"type\":\"array\",\"items\":\"int\"}"), "\1\1\2\0",
            "a negative size");
    REFUSED(ONE("\"int\""), "\2\2", "a block whose values do not end where it says");
}

static void test_container_refusals(void) {
    size_t whole;

    g_n = 0;
    refused("the document is empty");
    put("Obj\2", 4u);
    refused("begins with Obj and the version 1");
    put("Obj\1\0", 5u);
    memmove(g_doc, &g_doc[4], 5u);
    g_n = 5u;
    refused("an Avro header without a schema");
    header(ONE("\"int\""));
    refused("a container of no record");
    block("\2", 1u);
    whole = g_n;
    block("\2", 1u);
    refused("one record, and this is a second");
    g_n = whole;
    g_doc[g_n - 1u] ^= 1u;
    refused("sync marker is not the file's");
    g_doc[g_n - 1u] ^= 1u;
    put("x", 1u);
    refused(
        "the document ends inside a value"); /* 'x' is a count of 60, then the end */
    g_n = whole;
    number(0); /* a block of none is passed over */
    number(0);
    put(SYNC, 16u);
    {
        cf_error   err = CF_ERROR_INIT;
        cf_config* c   = read_doc(&err);

        check(cf_get_int(c, "a", 0) == 1, "a block of no record beside the one");
        cf_config_free(c);
        cf_error_clear(&err);
    }
    header(ONE("\"int\""));
    number(3);
    number(3);
    put("\2\2\2" SYNC, 19u);
    refused("a configuration is one record, and this block has 3");

    g_n = 0;
    put("Obj\1", 4u);
    number(2);
    text("avro.codec");
    text("deflate");
    refused("the codec 'deflate', which needs a decompressor");
    g_n = 0;
    put("Obj\1", 4u);
    number(-4); /* a block that says its size */
    {
        const size_t at = g_n;

        text("avro.codec");
        text("null");
        text("other");
        put("\4\xFF\xFE", 3u);
        text("avro.schema");
        text(ONE("\"int\""));
        text("avro.schema");
        text(ONE("\"int\""));
        {
            const size_t n = g_n - at;

            memmove(&g_doc[at + 2u], &g_doc[at], n);
            g_n = at;
            number((long)n);
            check(g_n == at + 2u, "the size is two bytes");
            g_n += n;
        }
    }
    refused("a second schema");
}

/* Every cut of a file is refused, and none reads past it. */
static void test_cuts(void) {
    size_t whole;
    size_t n;

    header(RECORD("R", FIELD("m", "{\"type\":\"map\",\"values\":\"string\"}")));
    block("\2\2k\6abc\0", 8u);
    whole = g_n;
    for (n = 0; n < whole; ++n) {
        cf_error   err = CF_ERROR_INIT;
        cf_config* c;

        g_n = n;
        c   = read_doc(&err);
        check(c == NULL, "a cut file is refused");
        cf_config_free(c);
        cf_error_clear(&err);
    }
}

/* ------------------------------------------------------------------ *
 * Limits
 * ------------------------------------------------------------------ */

static void test_types(unsigned types, const char* words) {
    static char schema[40000];
    size_t      n = 0;
    unsigned    i;

    n += (size_t)sprintf(schema, "{\"type\":\"record\",\"name\":\"R\",\"fields\":[");
    for (i = 1u; i < types; ++i) {
        n += (size_t)sprintf(&schema[n], "%s{\"name\":\"f%u\",\"type\":\"null\"}",
                             (i == 1u) ? "" : ",", i);
    }
    (void)sprintf(&schema[n], "]}");
    header(schema);
    block("", 0u);
    if (words != NULL) {
        refused(words);
    } else {
        cf_error   err = CF_ERROR_INIT;
        cf_config* c   = read_doc(&err);

        check(cf_type_of(c, "f1023") == CF_TYPE_NULL, "1024 types");
        cf_config_free(c);
        cf_error_clear(&err);
    }
}

static void test_limits(void) {
    static char deep[8 * CF_MAX_DEPTH + 8];

    test_types(1024u, NULL);
    test_types(1025u, "a schema with more than 1024 types");
    /* A record that is always inside itself takes no byte and has no end. */
    REFUSED(ONE("\"R\""), "", "nests deeper than");
    /* And 2^40 values of no byte are not walked. */
    REFUSED(ONE("{\"type\":\"array\",\"items\":\"null\"}"),
            "\x80\x80\x80\x80\x80\x80\1\0",
            "more values that take no byte than the document has bytes");
    REFUSED(ONE("{\"type\":\"array\",\"items\":" RECORD("P", "") "}"),
            "\x80\x80\x80\x80\x80\x80\1\0", "more values that take no byte");
    memset(deep, '[', sizeof deep - 1u);
    REFUSED(deep, "", "doc, the schema:1:");
}

/* ------------------------------------------------------------------ *
 * Written (W-8)
 * ------------------------------------------------------------------ */

#if CF_WITH_EMIT && CF_WITH_DOM

static char g_made[1u << 17];

/* The JSON `from` as an Avro file in g_made; its size, or 0 with the error. */
static size_t made(const char* from, size_t n, cf_error* err) {
    cf_blob in;
    cf_dom* tree;
    cf_sink out;
    cf_bool ok;

    cf_blob_mem(&in, from, n, "made");
    tree = cf_dom_read(cf_codec_by_name("json"), &in, NULL, err);
    check(tree != NULL, from);
    cf_sink_init(&out, g_made, sizeof g_made);
    ok = (tree != NULL) && cf_dom_write(tree, cf_codec_by_name("avro"), &out, err);
    cf_dom_free(tree);
    return ok ? out.len : 0u;
}

/* The JSON without the white space between its words. */
static void compact(char* s) {
    cf_bool in = CF_FALSE;
    size_t  n  = 0u;
    size_t  i;

    for (i = 0u; s[i] != '\0'; ++i) {
        if (s[i] == '"') {
            in = !in;
        }
        if (in || strchr(" \n", s[i]) == NULL) {
            s[n] = s[i];
            ++n;
        }
    }
    s[n] = '\0';
}

/* The JSON is the same after it was an Avro file. */
static void same_n(const char* json, size_t n) {
    static char back[1u << 17];
    cf_error    err  = CF_ERROR_INIT;
    size_t      size = made(json, n, &err);
    cf_dom*     tree = NULL;
    cf_blob     in;
    cf_sink     out;

    check(size != 0u, err.message);
    check(size < sizeof g_made, "there is room for it");
    cf_blob_mem(&in, g_made, size, "back");
    if (size != 0u) {
        tree = cf_dom_read(cf_codec_by_name("avro"), &in, NULL, &err);
        check(tree != NULL, err.message);
    }
    cf_sink_init(&out, back, sizeof back);
    check(tree != NULL && cf_dom_write(tree, cf_codec_by_name("json"), &out, &err),
          "and JSON again");
    back[(out.len < sizeof back) ? out.len : 0u] = '\0';
    compact(back);
    check(strlen(back) == n && memcmp(back, json, n) == 0, back);
    cf_dom_free(tree);
    cf_error_clear(&err);
}

static void same(const char* json) {
    same_n(json, strlen(json));
}

static void not_made(const char* json, const char* words) {
    cf_error err = CF_ERROR_INIT;

    check(made(json, strlen(json), &err) == 0u, json);
    has(err.message, words, words);
    cf_error_clear(&err);
}

static void has_schema(const char* json, const char* schema) {
    cf_error     err  = CF_ERROR_INIT;
    const size_t size = made(json, strlen(json), &err);
    const size_t n    = strlen(schema);
    size_t       i    = 0u;

    check(size != 0u, err.message);
    while ((i + n) < size && memcmp(&g_made[i], schema, n) != 0) {
        ++i;
    }
    check((i + n) < size, schema);
    cf_error_clear(&err);
}

static void test_written(void) {
    same("{}");
    same("{\"a\":null,\"b\":true,\"c\":false,\"d\":\"\",\"e\":\"text\"}");
    same("{\"a\":0,\"b\":-1,\"c\":63,\"d\":64,\"e\":-64,\"f\":-65,"
         "\"g\":9223372036854775807,\"h\":-9223372036854775808}");
#if CF_WITH_REAL
    same("{\"a\":1.5,\"b\":[1,2.5,3],\"c\":-0.25}");
#endif
    same("{\"t\":{},\"l\":[],\"u\":{\"v\":{\"w\":[[],[[1]]]}}}");
    /* A list of one type, of several, of nulls, and of records without a field. */
    same("{\"a\":[1,2,3],\"b\":[1,\"x\",null,true,{\"k\":1},[2]]}");
    same("{\"a\":[null,null,null],\"b\":[{},{}],\"c\":[{\"n\":null},{\"n\":null}]}");
    /* Records of other names, and of the same in another order. */
    same("{\"a\":[{\"x\":1},{\"y\":2},{\"x\":\"s\"},{\"x\":1,\"y\":2},{\"y\":2,\"x\":1}"
         "]}");
    same("{\"a\":[{\"ab\":1,\"c\":2},{\"a\":1,\"bc\":2}]}");
    /* Names that Avro has none of are keys of a map. */
    same("{\"a\":{\"x-y\":1,\"\":2,\"1\":\"t\"},\"b\":[{\"x-y\":1},{\"z\":2}]}");
    has_schema("{\"port\":1,\"on\":[true]}",
               "{\"type\":\"record\",\"name\":\"r0\",\"fields\":[{\"name\":\"port\","
               "\"type\":\"long\"},{\"name\":\"on\",\"type\":{\"type\":\"array\","
               "\"items\":\"boolean\"}}]}");
    has_schema("{\"a\":{\"x.y\":1}}", "{\"type\":\"map\",\"values\":\"long\"}");
    has_schema("{\"a\":[1,null]}", "\"items\":[\"long\",\"null\"]");
    has_schema("{\"a\":[null]}", "\"items\":[\"null\"]");
    not_made("{\"a\":{\"x-y\":1,\"z\":2,\"x-y\":3}}", "'a.x-y': it is given twice");
    not_made("{\"a\":1,\"a\":2}", "'a': it is given twice");
    not_made("{\"a-b\":1}", "the top of an Avro file is a record, whose fields' names");
    not_made("{\"\":1}", "the top of an Avro file is a record, whose fields' names");
    not_made("{\"1a\":1}", "the top of an Avro file is a record, whose fields' names");
}

/* A document is always the same file, and none is written by half. */
static void test_written_file(void) {
    static const char json[] = "{\"a\":[1,{\"b\":null}],\"c\":\"d\"}";
    static char       first[512];
    cf_error          err  = CF_ERROR_INIT;
    const size_t      n    = made(json, sizeof json - 1u, &err);
    const cf_codec*   avro = cf_codec_by_name("avro");

    check(n != 0u && n < sizeof first, "it is written");
    if (n < sizeof first) {
        memcpy(first, g_made, n);
        memset(g_made, 0, n);
        check(made(json, sizeof json - 1u, &err) == n && memcmp(first, g_made, n) == 0,
              "twice the same bytes");
    }
    check(avro->encoder == NULL && avro->encode_tree != NULL &&
              (avro->caps & CF_CODEC_WRITE) != 0u,
          "from a whole document alone");
    cf_error_clear(&err);
}

/* More shapes than a union has records, more fields than a record, and more types than
   a schema. */
static void test_written_wide(void) {
    static char           json[1u << 16];
    size_t                n = 0u;
    unsigned              i;
    unsigned              k;
    cf_error              err      = CF_ERROR_INIT;
    static const unsigned shapes[] = {15u, 16u, 17u, 40u};

    for (k = 0u; k < 4u; ++k) {
        n = (size_t)sprintf(json, "{\"a\":[");
        for (i = 0u; i < (2u * shapes[k]); ++i) {
            n += (size_t)sprintf(&json[n], "%s{\"f%u\":%u}", (i == 0u) ? "" : ",",
                                 i % shapes[k], i);
        }
        n += (size_t)sprintf(&json[n], "]}");
        same_n(json, n);
    }
    n = (size_t)sprintf(json, "{\"a\":{");
    for (i = 0u; i < 2000u; ++i) {
        n += (size_t)sprintf(&json[n], "%s\"f%u\":%u", (i == 0u) ? "" : ",", i, i);
    }
    n += (size_t)sprintf(&json[n], "}}");
    same_n(json, n);
    /* The same map with one of its names once more. */
    n -= 2u;
    n += (size_t)sprintf(&json[n], ",\"f1234\":0}}");
    check(made(json, n, &err) == 0u, "a name twice among many");
    has(err.message, "'a.f1234': it is given twice", "and it says which");
    cf_error_clear(&err);
    for (k = 1023u; k < 1025u; ++k) { /* fields, and the record itself is a type too */
        n = (size_t)sprintf(json, "{");
        for (i = 0u; i < k; ++i) {
            n += (size_t)sprintf(&json[n], "%s\"f%u\":%u", (i == 0u) ? "" : ",", i, i);
        }
        n += (size_t)sprintf(&json[n], "}");
        if (k == 1023u) {
            same_n(json, n);
        } else {
            check(made(json, n, &err) == 0u, "a type too many");
            has(err.message, "a schema of more than 1024 types", "and it says so");
            check(err.reason == CF_REASON_BUDGET, "as a limit");
        }
    }
    cf_error_clear(&err);
}

/* A build of fixed limits reads the schema's JSON, four levels for each of the
   document's, no deeper than a document. */
#if CF_DEPTH_CEILING > CF_MAX_DEPTH
#define DEEP CF_MAX_DEPTH
#else
#define DEEP (CF_MAX_DEPTH / 4)
#endif

/* As deep as a document may be, in lists, in records and in both. */
static void test_written_deep(void) {
    static char    json[32 * CF_MAX_DEPTH + 64];
    const unsigned most = (unsigned)DEEP - 1u;
    unsigned       kind;
    unsigned       i;
    size_t         n;

    for (kind = 0u; kind < 3u; ++kind) {
        n = (size_t)sprintf(json, "{\"a\":");
        for (i = 1u; i < most; ++i) {
            n += (size_t)sprintf(
                &json[n], "%s",
                (kind == 0u || (kind == 2u && (i % 2u) != 0u)) ? "[" : "{\"b\":");
        }
        json[n] = '7';
        ++n;
        for (i = most - 1u; i != 0u; --i) {
            json[n] = (kind == 0u || (kind == 2u && (i % 2u) != 0u)) ? ']' : '}';
            ++n;
        }
        n += (size_t)sprintf(&json[n], "}");
        same_n(json, n);
    }
}

#endif

int main(void) {
#if CF_WITH_EMIT && CF_WITH_DOM
    test_written();
    test_written_file();
    test_written_wide();
    test_written_deep();
#endif
    test_scalars();
    test_reals();
    test_containers();
    test_names();
    test_schema_refusals();
    test_value_refusals();
    test_container_refusals();
    test_cuts();
    test_limits();
    return cf_test_done();
}

#else

int main(void) {
    check(cf_codec_by_name("avro") == NULL, "a build without Avro has no codec of it");
    return cf_test_done();
}

#endif
