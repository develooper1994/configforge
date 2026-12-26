/*
 * test_subcommand.c - commands of a program, each with its keys (Y-75, D-296): which
 * key an option gives after one, what is not asked of the others, commands of a
 * command, the usage, and what a definition may not be. C89.
 */

#include "configforge/configforge.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_define.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_text.h"

#include "cf_test.h"

#include <string.h>

#define MAX_ARGS 14

static cf_error g_err = CF_ERROR_INIT;

static void names(cf_builder* b, const char* key, const char* const* allowed,
                  unsigned flags) {
    cf_def d;

    cf_def_init(&d, CF_TYPE_TEXT, key);
    d.flags   = (unsigned)CF_COMMAND | flags;
    d.allowed = allowed;
    (void)cf_builder_define(b, &d);
}

/* tool [-v] serve [-p <int>] <root>
   tool [-v] build [-p <profile>] [<targets>...]
   tool [-v] remote add <name> [-u <url>]
   tool [-v] remote list */
static cf_builder* tool(void) {
    static const char* const commands[] = {"serve", "build", "remote", NULL};
    static const char* const remotes[]  = {"add", "list", NULL};
    cf_builder*              b          = cf_build(NULL);
    cf_def                   d;

    (void)cf_builder_bool(b, "verbose", CF_FALSE, 0u);
    (void)cf_builder_alias(b, "verbose", "v");
    (void)cf_builder_text(b, "port", "outer", 0u);
    /* what a command has is defined before the command here, as a schema may do */
    (void)cf_builder_int(b, "serve.port", 80, 1, 65535, 0u);
    (void)cf_builder_alias(b, "serve.port", "p");
    (void)cf_builder_bool(b, "serve.tls", CF_TRUE, 0u);
    (void)cf_builder_text(b, "serve.root", NULL, CF_REQUIRED);
    (void)cf_builder_argument(b, "serve.root");
    (void)cf_builder_text(b, "build.profile", "debug", 0u);
    (void)cf_builder_alias(b, "build.profile", "p");
    cf_def_init(&d, CF_TYPE_TEXT, "build.targets");
    d.list_mode   = CF_LIST_REPLACE;
    d.has_default = CF_TRUE;
    (void)cf_builder_define(b, &d);
    (void)cf_builder_argument(b, "build.targets");
    names(b, "command", commands, CF_REQUIRED);
    names(b, "remote.what", remotes, CF_REQUIRED);
    (void)cf_builder_text(b, "remote.url", "none", 0u);
    (void)cf_builder_alias(b, "remote.url", "u");
    (void)cf_builder_text(b, "remote.add.name", NULL, CF_REQUIRED);
    (void)cf_builder_argument(b, "remote.add.name");
    return b;
}

/* `line` is the arguments with a blank between. */
static cf_config* run(cf_builder* b, const char* line) {
    static char text[256];
    char*       argv[MAX_ARGS];
    int         n = 0;
    char*       p = text;

    argv[n++] = text;
    (void)cf_fmt(text, sizeof text, "tool %s", line);
    while ((p = strchr(p, ' ')) != NULL && n < MAX_ARGS && p[1] != '\0') {
        *p++      = '\0';
        argv[n++] = p;
    }
    cf_error_clear(&g_err);
    (void)cf_builder_cli(b, "cli", CF_RANK_CLI, n, argv);
    return cf_builder_create(b, &g_err);
}

static void expect(const char* line, const char* key, const char* value) {
    cf_config*  c = run(tool(), line);
    char        buf[64];
    const char* text;

    check(c != NULL, line);
    if (c == NULL) {
        printf("  %s\n", g_err.message);
        return;
    }
    text = cf_get_text(c, key, NULL);
    if (text == NULL && cf_get_int(c, key, -1) != -1) {
        (void)cf_fmt(buf, sizeof buf, "%I", cf_get_int(c, key, -1));
        text = buf;
    } else if (text == NULL) {
        text = cf_get_bool(c, key, CF_FALSE) ? "true" : "false";
    } else {
        /* it is one */
    }
    check_text(text, value, line);
    cf_config_free(c);
}

static void refuse(cf_builder* b, const char* line, const char* why) {
    cf_config* c = run(b, line);

    check(c == NULL, line);
    has(g_err.message, why, line);
    cf_config_free(c);
}

static void test_scope(void) {
    expect("serve www", "command", "serve");
    expect("serve www", "serve.root", "www");
    expect("serve --port 81 www", "serve.port", "81");
    expect("serve --port=81 www", "port", "outer");
    expect("--port x serve www", "port", "x"); /* before the command, the program's */
    expect("--port x serve www", "serve.port", "80");
    expect("serve -p81 www", "serve.port", "81");
    expect("serve -vp 81 www", "serve.port", "81");
    expect("serve www -v", "verbose", "true");
    expect("serve --no-tls www", "serve.tls", "false");
    expect("serve -- --root", "serve.root", "--root");
    expect("--serve.port 82 serve www", "serve.port", "82");
    expect("build -p release", "build.profile", "release");
    expect("build -p release a b", "build.targets.1", "b");
    expect("build serve", "build.targets.0", "serve");
    expect("remote --url x list", "remote.url", "x");
    expect("remote list -u x", "remote.what", "list");
    expect("remote add origin -u x", "remote.add.name", "origin");
    expect("remote add origin --url x", "remote.url", "x");
}

static void test_refused(void) {
    refuse(tool(), "", "'command' is required");
    refuse(tool(), "sreve www", "command: not one of serve build remote");
    refuse(tool(), "sreve --port",
           "command: not one of"); /* and nothing about the port */
    refuse(tool(), "serve", "'serve.root' is required");
    refuse(tool(), "serve a b", "argv[3] is one argument too many");
    refuse(tool(), "remote", "'remote.what' is required");
    refuse(tool(), "remote add", "'remote.add.name' is required");
    refuse(tool(), "remote list x", "one argument too many");
    refuse(tool(), "build -p", "needs a value");
    refuse(tool(), "serve -uhttps://a:secret www",
           "argv[2]: '-u' is an option of another command");
    refuse(tool(), "serve -usecret www",
           "argv[2]: '-u' is an option of another command");
}

/* "-uSECRET" is an option of `remote`, and its value is nobody's to quote. */
static void test_unquoted(void) {
    static const char* const lines[] = {"serve -uhunter2 www", "-uhunter2 remote list",
                                        "build -uhunter2=x", "serve -vuhunter2 www"};
    cf_builder*              b;
    size_t                   i;

    for (i = 0; i < (sizeof lines / sizeof lines[0]); ++i) {
        refuse(tool(), lines[i], "is an option");
        check((strstr(g_err.message, "unter") == NULL) &&
                  (strstr(g_err.key, "unter") == NULL),
              "without the value");
    }
    b = tool();
    cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    refuse(b, "serve -xyz www", "unknown key 'xyz'");
}

/* A file gives the keys of every command, and the command itself. */
static void test_other_sources(void) {
    static const cf_pair pairs[] = {
        {"command", "build"}, {"build.profile", "release"}, {"serve.port", "90"}};
    cf_builder* b = tool();
    cf_config*  c;

    (void)cf_builder_memory(b, "pairs", CF_RANK_USER_FILE, pairs, 3);
    c = run(b, "-v");
    check(c != NULL, g_err.message);
    if (c != NULL) {
        check_text(cf_get_text(c, "command", ""), "build", "a file has the command");
        check(cf_get_int(c, "serve.port", 0) == 90, "and a key of another");
    }
    cf_config_free(c);
    b = tool();
    (void)cf_builder_memory(b, "pairs", CF_RANK_USER_FILE, pairs, 3);
    c = run(b, "serve www");
    check(c != NULL && cf_get_int(c, "serve.port", 0) == 90, "the command line wins");
    cf_config_free(c);
}

static void test_relations(void) {
    static const char* const other[] = {"serve.cert"};
    int                      i;

    for (i = 0; i < 2; ++i) {
        cf_builder* b = tool();

        (void)cf_builder_text(b, "serve.cert", NULL, 0u);
        (void)cf_builder_text(b, "serve.acme", NULL, 0u);
        check(
            cf_builder_relation(b, CF_REL_ONE_OF, "serve.acme", other, 1, NULL, &g_err),
            g_err.message);
        if (i == 0) {
            refuse(b, "serve www", "serve.cert");
        } else {
            cf_config* c = run(b, "build");

            check(c != NULL, "what a command needs is not asked of another");
            cf_config_free(c);
        }
    }
}

static void test_definitions(void) {
    static const char* const two[] = {"a", "b", NULL};
    cf_builder*              b     = cf_build(NULL);
    cf_def                   d;

    cf_def_init(&d, CF_TYPE_INT, "n");
    d.flags = CF_COMMAND;
    (void)cf_builder_define(b, &d);
    refuse(b, "", "CF_COMMAND is for one text with allowed values");
    b = cf_build(NULL);
    names(b, "one", two, 0u);
    names(b, "two", two, 0u);
    refuse(b, "", "one table has two keys with CF_COMMAND");
    b = cf_build(NULL);
    names(b, "one", two, 0u);
    names(b, "c.two", two, 0u);
    refuse(b, "", "is at the root or in the table of a command");

    /* what only two commands could share */
    b = cf_build(NULL);
    names(b, "one", two, 0u);
    (void)cf_builder_int(b, "a.x", 0, 0, 0, 0u);
    (void)cf_builder_int(b, "c.x", 0, 0, 0, 0u);
    (void)cf_builder_alias(b, "a.x", "x");
    (void)cf_builder_alias(b, "c.x", "x");
    refuse(b, "", "the option 'x' gives 'a.x', and cannot give 'c.x' too");
    b = cf_build(NULL);
    names(b, "one", two, 0u);
    cf_def_init(&d, CF_TYPE_INT, "a.x");
    d.list_mode = CF_LIST_REPLACE;
    (void)cf_builder_define(b, &d);
    (void)cf_builder_int(b, "c.x", 0, 0, 0, 0u);
    (void)cf_builder_argument(b, "a.x");
    (void)cf_builder_argument(b, "c.x");
    refuse(b, "", "no two commands have them");
}

#if CF_WITH_REPORT
static void test_usage(void) {
    static char text[4096];
    cf_config*  c = run(tool(), "serve www");

    check(c != NULL, g_err.message);
    if (c == NULL) {
        return;
    }
    (void)cf_usage(c, "tool", NULL, text, sizeof text);
    has(text, "Usage: tool serve [options] <root>\n", "the first line of a command");
    has(text, "  -p, --port <int>\n", "its keys as they are typed");
    has(text, "required; argument 1\n", "its argument");
    check(strstr(text, "profile") == NULL, "nothing of another command");
    check(strstr(text, "--command") == NULL, "nor the choice that is made");
    cf_config_free(c);

    c = run(tool(), "remote list");
    check(c != NULL, g_err.message);
    (void)cf_usage(c, "tool", NULL, text, sizeof text);
    has(text, "Usage: tool remote list [options]\n", "a command of a command");
    has(text, "  -u, --url <text>\n", "with the keys of both");
    cf_config_free(c);
}

static void test_usage_all(void) {
    static const char* const two[] = {"a", "b", NULL};
    static char              text[2048];
    cf_builder*              b = cf_build(NULL);
    cf_config*               c;

    names(b, "do", two, 0u);
    (void)cf_builder_int(b, "a.x", 0, 0, 0, 0u);
    c = run(b, "");
    check(c != NULL, g_err.message);
    (void)cf_usage(c, "tool", NULL, text, sizeof text);
    has(text, "Usage: tool [options] <a|b> ...\n", "the commands");
    has(text, "  --a.x <int>\n", "every key by its whole name");
    has(text, "the command", "which key it is");
    cf_config_free(c);
}
#endif

#if CF_WITH_JSON && CF_WITH_SCHEMA && CF_WITH_REPORT
static void test_schema(void) {
    static const char text[] =
        "{\"properties\": {\"serve\": {\"type\": \"object\", \"properties\": {"
        "\"port\": {\"type\": \"integer\", \"x-alias\": [\"p\"]}}},"
        "\"build\": {\"type\": \"object\", \"properties\": {"
        "\"path\": {\"type\": \"string\", \"x-alias\": [\"p\"]}}},"
        "\"cmd\": {\"enum\": [\"serve\", \"build\"], \"type\": \"string\", "
        "\"x-command\": true}}}";
    static char written[4096];
    cf_builder* b = cf_build(NULL);
    cf_config*  c;

    (void)cf_builder_schema(b, text, strlen(text), "s.json");
    c = run(b, "serve -p 1");
    check(c != NULL && cf_get_int(c, "serve.port", 0) == 1, g_err.message);
    (void)cf_schema(c, NULL, written, sizeof written);
    cf_config_free(c);
    b = cf_build(NULL);
    (void)cf_builder_schema(b, written, strlen(written), "w.json");
    c = run(b, "build -p x");
    check(c != NULL, g_err.message);
    check_text(cf_get_text(c, "build.path", ""), "x", "written and read again");
    cf_config_free(c);
}
#endif

int main(void) {
    test_scope();
    test_refused();
    test_unquoted();
    test_other_sources();
    test_relations();
    test_definitions();
#if CF_WITH_REPORT
    test_usage();
    test_usage_all();
#endif
#if CF_WITH_JSON && CF_WITH_SCHEMA && CF_WITH_REPORT
    test_schema();
#endif
    return cf_test_done();
}
