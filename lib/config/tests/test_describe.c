/*
 * test_describe.c - what a table is for, and hidden keys (D-303): the usage of a
 * program with sections and with commands, the schema and back, a derived
 * configuration, and what is refused. C89.
 */

#include "configforge/configforge.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_define.h"
#include "configforge/cf_error.h"
#include "configforge/cf_text.h"

#include "cf_test.h"

#include <string.h>

static cf_error g_err = CF_ERROR_INIT;

static cf_builder* sections(void) {
    cf_builder* b = cf_build(NULL);

    (void)cf_builder_int(b, "server.port", 80, 0, 0, 0u);
    (void)cf_builder_int(b, "server.tls.age", 1, 0, 0, 0u);
    (void)cf_builder_int(b, "server-x.n", 1, 0, 0, 0u);
    (void)cf_builder_int(b, "peers.*.n", 1, 0, 0, 0u);
    (void)cf_builder_int(b, "zone.<name>.n", 1, 0, 0, 0u);
    (void)cf_builder_int(b, "dump", 0, 0, 0, (unsigned)CF_HIDDEN);
    (void)cf_builder_int(b, "secret.dump", 0, 0, 0, (unsigned)CF_HIDDEN);
    (void)cf_builder_int(b, "all", 0, 0, 0, 0u);
    (void)cf_builder_describe(b, "zone", "By name");
    (void)cf_builder_describe(b, "server", "Not this");
    (void)cf_builder_describe(b, "server", "Where it listens\nand how");
    (void)cf_builder_describe(b, "peers.*", "In turn");
    (void)cf_builder_describe(b, "secret", "Nothing to see");
    return b;
}

static cf_config* made(cf_builder* b) {
    cf_config* c = cf_builder_create(b, &g_err);

    check(c != NULL, (c != NULL) ? "it is created" : g_err.message);
    return c;
}

static const char k_sections[] = "Usage: tool [options]\n"
                                 "\nOptions:\n"
                                 "  --all <int>\n"
                                 "        default 0\n"
                                 "  --server-x.n <int>\n"
                                 "        default 1\n"
                                 "\n[peers.<n>] In turn\n"
                                 "  --peers.<n>.n <int>\n"
                                 "        default 1\n"
                                 "\n[server] Where it listens\n"
                                 "        and how\n"
                                 "  --server.port <int>\n"
                                 "        default 80\n"
                                 "  --server.tls.age <int>\n"
                                 "        default 1\n"
                                 "\n[zone] By name\n"
                                 "  --zone.<name>.n <int>\n"
                                 "        default 1\n";

static void test_sections(void) {
    static char text[2048];
    static char part[2048];
    cf_config*  c = made(sections());
    size_t      n;
    size_t      i;

    if (c == NULL) {
        return;
    }
    n = cf_usage(c, "tool", NULL, text, sizeof text);
    check_text(text, k_sections, "the usage of sections");
    check(n == strlen(k_sections), "its length");
    for (i = 0u; i <= n; ++i) {
        if ((cf_usage(c, "tool", NULL, part, i + 1u) != n) || (strlen(part) != i) ||
            (memcmp(part, text, i) != 0)) {
            check(CF_FALSE, "a short buffer has what fits");
            break;
        }
    }
    check(cf_get_int(c, "dump", 7) == 0, "a hidden key is read");
#if CF_WITH_REPORT && CF_WITH_SCHEMA && CF_WITH_JSON
    {
        static char again[8192];
        static char schema[8192];
        cf_builder* b = cf_build(NULL);
        cf_config*  d;

        (void)cf_schema(c, NULL, schema, sizeof schema);
        has(schema, "\"x-hidden\": true", "a hidden key in the schema");
        has(schema, "\"description\": \"In turn\"", "a list's tables");
        (void)cf_builder_schema(b, schema, strlen(schema), "s.json");
        d = made(b);
        if (d != NULL) {
            (void)cf_usage(d, "tool", NULL, text, sizeof text);
            has(text, "\n[server] Where it listens\n        and how\n", "read back");
            has(text, "\n[zone] By name\n", "a map's");
            lacks(text, "dump", "still hidden");
            (void)cf_schema(d, NULL, again, sizeof again);
            check_text(again, schema, "there and back");
            cf_config_free(d);
        }
    }
#endif
    {
        cf_config* d = cf_derive(c, "more", NULL, 0u, &g_err);

        check(d != NULL, "derived");
        if (d != NULL) {
            (void)cf_usage(d, "tool", NULL, text, sizeof text);
            check_text(text, k_sections, "a derived one says the same");
            cf_config_free(d);
        }
    }
    cf_config_free(c);
}

static void names(cf_builder* b, const char* key, const char* const* allowed) {
    cf_def d;

    cf_def_init(&d, CF_TYPE_TEXT, key);
    d.flags   = (unsigned)CF_COMMAND;
    d.allowed = allowed;
    (void)cf_builder_define(b, &d);
}

static cf_builder* tool(void) {
    static const char* const root[]   = {"serve", "remote", "status", NULL};
    static const char* const remote[] = {"add", "list", NULL};
    cf_builder*              b        = cf_build(NULL);

    names(b, "command", root);
    names(b, "remote.what", remote);
    (void)cf_builder_int(b, "serve.port", 80, 0, 0, 0u);
    (void)cf_builder_int(b, "verbose", 0, 0, 0, 0u);
    (void)cf_builder_int(b, "remote.add.n", 0, 0, 0, 0u);
    (void)cf_builder_describe(b, "serve", "Answers requests");
    (void)cf_builder_describe(b, "status", "Says how it is");
    (void)cf_builder_describe(b, "remote.add", "One more");
    return b;
}

static void usage_of(char* line1, char* line2, char* text, size_t cap) {
    static char prog[] = "tool";
    char*       argv[3];
    cf_builder* b = tool();
    cf_config*  c;

    argv[0] = prog;
    argv[1] = line1;
    argv[2] = line2;
    (void)cf_builder_cli(b, "cli", CF_RANK_CLI,
                         1 + ((line1 != NULL) ? 1 : 0) + ((line2 != NULL) ? 1 : 0),
                         argv);
    c       = made(b);
    text[0] = '\0';
    if (c != NULL) {
        (void)cf_usage(c, "tool", NULL, text, cap);
        cf_config_free(c);
    }
}

static void test_commands(void) {
    static char text[4096];
    static char serve[]  = "serve";
    static char remote[] = "remote";
    static char add[]    = "add";
    static char status[] = "status";

    usage_of(NULL, NULL, text, sizeof text);
    has(text,
        "\nCommands:\n"
        "  serve\n        Answers requests\n"
        "  remote\n"
        "  status\n        Says how it is\n"
        "\nOptions:\n",
        "the commands and what they are for");
    has(text, "\n[serve]\n  --serve.port <int>\n", "said once");
    has(text, "\n[remote.add] One more\n", "a command further in");
    usage_of(serve, NULL, text, sizeof text);
    lacks(text, "Commands:", "no command follows");
    has(text, "\n[serve] Answers requests\n  --port <int>\n", "the command's own");
    lacks(text, "remote", "nothing of another");
    usage_of(remote, add, text, sizeof text);
    has(text, "\n[remote.add] One more\n  --n <int>\n", "a command of a command");
    usage_of(status, NULL, text, sizeof text);
    has(text, "\nOptions:\n  --verbose <int>\n", "a command without a key");
}

#if CF_WITH_REPORT && CF_WITH_SCHEMA && CF_WITH_JSON
static void test_schema(void) {
    static char text[8192];
    static char again[8192];
    cf_config*  c = made(tool());
    cf_builder* b = cf_build(NULL);

    if (c == NULL) {
        cf_builder_abort(b);
        return;
    }
    (void)cf_schema(c, NULL, text, sizeof text);
    has(text, "\"enumDescriptions\": [\"Answers requests\", \"\", \"Says how it is\"]",
        "the word that editors know");
    cf_config_free(c);
    (void)cf_builder_schema(b, text, strlen(text), "s.json");
    c = made(b);
    if (c != NULL) {
        (void)cf_schema(c, NULL, again, sizeof again);
        check_text(again, text, "there and back");
        cf_config_free(c);
    }
}

/* What only describes, wherever it stands and whatever it is. */
static void test_schema_loose(void) {
    static const char k[] =
        "{\"description\": \"all\", \"properties\": {"
        "\"none\": {\"type\": \"object\", \"description\": \"no key\"},"
        "\"odd\": {\"type\": \"object\", \"description\": 5, \"properties\": {"
        "\"n\": {\"type\": \"integer\", \"x-hidden\": false}}},"
        "\"mode\": {\"type\": \"string\", \"enum\": [\"a\", \"b\"], "
        "\"enumDescriptions\": [\"A\", \"B\"]}}}";
    static const char wrong[] =
        "{\"properties\": {\"n\": {\"type\": \"integer\", \"x-hidden\": 1}}}";
    static char text[1024];
    cf_builder* b = cf_build(NULL);
    cf_config*  c;

    (void)cf_builder_schema(b, k, sizeof k - 1u, "s.json");
    c = made(b);
    if (c != NULL) {
        (void)cf_usage(c, "tool", NULL, text, sizeof text);
        lacks(text, "\n[", "a line for none of them but the values");
        cf_config_free(c);
    }
    b = cf_build(NULL);
    (void)cf_builder_schema(b, wrong, sizeof wrong - 1u, "s.json");
    check(cf_builder_create(b, &g_err) == NULL, "x-hidden is true or false");
    has(g_err.message, "x-hidden is true or false", "as it is said");
}
#endif

static void refused(const char* table, const char* text, const char* want) {
    cf_builder* b = sections();

    check(!cf_builder_describe(b, table, text), "refused at the call");
    check(cf_builder_create(b, &g_err) == NULL, "and at the end");
    has(g_err.message, want, "with the reason");
    check(g_err.code == CF_E_DEFINITION, "as a mistake of the contract");
}

static void test_refused(void) {
    refused("serve", "x", "'serve' is no table of a key and no command");
    refused("server.port", "x", "is no table of a key");
    refused("peers", "x", "'peers' is a list of tables: the text is that of 'peers.*'");
    refused("server", "", "is not empty");
    refused("server", NULL, "is not empty");
    refused("", "x", "has a name");
    refused(NULL, "x", "has a name");
    check(!cf_builder_describe(NULL, "a", "b"), "no builder");
}

int main(void) {
    test_sections();
    test_commands();
#if CF_WITH_REPORT && CF_WITH_SCHEMA && CF_WITH_JSON
    test_schema();
    test_schema_loose();
#endif
    test_refused();
    return cf_test_done();
}
