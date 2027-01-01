/*
 * test_capnp.c - Cap'n Proto by a compiled schema (D-266): what capnp writes of values
 * (capnp_vectors.h), plain and packed; messages laid out by hand, a word a line; the
 * refusals, each at its byte; schemas that are none; and what a hostile message may
 * cost.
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

#if CF_WITH_CAPNP
#define SCHEMA_READS
#endif
#include "cf_test.h"
#include "schema_test.h"

#if CF_WITH_CAPNP

#include "capnp_vectors.h"

enum {
    ALL,
    ALL_SKIP,
    RULE,
    NODE,
    OLD,
    OLD_SKIP,
    TAG,
    TAG_SKIP,
    DEFT,
    DEEPEST,
    PACKED,
    PACKED_NODE,
    TOPS
};

static cf_codec_schema g_s[TOPS];
static cf_codec        g_c[TOPS];

static void codecs(void) {
    static const char* const top[TOPS] = {"All",  "all.capnp:All", "Rule", "Node",
                                          "Old",  "Old",           "Tag",  "Tag",
                                          "Deft", "Deep",          "All",  "Node"};
    cf_error                 err       = CF_ERROR_INIT;
    int                      i;

    for (i = 0; i < TOPS; ++i) {
        const int more = (i >= NODE && i <= DEEPEST) || i == PACKED_NODE;

        g_s[i] = named((i >= PACKED) ? CF_SCHEMA_CAPNP_PACKED : CF_SCHEMA_CAPNP,
                       more ? cv_more : cv_schema,
                       more ? sizeof cv_more : sizeof cv_schema, top[i]);
        if (i == ALL_SKIP || i == OLD_SKIP || i == TAG_SKIP) {
            g_s[i].unknown = CF_SCHEMA_UNKNOWN_SKIP;
        }
        check(cf_schema_codec(&g_c[i], &g_s[i], &err), err.message);
    }
    cf_error_clear(&err);
}

static void one_vector(const cf_codec* c, const cv_vector* v) {
    cf_error err = CF_ERROR_INIT;
    size_t   k;

#if CF_WITH_REAL
    says(c, v->p, v->n, v->is);
#endif
    for (k = 0; k < v->n; ++k) {
        check(!read_by(c, v->p, k, &err), "a message that was cut");
        check(err.reason == CF_REASON_TRUNCATED || err.reason == CF_REASON_EMPTY,
              err.message);
    }
    cf_error_clear(&err);
}

static void test_vectors(void) {
    size_t i;

    for (i = 0; i < sizeof cv_vectors / sizeof cv_vectors[0]; ++i) {
        one_vector(&g_c[ALL], &cv_vectors[i]);
        one_vector(&g_c[ALL_SKIP], &cv_vectors[i]);
        one_vector(&g_c[PACKED], &cv_packed[i]);
    }
}

/* A later writer's message, read by the schema of before. */
static void test_unknown(void) {
    cf_error err = CF_ERROR_INIT;

    refused(&g_c[OLD], cv_new, sizeof cv_new,
            "byte 16: a field that the struct 'Old' does not have, past its last");
    says(&g_c[OLD_SKIP], cv_new, sizeof cv_new, cv_new_is);
    refused(&g_c[TAG], cv_tags, sizeof cv_tags,
            "a union of a member that the schema does not have, number 2");
    check(read_by(&g_c[TAG_SKIP], cv_tags, sizeof cv_tags, &err), err.message);
    check_text(g_h.lines, "{}\n", "and nothing is said of it");
    refused(&g_c[ALL], cv_raw, sizeof cv_raw,
            "bytes, which a configuration has no type for");
    refused(&g_c[ALL], cv_big, sizeof cv_big,
            "a number past 63 bits, 18446744073709551615");
    cf_error_clear(&err);
}

/* The head of a message of one segment, of that many words. */
#define ONE(words) "\x00\x00\x00\x00" words "\x00\x00\x00"
/* A pointer to a struct that is `off` words on, of so many words and pointers. */
#define TO(off, words, ptrs) off "\x00\x00\x00" words "\x00" ptrs "\x00"
#define ZERO "\x00\x00\x00\x00\x00\x00\x00\x00"
#define TRUE_WORD "\x01\x00\x00\x00\x00\x00\x00\x00"

/* Node: { in: List(Node), yes: Bool } */
static void test_by_hand(void) {
    READS(&g_c[NODE], ONE("\x01") ZERO, "{}\n");
    READS(&g_c[NODE], ONE("\x01") "\xFC\xFF\xFF\xFF\x00\x00\x00\x00", "{}\n");
    READS(&g_c[NODE], ONE("\x02") TO("\x00", "\x01", "\x00") TRUE_WORD, "yes=true\n");
    READS(&g_c[NODE], ONE("\x03") TO("\x04", "\x01", "\x00") ZERO TRUE_WORD,
          "yes=true\n");
    /* from another segment, whose first word says what is after it */
    READS(&g_c[NODE],
          "\x01\x00\x00\x00\x01\x00\x00\x00\x02\x00\x00\x00\x00\x00\x00\x00"
          "\x02\x00\x00\x00\x01\x00\x00\x00" TO("\x00", "\x01", "\x00") TRUE_WORD,
          "yes=true\n");
    /* and from a third, by two words in the second */
    READS(&g_c[NODE],
          "\x02\x00\x00\x00\x01\x00\x00\x00\x02\x00\x00\x00\x01\x00\x00\x00"
          "\x06\x00\x00\x00\x01\x00\x00\x00"
          "\x02\x00\x00\x00\x02\x00\x00\x00" TO("\x00", "\x01", "\x00") TRUE_WORD,
          "yes=true\n");
    /* a list of nothing, and one of bytes read as the first field of structs */
    READS(&g_c[NODE],
          ONE("\x02") TO("\x00", "\x00", "\x01") "\x01\x00\x00\x00\x02\x00\x00\x00",
          "in/{}\n");
    READS(&g_c[NODE],
          ONE("\x03") TO("\x00", "\x00", "\x01") "\x01\x00\x00\x00\x12\x00\x00\x00"
                                                 "\x01\x00\x00\x00\x00\x00\x00\x00",
          "in/0/yes=true\nin/1/{}\n");
    /* packed: a word of zeros and no more of them, and one that is as it is */
    READS(&g_c[PACKED_NODE], "\x10\x02\x10\x01\x01\x01", "yes=true\n");
}

/* Deft: { u: union { none, li = [1, 2], st: New = (a = 7), tx = "t", no: List },
   after: Text }, of one word and two pointers: a member that the tag names and whose
   pointer is null has the schema's default. */
static void test_defaults(void) {
#define DEFT_OF(tag, after)                                                            \
    ONE("\x05")                                                                        \
    TO("\x00", "\x01", "\x02") tag "\x00\x00\x00\x00\x00\x00\x00" ZERO after
#define AFTER                                                                          \
    "\x01\x00\x00\x00\x12\x00\x00\x00"                                                 \
    "z\x00\x00\x00\x00\x00\x00\x00"
    READS(&g_c[DEFT], DEFT_OF("\x00", AFTER), "after=z\n");
    READS(&g_c[DEFT], DEFT_OF("\x01", AFTER), "u/li/0=1\nu/li/1=2\nafter=z\n");
    READS(&g_c[DEFT], DEFT_OF("\x02", AFTER), "u/st/a=7\nafter=z\n");
    READS(&g_c[DEFT], DEFT_OF("\x03", AFTER), "u/tx=t\nafter=z\n");
    READS(&g_c[DEFT], DEFT_OF("\x04", AFTER), "u/no/{}\nafter=z\n");
}

static void test_refusals(void) {
    REFUSED(&g_c[NODE], "", "doc: the document is empty");
    REFUSED(&g_c[NODE], "\x00\x00\x00\x00", "byte 0: a message that is not whole");
    REFUSED(&g_c[NODE], ONE("\x02") ZERO, "byte 0: a message that is not whole");
    REFUSED(&g_c[NODE], ONE("\x01") ZERO ZERO, "byte 16: more bytes after the message");
    REFUSED(&g_c[NODE], ONE("\x00"), "byte 8: a message without a root");
    REFUSED(&g_c[NODE], "\x00\x02\x00\x00\x00\x00\x00\x00",
            "a message of more than 512 segments");
    REFUSED(&g_c[NODE], "\xFF\xFF\xFF\xFF\x00\x00\x00\x00",
            "a message of more than 512 segments");
    REFUSED(&g_c[NODE], ONE("\x01") TO("\x04", "\x00", "\x00"),
            "byte 8: a pointer to no place in it");
    REFUSED(&g_c[NODE], ONE("\x01") "\xF4\xFF\xFF\xFF\x00\x00\x00\x00",
            "byte 8: a pointer to no place in it");
    REFUSED(&g_c[NODE], ONE("\x02") TO("\x00", "\x02", "\x00") ZERO,
            "byte 8: a struct that is not whole in it");
    REFUSED(&g_c[NODE], ONE("\x02") TO("\x01", "\x01", "\x00") ZERO,
            "byte 8: a pointer to another kind of thing than the schema's");
    REFUSED(&g_c[NODE], ONE("\x01") "\x03\x00\x00\x00\x00\x00\x00\x00",
            "byte 8: a pointer to another kind of thing than the schema's");
    /* a far pointer to no segment, past one, and to another far one */
    REFUSED(&g_c[NODE], ONE("\x01") "\x02\x00\x00\x00\x01\x00\x00\x00",
            "byte 8: a pointer to no place in it");
    REFUSED(&g_c[NODE], ONE("\x01") "\x0A\x00\x00\x00\x00\x00\x00\x00",
            "byte 8: a pointer to no place in it");
    REFUSED(&g_c[NODE], ONE("\x01") "\x02\x00\x00\x00\x00\x00\x00\x00",
            "byte 8: a pointer to no place in it");
    REFUSED(&g_c[NODE], ONE("\x01") "\x06\x00\x00\x00\x00\x00\x00\x00",
            "byte 8: a pointer to no place in it");
    /* lists */
    REFUSED(&g_c[NODE],
            ONE("\x02") TO("\x00", "\x00", "\x01") "\x01\x00\x00\x00\x0A\x00\x00\x00",
            "byte 16: a list that is not whole in it");
    REFUSED(&g_c[NODE],
            ONE("\x03") TO("\x00", "\x00", "\x01") "\x01\x00\x00\x00\x07\x00\x00\x00"
                                                   "\x04\x00\x00\x00\x01\x00\x00\x00",
            "byte 16: a list of more elements than there are words for");
    REFUSED(&g_c[NODE],
            ONE("\x03") TO("\x00", "\x00", "\x01") "\x01\x00\x00\x00\x09\x00\x00\x00"
                                                   "\x01\x00\x00\x00\x00\x00\x00\x00",
            "byte 16: a list of other elements than the schema's");
    /* Rule.path */
    REFUSED(&g_c[RULE],
            ONE("\x03") TO("\x00", "\x00", "\x01") "\x01\x00\x00\x00\x12\x00\x00\x00"
                                                   "/x\x00\x00\x00\x00\x00\x00",
            "byte 16: a text without the zero after it");
    REFUSED(&g_c[RULE],
            ONE("\x02") TO("\x00", "\x00", "\x01") "\x01\x00\x00\x00\x02\x00\x00\x00",
            "byte 16: a text without the zero after it");
    REFUSED(&g_c[RULE],
            ONE("\x03") TO("\x00", "\x00", "\x01") "\x01\x00\x00\x00\x12\x00\x00\x00"
                                                   "\xFF\x00\x00\x00\x00\x00\x00\x00",
            "byte 16: a text that is not UTF-8");
    /* packed: cut inside a word, and after the count that a word of zeros has */
    REFUSED(&g_c[PACKED_NODE], "\x10", "the document ends inside a packed word");
    REFUSED(&g_c[PACKED_NODE], "\x00", "the document ends inside a packed word");
    REFUSED(&g_c[PACKED_NODE], "\xFF\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01",
            "the document ends inside a packed word");
}

static void test_costs(void) {
    static unsigned char doc[2048];
    size_t               i;

    /* a list that is its own element's */
    REFUSED(&g_c[NODE],
            ONE("\x04") TO("\x00", "\x00", "\x01") "\x01\x00\x00\x00\x0F\x00\x00\x00"
                                                   "\x04\x00\x00\x00\x00\x00\x01\x00"
                                                   "\xF9\xFF\xFF\xFF\x0F\x00\x00\x00",
            "nests deeper than");
    /* elements that have no bytes, as many as there can be */
    REFUSED(&g_c[NODE],
            ONE("\x03") TO("\x00", "\x00", "\x01") "\x01\x00\x00\x00\x07\x00\x00\x00"
                                                   "\xFC\xFF\xFF\xFF\x00\x00\x00\x00",
            "parts that pointers share, to more bytes than");
    /* 2 KiB each for two bytes, a thousand times */
    for (i = 0; i < sizeof doc; ++i) {
        doc[i] = (i % 2u != 0u) ? 0xFFu : 0u;
    }
    refused(&g_c[PACKED_NODE], doc, sizeof doc, "a packed message of more bytes than");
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
    static unsigned char     s_bytes[sizeof cv_schema];
    static const char* const none[] = {"Nothing", "Level", "All.tls", "all.capnp",
                                       "all.capnp:Nothing"};
    cf_codec_schema          s;
    cf_error                 err = CF_ERROR_INIT;
    cf_codec                 c;
    size_t                   i;
    long                     good = 0;

    for (i = 0; i < sizeof none / sizeof none[0]; ++i) {
        char want[96];

        s = named(CF_SCHEMA_CAPNP, cv_schema, sizeof cv_schema, none[i]);
        sprintf(want, "schema 'settings': it has no struct '%s'", none[i]);
        no_codec(&s, CF_E_DEFINITION, want);
    }
    s = named(CF_SCHEMA_CAPNP, cv_more, sizeof cv_more, "Twin");
    no_codec(&s, CF_E_DEFINITION,
             "it has more than one struct 'Twin'; name it with its file");
    s.message = "other.capnp:Twin";
    check(cf_schema_codec(&c, &s, &err), err.message);
    s = named(CF_SCHEMA_CAPNP, cv_kinds, sizeof cv_kinds, "All");
    no_codec(&s, CF_E_DEFINITION, "schema 'settings', byte ");
    s = named(CF_SCHEMA_CAPNP, "struct All {}", 13u, "All");
    no_codec(&s, CF_E_DEFINITION,
             "not a compiled schema, which `capnp compile -o-` writes");
    for (i = 1; i < sizeof cv_schema; i += 5u * step()) {
        s = named(CF_SCHEMA_CAPNP, cv_schema, i, "All");
        check(!cf_schema_codec(&c, &s, &err), "a schema that was cut");
    }
    /* Any byte of it another: it is refused, or a document is read or is not. */
    s = named(CF_SCHEMA_CAPNP, s_bytes, sizeof s_bytes, "All");
    for (i = 0; i < sizeof s_bytes; i += step()) {
        static const unsigned char flip[4] = {0x01, 0x04, 0x10, 0xFF};
        const cv_vector*           v       = &cv_vectors[2u + (i % 2u)];

        memcpy(s_bytes, cv_schema, sizeof s_bytes);
        s_bytes[i] ^= flip[(i / 2u) % 4u];
        if (cf_schema_codec(&c, &s, &err)) {
            good += read_by(&c, v->p, v->n, &err) ? 1 : 0;
        }
    }
    check(good > 0 && good < (long)sizeof s_bytes, "some are, and some are not");
    cf_error_clear(&err);
}

/* As a configuration's document, with the program's default for what is not there. */
static void test_config(void) {
    cf_builder* b   = cf_build(NULL);
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c;

    cf_builder_int(b, "port", 42, 0, 100000, 0u);
    check(cf_builder_codec(b, &g_c[ALL]), "the codec joins the builder");
    cf_builder_document(b, "doc", CF_RANK_USER_FILE, (const char*)cv_groups,
                        sizeof cv_groups, "settings", 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, err.message);
    check(cf_get_int(c, "choice.many.b", 0) == 7, "a group of a union");
    check(cf_get_int(c, "port", 0) == 42,
          "a field that has the schema's default is the program's");
    cf_config_free(c);
    cf_error_clear(&err);
}

/* ---- written (W-9) --------------------------------------------------------------- */

#if CF_WITH_EMIT && CF_WITH_DOM

static char g_to[1u << 16];

/* The `n` bytes at `p`, which `from` reads, as a message of `c` in g_to; its size, or 0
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

/* What capnp wrote, written here: the same values, and then the same bytes. */
static void test_written(void) {
#if CF_WITH_REAL
    static char first[1u << 16];
    size_t      i;
    int         packed;

    for (i = 0; i < sizeof cv_vectors / sizeof cv_vectors[0]; ++i) {
        for (packed = 0; packed < 2; ++packed) {
            const cf_codec*  c = &g_c[packed ? PACKED : ALL];
            const cv_vector* v = packed ? &cv_packed[i] : &cv_vectors[i];
            const size_t     n =
                written(&g_c[ALL], c, cv_vectors[i].p, cv_vectors[i].n, NULL);

            memcpy(first, g_to, n);
            says(c, first, n, v->is);
            check(written(c, c, first, n, NULL) == n && memcmp(first, g_to, n) == 0,
                  "written again, the same bytes");
        }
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
    BYTES(NODE, "{\"yes\": true}",
          "\x00\x00\x00\x00\x03\x00\x00\x00\x00\x00\x00\x00\x01\x00\x01\x00"
          "\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00");
    BYTES(PACKED_NODE, "{\"yes\": true}", "\x10\x03\x50\x01\x01\x01\x01\x00\x00");
    GIVES(NODE, "{\"in\": [{\"yes\": true}, {}, {\"in\": []}], \"yes\": true}",
          "in/0/yes=true\nin/1/{}\nin/2/in/{}\nyes=true\n");
    /* A number that is its default is as one that was not set; a null is not there. */
    GIVES(ALL, "{\"port\": 8080, \"i8\": -128, \"s\": null, \"on\": true}",
          "i8=-128\n");
    GIVES(ALL, "{\"port\": 0, \"on\": false, \"level\": \"info\", \"s\": \"\"}",
          "s=\nlevel=info\nport=0\non=false\n");
    GIVES(ALL,
          "{\"u8\": 255, \"u16\": 65535, \"u32\": 4294967295, \"i64\": "
          "-9223372036854775808, \"u64\": 9223372036854775807, \"level\": 77}",
          "u8=255\nu16=65535\nu32=4294967295\ni64=-9223372036854775808\n"
          "u64=9223372036854775807\nlevel=77\n");
    GIVES(ALL,
          "{\"flags\": [true, false, true, true, false, false, false, false, true], "
          "\"levels\": [\"info\", \"debug\", 9], \"voids\": [null, null], \"grid\": "
          "[[1, -1], []]}",
          "flags/0=true\nflags/1=false\nflags/2=true\nflags/3=true\nflags/4=false\n"
          "flags/5=false\nflags/6=false\nflags/7=false\nflags/8=true\nlevels/0=info\n"
          "levels/1=debug\nlevels/2=9\ngrid/0/0=1\ngrid/0/1=-1\ngrid/1/{}\n"
          "voids/0=null\nvoids/1=null\n");
    /* A group is in its struct, and the member of a union is said by its tag. */
    GIVES(ALL,
          "{\"tls\": {\"depth\": 0, \"cert\": \"c\"}, \"choice\": {\"many\": "
          "{\"a\": 0, \"b\": 2}}, \"every\": 0}",
          "tls/cert=c\ntls/depth=0\nchoice/many/b=2\nevery=0\n");
    GIVES(ALL, "{\"choice\": {\"many\": {}}}", "choice/many/{}\n");
    GIVES(ALL, "{\"choice\": {\"text\": \"\"}}", "choice/text=\n");
    GIVES(ALL, "{\"choice\": {\"none\": null}, \"off\": null, \"nothing\": null}",
          "{}\n");
    GIVES(DEFT, "{\"u\": {\"li\": []}, \"after\": \"x\"}", "u/li/{}\nafter=x\n");

    NOT(ALL, "{\"no\": 1}", "'no': the schema has no field of that name here");
    NOT(ALL, "{\"tls\": {\"no\": 1}}",
        "'tls.no': the schema has no field of that name");
    NOT(ALL, "{\"tls\": 1}", "'tls': its type is a group, a table here");
    NOT(ALL, "{\"rules\": [1]}", "'rules[0]': its type is a struct, a table here");
    NOT(ALL, "{\"off\": null, \"every\": 1}", "'every': a second member of its union");
    NOT(ALL, "{\"choice\": {\"rule\": {}, \"text\": \"a\"}}",
        "'choice.text': a second member of its union");
    NOT(ALL, "{\"off\": 1}", "'off': its type has no value but null");
    NOT(ALL, "{\"voids\": [1]}", "'voids[0]': its type has no value but null");
    NOT(ALL, "{\"b\": 1}", "'b': its type is a boolean");
    NOT(ALL, "{\"i8\": 128}", "'i8': a number past the bits of its type");
    NOT(ALL, "{\"u8\": -1}", "'u8': a number below 0, and its type has no sign");
    NOT(ALL, "{\"i32\": \"x\"}", "'i32': its type is a whole number");
    NOT(ALL, "{\"i32\": [1]}", "'i32': a table or a list, and its type is a single");
    NOT(ALL, "{\"level\": \"loud\"}", "'level': no value of its enum has that name");
    NOT(ALL, "{\"s\": 1}", "'s': its type is a text");
    NOT(ALL, "{\"flags\": true}", "'flags': its type is a list");
    NOT(ALL, "{\"flags\": [true, null]}", "'flags[1]': its type is a boolean");
    NOT(ALL, "{\"raw\": \"a\"}", "'raw': bytes, which a configuration has no type for");
    NOT(ALL, "{\"any\": {}}", "'any': a pointer to what the schema does not say");
#if CF_WITH_REAL
    GIVES(ALL, "{\"gain\": 0.5, \"d\": 3, \"f\": \"-inf\"}", "f=-inf\nd=3.0\n");
    NOT(ALL, "{\"f\": 1e39}", "'f': a number past what a float holds");
    NOT(ALL, "{\"d\": true}", "'d': its type is a number with a point");
#endif
}

/* A group that says nothing is no level: what is written at the last one is read. */
static void test_deepest(void) {
    static char json[(size_t)CF_MAX_DEPTH * 8u];
    static char kept[(size_t)CF_MAX_DEPTH * 32u];
    cf_error    err = CF_ERROR_INIT;
    size_t      n   = 0u;
    size_t      m   = 0u;
    int         i;
    int         most;

    for (most = CF_MAX_DEPTH - 1; most < CF_MAX_DEPTH + 1; ++most) {
        n = 0u;
        for (i = 1; i < most; ++i) {
            n += (size_t)sprintf(&json[n], "{\"in\":");
        }
        n += (size_t)sprintf(&json[n], "{");
        for (i = 0; i < most; ++i) {
            json[n + (size_t)i] = '}';
        }
        m = written(cf_codec_by_name("json"), &g_c[DEEPEST], json, n + (size_t)most,
                    NULL);
        memcpy(kept, g_to, m);
        check(m != 0u && read_by(&g_c[DEEPEST], kept, m, &err), err.message);
    }
    /* One with a value in it is one: a word of the last struct's, the last but none. */
    if (m >= 16u) {
        kept[m - 16u] = 1;
    }
    check(!read_by(&g_c[DEEPEST], kept, m, &err) && err.reason == CF_REASON_DEPTH,
          "and one more is too many");
    cf_error_clear(&err);
}

/* Zeros and full words are packed by their number, 255 of them at a time. */
static void test_packed_runs(void) {
    static char json[40000];
    static char plain[1u << 15];
    size_t      n = 0u;
    unsigned    i;
    unsigned    k;

    for (k = 0u; k < 2u; ++k) {
        n = (size_t)sprintf(json, "{\"grid\": [[");
        for (i = 0u; i < 5000u; ++i) {
            /* 600 words of one kind, and then some of another */
            n += (size_t)sprintf(&json[n], "%s%d", (i == 0u) ? "" : ",",
                                 (((i / 2400u) + k) % 2u == 0u) ? 0
                                                                : 257 + (int)(i % 9u));
        }
        n += (size_t)sprintf(&json[n], "]]}");
        n = written(cf_codec_by_name("json"), &g_c[ALL], json, n, NULL);
        memcpy(plain, g_to, n);
        check(written(&g_c[ALL], &g_c[PACKED], plain, n, NULL) < n,
              "packed is shorter");
        {
            static char  packed[1u << 15];
            const size_t m = written(&g_c[ALL], &g_c[PACKED], plain, n, NULL);

            memcpy(packed, g_to, m);
            check(written(&g_c[PACKED], &g_c[ALL], packed, m, NULL) == n &&
                      memcmp(plain, g_to, n) == 0,
                  "and the same message");
        }
    }
}
#endif

/* The member of cf_codec that writes is a later one. */
static void test_written_by(void) {
    cf_error err = CF_ERROR_INIT;
    cf_codec old;

    memset(&old, 0, sizeof old);
    check(
        cf_schema_codec_sized(&old, offsetof(cf_codec, encode_tree), &g_s[ALL], &err) &&
            (old.caps & CF_CODEC_WRITE) == 0u,
        "a program of before has a reader");
    check((g_c[ALL].caps & CF_CODEC_WRITE) != 0u && g_c[PACKED].encode_tree != NULL,
          "and one of now a writer");
    cf_error_clear(&err);
}

#endif

#else

static void test_without(void) {
    cf_codec_schema s = named(CF_SCHEMA_CAPNP, "{}", 2u, "M");

    no_codec(&s, CF_E_CAPABILITY, "compiled without CF_WITH_CAPNP");
    s.kind = CF_SCHEMA_CAPNP_PACKED;
    no_codec(&s, CF_E_CAPABILITY, "compiled without CF_WITH_CAPNP");
}

#endif /* CF_WITH_CAPNP */

int main(void) {
#if CF_WITH_CAPNP
    codecs();
    test_vectors();
    test_unknown();
    test_by_hand();
    test_defaults();
    test_refusals();
    test_costs();
    test_schemas();
#if CF_WITH_EMIT && CF_WITH_DOM
    test_written();
    test_written_by();
#if CF_WITH_JSON
    test_from_json();
    test_packed_runs();
    test_deepest();
#endif
#endif
    test_config();
    starved(&g_c[PACKED_NODE], "\x10\x01\x00\x00", 4u, 4);
#else
    test_without();
#endif
    return cf_test_done();
}
