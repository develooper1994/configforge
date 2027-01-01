/*
 * test_thrift.c - Thrift by its compiler's JSON (D-264): what Apache's own library
 * writes in the two protocols (thrift_vectors.h); the freedoms of each; the refusals,
 * each at its byte; schemas that are none, or that make no sense; and what a hostile
 * document may cost.
 */

#include <configforge/cf_dom.h>
#include <configforge/cf_serialize.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if CF_WITH_THRIFT
#define SCHEMA_READS
#endif
#include "cf_test.h"
#include "schema_test.h"

#if CF_WITH_THRIFT

#include "thrift_vectors.h"

#define BINARY CF_SCHEMA_THRIFT_BINARY
#define COMPACT CF_SCHEMA_THRIFT_COMPACT

static cf_codec_schema g_s[4];
static cf_codec        g_b;      /* All, in the binary protocol */
static cf_codec        g_c;      /* and in the compact one */
static cf_codec        g_b_skip; /* and those that pass over what they do not have */
static cf_codec        g_c_skip;

static void codecs(void) {
    cf_error err = CF_ERROR_INIT;

    g_s[0]         = named(BINARY, tv_schema, sizeof tv_schema, "All");
    g_s[1]         = named(COMPACT, tv_schema, sizeof tv_schema, "All");
    g_s[2]         = g_s[0];
    g_s[3]         = g_s[1];
    g_s[2].unknown = CF_SCHEMA_UNKNOWN_SKIP;
    g_s[3].unknown = CF_SCHEMA_UNKNOWN_SKIP;
    check(cf_schema_codec(&g_b, &g_s[0], &err), err.message);
    check(cf_schema_codec(&g_c, &g_s[1], &err), err.message);
    check(cf_schema_codec(&g_b_skip, &g_s[2], &err), err.message);
    check(cf_schema_codec(&g_c_skip, &g_s[3], &err), err.message);
    cf_error_clear(&err);
}

static void one_vector(const cf_codec* c, const unsigned char* p, size_t n,
                       const char* const* is) {
    cf_error err = CF_ERROR_INIT;
    size_t   k;

    says(c, p, n, is);
    for (k = 0; k < n; ++k) {
        check(!read_by(c, p, k, &err), "a struct that was cut");
        check(err.reason == CF_REASON_TRUNCATED || err.reason == CF_REASON_EMPTY,
              err.message);
    }
    cf_error_clear(&err);
}

static void test_vectors(void) {
    size_t i;

    for (i = 0; i < sizeof tv_vectors / sizeof tv_vectors[0]; ++i) {
        const tv_vector* v = &tv_vectors[i];

#if !CF_WITH_REAL
        if (i < 2) {
            continue; /* which have reals */
        }
#endif
        one_vector(&g_b, v->binary, v->nbinary, v->is);
        one_vector(&g_c, v->compact, v->ncompact, v->is);
    }
}

#if CF_WITH_DOM && CF_WITH_EMIT
static char g_to[4096];

/* What `from` reads in `p`, written by `c`: `want`, or the words of the refusal. */
static void written(const cf_codec* from, const cf_codec* c, const char* p, size_t n,
                    const char* want, size_t want_n, const char* words) {
    cf_error err = CF_ERROR_INIT;
    cf_blob  in;
    cf_sink  out;
    cf_dom*  tree;

    memset(&in, 0, sizeof in);
    in.p    = p;
    in.n    = n;
    in.name = "<in>";
    cf_sink_init(&out, g_to, sizeof g_to);
    tree = cf_dom_read(from, &in, NULL, &err);
    check(tree != NULL, err.message);
    if (words == NULL) {
        check(cf_dom_write(tree, c, &out, &err), err.message);
        check(want != NULL && out.len == want_n && memcmp(g_to, want, want_n) == 0,
              "the bytes");
    } else {
        check(!cf_dom_write(tree, c, &out, &err), words);
        has(err.message, words, words);
        check(out.len == 0u, "nothing is written of what is refused");
    }
    cf_dom_free(tree);
    cf_error_clear(&err);
}

/* Each of Apache's structs, in its own protocol and from the other one. */
static void test_written(void) {
    size_t i;

    for (i = 0; i < sizeof tv_vectors / sizeof tv_vectors[0]; ++i) {
        const tv_vector* v = &tv_vectors[i];
        const char*      b = (const char*)v->binary;
        const char*      c = (const char*)v->compact;

        written(&g_b, &g_b, b, v->nbinary, b, v->nbinary, NULL);
        written(&g_c, &g_c, c, v->ncompact, c, v->ncompact, NULL);
        written(&g_c, &g_b, c, v->ncompact, b, v->nbinary, NULL);
        written(&g_b, &g_c, b, v->nbinary, c, v->ncompact, NULL);
    }
}

#if CF_WITH_JSON
#define GIVES(c, json, bytes)                                                          \
    written(cf_codec_by_name("json"), c, json, strlen(json), bytes,                    \
            sizeof(bytes) - 1u, NULL)
#define NOT(json, words)                                                               \
    written(cf_codec_by_name("json"), &g_b, json, strlen(json), NULL, 0u, words);      \
    written(cf_codec_by_name("json"), &g_c, json, strlen(json), NULL, 0u, words)

static void test_from_json(void) {
    /* By number, whatever the order; a null is not there. */
    GIVES(&g_b, "{\"i8\": -1, \"b\": true, \"s\": null}",
          "\x02\x00\x01\x01\x03\x00\x02\xFF\x00");
    GIVES(&g_c, "{\"i8\": -1, \"b\": true, \"s\": null}", "\x11\x13\xFF\x00");
    GIVES(&g_c, "{\"b\": false, \"last\": 1}", "\x12\x05\xD8\x04\x02\x00");
    GIVES(&g_c, "{\"level\": \"LOST\"}", "\x85\x03\x00");
    GIVES(&g_c, "{\"level\": 77}", "\x85\x9A\x01\x00");
    GIVES(&g_c, "{\"counts\": {}}", "\xDB\x00\x00");
    GIVES(&g_b, "{\"counts\": {}}", "\x0D\x00\x0D\x0B\x08\x00\x00\x00\x00\x00");
    GIVES(&g_c, "{\"by_level\": {\"WARN\": 1, \"-9\": 2}}",
          "\x0B\x20\x02\x53\x0A\x01\x11\x02\x00");
    GIVES(&g_c, "{}", "\x00");

    NOT("{\"nope\": 1}", "'nope': the schema has no field of that name here");
    NOT("{\"b\": 1}", "'b': its type is a boolean");
    NOT("{\"b\": []}", "'b': a table or a list, and its type is a single value");
    NOT("{\"i8\": 128}", "'i8': a number past the bits of its type");
    NOT("{\"i16\": -32769}", "'i16': a number past");
    NOT("{\"i32\": 2147483648}", "'i32': a number past");
    NOT("{\"i32\": \"1\"}", "'i32': its type is a whole number");
    NOT("{\"s\": 1}", "'s': its type is a text");
    NOT("{\"d\": true}", "'d': ");
    NOT("{\"level\": \"LOUD\"}", "'level': no value of its enum has that name");
    NOT("{\"raw\": \"x\"}", "'raw': bytes, which a configuration has no type for");
    NOT("{\"texts\": [\"a\", null]}", "'texts[1]': its type is a text");
    NOT("{\"texts\": {}}", "'texts': its type is a list");
    NOT("{\"counts\": []}", "'counts': its type is a map");
    NOT("{\"counts\": {\"a\": 1, \"b\": 2, \"a\": 3}}",
        "'counts.a': it is given twice");
    NOT("{\"by_id\": {\"1\": {\"n\": []}}}", "'by_id.1.n': a table or a list");
    NOT("{\"by_id\": {\"01\": {}}}", "'by_id.01': a map's key that is no whole number");
    NOT("{\"by_id\": {\"32768\": {}}}", "'by_id.32768': a number past");
    NOT("{\"by_flag\": {\"yes\": \"\"}}", "'by_flag.yes': a map's key that is neither");
    NOT("{\"by_level\": {\"LOUD\": 1}}", "'by_level.LOUD': a map's key that is no");
    NOT("{\"choice\": {}}", "'choice': a union has one field and no other");
    NOT("{\"choice\": {\"name\": \"a\", \"number\": 1}}", "'choice': a union has one");
    NOT("{\"rule\": {}}", "'rule': it has to have 'path'");
    NOT("{\"rule\": 1}", "'rule': its type is a struct");
    NOT("{\"grid\": [[1], [2, \"\"]]}", "'grid[1][1]': its type is a whole number");
}

/* A UUID, which no struct above has. */
static void test_uuid_written(void) {
    static const char schema[] =
        "{\"structs\": [{\"name\": \"U\", \"fields\": ["
        "{\"key\": 1, \"name\": \"id\", \"typeId\": \"uuid\"},"
        "{\"key\": 2, \"name\": \"of\", \"typeId\": \"map\", \"type\": "
        "{\"typeId\": \"map\", \"keyTypeId\": \"uuid\", \"valueTypeId\": \"i8\"}}]}]}";
#define U_TEXT "00112233-4455-6677-8899-aabbccddeeff"
#define U_BYTES "\x00\x11\x22\x33\x44\x55\x66\x77\x88\x99\xAA\xBB\xCC\xDD\xEE\xFF"
    cf_codec_schema          s    = named(COMPACT, schema, sizeof schema - 1u, "U");
    cf_error                 err  = CF_ERROR_INIT;
    const cf_codec*          json = cf_codec_by_name("json");
    cf_codec                 c;
    size_t                   i;
    static const char* const bad[] = {
        "{\"id\": \"\"}", "{\"id\": \"0011223344556677-8899-aabbccddeeff00\"}",
        "{\"id\": \"00112233-4455-6677-8899-aabbccddeefg\"}", "{\"id\": 1}",
        "{\"of\": {\"x\": 1}}"};

    check(cf_schema_codec(&c, &s, &err), err.message);
    GIVES(&c, "{\"id\": \"" U_TEXT "\", \"of\": {\"" U_TEXT "\": 3}}",
          "\x1D" U_BYTES "\x1B\x01\xD3" U_BYTES "\x03\x00");
    for (i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        written(json, &c, bad[i], strlen(bad[i]), NULL, 0u, "its type is a UUID");
    }
    cf_error_clear(&err);
}
#endif
#endif

/* A number of the compact protocol that takes more than eight bytes, whose bits beside
   the first byte's are 0. */
static void test_long_varint(void) {
    static const char two62[] = "\x56\x80\x80\x80\x80\x80\x80\x80\x80\x80\x01\x00";
    static const char least[] = "\x56\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\x01\x00";

    reads(&g_c, two62, sizeof two62 - 1u, "i64=4611686018427387904\n");
    reads(&g_c, least, sizeof least - 1u, "i64=-9223372036854775808\n");
}

/* A struct may be written in more ways than one. */
static void test_freedoms(void) {
    READS(&g_b, "\x00", "{}\n");
    READS(&g_c, "\x00", "{}\n");
    /* fields in any order */
    READS(&g_b,
          "\x08\x00\x04\x00\x00\x00\x07\x02\x00\x01\x01\x0B\x00\x07\x00\x00\x00"
          "\x01s\x00",
          "i32=7\nb=true\ns=s\n");
    /* and in the compact protocol by their numbers when they fall, or are far */
    READS(&g_c, "\x45\x0E\x01\x02\x68\x01s\x00", "i32=7\nb=true\ns=s\n");
    READS(&g_c, "\x05\xD8\x04\x02\x05\xFE\xFF\x03\x01\x00", "last=1\nmost=-1\n");
    /* a number in more bytes than it needs */
    READS(&g_c, "\x45\x8E\x80\x00\x00", "i32=7\n");
    /* a list whose size has a byte of its own; booleans by either number */
    READS(&g_c, "\xA9\xF8\x00\x00", "texts/{}\n");
    READS(&g_c, "\xB9\x21\x01\x02\x00", "flags/0=true\nflags/1=false\n");
    READS(&g_c, "\xB9\x22\x01\x02\x00", "flags/0=true\nflags/1=false\n");
    READS(&g_c, "\xB9\x21\x01\x00\x00", "flags/0=true\nflags/1=false\n");
    /* a map of nothing does not say its types; in the binary protocol it does */
    READS(&g_c, "\xDB\x00\x00", "counts/{}\n");
    READS(&g_b, "\x0D\x00\x0D\x0B\x08\x00\x00\x00\x00\x00", "counts/{}\n");
}

/* What a schema of today does not have, of every type. */
static void test_unknown(void) {
    static const char binary[] =
        "\x02\x01\x00\x01\x03\x01\x01\x07\x06\x01\x02\x00\x07\x08\x01\x03\x00\x00\x00"
        "\x07"
        "\x0A\x01\x04\x00\x00\x00\x00\x00\x00\x00\x07"
        "\x04\x01\x05\x00\x00\x00\x00\x00\x00\x00\x00\x0B\x01\x06\x00\x00\x00\x02\xFF"
        "\xFE"
        "\x10\x01\x07\x00\x01\x02\x03\x04\x05\x06\x07\x08\x09\x0A\x0B\x0C\x0D\x0E\x0F"
        "\x0C\x01\x08\x08\x00\x01\x00\x00\x00\x01\x00"
        "\x0F\x01\x09\x0F\x00\x00\x00\x02\x03\x00\x00\x00\x01\x05\x02\x00\x00\x00\x00"
        "\x0D\x01\x0A\x0E\x0C\x00\x00\x00\x01\x08\x00\x00\x00\x01\x00\x00\x00\x01"
        "\x02\x00\x02\x01\x00"
        "\x08\x00\x04\x00\x00\x00\x07\x00";
    static const char compact[] =
        "\x01\x80\x04\x12\x13\x07\x14\x0E\x15\x0E\x16\x0E"
        "\x17\x00\x00\x00\x00\x00\x00\x00\x00\x18\x02\xFF\xFE"
        "\x1D\x00\x01\x02\x03\x04\x05\x06\x07\x08\x09\x0A\x0B\x0C\x0D\x0E\x0F"
        "\x1C\x15\x02\x00\x19\x29\x13\x05\x01"
        "\x1B\x01\xAC\x15\x02\x21\x00"
        "\x1B\x00\x05\x08\x0E\x00";

    READS(&g_b_skip, binary, "i32=7\n");
    READS(&g_c_skip, compact, "i32=7\n");
    REFUSED(&g_b, binary,
            "doc, byte 0: a field numbered 256, which the struct 'All' does not have");
    REFUSED(&g_c, compact,
            "doc, byte 0: a field numbered 256, which the struct 'All' does not have");
    REFUSED(&g_c_skip, "\x0B\x80\x04\x01\x50\x01\x01\x00", "no type numbered 0");
    REFUSED(&g_c_skip, "\x08\x80\x04\x05\x01", "a length of 5 bytes");
    REFUSED(&g_b_skip, "\x10\x01\x00\x01", "a length of 16 bytes");
}

static void test_refusals(void) {
    REFUSED(&g_b, "", "doc: the document is empty");
    REFUSED(&g_b, "\x00\x00", "byte 1: ");
    REFUSED(&g_b, "\x80\x01\x00\x02", "byte 0: Thrift has no type numbered 128");
    REFUSED(&g_b, "\x07\x00\x01", "Thrift has no type numbered 7");
    REFUSED(&g_c, "\x1E", "Thrift has no type numbered 14");
    REFUSED(&g_c, "\x10", "Thrift has no type numbered 0");
    REFUSED(&g_b, "\x02\x00\x01\x02", "byte 3: a boolean of 2");
    REFUSED(&g_c, "\xB9\x11\x03", "byte 2: a boolean of 3");
    REFUSED(&g_b, "\x08\x00\x01\x00\x00\x00\x01",
            "byte 0: the field 'b' of another type than the schema's");
    REFUSED(&g_c, "\x45\x02\x05\x08\x02\x00", "byte 2: the field 'i32' a second time");
    REFUSED(&g_c, "\x35\x02", "the field 'i16' of another type");
    REFUSED(&g_c, "\x34\x80\x80\x04",
            "byte 1: an integer past the bits of its type, which "
            "are 16");
    REFUSED(&g_c, "\x45\x80\x80\x80\x80\x10", "which are 32");
    REFUSED(&g_c, "\x56\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\x02", "past 64 bits");
    REFUSED(&g_c, "\x05\x80\x80\x04", "which are 16"); /* a field's number */
    REFUSED(&g_c, "\x05\xFE\xFF\x03\x02\x15\x02", "a field's number past 16 bits");
    REFUSED(&g_b, "\x0B\x00\x07\xFF\xFF\xFF\xFF", "a size that is negative");
    REFUSED(&g_c, "\x78\xFF\xFF\xFF\xFF\x0F", "a size that is negative, or past 31");
    REFUSED(&g_b, "\x0B\x00\x07\x00\x00\x00\x02\xFF\xFE\x00",
            "byte 3: a string that is not");
    REFUSED(&g_b, "\x0B\x00\x15\x00\x00\x00\x01x\x00",
            "byte 3: bytes, which a configuration has no type for");
    REFUSED(&g_b, "\x0F\x00\x0A\x08\x00\x00\x00\x00\x00",
            "byte 3: elements of another type than the schema's");
    REFUSED(&g_b, "\x0D\x00\x0D\x08\x08\x00\x00\x00\x00\x00",
            "elements of another type");
    REFUSED(&g_b, "\x0F\x00\x0A\x0B\x7F\xFF\xFF\xFF",
            "byte 3: a length of 2147483647 elements, 0 bytes are left");
    REFUSED(&g_c, "\xDB\xFF\xFF\xFF\xFF\x07\x85",
            "2147483647 entries, 0 bytes are left");
    /* a union has one field, and a struct what it has to have */
    REFUSED(&g_b, "\x0C\x00\x12\x00\x00",
            "byte 3: the union 'Choice', which has one field");
    REFUSED(
        &g_b,
        "\x0C\x00\x12\x08\x00\x02\x00\x00\x00\x01\x0B\x00\x01\x00\x00\x00\x00\x00\x00",
        "the union 'Choice', which has one field");
    REFUSED(&g_b, "\x0C\x00\x13\x00\x00",
            "byte 3: a struct without 'path', which it has to have");
}

/* A list of structs, whose bits of what they have are kept while they are open, and a
   document that says a great many names in a few bytes. */
static void test_costs(void) {
    static const char schema[] =
        "{\"structs\":[{\"name\":\"N\",\"fields\":["
        "{\"key\":1,\"name\":\"in\",\"typeId\":\"list\",\"type\":{\"typeId\":\"list\","
        "\"elemTypeId\":\"struct\",\"elemType\":{\"typeId\":\"struct\",\"class\":\"N\"}"
        "}},"
        "{\"key\":2,\"typeId\":\"bool\",\"name\":\""
        "a_name_of_some_length_which_the_document_says_with_one_byte_and_as_often_as_"
        "it_"
        "likes_so_that_what_it_makes_is_many_times_its_own_size_in_every_tree\"}]}]}";
    static unsigned char doc[240000];
    cf_codec_schema      s   = named(COMPACT, schema, sizeof schema - 1u, "N");
    cf_error             err = CF_ERROR_INIT;
    cf_codec             c;
    size_t               n = 0;

    check(cf_schema_codec(&c, &s, &err), err.message);
    READS(
        &c, "\x19\x2C\x19\x1C\x00\x00\x21\x00\x00",
        "in/0/in/0/{}\nin/1/"
        "a_name_of_some_length_which_the_document_says_with_one_byte_"
        "and_as_often_as_it_likes_so_that_what_it_makes_is_many_times_its_own_size_in_"
        "every_tree=true\n");
    doc[n++] = 0x19;
    doc[n++] = 0xFC;
    doc[n++] = 0xB0; /* 110,000 of them */
    doc[n++] = 0xDB;
    doc[n++] = 0x06;
    while (n < 5u + 2u * 110000u) {
        doc[n++] = 0x21;
        doc[n++] = 0x00;
    }
    doc[n++] = 0x00;
    check(!read_by(&c, doc, n, &err), "names of more bytes than a document may make");
    has(err.message, "strings shared to more bytes than", "and says so");

    for (n = 0; n + 1u < 200u; n += 2u) {
        doc[n]      = 0x19;
        doc[n + 1u] = 0x1C;
    }
    check(!read_by(&c, doc, n, &err), "a hundred deep");
    has(err.message, "nests deeper than", "and says so");
    s.unknown = CF_SCHEMA_UNKNOWN_SKIP;
    check(cf_schema_codec(&c, &s, &err), err.message);
    doc[0] = 0x39; /* and in a field that is passed over */
    check(!read_by(&c, doc, n, &err), "a hundred deep");
    has(err.message, "nests deeper than", "and says so");
    cf_error_clear(&err);
}

/* ------------------------------------------------------------------ *
 * Schemas
 * ------------------------------------------------------------------ */

/* A schema that is one, whose struct cannot be read by: the first document says so. */
static void senseless(const char* structs, const char* words) {
    static char     text[2048];
    cf_codec_schema s;
    cf_error        err = CF_ERROR_INIT;
    cf_codec        c;

    sprintf(text, "{\"enums\":[{\"name\":\"E\",\"members\":[]}],\"structs\":[%s]}",
            structs);
    s = named(COMPACT, text, strlen(text), "M");
    check(cf_schema_codec(&c, &s, &err), err.message);
    check(!read_by(&c, "\x15\x02\x00", 3u, &err), words);
    has(err.message, words, words);
    has(err.message, "schema 'settings'", "it is the schema's fault");
    check(err.code == CF_E_DEFINITION, "and the program's");
    cf_error_clear(&err);
}

/* A schema in which no struct has a field. */
static void test_no_fields(void) {
    static const char schema[] = "{\"structs\":[{\"name\":\"M\",\"fields\":[]}]}";
    cf_codec_schema   s        = named(COMPACT, schema, sizeof schema - 1u, "M");
    cf_error          err      = CF_ERROR_INIT;
    cf_codec          c;

    check(cf_schema_codec(&c, &s, &err), err.message);
    READS(&c, "\x00", "{}\n");
    REFUSED(&c, "\x15\x02\x00", "a field numbered 1");
    cf_error_clear(&err);
}

#define M(fields) "{\"name\":\"M\",\"fields\":[" fields "]}"

/* How many bytes the loops over a schema's bytes go on by: every one, or a
   sample of them under Mull, where the test runs once a mutant. */
static size_t step(void) {
    return getenv("CF_UNDER_MUTATION") != NULL ? 17u : 1u;
}

static void test_schemas(void) {
    static const char* const cut[] = {
        "",
        " ",
        "[]",
        "{",
        "{\"structs\":[{\"name\":\"M\"}]",
        "\"",
        "{]]",
        "{\"structs\\",
        "{\"structs\":[{\"name\":\"M\"}]}}",
    };
    static const char* const without[] = {
        "{}",
        "{\"structs\":[]}",
        "{\"structs\":[{\"name\":\"N\"}]}",
        "{\"structs\":[{\"doc\":\"M\"}],\"name\":\"M\"}",
        "{\"enums\":[{\"name\":\"M\"}],\"structs\":[{\"fields\":[{\"name\":\"M\"}]}]}",
        "{\"structs\":[{\"name\":\"\\u004D\"}]}",
    };
    cf_codec_schema s;
    cf_error        err = CF_ERROR_INIT;
    cf_codec        c;
    size_t          i;

    s = named(BINARY, tv_schema, sizeof tv_schema, "Level"); /* an enum */
    no_codec(&s, CF_E_DEFINITION, "it does not define the struct 'Level'");
    for (i = 1; i < sizeof cut / sizeof cut[0]; ++i) {
        s = named(COMPACT, cut[i], strlen(cut[i]), "M");
        no_codec(&s, CF_E_DEFINITION, "this is no JSON object, whole");
    }
    for (i = 0; i < sizeof without / sizeof without[0]; ++i) {
        s = named(COMPACT, without[i], strlen(without[i]), "M");
        no_codec(&s, CF_E_DEFINITION, "it does not define the struct 'M'");
    }
    for (i = 1; i + 2u < sizeof tv_schema; i += step()) { /* whose end is a line's */
        s = named(BINARY, tv_schema, i, "All");
        check(!cf_schema_codec(&c, &s, &err), "a schema that was cut");
    }
    cf_error_clear(&err);

    senseless(M("{\"key\":1,\"typeId\":\"i32\"}"), "'M': a field without a name or");
    senseless(M("{\"name\":\"a\",\"typeId\":\"i32\"}"), "a field without a name or");
    senseless(M("{\"key\":1,\"name\":\"a\"}"), "a field without a type");
    senseless(M("{\"key\":1,\"name\":\"a\",\"typeId\":\"i128\"}"),
              "a type that Thrift does not have");
    senseless(M("{\"key\":1,\"name\":\"a\",\"typeId\":\"i32\",\"type\":{\"typeId\":"
                "\"i64\"}}"),
              "or that is two");
    senseless(M("{\"key\":\"1\",\"name\":\"a\",\"typeId\":\"i32\"}"),
              "that is no integer");
    senseless(M("{\"key\":1,\"name\":7,\"typeId\":\"i32\"}"), "a name that is no text");
    senseless(
        M("{\"key\":1,\"name\":\"a\",\"typeId\":\"i32\"},{\"key\":1,\"name\":\"b\","
          "\"typeId\":\"i32\"}"),
        "'M': two fields of one number");
    senseless(
        M("{\"key\":1,\"name\":\"a\",\"typeId\":\"i32\"},{\"key\":2,\"name\":\"a\","
          "\"typeId\":\"i32\"}"),
        "'M': two fields of one name");
    senseless(M("") "," M(""), "'M': a name that the schema defines twice");
    senseless(M("") ",{\"fields\":[]}", "a struct or an enum without a name");
    senseless(M("{\"key\":1,\"name\":\"a\",\"typeId\":\"enum\",\"type\":{\"typeId\":"
                "\"enum\",\"class\":\"other.E\"}}"),
              "'other.E': a type that the schema does not define; `thrift --gen "
              "json:merge`");
    senseless(M("{\"key\":1 \"name\":\"a\"}"), "schema 'settings'");
}

/* A UUID, which Thrift 0.17 has and few of its libraries write; the numbers of a schema
   in any order; a struct in itself; and an enum's number without a name. */
static void test_types(void) {
    static const char schema[] =
        "{\"enums\":[{\"name\":\"E\",\"members\":[{\"name\":\"B\",\"value\":9},"
        "{\"name\":\"A\",\"value\":-9}]}],\"structs\":[{\"name\":\"M\",\"fields\":["
        "{\"key\":9,\"name\":\"id\",\"typeId\":\"uuid\"},"
        "{\"key\":3,\"name\":\"by\",\"typeId\":\"map\",\"type\":{\"typeId\":\"map\","
        "\"keyTypeId\":\"uuid\",\"valueTypeId\":\"uuid\"}},"
        "{\"key\":2,\"name\":\"e\",\"typeId\":\"enum\",\"type\":{\"class\":\"E\"}},"
        "{\"key\":1,\"name\":\"m\",\"typeId\":\"struct\",\"type\":{\"class\":\"M\"}},"
        "{\"key\":4,\"name\":\"odd\",\"typeId\":\"map\",\"type\":{\"keyTypeId\":"
        "\"double\",\"valueTypeId\":\"bool\"}},"
        "{\"key\":5,\"name\":\"none\",\"typeId\":\"list\"}]}]}";
    cf_codec_schema s   = named(COMPACT, schema, sizeof schema - 1u, "M");
    cf_error        err = CF_ERROR_INIT;
    cf_codec        c;

    check(cf_schema_codec(&c, &s, &err), err.message);
    READS(&c,
          "\x9D\x00\x11\x22\x33\x44\x55\x66\x77\x88\x99\xAA\xBB\xCC\xDD\xEE\xFF\x00",
          "id=00112233-4455-6677-8899-aabbccddeeff\n");
    READS(&c,
          "\x3B\x01\xDD\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x01"
          "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x02\x00",
          "by/00000000-0000-0000-0000-000000000001="
          "00000000-0000-0000-0000-000000000002\n");
    READS(&c, "\x25\x12\x00", "e=B\n");
    READS(&c, "\x1C\x1C\x25\x11\x00\x00\x00", "m/m/e=A\n");
    READS(&c, "\x25\x10\x00", "e=8\n");
    REFUSED(&c, "\x4B\x01\x71\x00\x00\x00\x00\x00\x00\x00\x00\x01\x00",
            "byte 3: a map's key that is no text");
    REFUSED(&c, "\x59\x05\x00", "a list, a set or a map of no type");
    cf_error_clear(&err);
}

/* A sink that lends nothing is told so. */
static void test_no_storage(void) {
    starved(&g_c, "\x45\x0E\x9B\x00\x00", 5u, 5);
}

/* As a configuration's document, with the program's default for what is not there. */
static void test_config(void) {
    static const char doc[] = "\x78\x04host\x15\x0A\x5B\x01\x85\x01x\x04\x00";
    cf_builder*       b     = cf_build(NULL);
    cf_error          err   = CF_ERROR_INIT;
    cf_config*        c;

    cf_builder_int(b, "i32", 42, 0, 100, 0u);
    check(cf_builder_codec(b, &g_c), "the codec joins the builder");
    cf_builder_document(b, "doc", CF_RANK_USER_FILE, doc, sizeof doc - 1u, "settings",
                        0);
    c = cf_builder_create(b, &err);
    check(c != NULL, err.message);
    check_text(cf_get_text(c, "s", ""), "host", "a string");
    check_text(cf_get_text(c, "level", ""), "WARN", "an enum");
    check(cf_get_int(c, "counts.x", 0) == 2, "an entry of a map");
    check(cf_get_int(c, "i32", 0) == 42,
          "a field that is not there is the program's default");
    cf_config_free(c);
    cf_error_clear(&err);
}

#else

static void test_without(void) {
    cf_codec_schema s = named(CF_SCHEMA_THRIFT_BINARY, "{}", 2u, "M");

    no_codec(&s, CF_E_CAPABILITY, "compiled without CF_WITH_THRIFT");
    s.kind = CF_SCHEMA_THRIFT_COMPACT;
    no_codec(&s, CF_E_CAPABILITY, "compiled without CF_WITH_THRIFT");
}

#endif /* CF_WITH_THRIFT */

int main(void) {
#if CF_WITH_THRIFT
    codecs();
    test_vectors();
#if CF_WITH_DOM && CF_WITH_EMIT
    test_written();
#if CF_WITH_JSON
    test_from_json();
    test_uuid_written();
#endif
#endif
    test_freedoms();
    test_long_varint();
    test_unknown();
    test_refusals();
    test_costs();
    test_schemas();
    test_types();
    test_no_fields();
    test_no_storage();
    test_config();
#else
    test_without();
#endif
    return cf_test_done();
}
