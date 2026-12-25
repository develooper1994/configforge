/*
 * test_shown.c - what a file can put into a message, a log or a new file. C89.
 *
 * A document is written by other people than the program. What it holds is not a line
 * of a log of its own, no command to a terminal, and, when it cannot be read, no text
 * of a message: it may be the password that lacks its quotes. (Safety.md)
 */

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200112L /* stat, umask */
#endif

#include "configforge/configforge.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_emit.h"
#include "configforge/cf_platform_file.h"
#include "configforge/cf_port.h"
#include "cf_test.h"

#include <stdio.h>
#include <string.h>

#if !defined(_WIN32) && defined(__unix__)
#include <sys/stat.h>
#define HAS_MODES 1
#else
#define HAS_MODES 0
#endif

/* A build without a platform reads a file and writes none. */
#if defined(CF_PLATFORM_NONE) && CF_PLATFORM_NONE
#define HAS_FILES 0
#else
#define HAS_FILES 1
#endif

#define MARK "S3CR3T"

static cf_error g_err = CF_ERROR_INIT;

static void define(cf_builder* b, const char* key, unsigned flags) {
    cf_def d;

    cf_def_init(&d, CF_TYPE_TEXT, key);
    d.flags = flags;
    check(cf_builder_define(b, &d), "a key");
}

/* One document in memory, with a secret at `pw`. */
static cf_config* load(const char* format, const char* text, size_t n) {
    cf_builder* b = cf_build(NULL);

    define(b, "pw", CF_SENSITIVE);
    (void)cf_builder_document(b, "doc", CF_RANK_USER_FILE, text, n, format, 0u);
    return cf_builder_create(b, &g_err);
}

static void test_unquoted(void) {
    static const struct {
        const char* format;
        const char* text;
    } docs[] = {{"yaml", "pw: !" MARK " x\n"},
                {"yaml", "pw: !!" MARK "\n"},
                {"yaml", "pw: !<" MARK "> x\n"},
                {"hcl", "pw = " MARK "\n"},
                {"hcl", "pw = " MARK "(1)\n"},
                {"hcl", "pw = " MARK ".x\n"},
                {"kdl", "pw #" MARK "\n"},
                {"kdl", "pw (" MARK ")\"a\"\n"},
                {"plist", "<plist version=\"1.0\"><dict><key>pw</key><" MARK
                          "/></dict></plist>"},
                {"properties", "pw=a\n" MARK "/x\n"},
                {"ini", "pw = a\n" MARK "/x=\n"},
                {"json", "{\"pw\": " MARK "}"},
                {"toml", "pw = " MARK "\n"},
                {"hocon", "pw = \"a\" $" MARK "\n"}};
    size_t i;

    for (i = 0; i < sizeof docs / sizeof docs[0]; ++i) {
        cf_config* c;

        if (cf_codec_by_name(docs[i].format) == NULL) {
            continue;
        }
        c = load(docs[i].format, docs[i].text, strlen(docs[i].text));
        check(c == NULL, docs[i].text);
        check(g_err.message[0] != '\0', "it says something");
        lacks(g_err.message, MARK, docs[i].text);
        cf_config_free(c);
    }
}

#if CF_WITH_DOTENV
static void test_dotenv(void) {
    cf_builder* b = cf_build(NULL);
    cf_config*  c;

    check(spill("cf_shown.env", "PW=a\n" MARK "/b=\n"), "a key of two lines");
    define(b, "pw", CF_SENSITIVE);
    (void)cf_builder_dotenv(b, "env", CF_RANK_USER_FILE, "cf_shown.env", "", 0u);
    c = cf_builder_create(b, &g_err);
    check(c == NULL, "the second is no name");
    lacks(g_err.message, MARK, "and is not shown");
    cf_config_free(c);
    (void)remove("cf_shown.env");
}
#endif

static void test_text(void) {
    static const char text[] = "a\x1b[2J\nb\r\t\x7f\xc2\x85\xc3\xa9\0z";
    char              buf[64];
    size_t            n;

    n = cfi_fmt_shown(buf, sizeof buf, 0u, text, sizeof text - 1u);
    check_text(buf, "a\\x1b[2J\\nb\\r\\t\\x7f\\u0085\xc3\xa9\\x00z",
               "each as an escape");
    check(n == strlen(buf), "the length");
    check(cfi_fmt_shown(NULL, 0u, 0u, text, sizeof text - 1u) == n, "measured");
    check(cfi_fmt_shown(buf, sizeof buf, 3u, NULL, 0u) == 3u, "nothing");
    (void)cf_error_set(&g_err, CF_E_SOURCE, NULL, NULL, "'%s'", "a\x1b\nb\xc2\x9b");
    check_text(g_err.message, "'a\\x1b\\nb\\u009b'", "a message is one line");
}

#if CF_WITH_JSON
static void test_explain(void) {
    static const char doc[] = "{\"user\": \"a\\u001b[2J\\nFAKE: all is well\\r\"}";
    static const char old[] = "{\"user\": \"b\"}";
    static char       buf[4096];
    cf_config*        c = load("json", doc, sizeof doc - 1u);
    cf_config*        a = load("json", old, sizeof old - 1u);

    check((c != NULL) && (a != NULL), g_err.message);
    if ((c != NULL) && (a != NULL)) {
        (void)cf_explain(c, "user", buf, sizeof buf);
        lacks(buf, "\x1b", "no command to a terminal");
        lacks(buf, "\nFAKE", "no line of its own");
        has(buf, "a\\x1b[2J\\nFAKE: all is well\\r", "but shown");
        (void)cf_diff_text(a, c, buf, sizeof buf);
        lacks(buf, "\x1b", "nor in a difference");
        lacks(buf, "\nFAKE", "of two");
    }
    cf_config_free(a);
    cf_config_free(c);
    c = load("json", "{\"user\": \"${a\\u001b\\nFAKE}\"}", 28u);
    if (c == NULL) {
        lacks(g_err.message, "\x1b", "nor in a message");
        lacks(g_err.message, "\n", "of one line");
    }
    cf_config_free(c);
}

/* A value at the table that a secret is in, which nobody defined. */
static void test_table(void) {
    static const char doc[] = "{\"db\": \"" MARK "\"}";
    static char       buf[2048];
    cf_builder*       b = cf_build(NULL);
    cf_config*        c;

    define(b, "db.pw", CF_SENSITIVE);
    (void)cf_builder_document(b, "doc", CF_RANK_USER_FILE, doc, sizeof doc - 1u, "json",
                              0u);
    c = cf_builder_create(b, &g_err);
    check(c != NULL, g_err.message);
    if (c != NULL) {
        (void)cf_explain(c, "db", buf, sizeof buf);
        has(buf, "<sensitive", "is held to be the secret");
        lacks(buf, MARK, "and not shown");
    }
    cf_config_free(c);
}

/* A secret of the configuration before, which the one after has as a plain key. */
static void test_diff(void) {
    static const char doc[] = "{\"pw\": \"" MARK "\"}";
    static char       buf[2048];
    cf_config*        a = load("json", doc, sizeof doc - 1u);
    cf_builder*       b = cf_build(NULL);
    cf_config*        c;

    define(b, "pw", 0u);
    (void)cf_builder_document(b, "doc", CF_RANK_USER_FILE, "{\"pw\": \"x\"}", 11u,
                              "json", 0u);
    c = cf_builder_create(b, &g_err);
    check((a != NULL) && (c != NULL), g_err.message);
    if ((a != NULL) && (c != NULL)) {
        (void)cf_diff_text(a, c, buf, sizeof buf);
        has(buf, "<sensitive>", "changed");
        lacks(buf, MARK, "and not from what");
        (void)cf_diff_json(a, c, buf, sizeof buf);
        lacks(buf, MARK, "nor as JSON");
    }
    cf_config_free(a);
    cf_config_free(c);
}

static void nul_refused(const cf_def* d, const char* pattern, const char* what) {
    static const char doc[] = "{\"host\": \"evil.net\\u0000.example.com\"}";
    cf_builder*       b     = cf_build(NULL);
    cf_config*        c;

    check(cf_builder_define(b, d), "a host");
    if (pattern != NULL) {
        check(cf_builder_relation(b, CF_REL_MATCHES, "host", NULL, 0u, pattern, NULL),
              "a pattern");
    }
    (void)cf_builder_document(b, "doc", CF_RANK_USER_FILE, doc, sizeof doc - 1u, "json",
                              0u);
    c = cf_builder_create(b, &g_err);
    check(c == NULL, what);
    has(g_err.message, "NUL", what);
    cf_config_free(c);
}

/* What is behind a NUL is not what the program reads. */
static void test_nul(void) {
    cf_def d;

    cf_def_init(&d, CF_TYPE_TEXT, "host");
    d.min_len = 12u;
    nul_refused(&d, NULL, "no length holds it");
#if CF_WITH_PATTERN
    d.min_len = 0u;
    nul_refused(&d, "\\.example\\.com$", "nor a pattern");
#endif
}

#if CF_WITH_EMIT && HAS_FILES
#if HAS_MODES
static int mode_of(const char* path) {
    struct stat st;

    return (stat(path, &st) == 0) ? (int)(st.st_mode & 0777) : -1;
}
#endif

static void test_export(void) {
    static const char secret[] = "{\"pw\": \"x\", \"n\": 1}";
    static const char plain[]  = "{\"n\": 1}";
    const char* const path     = "cf_shown_out.json";
    cf_config*        c        = load("json", secret, sizeof secret - 1u);
    cf_config*        p        = load("json", plain, sizeof plain - 1u);

    check((c != NULL) && (p != NULL), g_err.message);
    if ((c != NULL) && (p != NULL)) {
#if HAS_MODES
        const mode_t old = umask(022);
#endif
        (void)remove(path);
        check(cf_write_file(c, path, NULL, &g_err), g_err.message);
#if HAS_MODES
        check(mode_of(path) == 0600, "a new file with a secret is its owner's");
        check(chmod(path, 0640) == 0, "a mode of its own");
        check(cf_write_file(c, path, NULL, &g_err), g_err.message);
        check(mode_of(path) == 0640, "stays");
#endif
        check(!cf_write_new_file(c, path, NULL, &g_err), "it is there");
        (void)remove(path);
        check(cf_write_new_file(c, path, NULL, &g_err), g_err.message);
#if HAS_MODES
        check(mode_of(path) == 0600, "a new one too");
#endif
        (void)remove(path);
        check(cf_write_file(p, path, NULL, &g_err), g_err.message);
#if HAS_MODES
        check(mode_of(path) == 0644, "without a secret as the umask has it");
        (void)umask(old);
#endif
        (void)remove(path);
    }
    cf_config_free(c);
    cf_config_free(p);
}
#endif

#if CF_WITH_INCLUDE
/* Ten includes of a file of ten, and so on: every one an empty document in the end. */
static void test_fan(void) {
    cf_file_source_options o;
    cf_builder*            b = cf_build(NULL);
    cf_config*             c;
    char                   name[32];
    char                   text[1024];
    int                    i;
    int                    k;

    for (i = 0; i < 8; ++i) {
        size_t at = cf_fmt(text, sizeof text, "{");

        for (k = 0; (k < 10) && (i < 7); ++k) {
            at = cf_fmt_append(text, sizeof text, at,
                               "%s\"k%d\": {\"$include\": \"cf_fan%d.json\"}",
                               (k == 0) ? "" : ", ", k, i + 1);
        }
        (void)cf_fmt_append(text, sizeof text, at, "}");
        (void)cf_fmt(name, sizeof name, "cf_fan%d.json", i);
        check(spill(name, text), name);
    }
    cf_file_source_options_init(&o);
    o.extensions |= CF_EXT_INCLUDE;
    check(cf_builder_file_with(b, "f", CF_RANK_USER_FILE, "cf_fan0.json", &o),
          "a file");
    c = cf_builder_create(b, &g_err);
    check(c == NULL, "ten million includes");
    has(g_err.message, "budget", "are more than a document may have");
    cf_config_free(c);
    b = cf_build(NULL);
    check(cf_builder_file_with(b, "f", CF_RANK_USER_FILE, "cf_fan5.json", &o),
          "a file");
    c = cf_builder_create(b, &g_err);
    check(c != NULL, g_err.message);
    cf_config_free(c);
    for (i = 0; i < 8; ++i) {
        (void)cf_fmt(name, sizeof name, "cf_fan%d.json", i);
        (void)remove(name);
    }
}
#endif
#endif /* CF_WITH_JSON */

static void test_response(void) {
    static const char line[] = "--user=evil\0.example.com\n";
    static char       prog[] = "prog";
    static char       arg[]  = "@cf_shown.rsp";
    char*             argv[3];
    cf_builder*       b;
    cf_config*        c;
    FILE*             f = fopen("cf_shown.rsp", "wb");

    argv[0] = prog;
    argv[1] = arg;
    argv[2] = NULL;
    check((f != NULL) && (fwrite(line, 1u, sizeof line - 1u, f) == sizeof line - 1u),
          "a file of arguments");
    if (f != NULL) {
        (void)fclose(f);
    }
    b = cf_app_builder("cf-shown", 2, argv);
    define(b, "user", 0u);
    check(!cf_builder_response_files(b), "the file is refused");
    c = cf_builder_create(b, &g_err);
    check(c == NULL, "an argument with a NUL is not cut");
    cf_config_free(c);
    (void)remove("cf_shown.rsp");
}

/* A default is the program's, and no less a secret. */
static void test_default(void) {
    cf_builder* b = cf_build(NULL);
    cf_config*  c;
    cf_def      d;

    cf_def_init(&d, CF_TYPE_INT, "pin");
    d.flags       = CF_SENSITIVE;
    d.has_default = CF_TRUE;
    d.step        = 1000;
    cf_value_int(&d.default_value, 48151623);
    (void)cf_builder_define(b, &d);
    c = cf_builder_create(b, &g_err);
    check(c == NULL, "no multiple of its step");
    lacks(g_err.message, "48151623", "and not shown");
    cf_config_free(c);
}

int main(void) {
    test_unquoted();
#if CF_WITH_DOTENV
    test_dotenv();
#endif
    test_text();
#if CF_WITH_JSON
    test_explain();
    test_table();
    test_diff();
    test_nul();
#if CF_WITH_EMIT && HAS_FILES
    test_export();
#endif
#if CF_WITH_INCLUDE
    test_fan();
#endif
#endif
    test_response();
    test_default();
    return cf_test_done();
}
