/*
 * test_schema_ref.c - a JSON Schema that names parts of itself (D-289), what may be
 * null, and the two rules that came with them: uniqueItems and multipleOf.
 */

#include <configforge/configforge.h>
#include <configforge/cf_alloc.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_test.h"

/* ------------------------------------------------------------------ *
 * The rules, without a schema
 * ------------------------------------------------------------------ */

/* `n` elements of an int list, the last one `last`. */
static cf_config* numbers(size_t n, cf_i64 last, unsigned flags, cf_error* err) {
    static cf_pair pairs[2001];
    static char    keys[2001][16];
    static char    values[2001][24];
    cf_builder*    b = cf_build(NULL);
    cf_def         d;
    size_t         i;

    for (i = 0; i < n; ++i) {
        const cf_i64 v = (i + 1u == n) ? last : (cf_i64)((i * 7919u) % 2003u);

        (void)cf_fmt(keys[i], sizeof keys[i], "n.%zu", i);
        (void)cf_fmt(values[i], sizeof values[i], "%I", v);
        pairs[i].key   = keys[i];
        pairs[i].value = values[i];
    }
    (void)cf_fmt(values[n], sizeof values[n], "%zu", n);
    pairs[n].key   = "n.count";
    pairs[n].value = values[n];
    cf_def_init(&d, CF_TYPE_INT, "n");
    d.list_mode = CF_LIST_REPLACE;
    d.flags     = flags;
    (void)cf_builder_define(b, &d);
    (void)cf_builder_memory(b, "given", CF_RANK_USER_FILE, pairs, n + 1u);
    return cf_builder_create(b, err);
}

static void test_unique(void) {
    static const size_t sizes[] = {2, 3, 31, 32, 33, 34, 100, 2000};
    static cf_error     err     = CF_ERROR_INIT;
    size_t              i;
    cf_config*          c;
    cf_builder*         b;
    cf_def              d;
    cf_value            dflt[2];

    for (i = 0; i < sizeof sizes / sizeof sizes[0]; ++i) {
        const size_t n = sizes[i];
        char         want[80];

        c = numbers(n, -1, CF_UNIQUE, &err);
        check(c != NULL, "a list of different values");
        cf_config_free(c);
        /* 0 is the value of n.0, and no other element's. */
        c = numbers(n, 0, CF_UNIQUE, &err);
        check(c == NULL && err.code == CF_E_VALIDATE, "a value that is there twice");
        cf_config_free(c);
        (void)cf_fmt(want, sizeof want,
                     "'n.%zu' has the value of 'n.0', and a value is once in 'n'",
                     n - 1u);
        has(err.message, want, "both are named");
        c = numbers(n, 0, 0u, &err);
        check(c != NULL, "which a list without the rule may have");
        cf_config_free(c);
    }
    b = cf_build(NULL);
    cf_def_init(&d, CF_TYPE_TEXT, "a");
    d.flags = CF_UNIQUE;
    (void)cf_builder_define(b, &d);
    c = cf_builder_create(b, &err);
    check(c == NULL, "one value is no list");
    has(err.message, "CF_UNIQUE is for a list", "and is told so");

    b = cf_build(NULL);
    cf_def_init(&d, CF_TYPE_TEXT, "a");
    d.flags       = CF_UNIQUE | CF_SENSITIVE;
    d.list_mode   = CF_LIST_REPLACE;
    d.has_default = CF_TRUE;
    cf_value_text(&dflt[0], "hush", 4);
    cf_value_text(&dflt[1], "hush", 4);
    d.list_defaults      = dflt;
    d.list_default_count = 2;
    (void)cf_builder_define(b, &d);
    c = cf_builder_create(b, &err);
    check(c == NULL && strstr(err.message, "hush") == NULL,
          "a default is held to it, and a secret not shown");
}

static cf_config* stepped(cf_i64 step, const char* given, cf_type type, unsigned flags,
                          cf_error* err) {
    cf_builder* b = cf_build(NULL);
    cf_pair     pair;
    cf_def      d;

    pair.key   = "n";
    pair.value = given;
    cf_def_init(&d, type, "n");
    d.step  = step;
    d.flags = flags;
    (void)cf_builder_define(b, &d);
    (void)cf_builder_memory(b, "given", CF_RANK_USER_FILE, &pair, 1);
    return cf_builder_create(b, err);
}

static void test_step(void) {
    static const struct {
        cf_i64      step;
        const char* given;
        cf_bool     holds;
    } all[]             = {{8, "0", CF_TRUE},
                           {8, "4096", CF_TRUE},
                           {8, "-16", CF_TRUE},
                           {8, "4097", CF_FALSE},
                           {8, "-15", CF_FALSE},
                           {1, "7", CF_TRUE},
                           {0, "7", CF_TRUE},
                           {2, "-9223372036854775808", CF_TRUE},
                           {3, "-9223372036854775808", CF_FALSE},
                           {CF_I64_MAX, "9223372036854775807", CF_TRUE},
                           {CF_I64_MAX, "1", CF_FALSE}};
    static cf_error err = CF_ERROR_INIT;
    cf_config*      c;
    cf_builder*     b;
    cf_def          d;
    size_t          i;

    for (i = 0; i < sizeof all / sizeof all[0]; ++i) {
        c = stepped(all[i].step, all[i].given, CF_TYPE_INT, 0u, &err);
        check((c != NULL) == (all[i].holds != CF_FALSE), all[i].given);
        cf_config_free(c);
    }
    c = stepped(8, "4097", CF_TYPE_INT, 0u, &err);
    check(c == NULL, "refused");
    has(err.message, "4097 is not a multiple of 8", "and says what of what");
    c = stepped(8, "4097", CF_TYPE_INT, CF_SENSITIVE, &err);
    check(c == NULL && strstr(err.message, "4097") == NULL, "a secret is not shown");
    c = stepped(-8, "8", CF_TYPE_INT, 0u, &err);
    check(c == NULL, "a step below 1");
    c = stepped(8, "8", CF_TYPE_TEXT, 0u, &err);
    check(c == NULL, "a step of a text");
    has(err.message, "a step is of an int", "says of what it is");

    b = cf_build(NULL);
    cf_def_init(&d, CF_TYPE_INT, "n");
    d.step        = 8;
    d.has_default = CF_TRUE;
    cf_value_int(&d.default_value, 9);
    (void)cf_builder_define(b, &d);
    c = cf_builder_create(b, &err);
    check(c == NULL, "a default is held to it");
    has(err.message, "the default 9 is not a multiple of 8", "by name");
}

/* The step and the flag in a table of fields. */
typedef struct sized {
    int    block;
    int    sizes[4];
    size_t nsizes;
} sized;

static const cf_field sized_fields[] = {
    CF_FIELD_INT(sized, block, "block", 4096, 0, 0),
    CF_FIELD_STEP(sized, 512),
    CF_FIELD_INT_WITH(sized, sizes[0], "sizes", 0, 0, 0, CF_UNIQUE, NULL),
    CF_FIELD_LIST(sized, sizes, nsizes),
    CF_FIELD_STEP(sized, 8),
};

static cf_bool sized_holds(const char* block, const char* last, cf_error* err) {
    cf_builder* b = cf_build(NULL);
    cf_pair     pairs[4];
    cf_config*  c;

    pairs[0].key   = "block";
    pairs[0].value = block;
    pairs[1].key   = "sizes.0";
    pairs[1].value = "8";
    pairs[2].key   = "sizes.1";
    pairs[2].value = last;
    pairs[3].key   = "sizes.count";
    pairs[3].value = "2";
    (void)cf_fields_define(b, CF_FIELDS_OF(sized_fields));
    (void)cf_builder_memory(b, "given", CF_RANK_USER_FILE, pairs, 4);
    c = cf_builder_create(b, err);
    if (c == NULL) {
        return CF_FALSE;
    }
    cf_config_free(c);
    return CF_TRUE;
}

static void test_fields(void) {
    static const cf_field none[] = {CF_FIELD_INT(sized, block, "block", 0, 0, 0),
                                    CF_FIELD_STEP(sized, 0)};
    static cf_error       err    = CF_ERROR_INIT;
    cf_builder*           b      = cf_build(NULL);

    check(sized_holds("1024", "16", &err), "multiples, each once");
    check(!sized_holds("1000", "16", &err), "no multiple");
    has(err.message, "not a multiple of 512", "of the field's step");
    check(!sized_holds("1024", "12", &err), "one of the list");
    has(err.message, "not a multiple of 8", "of the list's step");
    check(!sized_holds("1024", "8", &err), "one of the list twice");
    check(!cf_fields_define(b, CF_FIELDS_OF(none)), "a step of nothing");
    cf_config_free(cf_builder_create(b, &err));
    has(err.message, "its step is 1 or more", "and why");
}

#if CF_WITH_SCHEMA

/* ------------------------------------------------------------------ *
 * Schemas
 * ------------------------------------------------------------------ */

static cf_arena* g_ar;

/* The definitions of `text`, or NULL with why in g_err. */
static cf_error   g_err = CF_ERROR_INIT;
static cf_defset* read_schema(const char* text) {
    static cf_defset ds;

    cf_arena_free(g_ar);
    g_ar = cf_arena_new(NULL, 0);
    return (cf_defset_init(&ds, g_ar, 8) &&
            cf_defset_schema(&ds, text, strlen(text), "s.json", &g_err))
               ? &ds
               : NULL;
}

static const cf_def* def_of(const char* text, const char* key) {
    const cf_defset* ds = read_schema(text);

    if (ds == NULL) {
        printf("  %s\n", g_err.message);
        return NULL;
    }
    return cf_defset_find(ds, key, strlen(key));
}

static void refused(const char* text, const char* needle, const char* what) {
    check(read_schema(text) == NULL, what);
    has(g_err.message, needle, what);
    has(g_err.message, "s.json", "with the schema's name");
}

#define PORT                                                                           \
    "{\"type\": \"integer\", \"minimum\": 1, \"maximum\": 65535, "                     \
    "\"description\": \"A port\", \"default\": 80}"

static void test_ref(void) {
    const cf_def* d;
    cf_defset*    ds;

    d = def_of("{\"$defs\": {\"port\": " PORT "}, \"properties\": {"
               "\"a\": {\"$ref\": \"#/$defs/port\"}, "
               "\"b\": {\"$ref\": \"#/$defs/port\", \"default\": 443, "
               "\"description\": \"Another\"}}}",
               "a");
    check(d != NULL && d->type == CF_TYPE_INT && d->imax == 65535 &&
              d->default_value.u.i == 80 && strcmp(d->description, "A port") == 0,
          "a part, read in the place of its reference");
    d = def_of("{\"$defs\": {\"port\": " PORT "}, \"properties\": {"
               "\"b\": {\"$ref\": \"#/$defs/port\", \"default\": 443, "
               "\"description\": \"Another\"}}}",
               "b");
    check(d != NULL && d->imax == 65535 && d->default_value.u.i == 443 &&
              strcmp(d->description, "Another") == 0,
          "with the words beside it, the nearest of what describes");
    d = def_of("{\"definitions\": {\"port\": " PORT "}, \"properties\": {"
               "\"a\": {\"$ref\": \"#/definitions/port\"}}}",
               "a");
    check(d != NULL && d->imin == 1, "of definitions, as older schemas have it");
    d = def_of("{\"properties\": {\"a\": " PORT ", "
               "\"b\": {\"$ref\": \"#/properties/a\"}}}",
               "b");
    check(d != NULL && d->imin == 1, "of any place in the document");
    d = def_of("{\"$defs\": {\"a/b~c d%\": " PORT "}, \"properties\": {"
               "\"a\": {\"$ref\": \"#/%24defs/a~1b~0c%20d%25\"}}}",
               "a");
    check(d != NULL && d->imin == 1, "by a pointer with escapes");
    d = def_of("{\"$defs\": {\"x\": {\"allOf\": [{}, " PORT "]}}, \"properties\": {"
               "\"a\": {\"$ref\": \"#/$defs/x/allOf/1\"}}}",
               "a");
    check(d != NULL && d->imin == 1, "and with the number of an element");
    d = def_of("{\"$defs\": {\"a\": {\"$ref\": \"#/$defs/b\", \"maximum\": 65535}, "
               "\"b\": " PORT "}, \"properties\": {"
               "\"a\": {\"$ref\": \"#/$defs/a\", \"minimum\": 1}}}",
               "a");
    check(d != NULL && d->imin == 1, "a reference to a reference, saying the same");

    ds = read_schema(
        "{\"$ref\": \"#/$defs/all\", \"$defs\": {\"all\": {\"type\": \"object\", "
        "\"required\": [\"s\"], \"properties\": {\"s\": {\"$ref\": \"#/$defs/s\"}, "
#if CF_WITH_MEMBERS
        "\"l\": {\"type\": \"array\", \"items\": {\"$ref\": \"#/$defs/s\"}}, "
#endif
        "\"p\": {\"type\": \"array\", \"uniqueItems\": true, "
        "\"items\": {\"$ref\": \"#/$defs/n\"}}}}, "
        "\"n\": {\"type\": \"integer\", \"multipleOf\": 8}, "
        "\"s\": {\"type\": \"object\", \"properties\": {\"n\": {\"$ref\": "
        "\"#/$defs/n\"}}}}}");
    check(ds != NULL, "a document that is a reference itself");
    if (ds != NULL) {
        d = cf_defset_find(ds, "s.n", 3);
        check(d != NULL && d->step == 8, "a table");
        d = cf_defset_find(ds, "p", 1);
        check(d != NULL && d->list_mode == CF_LIST_REPLACE && d->step == 8 &&
                  (d->flags & CF_UNIQUE) != 0u,
              "a list");
#if CF_WITH_MEMBERS
        d = cf_defset_find(ds, "l.*.n", 5);
        check(d != NULL && d->step == 8, "and a list of tables");
#endif
    }
}

static void test_ref_adds(void) {
    cf_defset*    ds;
    const cf_def* d;

    /* pydantic before 2.9 and schemars: a reference with words beside it. */
    d = def_of("{\"$defs\": {\"port\": " PORT "}, \"properties\": {\"a\": "
               "{\"allOf\": [{\"$ref\": \"#/$defs/port\"}], \"default\": 5}}}",
               "a");
    check(d != NULL && d->imax == 65535 && d->default_value.u.i == 5,
          "an allOf of one reference");
    ds = read_schema(
        "{\"$defs\": {\"base\": {\"type\": \"object\", \"required\": [\"a\"], "
        "\"properties\": {\"a\": {\"type\": \"string\"}, \"b\": {\"type\": "
        "\"string\"}}}, \"r\": {\"dependentRequired\": {\"b\": [\"c\"]}}}, "
        "\"properties\": {\"t\": {\"allOf\": [{\"$ref\": \"#/$defs/base\"}, "
        "{\"$ref\": \"#/$defs/r\"}, {\"dependentRequired\": {\"c\": [\"b\"]}}], "
        "\"required\": [\"c\"], \"properties\": {\"c\": {\"type\": \"string\"}, "
        "\"b\": {\"type\": \"string\"}}}}}");
    check(ds != NULL, "a table of a base, more keys and two relations");
    if (ds == NULL) {
        printf("  %s\n", g_err.message);
        return;
    }
    d = cf_defset_find(ds, "t.a", 3);
    check(d != NULL && (d->flags & CF_REQUIRED) != 0u, "what the base requires");
    d = cf_defset_find(ds, "t.c", 3);
    check(d != NULL && (d->flags & CF_REQUIRED) != 0u, "and what is required here");
    check(ds->relations != NULL && ds->relations->next != NULL &&
              ds->relations->next->next == NULL,
          "both relations");
}

static void test_ref_refused(void) {
    static char big[70000];
    size_t      n;
    int         i;

#define REF(r) "{\"$defs\": {\"n\": 5}, \"properties\": {\"a\": {\"$ref\": " r "}}}"
    refused(REF("\"#/$defs/x\""), "'#/$defs/x' is a reference to nothing",
            "a part that is not there");
    refused(REF("\"#/$defs/n\""), "to what is no schema", "a part that is a number");
    refused(REF("\"#/$defs/n/x\""), "to nothing", "a part of a number");
    refused(REF("\"other.json#/x\""), "'other.json#/x' is a part of another document",
            "another document");
    refused(REF("\"\""), "another document", "an empty reference");
    refused(REF("5"), "$ref is a text", "a number");
    refused(REF("\"#name\""), "is no JSON Pointer", "an anchor");
    refused(REF("\"#/%2\""), "is no JSON Pointer", "half an escape");
    refused(REF("\"#/%zz\""), "is no JSON Pointer", "an escape of no digits");
    refused(REF("\"#/$defs/~2\""), "to nothing", "a '~' of another kind");
    refused(REF("\"#\""), "a part that has itself in it: # -> #", "the document");
    refused("{\"properties\": {\"a\": {\"$ref\": \"#/properties/a\"}}}",
            "#/properties/a -> #/properties/a", "itself");
    refused("{\"$defs\": {\"a\": {\"$ref\": \"#/$defs/b\"}, \"b\": {\"type\": "
            "\"object\", \"properties\": {\"x\": {\"$ref\": \"#/$defs/c\"}}}, \"c\": "
            "{\"type\": \"array\", \"items\": {\"$ref\": \"#/$defs/a\"}}}, "
            "\"properties\": {\"r\": {\"$ref\": \"#/$defs/a\"}}}",
            "in it: #/$defs/a -> #/$defs/b -> #/$defs/c -> #/$defs/a", "a circle");
    refused("{\"$defs\": {\"p\": " PORT "}, \"properties\": {\"a\": {\"$ref\": "
            "\"#/$defs/p\", \"maximum\": 80}}}",
            "'maximum' says another thing than the part it refers to",
            "two that contradict");
    refused("{\"$defs\": {\"p\": {\"properties\": {\"x\": " PORT "}}}, "
            "\"properties\": {\"a\": {\"$ref\": \"#/$defs/p\", \"properties\": "
            "{\"x\": {\"type\": \"string\"}}}}}",
            "'x' is said twice, and differently", "a key of two kinds");
    refused("{\"$defs\": {\"s\": {\"type\": \"string\", \"writeOnly\": true}}, "
            "\"properties\": {\"a\": {\"$ref\": \"#/$defs/s\", \"writeOnly\": "
            "false}}}",
            "'writeOnly' says another", "a secret is not made public by the way");
#undef REF
    /* Each part is two of the next: 2 to the 25th tables. */
    n = cf_fmt(big, sizeof big, "{\"$defs\": {");
    for (i = 0; i < 25; ++i) {
        n +=
            cf_fmt(&big[n], sizeof big - n,
                   "\"p%d\": {\"type\": \"object\", \"properties\": {\"a\": {\"$ref\": "
                   "\"#/$defs/p%d\"}, \"b\": {\"$ref\": \"#/$defs/p%d\"}}}, ",
                   i, i + 1, i + 1);
    }
    n += cf_fmt(&big[n], sizeof big - n,
                "\"p25\": {\"type\": \"object\"}}, \"properties\": {\"x\": {\"$ref\": "
                "\"#/$defs/p0\"}}}");
    refused(big, "bring are more than 4 MiB", "parts of parts of parts");
    /* A chain longer than anything nests. */
    n = cf_fmt(big, sizeof big, "{\"$defs\": {");
    for (i = 0; i < 1000; ++i) {
        n += cf_fmt(&big[n], sizeof big - n, "\"p%d\": {\"$ref\": \"#/$defs/p%d\"}, ",
                    i, i + 1);
    }
    n += cf_fmt(&big[n], sizeof big - n,
                "\"p1000\": " PORT "}, \"properties\": {\"x\": {\"$ref\": "
                "\"#/$defs/p0\"}}}");
    refused(big, "nest deeper than", "a chain of a thousand");
}

static void test_null(void) {
    cf_defset*    ds;
    const cf_def* d;

    d = def_of("{\"properties\": {\"a\": {\"anyOf\": [{\"type\": \"string\", "
               "\"maxLength\": 9}, {\"type\": \"null\"}], \"default\": null}}}",
               "a");
    check(d != NULL && d->type == CF_TYPE_TEXT && d->max_len == 9u && !d->has_default,
          "a text or null is a text without a default");
    d = def_of("{\"properties\": {\"a\": {\"type\": [\"null\", \"integer\"], "
               "\"default\": 5}}}",
               "a");
    check(d != NULL && d->type == CF_TYPE_INT && d->default_value.u.i == 5,
          "and so by a type of two names");
    d = def_of("{\"required\": [\"a\"], \"properties\": {\"a\": {\"type\": "
               "[\"null\", \"integer\"]}}}",
               "a");
    check(d != NULL && (d->flags & CF_REQUIRED) != 0u, "a required one is required");
    refused("{\"properties\": {\"a\": {\"anyOf\": [{\"type\": \"string\"}, "
            "{\"type\": \"integer\"}]}}}",
            "'anyOf'", "any of two types");
    refused("{\"properties\": {\"a\": {\"type\": \"array\", \"items\": {\"type\": "
            "[\"string\", \"null\"]}}}}",
            "never null", "a list with a null in it");
    refused("{\"properties\": {\"a\": {\"type\": \"string\", \"default\": null}}}",
            "not a value of its type", "a default of null for what is never null");

    ds = read_schema("{\"properties\": {\"t\": {\"anyOf\": [{\"type\": \"object\", "
                     "\"required\": [\"c\", \"k\"], \"properties\": {\"c\": {\"type\": "
                     "\"string\"}, \"k\": {\"type\": \"string\"}, \"v\": {\"type\": "
                     "\"integer\"}}}, {\"type\": \"null\"}]}}}");
    check(ds != NULL, "a table that may be null");
    if (ds != NULL) {
        d = cf_defset_find(ds, "t.c", 3);
        check(d != NULL && (d->flags & CF_REQUIRED) == 0u, "need not be there");
        check(ds->relations != NULL, "and is whole when it is");
    }
}

#if CF_WITH_JSON
/* What a document is under a schema: NULL, or why not. */
static const char* under(const char* schema, size_t n, const char* doc) {
    cf_builder* b = cf_build(NULL);
    cf_config*  c;

    (void)cf_builder_schema(b, schema, n, "s.json");
    (void)cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    (void)cf_builder_document(b, "a.json", CF_RANK_USER_FILE, doc, strlen(doc), NULL,
                              0);
    c = cf_builder_create(b, &g_err);
    if (c == NULL) {
        return g_err.message;
    }
    cf_config_free(c);
    return NULL;
}

static size_t slurp(const char* path, char* to, size_t cap) {
    FILE*  f = fopen(path, "rb");
    size_t n = 0;

    if (f != NULL) {
        n = fread(to, 1, cap, f);
        (void)fclose(f);
    }
    return n;
}

#if CF_WITH_MEMBERS
/* A table that may be null and requires a key: given by a list of tables it is there
   too, and where no relation can say so the schema is refused. */
static void test_null_given(void) {
#define NULLABLE(props, more)                                                          \
    "{\"properties\": {\"db\": {\"anyOf\": [{\"type\": \"object\", \"required\": "     \
    "[\"n\"], \"properties\": {\"n\": {\"type\": \"string\"}" props "}" more           \
    "}, {\"type\": \"null\"}]}}}"
    static const char hosts[] =
        NULLABLE(", \"h\": {\"type\": \"array\", \"items\": {\"type\": \"object\", "
                 "\"properties\": {\"a\": {\"type\": \"string\"}, \"b\": {\"type\": "
                 "\"string\"}}}}",
                 "");
    static const char names[] =
        NULLABLE(", \"m\": {\"type\": \"object\", \"additionalProperties\": "
                 "{\"type\": \"string\"}}",
                 "");
    static const char open[] = NULLABLE("", ", \"additionalProperties\": true");
    static const char inner[] =
        "{\"properties\": {\"l\": {\"type\": \"array\", \"items\": {\"type\": "
        "\"object\", \"properties\": {\"t\": {\"anyOf\": [{\"type\": \"object\", "
        "\"required\": [\"c\"], \"properties\": {\"c\": {\"type\": \"string\"}}}, "
        "{\"type\": \"null\"}]}}}}}}";
    const char* why;
#undef NULLABLE

    check(under(hosts, sizeof hosts - 1u, "{}") == NULL, "not there");
    check(under(hosts, sizeof hosts - 1u,
                "{\"db\": {\"n\": \"x\", \"h\": [{\"a\": \"y\"}]}}") == NULL,
          "whole");
    why = under(hosts, sizeof hosts - 1u, "{\"db\": {\"h\": [{\"a\": \"y\"}]}}");
    check(why != NULL && strstr(why, "db.n") != NULL, "given by its list alone");
    refused(names, "names that the user picks", "names in a table that may be null");
    refused(open, "an open part", "an open table that may be null");
    refused(inner, "a table in a list", "and one in a list");
}
#endif

#if CF_WITH_MEMBERS /* its schema has a list of tables */
/* A schema that pydantic 2 wrote, and documents that its class takes or not. */
static void test_pydantic(void) {
    static char  text[8192];
    const size_t n = slurp(CF_TEST_PYDANTIC, text, sizeof text);
    cf_builder*  b;
    cf_config*   c;
    const char*  why;

    check(n > 1000u && n < sizeof text, "the schema is there");
    why = under(text, n, "{}");
    check(why == NULL, "nothing given");
    if (why != NULL) {
        printf("  %s\n", why);
    }
    check(under(text, n,
                "{\"server\": {\"tls\": {\"cert\": \"c\", \"key\": \"k\"}}}") == NULL,
          "a table that may be null, whole");
    why = under(text, n, "{\"server\": {\"tls\": {\"cert\": \"c\"}}}");
    check(why != NULL && strstr(why, "server.tls.key") != NULL, "and in part");
    why = under(text, n, "{\"server\": {\"tls\": {\"key\": \"k\"}}}");
    check(why != NULL && strstr(why, "server.tls.cert") != NULL, "the other part");
    why = under(text, n, "{\"level\": \"loud\"}");
    check(why != NULL && strstr(why, "level") != NULL, "an enumeration");
    why = under(text, n, "{\"one\": \"y\"}");
    check(why != NULL && strstr(why, "one") != NULL, "a const");
    why = under(text, n, "{\"tags\": [\"a\", \"b\", \"a\"]}");
    check(why != NULL && strstr(why, "tags.2") != NULL, "a set");
    why = under(text, n, "{\"peers\": [{\"name\": \"a\", \"weight\": 3}]}");
    check(why != NULL && strstr(why, "multiple of 2") != NULL, "a step");
    why = under(text, n, "{\"peers\": [{\"weight\": 2}]}");
    check(why != NULL && strstr(why, "peers.0.name") != NULL, "a name of each");
    b = cf_build(NULL);
    (void)cf_builder_schema(b, text, n, "s.json");
    c = cf_builder_create(b, &g_err);
    check(c != NULL && cf_get_int(c, "server.port", 0) == 8080 &&
              cf_get_int(c, "admin.port", 0) == 9000,
          "the default of a table is one of its keys'");
    check(c != NULL && !cf_has(c, "server.tls.cert"), "and null is none");
    cf_config_free(c);
}
#endif
#endif

static void test_table_default(void) {
    const cf_def* d;

#define TABLE(dflt)                                                                    \
    "{\"properties\": {\"t\": {\"default\": " dflt ", \"required\": [\"a\"], "         \
    "\"properties\": {\"a\": {\"type\": \"integer\"}, \"u\": {\"properties\": "        \
    "{\"b\": {\"type\": \"integer\", \"default\": 1}}}}}}}"
    d = def_of(TABLE("{\"a\": 7, \"u\": {\"b\": 2}}"), "t.a");
    check(d != NULL && d->has_default && d->default_value.u.i == 7 &&
              (d->flags & CF_REQUIRED) == 0u,
          "a key's default from its table's");
    d = def_of(TABLE("{\"a\": 7, \"u\": {\"b\": 2}}"), "t.u.b");
    check(d != NULL && d->default_value.u.i == 2, "through a table in it");
    d = def_of(TABLE("{}"), "t.u.b");
    check(d != NULL && d->default_value.u.i == 1, "and its own where that has none");
    refused(TABLE("{\"x\": 7}"), "'x' is in the default of an object and no property",
            "a name that is no key");
    refused(TABLE("5"), "the default of an object is an object", "a number");
    refused(TABLE("{\"a\": \"x\"}"), "not a value of its type", "a value of no use");
#undef TABLE
}

static void test_written(void) {
#if CF_WITH_REPORT
    static char              one[4096], two[4096];
    static const char* const text =
        "{\"properties\": {\"a\": {\"type\": \"integer\", \"multipleOf\": 512}, "
        "\"l\": {\"type\": \"array\", \"uniqueItems\": true, \"items\": {\"type\": "
        "\"integer\", \"multipleOf\": 2}}}}";
    cf_defset* ds = read_schema(text);
    size_t     n;

    check(ds != NULL, "both rules are read");
    if (ds == NULL) {
        return;
    }
    n = cf_schema_write(ds, NULL, CF_TRUE, one, sizeof one, NULL);
    check(n != 0u, "and written");
    has(one, "\"multipleOf\": 512", "a step");
    has(one,
        "\"uniqueItems\": true, \"items\": { \"type\": \"integer\", "
        "\"multipleOf\": 2 }",
        "each at its place");
    ds = read_schema(one);
    check(ds != NULL &&
              cf_schema_write(ds, NULL, CF_TRUE, two, sizeof two, NULL) == n &&
              strcmp(one, two) == 0,
          "and read back the same");
#endif
    refused("{\"properties\": {\"a\": {\"type\": \"integer\", \"multipleOf\": 0}}}",
            "an integer from 1", "a step of nothing");
#if CF_WITH_REAL
    refused("{\"properties\": {\"a\": {\"type\": \"number\", \"multipleOf\": 1}}}",
            "no exact value", "a step of a real");
#endif
    refused("{\"properties\": {\"a\": {\"type\": \"string\", \"uniqueItems\": true}}}",
            "'uniqueItems'", "a rule of lists for a text");
    refused("{\"properties\": {\"a\": {\"type\": \"string\", \"const\": 5}}}",
            "a const of a string", "a const of another type");
}

/* ------------------------------------------------------------------ *
 * Without memory
 * ------------------------------------------------------------------ */

static long g_left;

static void* some_alloc(void* user, size_t n) {
    (void)user;
    return (g_left-- > 0) ? malloc(n) : NULL;
}
static void some_free(void* user, void* p) {
    (void)user;
    free(p);
}

static void test_memory(void) {
    static const char text[] =
        "{\"$defs\": {\"t\": {\"type\": \"object\", \"required\": [\"a\", \"b\"], "
        "\"properties\": {\"a\": {\"type\": \"string\", \"const\": \"x\"}, \"b\": "
        "{\"type\": \"integer\"}}}}, \"properties\": {\"t\": {\"anyOf\": [{\"allOf\": "
        "[{\"$ref\": \"#/$defs/t\"}]}, {\"type\": \"null\"}]}, \"l\": {\"type\": "
        "\"array\", \"items\": {\"$ref\": \"#/$defs/t/properties/b\"}}}}";
    cf_allocator a;
    long         most;
    cf_bool      ok = CF_FALSE;

    (void)memset(&a, 0, sizeof a);
    a.alloc   = some_alloc;
    a.release = some_free;
    for (most = 0; most < 500 && !ok; ++most) {
        cf_arena* ar;
        cf_defset ds;
        cf_error  err = CF_ERROR_INIT;

        g_left = most;
        ar     = cf_arena_new(&a, 64);
        if (ar == NULL) {
            continue;
        }
        if (cf_defset_init(&ds, ar, 1)) {
            ok = cf_defset_schema(&ds, text, sizeof text - 1u, "s.json", &err);
            check(ok || err.code == CF_E_MEMORY || err.code == CF_E_SOURCE ||
                      err.code == CF_E_DEFINITION,
                  "no memory is an error");
        }
        cf_arena_free(ar);
    }
    check(ok && most > 1, "and with enough it is read");
}

#endif /* CF_WITH_SCHEMA */

int main(void) {
    test_unique();
    test_step();
    test_fields();
#if CF_WITH_SCHEMA
    test_ref();
    test_ref_adds();
    test_ref_refused();
    test_null();
    test_table_default();
#if CF_WITH_JSON
#if CF_WITH_MEMBERS
    test_pydantic();
    test_null_given();
#endif
#endif
    test_written();
    test_memory();
    cf_arena_free(g_ar);
#endif
    return cf_test_done();
}
