/*
 * test_file.c - configuration files as sources.
 */

#include <configforge/configforge.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_test.h"

/* A format the library knows and this build left out, for the checks of
   what that does. */
#if !CF_WITH_XML
#define ABSENT "xml"
#define ABSENT_OPTION "CF_WITH_XML"
#elif !CF_WITH_YAML
#define ABSENT "yaml"
#define ABSENT_OPTION "CF_WITH_YAML"
#elif !CF_WITH_INI
#define ABSENT "ini"
#define ABSENT_OPTION "CF_WITH_INI"
#elif !CF_WITH_JSON
#define ABSENT "json"
#define ABSENT_OPTION "CF_WITH_JSON"
#endif

static char  a0[]    = "prog";
static char* argv0[] = {a0, NULL};

/* ---------------------------------------------------------------- */

static void test_ini_file(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b;
    cf_config*  cfg;
    static char buf[2048];

    check(spill("cf_t1.ini", "# written by the test\n"
                             "[server]\n"
                             "port = 3000\n"
                             "host = 10.0.0.1\n"),
          "wrote the fixture");

    b = cf_build(NULL);
    cf_builder_file(b, "user-file", CF_RANK_USER_FILE, "cf_t1.ini", NULL, 0);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cf_builder_text(b, "server.host", "0.0.0.0", 0);

    cfg = cf_builder_create(b, &err);
    check(cfg != NULL, "a file source builds");
    if (cfg == NULL) {
        printf("  %s\n", err.message);
        return;
    }

    check(cf_get_int(cfg, "server.port", 0) == 3000, "the file wins");
    check(strcmp(cf_get_text(cfg, "server.host", ""), "10.0.0.1") == 0,
          "text from the file");

    /* The location is what a reader has to open and which line to
       change, which is the whole reason a file source exists. */
    cf_explain(cfg, "server.port", buf, sizeof buf);
    has(buf, "cf_t1.ini:3:1", "the file, line and column are reported");
    has(buf, "8080", "the default is still in the chain");
    has(buf, "shadowed", "and is marked as having lost");

    cf_config_free(cfg);
    remove("cf_t1.ini");
}

static void test_json_file_and_precedence(void) {
    static char  a1[]   = "--server.port=7000";
    static char* argv[] = {a0, a1, NULL};
    cf_error     err    = CF_ERROR_INIT;
    cf_builder*  b;
    cf_config*   cfg;

    check(spill("cf_t2.json",
                "{ \"server\": { \"port\": 3000, \"tags\": [\"a\",\"b\"] } }"),
          "wrote the json fixture");

    b = cf_build(NULL);
    cf_builder_cli(b, "cli", CF_RANK_CLI, 2, argv);
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_t2.json", NULL, 0);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);

    cfg = cf_builder_create(b, &err);
    check(cfg != NULL, "json file builds");
    if (cfg == NULL) {
        printf("  %s\n", err.message);
        return;
    }

    check(cf_get_int(cfg, "server.port", 0) == 7000, "the command line beats the file");
    /* Arrays survive the trip as index keys plus a length. */
    check(strcmp(cf_get_text(cfg, "server.tags.0", ""), "a") == 0, "element 0");
    check(cf_get_int(cfg, "server.tags.count", 0) == 2, "array length");

    cf_config_free(cfg);
    remove("cf_t2.json");
}

static void test_missing_file(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b;
    cf_config*  cfg;
    static char buf[1024];

    /* Required and absent: an error that names the file. */
    b = cf_build(NULL);
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_absent", NULL, 0);
    cfg = cf_builder_create(b, &err);
    check(cfg == NULL, "a missing required file fails");
    check(err.code == CF_E_SOURCE, "reported as a source error");
    has(err.message, "cf_absent", "names the file");

    /* Optional and absent: not an error, and not silence either. */
    b = cf_build(NULL);
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_absent", NULL, CF_FILE_OPTIONAL);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cfg = cf_builder_create(b, &err);
    check(cfg != NULL, "a missing optional file is accepted");
    if (cfg == NULL) {
        return;
    }
    check(cf_get_int(cfg, "server.port", 0) == 8080, "defaults still apply");

    cf_inspect(cfg, buf, sizeof buf);
    has(buf, "source 'file' supplied nothing",
        "an absent optional file is visible, not silent");
    cf_config_free(cfg);

    /* There, and not to be read as what it was given for: never excused. */
#if !(defined(CF_PLATFORM_NONE) && CF_PLATFORM_NONE)
    b = cf_build(NULL);
    cf_builder_file(b, "file", CF_RANK_USER_FILE, ".", cf_codec_at(0)->name,
                    CF_OPTIONAL);
    cfg = cf_builder_create(b, &err);
    check(cfg == NULL && err.code == CF_E_SOURCE,
          "an optional file that is a directory");
    cf_config_free(cfg);
#if CF_WITH_DIR
    check(spill("cf_there", "x"), "a file is written");
    b = cf_build(NULL);
    cf_builder_dir(b, "dir", CF_RANK_USER_FILE, "cf_there", NULL, CF_OPTIONAL);
    cfg = cf_builder_create(b, &err);
    check(cfg == NULL && err.code == CF_E_SOURCE,
          "an optional directory that is a file");
    cf_config_free(cfg);
#if CF_WITH_SECRETS
    b = cf_build(NULL);
    cf_builder_secrets(b, "secrets", CF_RANK_USER_FILE, "cf_there", NULL,
                       CF_OPTIONAL | CF_ANY_WRITER);
    cfg = cf_builder_create(b, &err);
    check(cfg == NULL && err.code == CF_E_SOURCE, "nor a secrets directory");
    cf_config_free(cfg);
#endif
    remove("cf_there");
#endif
#if CF_WITH_DOTENV
    b = cf_build(NULL);
    cf_builder_dotenv(b, ".env", CF_RANK_USER_FILE, ".", NULL, CF_OPTIONAL);
    cfg = cf_builder_create(b, &err);
    check(cfg == NULL && err.code == CF_E_SOURCE, "nor a .env file");
    cf_config_free(cfg);
#endif
#endif
}

static void test_uncompiled_format(void) {
#ifdef ABSENT
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  cfg;

    check(spill("cf_t3." ABSENT, "port = 1\n"), "wrote a fixture in a format left out");

    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_t3." ABSENT, NULL, 0);
    cfg = cf_builder_create(b, &err);

    /* A build option must never make a file invisible. The error has
       to name the format and the option, or the reader goes looking
       for a typo that is not there. */
    check(cfg == NULL, "a format this build lacks is an error, not a skip");
    check(err.code == CF_E_CAPABILITY, "reported as a capability error");
    has(err.message, ABSENT, "names the format");
    has(err.message, ABSENT_OPTION, "names the option to turn on");
    remove("cf_t3." ABSENT);
#endif
}

static void test_unknown_extension(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  cfg;
    int         has_ini  = CF_WITH_INI;
    int         has_json = CF_WITH_JSON;

    /* The name gives no format, so the content decides (D-73); text that
       no format reads is still an error. */
    check(spill("cf_t4.zzz", "no format reads this\n"), "wrote an odd fixture");
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_t4.zzz", NULL, 0);
    cfg = cf_builder_create(b, &err);
    check(cfg == NULL, "an unrecognised extension and unreadable content is an error");
    has(err.message, "set one explicitly", "and says what to do about it");

    if (has_ini || has_json) {
        const char* format = has_ini ? "ini" : "json";
        const char* doc    = strcmp(format, "ini") == 0 ? "port = 1\n" : "{\"port\":1}";

        /* Naming the format explicitly is the way out. */
        check(spill("cf_t4.zzz", doc), "wrote a file in an explicitly named format");
        b = cf_build(NULL);
        cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_t4.zzz", format, 0);
        cf_builder_int(b, "port", 0, 0, 0, 0);
        cfg = cf_builder_create(b, &err);
        check(cfg != NULL, "an explicit format overrides the extension");
        if (cfg != NULL) {
            check(cf_get_int(cfg, "port", 0) == 1, "and it reads");
            cf_config_free(cfg);
        }
    }

    remove("cf_t4.zzz");
}

static void test_malformed_file(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  cfg;

    check(spill("cf_t5.json", "{ \"a\": 1, }"), "wrote a broken fixture");
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_t5.json", NULL, 0);
    cfg = cf_builder_create(b, &err);

    check(cfg == NULL, "a malformed file fails construction");
    /* The specific parse error must survive, not be replaced by a
       generic "could not be read". */
    has(err.message, "cf_t5.json:1:", "with the exact position");
    has(err.message, "trailing comma", "and what was wrong");
    remove("cf_t5.json");
}

static void test_file_over_defaults_over_nothing(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b;
    cf_config*  cfg;
    cf_u64      d1, d2;

    check(spill("cf_t6a.ini", "[server]\nport = 3000\n"), "fixture a");
    check(spill("cf_t6b.json", "{\"server\":{\"port\":3000}}"), "fixture b");

    b = cf_build(NULL);
    cf_builder_file(b, "f", CF_RANK_USER_FILE, "cf_t6a.ini", NULL, 0);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cfg = cf_builder_create(b, &err);
    check(cfg != NULL, "ini builds");
    d1 = cf_digest(cfg);
    cf_config_free(cfg);

    b = cf_build(NULL);
    cf_builder_file(b, "f", CF_RANK_USER_FILE, "cf_t6b.json", NULL, 0);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cfg = cf_builder_create(b, &err);
    check(cfg != NULL, "json builds");
    d2 = cf_digest(cfg);
    cf_config_free(cfg);

    /* The same configuration written in two formats is the same
       configuration. The digest is over the resolved values, so the
       format it arrived in cannot show through. */
    check(d1 == d2, "format does not affect the resolved configuration");

    remove("cf_t6a.ini");
    remove("cf_t6b.json");
}

/* The command line gains its remaining forms only with a contract,
   which is the same shape as the environment's two spellings. */
static void test_cli_tier1_end_to_end(void) {
    static char  b0[]   = "prog";
    static char  b1[]   = "--server.port";
    static char  b2[]   = "7000";
    static char  b3[]   = "--no-tls.enabled";
    static char* argv[] = {b0, b1, b2, b3, NULL};
    cf_error     err    = CF_ERROR_INIT;
    cf_builder*  b;
    cf_config*   cfg;
    cf_def       d;

    b = cf_build(NULL);
    cf_builder_cli(b, "cli", CF_RANK_CLI, 4, argv);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cf_builder_bool(b, "tls.enabled", CF_TRUE, 0);
    cfg = cf_builder_create(b, &err);
    check(cfg != NULL, "tier 1 command line builds");
    if (cfg == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(cf_get_int(cfg, "server.port", 0) == 7000, "--key value works");
    check(cf_get_bool(cfg, "tls.enabled", CF_TRUE) == CF_FALSE,
          "--no-key turns a declared flag off");
    cf_config_free(cfg);

    /* An alias is only meaningful with a declaration, which is what
       makes it unambiguous. */
    {
        static const char* const aliases[] = {"p", NULL};
        static char              c1[]      = "-p";
        static char              c2[]      = "5555";
        static char*             cargv[]   = {b0, c1, c2, NULL};

        b = cf_build(NULL);
        cf_builder_cli(b, "cli", CF_RANK_CLI, 3, cargv);
        cf_def_init(&d, CF_TYPE_INT, "server.port");
        d.has_default = CF_TRUE;
        cf_value_int(&d.default_value, 8080);
        d.aliases = aliases;
        cf_builder_define(b, &d);
        cfg = cf_builder_create(b, &err);
        check(cfg != NULL, "alias builds");
        if (cfg != NULL) {
            check(cf_get_int(cfg, "server.port", 0) == 5555, "-p resolves");
            cf_config_free(cfg);
        }
    }
}

#if CF_WITH_DOTENV
static void test_dotenv_file(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b;
    cf_config*  cfg;
    static char buf[2048];

    check(spill("cf_t7.env", "# written by the test\n"
                             "export MYAPP_SERVER__PORT=3000\n"
                             "MYAPP_SERVER__HOST=\"10.0.0.1\"\n"),
          "wrote a .env fixture");

    b = cf_build(NULL);
    cf_builder_dotenv(b, "dotenv", CF_RANK_USER_FILE, "cf_t7.env", "MYAPP_", 0);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cf_builder_text(b, "server.host", "0.0.0.0", 0);
    cfg = cf_builder_create(b, &err);
    check(cfg != NULL, "a .env source builds");
    if (cfg == NULL) {
        printf("  %s\n", err.message);
        remove("cf_t7.env");
        return;
    }
    check(cf_get_int(cfg, "server.port", 0) == 3000, "the file wins");
    check(strcmp(cf_get_text(cfg, "server.host", ""), "10.0.0.1") == 0,
          "quotes stripped");

    cf_explain(cfg, "server.port", buf, sizeof buf);
    has(buf, "cf_t7.env:2", "the file and line are reported");
    cf_config_free(cfg);

    /* Unlike the environment, this file belongs to the program. */
    check(spill("cf_t8.env", "BAD KEY=1\n"), "wrote a broken fixture");
    b = cf_build(NULL);
    cf_builder_dotenv(b, "dotenv", CF_RANK_USER_FILE, "cf_t8.env", NULL, 0);
    check(cf_builder_create(b, &err) == NULL, "a bad name fails construction");
    has(err.message, "cf_t8.env:1", "with the line");

    remove("cf_t7.env");
    remove("cf_t8.env");
}
#endif

#if CF_WITH_DIR
/* conf.d: every file at one rank, byte order, later wins. The ordering
   falls out of a decision made elsewhere - within one source the later
   candidate wins - so nothing here needed a merge rule. */
static void test_drop_in_directory(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b;
    cf_config*  cfg;
    static char buf[4096];
    int         has_ini = CF_WITH_INI;

#if defined(__wasi__)
    /* No shell to run mkdir: the build made the directory (CMake). */
#elif defined(_WIN32)
    check(system("mkdir cf_confd >nul 2>&1") >= 0, "made a directory");
#else
    check(system("mkdir -p cf_confd") == 0, "made a directory");
#endif
    if (has_ini) {
        check(spill("cf_confd/10-base.ini", "[server]\nport = 1000\nhost = 0.0.0.0\n"),
              "wrote the base file");
        check(spill("cf_confd/90-site.ini", "[server]\nport = 9000\n"),
              "wrote the override");
        check(spill("cf_confd/.10-editor.ini.swp", "[server]\nport = 7\n"),
              "wrote something an editor would leave behind");

        b = cf_build(NULL);
        cf_builder_dir(b, "conf.d", CF_RANK_SYS_FILE, "cf_confd", NULL, 0);
        cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
        cf_builder_text(b, "server.host", "0.0.0.0", 0);
        cfg = cf_builder_create(b, &err);
        check(cfg != NULL, "a directory source builds");
        if (cfg == NULL) {
            printf("  %s\n", err.message);
            return;
        }

        check(cf_get_int(cfg, "server.port", 0) == 9000, "90-site overrides 10-base");
        check(strcmp(cf_get_text(cfg, "server.host", ""), "0.0.0.0") == 0,
              "and what it does not set is left alone");

        /* Precedence, not a merge rule: the losing file is still in the
           chain with its own line number. */
        cf_explain(cfg, "server.port", buf, sizeof buf);
        has(buf, "cf_confd/90-site.ini", "the winner is named");
        has(buf, "cf_confd/10-base.ini", "and so is the file it beat");
        has(buf, "shadowed", "which did not silently disappear");

        /* A dotfile is not configuration. */
        check(cf_get_int(cfg, "server.port", 0) != 7, "the .swp was skipped");
        cf_config_free(cfg);
    }

    /* A missing directory is an error unless it was declared optional,
       exactly like a missing file. */
    b = cf_build(NULL);
    cf_builder_dir(b, "conf.d", CF_RANK_SYS_FILE, "cf_absent.d", NULL, 0);
    check(cf_builder_create(b, &err) == NULL, "a missing directory fails");

    b = cf_build(NULL);
    cf_builder_dir(b, "conf.d", CF_RANK_SYS_FILE, "cf_absent.d", NULL,
                   CF_FILE_OPTIONAL);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cfg = cf_builder_create(b, &err);
    check(cfg != NULL && cf_get_int(cfg, "server.port", 0) == 8080,
          "an optional missing directory is accepted");
    if (cfg != NULL) {
        cf_config_free(cfg);
    }

    /* A file the build cannot read is named rather than skipped: a
       directory that silently ignores half its contents is the worst
       possible place for a build option to hide. */
#ifdef ABSENT
    check(spill("cf_confd/50-extra." ABSENT, "port = 1\n"),
          "wrote a file in a format left out");
    b = cf_build(NULL);
    cf_builder_dir(b, "conf.d", CF_RANK_SYS_FILE, "cf_confd", NULL, 0);
    check(cf_builder_create(b, &err) == NULL, "an unreadable format fails");
    has(err.message, ABSENT_OPTION, "naming the option to turn on");
    remove("cf_confd/50-extra." ABSENT);
#endif

    remove("cf_confd/10-base.ini");
    remove("cf_confd/90-site.ini");
    remove("cf_confd/50-extra.xml");
    remove("cf_confd/.10-editor.ini.swp");
    /* C89 has no rmdir. The result is kept rather than cast away: glibc
       marks system() warn_unused_result once optimised, and a (void)
       cast does not silence that. A directory left behind is harmless. */
#if defined(__wasi__)
    /* Left for the build directory, which made it. */
#elif defined(_WIN32)
    if (system("rmdir cf_confd >nul 2>&1") != 0) {
        printf("note: cf_confd left behind\n");
    }
#else
    if (system("rmdir cf_confd") != 0) {
        printf("note: cf_confd left behind\n");
    }
#endif
}
#endif

/* A file's bytes are gone once it is read (D-61): a file of 200 KB that
   holds one key leaves its key, not its size, in the configuration. */
static void test_bytes_are_transient(void) {
    static char text[200 * 1024];
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b;
    cf_config*  c;
    size_t      i;

    /* "port = 9443", then comment lines of 64 bytes, each ';' first. */
    memcpy(text, "port = 9443\n", 12);
    for (i = 12; i + 1 < sizeof text; ++i) {
        size_t at = (i - 12) % 64;
        text[i]   = (at == 0) ? ';' : (at == 63) ? '\n' : 'x';
    }
    text[sizeof text - 1] = '\0';
    check(spill("cf_transient.ini", text), "wrote a large file");
    b = cf_build(NULL);
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_transient.ini", NULL, 0);
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_get_int(c, "port", 0) == 9443, "the one key is read");
    if (c != NULL) {
        size_t used = cf_arena_used(cf_ks_arena(cf_keys(c)));
        check(used < sizeof text / 2, "and the file's bytes are not kept");
        if (used >= sizeof text / 2) {
            printf("  the configuration holds %lu bytes\n", (unsigned long)used);
        }
    }
    cf_config_free(c);
    remove("cf_transient.ini");
}

/* A file of 3 MiB, over the size at which the system may be told it is
   read from the start to the end (L-16b): read whole and the same. The
   first key and the last are on its first and last lines, and the blob
   is exactly the bytes written. */
static void test_large_file_read(void) {
    static char text[3 * 1024 * 1024];
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b;
    cf_config*  c;
    cf_arena*   ar;
    cf_blob     blob;
    size_t      i, end;

    memcpy(text, "first = 1\n", 10);
    end = sizeof text - 12;
    for (i = 10; i < end; ++i) {
        size_t at = (i - 10) % 64;
        text[i]   = (at == 0) ? ';' : (at == 63) ? '\n' : (char)('a' + (int)(i % 26u));
    }
    text[end - 1] = '\n';
    memcpy(text + end, "last = 2\n", 9);
    end += 9;
    check(spill_n("cf_large.ini", text, end), "wrote a 3 MiB file");
    b = cf_build(NULL);
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_large.ini", NULL, 0);
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_get_int(c, "first", 0) == 1 && cf_get_int(c, "last", 0) == 2,
          "a large file is read to its last line");
    if (c == NULL) {
        printf("  %s\n", err.message);
    }
    cf_config_free(c);
    ar = cf_arena_new(NULL, 0);
    check(ar != NULL && cf_blob_file(&blob, ar, "cf_large.ini", &err) &&
              blob.n == end && memcmp(blob.p, text, end) == 0,
          "and its bytes are the bytes written");
    cf_arena_free(ar);
    remove("cf_large.ini");
}

int main(void) {
    int has_ini  = CF_WITH_INI;
    int has_json = CF_WITH_JSON;

    (void)argv0;
    if (has_ini) {
        test_bytes_are_transient();
        test_large_file_read();
        test_ini_file();
    } else {
        printf("skipped: ini is not in this build\n");
    }
    test_cli_tier1_end_to_end();
#if CF_WITH_DOTENV
    test_dotenv_file();
#endif
#if CF_WITH_DIR
    if (cf_platform_has_dir_list()) {
        test_drop_in_directory();
    } else {
        puts("skipped: no directory listing");
    }
#endif
    if (has_json) {
        test_json_file_and_precedence();
        test_malformed_file();
    } else {
        printf("skipped: json is not in this build\n");
    }
    test_missing_file();
    test_uncompiled_format();
    test_unknown_extension();
    if (has_ini && has_json) {
        test_file_over_defaults_over_nothing();
    }

    return cf_test_done();
}
