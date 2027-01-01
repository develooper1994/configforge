/*
 * test_flatbuffers.c - FlatBuffers by a binary schema (D-265): what flatc writes of
 * JSON (flatbuffers_vectors.h); buffers laid out by hand; the refusals, each at its
 * byte; schemas that are none; and what a hostile buffer may cost.
 */

#include <configforge/cf_build_options.h>
#if CF_WITH_DOM
#include <configforge/cf_dom.h>
#endif
#include <configforge/cf_serialize.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if CF_WITH_FLATBUFFERS
#define SCHEMA_READS
#endif
#include "cf_test.h"
#include "schema_test.h"

#if CF_WITH_FLATBUFFERS

#include "flatbuffers_vectors.h"

enum { ALL, ALL_SKIP, NODE, OLD, OLD_SKIP, HOLDER, HOLDER_SKIP, RULE, HOLDS, TOPS };

static cf_codec_schema g_s[TOPS];
static cf_codec        g_c[TOPS];

static void codecs(void) {
    static const char* const top[TOPS] = {"app.All",    "app.All",  "app.Node",
                                          "app.Old",    "app.Old",  "app.Holder",
                                          "app.Holder", "app.Rule", "app.Holds"};
    cf_error                 err       = CF_ERROR_INIT;
    int                      i;

    for (i = 0; i < TOPS; ++i) {
        g_s[i] = named(CF_SCHEMA_FLATBUFFERS, fv_schema, sizeof fv_schema, top[i]);
        if (i == ALL_SKIP || i == OLD_SKIP || i == HOLDER_SKIP) {
            g_s[i].unknown = CF_SCHEMA_UNKNOWN_SKIP;
        }
        check(cf_schema_codec(&g_c[i], &g_s[i], &err), err.message);
    }
    cf_error_clear(&err);
}

static void test_vectors(void) {
    size_t i;

    for (i = 0; i < sizeof fv_vectors / sizeof fv_vectors[0]; ++i) {
        const fv_vector* v   = &fv_vectors[i];
        cf_error         err = CF_ERROR_INIT;
        size_t           k;

#if CF_WITH_REAL
        says(&g_c[ALL], v->p, v->n, v->is);
        says(&g_c[ALL_SKIP], v->p, v->n, v->is);
#endif
        /* The last eight bytes may be of no part. */
        for (k = 0; k + 8u < v->n; ++k) {
            check(!read_by(&g_c[ALL], v->p, k, &err), "a buffer that was cut");
            check(err.reason != 0 && err.message[0] != '\0', "and why");
        }
        cf_error_clear(&err);
    }
}

/* A later writer's table, read by the schema of before. */
static void test_unknown(void) {
    refused(&g_c[OLD], fv_new, sizeof fv_new,
            "a field numbered 1, which the table 'app.Old' does not have");
    says(&g_c[OLD_SKIP], fv_new, sizeof fv_new, fv_new_is);
}

/* A table that has its list of fields before it, at byte 4, and is at byte `at`. */
#define AT(at) "" at "\x00\x00\x00"

/* Node: { in: [Node], yes: bool } */
static void test_by_hand(void) {
    /* a list of fields that is shorter than the table has fields; one of none */
    READS(&g_c[NODE], AT("\x08") "\x04\x00\x04\x00\x04\x00\x00\x00", "{}\n");
    READS(&g_c[NODE],
          AT("\x0C") "\x08\x00\x08\x00\x00\x00\x04\x00\x08\x00\x00\x00\x01\x00\x00\x00",
          "yes=true\n");
    /* the list after the table: a negative distance */
    READS(&g_c[NODE],
          AT("\x04") "\xF8\xFF\xFF\xFF\x01\x00\x00\x00\x08\x00\x08\x00\x00\x00\x04\x00",
          "yes=true\n");
    /* a list of nothing */
    READS(&g_c[NODE],
          AT("\x0C") "\x06\x00\x08\x00\x04\x00\x00\x00\x08\x00\x00\x00\x04\x00\x00\x00"
                     "\x00\x00\x00\x00",
          "in/{}\n");
    /* bytes that no offset leads to are not looked at */
    READS(&g_c[NODE],
          AT("\x0C") "\x08\x00\x08\x00\x00\x00\x04\x00\x08\x00\x00\x00\x01"
                     "and what is after it",
          "yes=true\n");
}

static void test_refusals(void) {
    REFUSED(&g_c[NODE], "", "doc: the document is empty");
    REFUSED(&g_c[NODE], "\x04\x00", "byte 0: the document ends inside the offset");
    REFUSED(&g_c[NODE], "\x00\x00\x00\x00", "byte 0: an offset to no place in it");
    REFUSED(&g_c[NODE], "\x04\x00\x00\x00", "byte 0: an offset to no place in it");
    REFUSED(&g_c[NODE], "\xFF\xFF\xFF\xFF\x00\x00\x00\x00", "an offset to no place");
    REFUSED(&g_c[NODE], "\x04\x00\x00\x00\x00", "byte 4: a table that is not whole");
    /* its list before the start, after the end, of an odd size, of a size past it */
    REFUSED(&g_c[NODE], "\x04\x00\x00\x00\x05\x00\x00\x00",
            "a table that is not whole");
    REFUSED(&g_c[NODE], "\x04\x00\x00\x00\xFC\xFF\xFF\xFF",
            "a table that is not whole");
    REFUSED(&g_c[NODE], AT("\x0C") "\x05\x00\x04\x00\x00\x00\x00\x00\x08\x00\x00\x00",
            "byte 12: a table that is not whole");
    REFUSED(&g_c[NODE], AT("\x0C") "\x40\x00\x04\x00\x00\x00\x00\x00\x08\x00\x00\x00",
            "byte 12: a table that is not whole");
    REFUSED(&g_c[NODE], AT("\x0C") "\x08\x00\x09\x00\x00\x00\x04\x00\x08\x00\x00\x00",
            "byte 12: a table that is not whole");
    /* a field past its table, or in the place of its head */
    REFUSED(
        &g_c[NODE],
        AT("\x0C") "\x08\x00\x08\x00\x00\x00\x08\x00\x08\x00\x00\x00\x01\x00\x00\x00",
        "byte 12: a field that is not in its table");
    REFUSED(&g_c[NODE],
            AT("\x0C") "\x08\x00\x08\x00\x00\x00\x02\x00\x08\x00\x00\x00\x01"
                       "\x00\x00\x00",
            "byte 12: a field that is not in its table");
    REFUSED(&g_c[NODE],
            AT("\x0C") "\x08\x00\x08\x00\x00\x00\x04\x00\x08\x00\x00\x00\x02"
                       "\x00\x00\x00",
            "byte 16: a boolean of 2");
    /* more elements than there are bytes for */
    REFUSED(
        &g_c[NODE],
        AT("\x0C") "\x06\x00\x08\x00\x04\x00\x00\x00\x08\x00\x00\x00\x04\x00\x00\x00"
                   "\x02\x00\x00\x00\x00\x00\x00\x00",
        "byte 20: a vector of more elements than there are bytes for");
    REFUSED(
        &g_c[NODE],
        AT("\x0C") "\x06\x00\x08\x00\x04\x00\x00\x00\x08\x00\x00\x00\x03\x00\x00\x00"
                   "\x00\x00",
        "byte 19: a vector that is not whole");
    /* a string's zero, its bytes, and a field that has to be there: Rule.path */
    REFUSED(
        &g_c[RULE],
        AT("\x0C") "\x06\x00\x08\x00\x04\x00\x00\x00\x08\x00\x00\x00\x04\x00\x00\x00"
                   "\x02\x00\x00\x00/x",
        "byte 20: a string without the zero after it");
    REFUSED(
        &g_c[RULE],
        AT("\x0C") "\x06\x00\x08\x00\x04\x00\x00\x00\x08\x00\x00\x00\x04\x00\x00\x00"
                   "\x01\x00\x00\x00/x",
        "byte 20: a string without the zero after it");
    REFUSED(
        &g_c[RULE],
        AT("\x0C") "\x06\x00\x08\x00\x04\x00\x00\x00\x08\x00\x00\x00\x04\x00\x00\x00"
                   "\x05\x00\x00\x00/x\x00\x00",
        "byte 20: a string that is not whole");
    REFUSED(
        &g_c[RULE],
        AT("\x0C") "\x06\x00\x08\x00\x04\x00\x00\x00\x08\x00\x00\x00\x04\x00\x00\x00"
                   "\x01\x00\x00\x00\xFF\x00",
        "byte 20: a string that is not UTF-8");
    REFUSED(&g_c[RULE], AT("\x08") "\x04\x00\x04\x00\x04\x00\x00\x00",
            "byte 8: a table 'app.Rule' without 'path', which it has to have");
}

/* Holder: { u_type, u: Choice, us_type, us: [Choice] } */
#define HOLDS(type)                                                                    \
    AT("\x0C") "\x08\x00\x0C\x00\x04\x00\x08\x00\x08\x00\x00\x00" type "\x00\x00\x00"

static void test_unions(void) {
    READS(&g_c[HOLDER], HOLDS("\x03") "\x04\x00\x00\x00\x01\x00\x00\x00t\x00",
          "u_type=Text\nu=t\n");
    REFUSED(&g_c[HOLDER], HOLDS("\x00") "\x04\x00\x00\x00\x01\x00\x00\x00t\x00",
            "byte 20: a union's value without its type");
    REFUSED(&g_c[HOLDER], HOLDS("\x63") "\x04\x00\x00\x00\x01\x00\x00\x00t\x00",
            "byte 20: a union of a type that the schema does not have, number 99");
    READS(&g_c[HOLDER_SKIP], HOLDS("\x63") "\x04\x00\x00\x00\x01\x00\x00\x00t\x00",
          "u_type=99\n");
    REFUSED(&g_c[HOLDER], HOLDS("\x03") "\x00\x00\x00\x00", "byte 20: an offset to no");
    REFUSED(&g_c[HOLDER], HOLDS("\x02") "\x04\x00\x00\x00\x01\x00\x00\x00t\x00",
            "byte 24: a struct that is not whole");
    /* the types of a list are another: one for two; and none */
    REFUSED(
        &g_c[HOLDER],
        AT("\x10") "\x0C\x00\x0C\x00\x00\x00\x00\x00\x04\x00\x08\x00\x0C\x00\x00\x00"
                   "\x08\x00\x00\x00\x0C\x00\x00\x00"
                   "\x01\x00\x00\x00\x03\x00\x00\x00"
                   "\x02\x00\x00\x00\x04\x00\x00\x00\x04\x00\x00\x00",
        "a vector of unions without a type for each");
    REFUSED(
        &g_c[HOLDER],
        AT("\x10") "\x0C\x00\x08\x00\x00\x00\x00\x00\x00\x00\x04\x00\x0C\x00\x00\x00"
                   "\x04\x00\x00\x00"
                   "\x01\x00\x00\x00\x04\x00\x00\x00\x00\x00\x00\x00\x00",
        "a vector of unions without a type for each");
    /* no elements, and still no list of their types */
    REFUSED(
        &g_c[HOLDER],
        AT("\x10") "\x0C\x00\x08\x00\x00\x00\x00\x00\x00\x00\x04\x00\x0C\x00\x00\x00"
                   "\x04\x00\x00\x00"
                   "\x00\x00\x00\x00",
        "a vector of unions without a type for each");
}

/* The four letters after the first offset, which the schema names for its root. */
static void test_identifier(void) {
    static unsigned char doc[sizeof fv_unions];

    memcpy(doc, fv_unions, sizeof doc);
    doc[4] = 'c';
    refused(&g_c[ALL], doc, sizeof doc,
            "doc, byte 4: without 'CFFB', the identifier of the schema's files");
    REFUSED(&g_c[ALL], "\x04\x00\x00\x00", "without 'CFFB'");
}

static void put(unsigned char* p, size_t x) {
    p[0] = (unsigned char)(x & 0xFFu);
    p[1] = (unsigned char)((x >> 8) & 0xFFu);
    p[2] = 0;
    p[3] = 0;
}

/* `levels` tables one in another, each `wide` times by offsets that meet. */
static size_t nested(unsigned char* doc, size_t levels, size_t wide) {
    static const unsigned char head[] = {12, 0, 0, 0, 6, 0, 8, 0, 4, 0, 0, 0};
    const size_t               each   = 12u + (wide * 4u);
    size_t                     i;
    size_t                     k;

    memcpy(doc, head, sizeof head);
    for (i = 0; i < levels; ++i) {
        const size_t at = sizeof head + (i * each);

        put(doc + at, at - 4u);
        put(doc + at + 4u, 4u);
        put(doc + at + 8u, (i + 1u < levels) ? wide : 0u);
        for (k = 0; k < wide; ++k) {
            put(doc + at + 12u + (k * 4u), each - 12u - (k * 4u));
        }
    }
    return sizeof head + (levels * each);
}

/* Holds: a list of `n` offsets to one Held, whose Blob is a thousand numbers. */
static size_t heaped(unsigned char* doc, size_t n) {
    static const unsigned char head[] = {12, 0, 0, 0, 6, 0, 8, 0, 4, 0,
                                         0,  0, 8, 0, 0, 0, 4, 0, 0, 0};
    const size_t               list   = sizeof head;
    const size_t               fields = list + 4u + (n * 4u);
    const size_t               held   = fields + 8u;
    size_t                     k;

    memset(doc, 0, held + 1004u);
    memcpy(doc, head, sizeof head);
    put(doc + list, n);
    for (k = 0; k < n; ++k) {
        put(doc + list + 4u + (k * 4u), held - (list + 4u + (k * 4u)));
    }
    doc[fields]      = 6u;
    doc[fields + 2u] = (unsigned char)(1004u % 256u);
    doc[fields + 3u] = (unsigned char)(1004u / 256u);
    doc[fields + 4u] = 4u;
    put(doc + held, 8u);
    return held + 1004u;
}

static void test_costs(void) {
    static unsigned char held[4096];
    static unsigned char doc[4096];
    cf_error             err = CF_ERROR_INIT;

    check(read_by(&g_c[NODE], doc, nested(doc, 3u, 2u), &err), err.message);
    check_text(g_h.lines,
               "in/0/in/0/in/{}\nin/0/in/1/in/{}\nin/1/in/0/in/{}\nin/1/in/1/in/{}\n",
               "a table that is met twice is there twice");
    check(!read_by(&g_c[NODE], doc, nested(doc, 12u, 16u), &err),
          "sixteen times itself, eleven times");
    has(err.message, "parts that offsets share, to more bytes than", "and says so");
    check(!read_by(&g_c[NODE], doc, nested(doc, 100u, 1u), &err), "a hundred deep");
    has(err.message, "nests deeper than", "and says so");
    check(read_by(&g_c[HOLDS], held, heaped(held, 2u), &err), err.message);
    check(!read_by(&g_c[HOLDS], held, heaped(held, 500u), &err),
          "a struct of a thousand numbers, by five hundred offsets");
    has(err.message, "parts that offsets share, to more bytes than", "and says so");
    cf_error_clear(&err);
}

/* ------------------------------------------------------------------ *
 * Schemas
 * ------------------------------------------------------------------ */

/* How many bytes the loops over a schema's bytes go on by: every one, or a
   sample of them under Mull, where the test runs once a mutant. */
static size_t step(void) {
    return getenv("CF_UNDER_MUTATION") != NULL ? 17u : 1u;
}

static void test_schemas(void) {
    static unsigned char s_bytes[sizeof fv_schema];
    cf_codec_schema      s;
    cf_error             err = CF_ERROR_INIT;
    cf_codec             c;
    size_t               i;
    long                 good = 0;

    s = named(CF_SCHEMA_FLATBUFFERS, fv_schema, sizeof fv_schema, "app.Nothing");
    no_codec(&s, CF_E_DEFINITION, "schema 'settings': it has no table 'app.Nothing'");
    s.message = "All";
    no_codec(&s, CF_E_DEFINITION, "it has no table 'All'");
    s.message = "app.Point"; /* a struct, which no document is */
    no_codec(&s, CF_E_DEFINITION, "it has no table 'app.Point'");
    s = named(CF_SCHEMA_FLATBUFFERS, fv_unions, sizeof fv_unions, "app.All");
    no_codec(&s, CF_E_DEFINITION, "byte 0: not a binary schema, which `flatc --binary");
    s = named(CF_SCHEMA_FLATBUFFERS, "table", 5u, "app.All");
    no_codec(&s, CF_E_DEFINITION, "not a binary schema");
    s = named(CF_SCHEMA_FLATBUFFERS,
              "\x08\x00\x00\x00"
              "BFBS",
              8u, "app.All");
    no_codec(&s, CF_E_DEFINITION, "an offset to no place in it");
    for (i = 1; i + 8u < sizeof fv_schema; i += step()) {
        s = named(CF_SCHEMA_FLATBUFFERS, fv_schema, i, "app.All");
        check(!cf_schema_codec(&c, &s, &err), "a schema that was cut");
    }
    /* a field's name that is not UTF-8 */
    memcpy(s_bytes, fv_schema, sizeof s_bytes);
    for (i = 0; i + 5u < sizeof s_bytes; ++i) {
        if (memcmp(&s_bytes[i], "maybe", 6u) == 0) {
            s_bytes[i] = 0xFFu;
        }
    }
    s = named(CF_SCHEMA_FLATBUFFERS, s_bytes, sizeof s_bytes, "app.All");
    no_codec(&s, CF_E_DEFINITION, "a name that is not UTF-8");
    /* Any byte of it another: it is refused, or a document is read or is not. */
    s = named(CF_SCHEMA_FLATBUFFERS, s_bytes, sizeof s_bytes, "app.All");
    for (i = 0; i < 4u * sizeof s_bytes; i += step()) {
        static const unsigned char flip[4] = {0x01, 0x04, 0x10, 0xFF};
        const fv_vector*           v       = &fv_vectors[2u + (i % 2u)];

        memcpy(s_bytes, fv_schema, sizeof s_bytes);
        s_bytes[i / 4u] ^= flip[i % 4u];
        if (cf_schema_codec(&c, &s, &err)) {
            good += read_by(&c, v->p, v->n, &err) ? 1 : 0;
        }
    }
    check(good < (long)(4u * sizeof s_bytes), "some are not");
#if CF_WITH_REAL
    check(good > 0, "and some are"); /* the messages have reals in them */
#endif
    cf_error_clear(&err);
}

#if CF_WITH_REAL
/* As a configuration's document, with the program's default for what is not there. */
static void test_config(void) {
    cf_builder* b   = cf_build(NULL);
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c;

    cf_builder_int(b, "port", 42, 0, 100000, 0u);
    check(cf_builder_codec(b, &g_c[ALL]), "the codec joins the builder");
    cf_builder_document(b, "doc", CF_RANK_USER_FILE, (const char*)fv_unions,
                        sizeof fv_unions, "settings", 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, err.message);
    check_text(cf_get_text(c, "choice.path", ""), "/", "a union's table");
    check_text(cf_get_text(c, "choice_type", ""), "Rule", "and its type");
    check(cf_get_int(c, "port", 0) == 42,
          "a field that is not there is the program's default, and not the schema's");
    cf_config_free(c);
    cf_error_clear(&err);
}
#endif

/* ---- written (W-9) --------------------------------------------------------------- */

#if CF_WITH_EMIT && CF_WITH_DOM

static char g_to[1u << 16];

/* The `n` bytes at `p`, which `from` reads, as a buffer of `c` in g_to; its size, or 0
   when it is refused with `words`. */
static size_t written(const cf_codec* from, const cf_codec* c, const void* p, size_t n,
                      const char* words) {
    cf_error err = CF_ERROR_INIT;
    cf_blob  in;
    cf_sink  out;
    cf_dom*  tree;

    cf_blob_mem(&in, p, n, "<in>");
    cf_sink_init(&out, g_to, sizeof g_to);
    tree = cf_dom_read(from, &in, NULL, &err);
    check(tree != NULL, err.message);
    if (words == NULL) {
        check(cf_dom_write(tree, c, &out, &err), err.message);
        check(out.len != 0u && out.len < sizeof g_to, "it is written");
    } else {
        check(!cf_dom_write(tree, c, &out, &err), words);
        has(err.message, words, words);
        check(out.len == 0u, "nothing is written of what is refused");
    }
    cf_dom_free(tree);
    cf_error_clear(&err);
    return out.len;
}

/* What flatc wrote, written here: the same values, and then the same bytes. */
static void test_written(void) {
#if CF_WITH_REAL
    static char first[1u << 16];
    size_t      i;

    for (i = 0; i < sizeof fv_vectors / sizeof fv_vectors[0]; ++i) {
        const fv_vector* v = &fv_vectors[i];
        const size_t     n = written(&g_c[ALL], &g_c[ALL], v->p, v->n, NULL);

        memcpy(first, g_to, n);
        says(&g_c[ALL], first, n, v->is);
        check(memcmp(&first[4], "CFFB", 4u) == 0, "with the letters of the schema");
        check(written(&g_c[ALL], &g_c[ALL], first, n, NULL) == n &&
                  memcmp(first, g_to, n) == 0,
              "written again, the same bytes");
    }
#endif
}

#if CF_WITH_JSON
#define BYTES(top, json, bytes)                                                        \
    check(written(cf_codec_by_name("json"), &g_c[top], json, strlen(json), NULL) ==    \
                  sizeof(bytes) - 1u &&                                                \
              memcmp(g_to, bytes, sizeof(bytes) - 1u) == 0,                            \
          json)
#define GIVES(top, json, lines)                                                        \
    reads(&g_c[top], g_to,                                                             \
          written(cf_codec_by_name("json"), &g_c[top], json, strlen(json), NULL),      \
          lines)
#define NOT(top, json, words)                                                          \
    (void)written(cf_codec_by_name("json"), &g_c[top], json, strlen(json), words)

static void test_from_json(void) {
    BYTES(NODE, "{}", "\x08\x00\x00\x00\x04\x00\x04\x00\x04\x00\x00\x00");
    BYTES(NODE, "{\"yes\": true}",
          "\x0C\x00\x00\x00\x08\x00\x05\x00\x00\x00\x04\x00\x08\x00\x00\x00\x01");
    /* Two tables of one kind, and one list of their fields. */
    GIVES(NODE, "{\"in\": [{\"yes\": true}, {\"yes\": false}, {}], \"yes\": true}",
          "in/0/yes=true\nin/1/yes=false\nin/2/{}\nyes=true\n");
    /* By number, whatever the order; a null is not there, and a default is. */
    GIVES(ALL, "{\"port\": 8080, \"i8\": -128, \"s\": null, \"b\": false}",
          "b=false\ni8=-128\nport=8080\n");
    GIVES(ALL, "{\"level\": \"Warn\", \"big\": \"Top\", \"levels\": [\"Debug\", 77]}",
          "level=Warn\nbig=Top\nlevels/0=Debug\nlevels/1=77\n");
    GIVES(ALL,
          "{\"u8\": 255, \"u16\": 65535, \"u32\": 4294967295, \"i64\": "
          "-9223372036854775808, \"u64\": 9223372036854775807}",
          "u8=255\nu16=65535\nu32=4294967295\ni64=-9223372036854775808\n"
          "u64=9223372036854775807\n");
    GIVES(HOLDER, "{\"u\": \"a\", \"u_type\": \"Text\"}", "u_type=Text\nu=a\n");
    GIVES(HOLDER, "{\"u_type\": 3, \"u\": \"a\"}", "u_type=Text\nu=a\n");
    GIVES(HOLDER,
          "{\"us_type\": [\"Text\", \"Rule\"], \"us\": [\"a\", {\"path\": \"\"}]}",
          "us_type/0=Text\nus_type/1=Rule\nus/0=a\nus/1/path=\n");

    NOT(ALL, "{\"no\": 1}", "'no': the schema has no field of that name here");
    NOT(ALL, "{\"b\": 1}", "'b': its type is a boolean");
    NOT(ALL, "{\"i8\": 128}", "'i8': a number past the bits of its type");
    NOT(ALL, "{\"i8\": -129}", "'i8': a number past the bits of its type");
    NOT(ALL, "{\"u8\": 256}", "'u8': a number past the bits of its type");
    NOT(ALL, "{\"u8\": -1}", "'u8': a number below 0, and its type has no sign");
    NOT(ALL, "{\"u64\": -1}", "'u64': a number below 0, and its type has no sign");
    NOT(ALL, "{\"i32\": \"x\"}", "'i32': its type is a whole number");
    NOT(ALL, "{\"i32\": [1]}", "'i32': a table or a list, and its type is a single");
    NOT(ALL, "{\"level\": \"Loud\"}", "'level': no value of its enum has that name");
    NOT(ALL, "{\"s\": 1}", "'s': its type is a text");
    NOT(ALL, "{\"flags\": true}", "'flags': its type is a list");
    NOT(ALL, "{\"flags\": [true, null]}", "'flags[1]': its type is a boolean");
    NOT(ALL, "{\"rules\": [1]}", "'rules[0]': its type is a table");
    NOT(ALL, "{\"rules\": [{\"codes\": []}]}", "'rules[0]': it has to have 'path'");
    NOT(ALL, "{\"points\": [7]}", "'points[0]': its type is a struct, a table here");
    NOT(ALL, "{\"points\": [{\"x\": 1}]}", "'points[0]': it has to have 'y'");
#if CF_WITH_REAL
    GIVES(ALL, "{\"d\": 3, \"f\": \"-inf\"}", "f=-inf\nd=3.0\n");
    NOT(ALL, "{\"f\": 1e39}", "'f': a number past what a float holds");
    NOT(ALL, "{\"d\": true}", "'d': its type is a number with a point");
    NOT(ALL,
        "{\"box\": {\"a\": {\"x\": 1, \"y\": 1}, \"b\": [1, 2], \"level\": 0, "
        "\"far\": 1, \"at\": []}}",
        "'box.b': its type is a list of a fixed length, and this has another");
#endif
    NOT(HOLDER, "{\"u\": \"a\"}", "'u': a union's value without its type");
    NOT(HOLDER, "{\"u\": \"a\", \"u_type\": \"NONE\"}",
        "'u': a union's value, and its type says none");
    NOT(HOLDER, "{\"u\": \"a\", \"u_type\": \"Rule\"}", "'u': its type is a table");
    NOT(HOLDER, "{\"u\": \"a\", \"u_type\": \"Nil\"}",
        "'u_type': no value of its enum has that name");
    NOT(HOLDER, "{\"us\": [\"a\"]}", "'us': a list of unions without a type for each");
    NOT(HOLDER, "{\"us\": [\"a\"], \"us_type\": []}",
        "'us': a list of unions without a type for each");
}
#endif

/* The member of cf_codec that writes is a later one. */
static void test_written_by(void) {
#if CF_WITH_REAL
    cf_error err = CF_ERROR_INIT;
    cf_codec old;

    memset(&old, 0, sizeof old);
    check(
        cf_schema_codec_sized(&old, offsetof(cf_codec, encode_tree), &g_s[ALL], &err) &&
            (old.caps & CF_CODEC_WRITE) == 0u,
        "a program of before has a reader");
    check((g_c[ALL].caps & CF_CODEC_WRITE) != 0u && g_c[ALL].encoder == NULL,
          "and one of now a writer, of a whole document alone");
    cf_error_clear(&err);
#endif
}

#endif

#else

static void test_without(void) {
    cf_codec_schema s = named(CF_SCHEMA_FLATBUFFERS, "{}", 2u, "M");

    no_codec(&s, CF_E_CAPABILITY, "compiled without CF_WITH_FLATBUFFERS");
}

#endif /* CF_WITH_FLATBUFFERS */

int main(void) {
#if CF_WITH_FLATBUFFERS
    codecs();
    test_vectors();
    test_unknown();
    test_by_hand();
    test_refusals();
    test_unions();
    test_identifier();
    test_costs();
    test_schemas();
#if CF_WITH_EMIT && CF_WITH_DOM
    test_written();
    test_written_by();
#if CF_WITH_JSON
    test_from_json();
#endif
#endif
#if CF_WITH_REAL
    test_config();
#endif
    starved(&g_c[NODE], "\x08\x00\x00\x00\x04\x00\x04\x00\x04\x00\x00\x00", 12u, 2);
#else
    test_without();
#endif
    return cf_test_done();
}
