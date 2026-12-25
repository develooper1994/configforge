/*
 * test_relation.c - rules across keys (Y-30-m, D-211): through the call and
 * through a schema, held and broken, with the places in the message; what a
 * relation cannot be; and the schema written back.
 */

#include <configforge/cf_alloc.h>
#include <configforge/cf_define.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

static char     err_text[CF_MESSAGE_MAX];
static cf_error err = CF_ERROR_INIT;

/* The contract every case is over. */
static cf_builder* contract(void) {
    cf_builder* b = cf_build(NULL);

    cf_builder_bool(b, "tls.enabled", CF_FALSE, 0);
    cf_builder_text(b, "tls.cert", "none.pem", 0);
    cf_builder_text(b, "tls.key", NULL, CF_SENSITIVE);
    cf_builder_text(b, "tls.mode", "loose", 0);
    cf_builder_int(b, "pool.min", 1, 0, 100, 0);
    cf_builder_int(b, "pool.max", 10, 0, 100, 0);
    cf_builder_text(b, "db.url", NULL, 0);
    cf_builder_text(b, "db.host", NULL, 0);
    cf_builder_text(b, "db.socket", NULL, 0);
    cf_builder_text(b, "a.password", NULL, CF_SENSITIVE);
    return b;
}

/* What the pairs make, or NULL with the message kept. */
static cf_config* made(cf_builder* b, const cf_pair* pairs, size_t n) {
    cf_config* c;

    cf_builder_memory(b, "memory", CF_RANK_ENV, pairs, n);
    cf_error_clear(&err);
    c = cf_builder_create(b, &err);
    (void)cf_fmt(err_text, sizeof err_text, "%s", err.message);
    return c;
}

static void holds(cf_builder* b, const cf_pair* pairs, size_t n, const char* what) {
    cf_config* c = made(b, pairs, n);

    check(c != NULL, what);
    if (c == NULL) {
        printf("  %s\n", err_text);
    }
    cf_config_free(c);
}

/* Refused with CF_E_VALIDATE and a message that has every one of `parts`. */
static void breaks(cf_builder* b, const cf_pair* pairs, size_t n,
                   const char* const* parts, const char* what) {
    cf_config* c   = made(b, pairs, n);
    cf_bool    all = CF_TRUE;

    for (; *parts != NULL; ++parts) {
        if (strstr(err_text, *parts) == NULL) {
            all = CF_FALSE;
        }
    }
    check(c == NULL && err.code == CF_E_VALIDATE && all, what);
    if (c != NULL || err.code != CF_E_VALIDATE || !all) {
        printf("  code %d: %s\n", (int)err.code, err_text);
    }
    cf_config_free(c);
}

static cf_builder* related(cf_relation kind, const char* key, const char* o0,
                           const char* o1, const char* value) {
    cf_builder* b = contract();
    const char* others[2];

    others[0] = o0;
    others[1] = o1;
    cf_error_clear(&err);
    if (!cf_builder_relation(b, kind, key, others, (o1 != NULL) ? 2u : 1u, value,
                             &err)) {
        check(CF_FALSE, "the relation is taken");
        printf("  %s\n", err.message);
    }
    return b;
}

static void test_requires(void) {
    static const cf_pair     none[] = {{"pool.min", "2"}};
    static const cf_pair     both[] = {{"tls.key", "k"}, {"tls.cert", "c.pem"}};
    static const cf_pair     lone[] = {{"tls.key", "s3cr3t"}};
    static const char* const says[] = {"'tls.key' (memory", ") requires 'tls.cert'",
                                       "which no source sets", NULL};
    const char*              cert   = "tls.cert";

    holds(related(CF_REL_REQUIRES, "tls.key", cert, NULL, NULL), none, 1,
          "requires: a key that is not given asks for nothing");
    holds(related(CF_REL_REQUIRES, "tls.key", cert, NULL, NULL), both, 2,
          "requires: both given");
    breaks(related(CF_REL_REQUIRES, "tls.key", cert, NULL, NULL), lone, 1, says,
           "requires: the other's default does not satisfy it");
    check(strstr(err_text, "s3cr3t") == NULL, "requires: no value in the message");
    check(strcmp(err.key, "tls.key") == 0, "requires: the error is the key's");
}

static void test_at_least(void) {
    static const cf_pair     good[] = {{"pool.min", "5"}, {"pool.max", "5"}};
    static const cf_pair     bad[]  = {{"pool.min", "6"}, {"pool.max", "5"}};
    static const cf_pair     over[] = {{"pool.min", "11"}};
    static const char* const says[] = {"'pool.max' (memory",
                                       ") must be at least 'pool.min' (memory", NULL};
    static const char* const dflt[] = {"'pool.max' (its default) must be at least",
                                       NULL};

    holds(related(CF_REL_AT_LEAST, "pool.max", "pool.min", NULL, NULL), good, 2,
          "at least: equal is enough");
    breaks(related(CF_REL_AT_LEAST, "pool.max", "pool.min", NULL, NULL), bad, 2, says,
           "at least: below is refused");
    breaks(related(CF_REL_AT_LEAST, "pool.max", "pool.min", NULL, NULL), over, 1, dflt,
           "at least: a default is a value");
}

static void test_one_of(void) {
    static const cf_pair url[]   = {{"db.url", "x"}};
    static const cf_pair sock[]  = {{"db.socket", "x"}};
    static const cf_pair none[]  = {{"pool.min", "2"}};
    static const cf_pair two[]   = {{"db.url", "x"}, {"db.host", "y"}};
    static const cf_pair three[] = {
        {"db.url", "x"}, {"db.host", "y"}, {"db.socket", "z"}};
    static const char* const no[] = {
        "exactly one of 'db.url', 'db.host', 'db.socket' must be set; none is", NULL};
    static const char* const some[] = {"must be set; 2 are (memory", NULL};
    static const char* const all[]  = {"must be set; 3 are (memory", NULL};
    static const char* const both[] = {
        "exactly one of 'db.url', 'db.host' must be set; both are (memory", NULL};

    holds(related(CF_REL_ONE_OF, "db.url", "db.host", "db.socket", NULL), url, 1,
          "one of: the first");
    holds(related(CF_REL_ONE_OF, "db.url", "db.host", "db.socket", NULL), sock, 1,
          "one of: the last");
    breaks(related(CF_REL_ONE_OF, "db.url", "db.host", "db.socket", NULL), none, 1, no,
           "one of: none");
    breaks(related(CF_REL_ONE_OF, "db.url", "db.host", "db.socket", NULL), two, 2, some,
           "one of: two of three");
    breaks(related(CF_REL_ONE_OF, "db.url", "db.host", "db.socket", NULL), three, 3,
           all, "one of: all three");
    breaks(related(CF_REL_ONE_OF, "db.url", "db.host", NULL, NULL), two, 2, both,
           "one of: both of two");
}

static void test_at_most_one(void) {
    static const cf_pair url[]   = {{"db.url", "x"}};
    static const cf_pair none[]  = {{"pool.min", "2"}};
    static const cf_pair two[]   = {{"db.host", "x"}, {"db.socket", "y"}};
    static const cf_pair three[] = {
        {"db.url", "x"}, {"db.host", "y"}, {"db.socket", "z"}};
    static const cf_pair     cert[] = {{"tls.key", "k"}};
    static const char* const some[] = {
        "at most one of 'db.url', 'db.host', 'db.socket' may be set; 2 are (memory",
        NULL};
    static const char* const all[]  = {"may be set; 3 are (memory", NULL};
    static const char* const both[] = {
        "at most one of 'db.host', 'db.socket' may be set; both are (memory", NULL};
    const char* host = "db.host";

    holds(related(CF_REL_AT_MOST_ONE, "db.url", host, "db.socket", NULL), none, 1,
          "at most one: none");
    holds(related(CF_REL_AT_MOST_ONE, "db.url", host, "db.socket", NULL), url, 1,
          "at most one: one");
    breaks(related(CF_REL_AT_MOST_ONE, "db.url", host, "db.socket", NULL), two, 2, some,
           "at most one: two of three");
    breaks(related(CF_REL_AT_MOST_ONE, "db.url", host, "db.socket", NULL), three, 3,
           all, "at most one: all three");
    breaks(related(CF_REL_AT_MOST_ONE, host, "db.socket", NULL, NULL), two, 2, both,
           "at most one: both of two");
    holds(related(CF_REL_AT_MOST_ONE, "tls.key", "tls.cert", NULL, NULL), cert, 1,
          "at most one: a default is not given");
}

static void test_if_equals(void) {
    static const cf_pair off[]  = {{"tls.enabled", "false"}};
    static const cf_pair on[]   = {{"tls.enabled", "true"}};
    static const cf_pair full[] = {
        {"tls.enabled", "true"}, {"tls.cert", "c"}, {"tls.key", "k"}};
    static const char* const says[] = {"'tls.enabled' (memory",
                                       ") has a value that requires 'tls.cert'", NULL};
    static const char* const dflt[] = {
        "'tls.mode' (its default) has a value that requires 'tls.key'", NULL};

    holds(related(CF_REL_IF_EQUALS, "tls.enabled", "tls.cert", "tls.key", "true"), off,
          1, "if equals: another value asks for nothing");
    holds(related(CF_REL_IF_EQUALS, "tls.enabled", "tls.cert", "tls.key", "true"), full,
          3, "if equals: all given");
    breaks(related(CF_REL_IF_EQUALS, "tls.enabled", "tls.cert", "tls.key", "true"), on,
           1, says, "if equals: the value, and nothing given");
    breaks(related(CF_REL_IF_EQUALS, "tls.mode", "tls.key", NULL, "loose"), off, 1,
           dflt, "if equals: a default is a value");
}

/* Each refused at the call, and by cf_builder_create after it. */
static void refused(cf_relation kind, const char* key, const char* o0, const char* o1,
                    const char* value, const char* part, const char* what) {
    cf_builder* b = contract();
    cf_config*  c;
    const char* others[2];

    others[0] = o0;
    others[1] = o1;
    cf_error_clear(&err);
    check(!cf_builder_relation(b, kind, key, others, (o1 != NULL) ? 2u : 1u, value,
                               &err) &&
              err.code == CF_E_DEFINITION && strstr(err.message, part) != NULL,
          what);
    if (strstr(err.message, part) == NULL) {
        printf("  %s\n", err.message);
    }
    cf_error_clear(&err);
    c = cf_builder_create(b, &err);
    check(c == NULL && err.code == CF_E_DEFINITION, what);
    cf_config_free(c);
}

static void test_refused(void) {
    cf_builder* b;
    const char* others[1];

    refused((cf_relation)9, "tls.key", "tls.cert", NULL, NULL, "unknown kind",
            "refused: a kind");
    refused(CF_REL_REQUIRES, "tls.kye", "tls.cert", NULL, NULL, "'tls.kye'",
            "refused: a key");
    refused(CF_REL_REQUIRES, "tls.key", "tls.crt", NULL, NULL, "'tls.crt'",
            "refused: another key");
    refused(CF_REL_REQUIRES, "tls", "tls.cert", NULL, NULL, "'tls'",
            "refused: a table");
    refused(CF_REL_REQUIRES, "tls.key", "tls.key", NULL, NULL, "itself",
            "refused: the key itself");
    refused(CF_REL_AT_LEAST, "tls.mode", "pool.min", NULL, NULL, "two integers",
            "refused: at least of a text");
    refused(CF_REL_AT_LEAST, "pool.max", "pool.min", "pool.min", NULL, "one other",
            "refused: at least two");
    refused(CF_REL_REQUIRES, "tls.key", "tls.cert", NULL, "x", "CF_REL_IF_EQUALS",
            "refused: a value for requires");
    refused(CF_REL_IF_EQUALS, "tls.enabled", "tls.cert", NULL, NULL, "CF_REL_IF_EQUALS",
            "refused: no value to equal");
    refused(CF_REL_IF_EQUALS, "tls.enabled", "tls.cert", NULL, "maybe", "cannot have",
            "refused: a value the key cannot have");

    others[0] = "tls.cert";
    b         = contract();
    check(!cf_builder_relation(b, CF_REL_REQUIRES, "tls.key", others, 0, NULL, &err),
          "refused: no other key");
    check(!cf_builder_relation(b, CF_REL_REQUIRES, "tls.key", others, 1, NULL, NULL),
          "refused: a builder that has failed, with nowhere to say it");
    cf_builder_abort(b);
    cf_error_clear(&err);
    check(
        !cf_builder_relation(NULL, CF_REL_REQUIRES, "tls.key", others, 1, NULL, &err) &&
            err.code == CF_E_DEFINITION,
        "refused: no builder");
}

/* A derived configuration keeps the rules. */
static void test_derive(void) {
    static const cf_pair good[] = {{"pool.min", "5"}, {"pool.max", "6"}};
    static const cf_pair bad[]  = {{"pool.min", "7"}};
    cf_config*           c =
        made(related(CF_REL_AT_LEAST, "pool.max", "pool.min", NULL, NULL), good, 2);
    cf_config* d;

    check(c != NULL, "derive: the base");
    cf_error_clear(&err);
    d = cf_derive(c, "override", bad, 1, &err);
    check(d == NULL && err.code == CF_E_VALIDATE &&
              strstr(err.message, "must be at least") != NULL,
          "derive: a relation the override breaks");
    cf_config_free(d);
    cf_config_free(c);
}

/* A pattern (Y-39-m, D-218): one key's text, whose value is never quoted. */
#if CF_WITH_PATTERN
static cf_builder* patterned(const char* key, const char* pattern) {
    cf_builder* b = contract();

    cf_error_clear(&err);
    check(cf_builder_relation(b, CF_REL_MATCHES, key, NULL, 0, pattern, &err),
          "the pattern is taken");
    return b;
}

static void test_matches(void) {
    static const cf_pair     good[] = {{"db.host", "abc"}};
    static const cf_pair     bad[]  = {{"db.host", "aB1"}};
    static const cf_pair     key[]  = {{"a.password", "s3cr3t"}};
    static const cf_pair     none[] = {{"pool.min", "2"}};
    static const char* const says[] = {"'db.host' (memory",
                                       ") does not match the pattern '^[a-z]+$'", NULL};
    static const char* const dflt[] = {"'tls.mode' (its default)", NULL};
    static const char* const steps[] = {"needs more than 3 steps", NULL};
    const char*              other[] = {"db.url"};
    cf_builder*              b;
    cf_config*               c;
    cf_config*               d;

    holds(patterned("db.host", "^[a-z]+$"), good, 1, "matches: held");
    holds(patterned("db.host", "^[a-z]+$"), none, 1, "matches: a key with no value");
    breaks(patterned("db.host", "^[a-z]+$"), bad, 1, says, "matches: broken");
    breaks(patterned("a.password", "^[a-z]+$"), key, 1, says + 1, "matches: a secret");
    check(strstr(err_text, "s3cr3t") == NULL, "matches: no value in the message");
    breaks(patterned("tls.mode", "^strict$"), none, 1, dflt, "matches: a default");

    b = patterned("db.host", "^[a-z]+$");
    check(cf_builder_pattern_budget(b, 3ul), "matches: a budget");
    breaks(b, good, 1, steps, "matches: over the budget");
    b = patterned("db.host", "^[a-z]+$");
    check(cf_builder_pattern_budget(b, 0ul), "matches: no budget");
    holds(b, good, 1, "matches: unlimited");
    check(!cf_builder_pattern_budget(NULL, 0ul), "matches: no builder");

    c = made(patterned("db.host", "^[a-z]+$"), good, 1);
    cf_error_clear(&err);
    d = cf_derive(c, "override", bad, 1, &err);
    check(d == NULL && err.code == CF_E_VALIDATE, "matches: derived");
    cf_config_free(d);
    cf_config_free(c);

    refused(CF_REL_MATCHES, "db.host", "db.url", NULL, "a", "no other key",
            "refused: a pattern of two keys");
    b = contract();
    check(!cf_builder_relation(b, CF_REL_MATCHES, "db.host", other, 0, NULL, &err),
          "refused: no pattern");
    cf_builder_abort(b);
    b = contract();
    check(!cf_builder_relation(b, CF_REL_MATCHES, "pool.min", NULL, 0, "1", &err) &&
              strstr(err.message, "one text") != NULL,
          "refused: a pattern of a number");
    cf_builder_abort(b);
    cf_error_clear(&err);
    b = contract();
    check(!cf_builder_relation(b, CF_REL_MATCHES, "db.host", NULL, 0, "a(b", &err) &&
              err.code == CF_E_DEFINITION && strstr(err.message, "column 2") != NULL,
          "refused: a bad pattern, at its column");
    cf_builder_abort(b);
    b = patterned("db.host", "a");
    check(!cf_builder_relation(b, CF_REL_MATCHES, "db.host", NULL, 0, "b", &err) &&
              strstr(err.message, "already") != NULL,
          "refused: a second pattern");
    cf_builder_abort(b);
}
#else
static void test_matches(void) {
    cf_builder* b = contract();

    cf_error_clear(&err);
    check(!cf_builder_relation(b, CF_REL_MATCHES, "db.host", NULL, 0, "a", &err) &&
              err.code == CF_E_CAPABILITY,
          "matches: not in this build");
    cf_builder_abort(b);
}
#endif

#if CF_WITH_SCHEMA
#define PROPS                                                                          \
    "\"properties\": {\"mode\": {\"type\": \"string\"},"                               \
    " \"tls\": {\"properties\": {\"on\": {\"type\": \"boolean\"},"                     \
    " \"cert\": {\"type\": \"string\"}, \"key\": {\"type\": \"string\"},"              \
    " \"level\": {\"type\": \"integer\"}, \"floor\": {\"type\": \"integer\"}}"
#define ROOT PROPS "}}"
#define IN_TLS(more) "{" PROPS ", " more "}}}"
#define AT_ROOT(more) "{" ROOT ", " more "}"

static cf_builder* from_schema(const char* text) {
    cf_builder* b = cf_build(NULL);

    (void)cf_builder_schema(b, text, strlen(text), "s.json");
    return b;
}

/* It is a schema's "not" of two keys, one for each pair, and read again. */
static void test_at_most_one_schema(void) {
    static const cf_pair     two[]  = {{"db.host", "x"}, {"db.socket", "y"}};
    static const char* const says[] = {
        "at most one of 'db.host', 'db.socket' may be set; both are (memory", NULL};
#if CF_WITH_REPORT
    static const cf_pair url[] = {{"db.url", "x"}};
    static char          written[4096];
    cf_config*           c = made(
        related(CF_REL_AT_MOST_ONE, "db.url", "db.host", "db.socket", NULL), url, 1);
    size_t n     = (c != NULL) ? cf_schema(c, NULL, written, sizeof written) : 0u;
    size_t pairs = 0u;
    size_t i;

    check((n > 0u) && (n < sizeof written), "at most one: written");
    cf_config_free(c);
    for (i = 0u; (i + 5u <= n) && (n < sizeof written); ++i) {
        if (memcmp(written + i, "\"not\"", 5) == 0) {
            ++pairs;
        }
    }
    check(pairs == 3u, "at most one: a schema for each pair");
    breaks(from_schema(written), two, 2, says, "at most one: read again, broken");
    holds(from_schema(written), url, 1, "at most one: read again, held");
#endif
    breaks(from_schema("{\"properties\": {\"db\": {\"properties\": {\"host\": "
                       "{\"type\": \"string\"}, \"socket\": {\"type\": "
                       "\"string\"}}, \"not\": {\"required\": [\"host\", "
                       "\"socket\"]}}}}"),
           two, 2, says, "at most one: as a schema is written by hand");
}

static void test_schema(void) {
    static const cf_pair     on[]    = {{"tls.on", "true"}};
    static const cf_pair     off[]   = {{"tls.on", "false"}};
    static const cf_pair     key[]   = {{"tls.key", "k"}};
    static const cf_pair     two[]   = {{"tls.key", "k"}, {"tls.cert", "c"}};
    static const cf_pair     mode[]  = {{"mode", "b"}};
    static const cf_pair     low[]   = {{"tls.level", "1"}, {"tls.floor", "2"}};
    static const char* const cert[]  = {"requires 'tls.cert'", NULL};
    static const char* const least[] = {"'tls.level' (memory", "at least 'tls.floor'",
                                        NULL};
    static const char* const one[]   = {"'tls.cert', 'tls.key'", "both are", NULL};
    const char*              s;

    s = IN_TLS("\"dependentRequired\": {\"key\": [\"cert\"], \"on\": []}");
    breaks(from_schema(s), key, 1, cert, "schema: dependentRequired, broken");
    holds(from_schema(s), two, 2, "schema: dependentRequired, held");
    holds(from_schema(s), on, 1, "schema: an empty dependentRequired");

    s = IN_TLS("\"if\": {\"properties\": {\"on\": {\"const\": true}}, \"required\": "
               "[\"on\"]}, \"then\": {\"required\": [\"cert\", \"key\"]}");
    breaks(from_schema(s), on, 1, cert, "schema: if a const, broken");
    holds(from_schema(s), off, 1, "schema: if a const, held");

    s = AT_ROOT("\"if\": {\"properties\": {\"mode\": {\"enum\": [\"a\", \"b\"]}}, "
                "\"required\": [\"mode\"]}, \"then\": {\"properties\": {\"tls\": "
                "{\"required\": [\"cert\"]}}, \"required\": [\"tls\"]}");
    breaks(from_schema(s), mode, 1, cert, "schema: if an enum, a key of another table");
    holds(from_schema(s), key, 1, "schema: an absent key has no value");

    s = IN_TLS("\"oneOf\": [{\"required\": [\"cert\"]}, {\"required\": [\"key\"]}]");
    breaks(from_schema(s), two, 2, one, "schema: oneOf, both");
    holds(from_schema(s), key, 1, "schema: oneOf, one");

    s = AT_ROOT("\"allOf\": [{\"x-configforge-atleast\": {\"key\": \"tls.level\", "
                "\"other\": \"tls.floor\"}}, {\"oneOf\": [{\"required\": [\"mode\"]}, "
                "{\"properties\": {\"tls\": {\"required\": [\"level\"]}}, "
                "\"required\": [\"tls\"]}]}]");
    breaks(from_schema(s), low, 2, least, "schema: at least, in an allOf");
    holds(from_schema(s), mode, 1, "schema: the allOf's other, held");
}

static void test_schema_refused(void) {
    static const struct {
        const char* text;
        const char* says;
        const char* what;
    } cases[] = {
        {IN_TLS("\"oneOf\": [{\"type\": \"string\"}, {\"required\": [\"key\"]}]"),
         "\"required\": [names]", "a oneOf of types"},
        {IN_TLS("\"oneOf\": [{\"required\": [\"cert\", \"on\"]}, {\"required\": "
                "[\"key\"]}]"),
         "asks for one key", "a oneOf of two keys at once"},
        {IN_TLS("\"oneOf\": [{\"required\": [\"key\"]}]"), "two keys or more",
         "a oneOf of one"},
        {IN_TLS("\"not\": {\"required\": [\"key\"]}"), "is of two keys",
         "a not of one"},
        {IN_TLS("\"not\": {\"required\": [\"key\", \"cert\", \"on\"]}"),
         "is of two keys", "a not of three"},
        {IN_TLS("\"not\": {\"type\": \"string\"}"), "\"required\": [names]",
         "a not of a type"},
        {IN_TLS("\"not\": 1"), "s.json:", "a not that is no schema"},
        {IN_TLS("\"anyOf\": [{\"required\": [\"key\"]}]"), "'anyOf'", "anyOf"},
        {IN_TLS("\"allOf\": [{\"required\": [\"key\"]}]"), "'required'",
         "an allOf of more than relations"},
        {IN_TLS("\"if\": {\"required\": [\"key\"]}"), "together", "if with no then"},
        {IN_TLS("\"then\": {\"required\": [\"key\"]}"), "together", "then with no if"},
        {IN_TLS("\"if\": {\"required\": [\"key\"]}, \"then\": {\"required\": "
                "[\"cert\"]}, \"else\": {\"required\": [\"on\"]}"),
         "'else'", "else"},
        {IN_TLS("\"if\": {\"properties\": {\"on\": {\"const\": true}}}, \"then\": "
                "{\"required\": [\"cert\"]}"),
         "\"required\"", "if a value, an absent key passing"},
        {IN_TLS("\"if\": {\"properties\": {\"on\": {\"const\": true}}, \"required\": "
                "[\"key\"]}, \"then\": {\"required\": [\"cert\"]}"),
         "'on' is asked about", "if a value, another key required"},
        {IN_TLS("\"if\": {\"properties\": {\"key\": {\"pattern\": \"^a\"}}, "
                "\"required\": [\"key\"]}, \"then\": {\"required\": [\"cert\"]}"),
         "'pattern'", "if a pattern"},
        {IN_TLS("\"if\": {\"required\": [\"key\", \"on\"]}, \"then\": {\"required\": "
                "[\"cert\"]}"),
         "asks about one key", "if two keys"},
        {IN_TLS("\"if\": {\"required\": [\"key\"]}, \"then\": {\"properties\": "
                "{\"cert\": {\"const\": \"x\"}}, \"required\": [\"cert\"]}"),
         "in \"if\" only", "then a value"},
        {IN_TLS("\"if\": {\"properties\": {\"level\": {\"const\": \"x\"}}, "
                "\"required\": [\"level\"]}, \"then\": {\"required\": [\"cert\"]}"),
         "cannot have", "if a value of another type"},
        {IN_TLS("\"if\": {\"properties\": {\"level\": {\"const\": \"1\"}}, "
                "\"required\": [\"level\"]}, \"then\": {\"required\": [\"cert\"]}"),
         "of another type", "if a number is a text of it"},
        {IN_TLS("\"if\": {\"properties\": {\"key\": {\"enum\": [\"a\", 1]}}, "
                "\"required\": [\"key\"]}, \"then\": {\"required\": [\"cert\"]}"),
         "of another type", "if a text is one of a number"},
        {IN_TLS("\"dependentRequired\": {\"key\": [\"crt\"]}"), "'tls.crt'",
         "dependentRequired of no key"},
        {IN_TLS("\"dependentRequired\": {\"key\": \"cert\"}"), "array of names",
         "dependentRequired of a text"},
        {IN_TLS("\"x-configforge-atleast\": {\"key\": \"level\"}"), "\"other\"",
         "at least nothing"},
        {IN_TLS("\"x-configforge-atleast\": {\"key\": \"cert\", \"other\": \"key\"}"),
         "two integers", "at least of texts"}};
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        cf_config* c;

        cf_error_clear(&err);
        c = cf_builder_create(from_schema(cases[i].text), &err);
        check(c == NULL && err.code == CF_E_DEFINITION &&
                  strstr(err.message, cases[i].says) != NULL,
              cases[i].what);
        if (c != NULL || strstr(err.message, cases[i].says) == NULL) {
            printf("  %s: code %d: %s\n", cases[i].what, (int)err.code, err.message);
        }
        cf_config_free(c);
    }
    /* With nowhere to say why, each is refused all the same. */
    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        cf_arena* ar = cf_arena_new(NULL, 0);
        cf_defset ds;

        check(cf_defset_init(&ds, ar, 8) &&
                  !cf_defset_schema(&ds, cases[i].text, strlen(cases[i].text), "s.json",
                                    NULL),
              cases[i].what);
        cf_arena_free(ar);
    }
}

/* The keyword, refused by name in a build without the engine. */
static void test_schema_pattern(void) {
    static const char text[] = "{\"properties\": {\"name\": {\"type\": \"string\", "
                               "\"pattern\": \"^[a-z]+$\"}}}";
#if CF_WITH_PATTERN
    static const cf_pair     good[] = {{"name", "abc"}};
    static const cf_pair     bad[]  = {{"name", "aB1"}};
    static const char* const says[] = {"'name' (memory", "'^[a-z]+$'", NULL};
    static const struct {
        const char* text;
        const char* says;
    } wrong[] = {{"{\"type\": \"string\", \"pattern\": 1}", "a text"},
                 {"{\"type\": \"string\", \"pattern\": \"a\\u0000b\"}", "a NUL"},
                 {"{\"type\": \"string\", \"pattern\": \"(?=a)\"}", "look-around"},
                 {"{\"type\": \"integer\", \"pattern\": \"a\"}", "'pattern'"},
                 {"{\"type\": \"array\", \"items\": {\"type\": \"string\", "
                  "\"pattern\": \"a\"}}",
                  "one text"}};
    size_t i;
#if CF_WITH_REPORT
    static char written[2048];
    cf_config*  c = made(from_schema(text), good, 1);

    check(cf_schema(c, NULL, written, sizeof written) > 0 &&
              strstr(written, "\"pattern\": \"^[a-z]+$\"") != NULL &&
              strstr(written, "allOf") == NULL,
          "schema: the pattern written back, with its key");
    cf_config_free(c);
    breaks(from_schema(written), bad, 1, says, "schema: and read again");
#endif
    holds(from_schema(text), good, 1, "schema: a pattern, held");
    breaks(from_schema(text), bad, 1, says, "schema: a pattern, broken");
    for (i = 0; i < sizeof wrong / sizeof wrong[0]; ++i) {
        char       whole[256];
        cf_config* none;

        (void)cf_fmt(whole, sizeof whole, "{\"properties\": {\"k\": %s}}",
                     wrong[i].text);
        cf_error_clear(&err);
        none = cf_builder_create(from_schema(whole), &err);
        check(none == NULL && strstr(err.message, wrong[i].says) != NULL,
              wrong[i].text);
        if (none == NULL && strstr(err.message, wrong[i].says) == NULL) {
            printf("  %s\n", err.message);
        }
        cf_config_free(none);
    }
#else
    cf_config* c;

    cf_error_clear(&err);
    c = cf_builder_create(from_schema(text), &err);
    check(c == NULL && strstr(err.message, "'pattern'") != NULL,
          "schema: a pattern, refused by name");
    cf_config_free(c);
#endif
}

#if CF_WITH_REPORT
/* Written, read and written again: the same text, and the same rules. */
static void test_written(void) {
    static char              first[8192];
    static char              second[8192];
    static const cf_pair     on[]     = {{"tls.enabled", "true"}, {"db.url", "x"}};
    static const char* const cert[]   = {"requires 'tls.cert'", NULL};
    static const char* const least[]  = {"pool.min", NULL};
    static const char* const one[]    = {"db.host", "db.socket", NULL};
    static const char* const url[]    = {"db.url", NULL};
    static const char* const secret[] = {"tls.cert", "tls.key", NULL};
    cf_builder*              b        = contract();
    cf_config*               c;
    size_t                   n;

    check(
        cf_builder_relation(b, CF_REL_ONE_OF, "db.url", one, 2, NULL, &err) &&
            cf_builder_relation(b, CF_REL_AT_LEAST, "pool.max", least, 1, NULL, &err) &&
            cf_builder_relation(b, CF_REL_REQUIRES, "a.password", url, 1, NULL, &err) &&
            cf_builder_relation(b, CF_REL_IF_EQUALS, "tls.enabled", secret, 2, "true",
                                &err),
        "written: four relations");
    c = made(b, on + 1, 1);
    check(c != NULL, "written: the configuration");
    n = cf_schema(c, NULL, first, sizeof first);
    check(n > 0 && n < sizeof first, "written: the schema");
    check(strstr(first, "\"allOf\": [\n") != NULL &&
              strstr(first, "{ \"x-configforge-atleast\": { \"key\": \"pool.max\", "
                            "\"other\": \"pool.min\" } }") != NULL,
          "written: the relations, in an allOf");
    cf_config_free(c);

    b = from_schema(first);
    c = made(b, on + 1, 1);
    check(c != NULL, "written: read back");
    if (c == NULL) {
        printf("  %s\n%s\n", err_text, first);
    }
    n = cf_schema(c, NULL, second, sizeof second);
    check(n > 0 && strcmp(first, second) == 0, "written: twice the same");
    cf_config_free(c);
    breaks(from_schema(first), on, 2, cert, "written: the rules hold as before");

    /* What a sensitive key is compared with stays out, wherever the rule is. */
    b = cf_build(NULL);
    cf_builder_text(b, "db.mode", "m", CF_SENSITIVE);
    cf_builder_text(b, "db.host", "h", 0);
    cf_builder_text(b, "db.url", "u", 0);
    check(
        cf_builder_relation(b, CF_REL_IF_EQUALS, "db.mode", url, 1, "WITHHELD", &err) &&
            cf_builder_relation(b, CF_REL_REQUIRES, "db.host", url, 1, NULL, &err) &&
            cf_builder_relation(b, CF_REL_IF_EQUALS, "db.mode", url, 1, "WITHHELD",
                                &err),
        "written: three relations, two on a sensitive value");
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_schema(c, NULL, first, sizeof first) != 0,
          "written: their schema");
    lacks(first, "WITHHELD", "written: without the value");
    check(strstr(first, "\"allOf\": [\n    { \"if\"") != NULL &&
              strstr(first, "}\n  ]\n}") != NULL,
          "written: with the other relation, alone in its list");
    cf_config_free(c);
}
#endif /* CF_WITH_REPORT */
#endif /* CF_WITH_SCHEMA */

int main(void) {
    test_requires();
    test_at_least();
    test_one_of();
    test_at_most_one();
#if CF_WITH_SCHEMA
    test_at_most_one_schema();
#endif
    test_if_equals();
    test_refused();
    test_derive();
    test_matches();
#if CF_WITH_SCHEMA
    test_schema_pattern();
    test_schema();
    test_schema_refused();
#if CF_WITH_REPORT
    test_written();
#endif
#endif
    cf_error_clear(&err);
    return cf_test_done();
}
