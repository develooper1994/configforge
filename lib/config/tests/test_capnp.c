/*
 * test_capnp.c - Cap'n Proto by a compiled schema (D-266): what capnp writes of values
 * (capnp_vectors.h), plain and packed; messages laid out by hand, a word a line; the
 * refusals, each at its byte; schemas that are none; and what a hostile message may
 * cost.
 */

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
    PACKED,
    PACKED_NODE,
    TOPS
};

static cf_codec_schema g_s[TOPS];
static cf_codec        g_c[TOPS];

static void codecs(void) {
    static const char* const top[TOPS] = {"All",  "all.capnp:All", "Rule", "Node",
                                          "Old",  "Old",           "Tag",  "Tag",
                                          "Deft", "All",           "Node"};
    cf_error                 err       = CF_ERROR_INIT;
    int                      i;

    for (i = 0; i < TOPS; ++i) {
        const int more = (i >= NODE && i <= DEFT) || i == PACKED_NODE;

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
    test_config();
    starved(&g_c[PACKED_NODE], "\x10\x01\x00\x00", 4u, 4);
#else
    test_without();
#endif
    return cf_test_done();
}
