/*
 * test_include.c - "$include" and "$import" in a file's own syntax (Y-42, D-228).
 *
 * The files are written under cf_inc/, which CMake makes in the test's
 * working directory (with cf_inc/sub, cf_inc/deep and cf_inc/conf.d).
 */

#include <configforge/configforge.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_test.h"

/* The cases need TOML for the including file, and JSON and YAML for the
   ones across formats. */
#if CF_WITH_TOML

#define D "cf_inc/"

static char err_text[CF_MESSAGE_MAX];

static void options(cf_file_source_options* o, unsigned ext) {
    cf_file_source_options_init(o);
    o->extensions = CF_EXT_REF | ext;
}

/* `path` read with `o` (NULL: the plain cf_builder_file), the keys the cases
   look at defined; NULL with the message kept in err_text. */
static cf_config* load_flags(const char* path, const cf_file_source_options* o,
                             unsigned flags, cf_error* err) {
    cf_builder* b = cf_build(NULL);
    cf_config*  c;

    if (o != NULL) {
        cf_file_source_options oo = *o;
        oo.flags                  = flags;
        (void)cf_builder_file_with(b, "app", CF_RANK_USER_FILE, path, &oo);
    } else {
        (void)cf_builder_file(b, "app", CF_RANK_USER_FILE, path, NULL, flags);
    }
    cf_builder_int(b, "port", 1, 0, 100000, 0);
    cf_builder_text(b, "host", "none", 0);
    cf_builder_text(b, "db.host", "none", 0);
    cf_builder_int(b, "db.port", 0, 0, 100000, 0);
    c           = cf_builder_create(b, err);
    err_text[0] = '\0';
    if (c == NULL) {
        strncpy(err_text, err->message, sizeof err_text - 1);
        err_text[sizeof err_text - 1] = '\0';
    }
    return c;
}

static cf_config* load(const char* path, const cf_file_source_options* o,
                       cf_error* err) {
    return load_flags(path, o, 0, err);
}

/* ---------------------------------------------------------------- */

static void test_include_basic(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_config*             c;
    static char            buf[2048];

    check(spill(D "base.toml", "port = 1\nhost = \"h\"\n"), "wrote base");
    check(spill(D "app.toml", "\"$include\" = \"base.toml\"\nport = 9000\n"),
          "wrote app");
    options(&o, CF_EXT_INCLUDE);
    c = load(D "app.toml", &o, &err);
    check(c != NULL, "an include reads");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(cf_get_int(c, "port", 0) == 9000, "a key after the member wins");
    check_text(cf_get_text(c, "host", ""), "h", "the included key arrives");
    cf_explain(c, "host", buf, sizeof buf);
    has(buf, "base.toml:", "explain names the included file");
    has(buf, "base.toml:2", "and its line");
    cf_config_free(c);

    /* the member after the key: the included one is later, and wins */
    check(spill(D "app2.toml", "port = 9000\n\"$include\" = \"base.toml\"\n"),
          "wrote app2");
    c = load(D "app2.toml", &o, &err);
    check(c != NULL, "an include after a key reads");
    if (c != NULL) {
        check(cf_get_int(c, "port", 0) == 1, "a key before the member loses to it");
        cf_config_free(c);
    }
}

static void test_default_off(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_config*             c;
    char                   first[CF_MESSAGE_MAX];

    /* the plain call and the options' defaults: the member is no member */
    c = load(D "app.toml", NULL, &err);
    check(c == NULL, "off by default, a '$include' key is refused as before");
    has(err_text, "app.toml", "and the refusal names the file");
    has(err_text, "not a valid key", "as the key rules refuse it");
    strcpy(first, err_text);
    cf_file_source_options_init(&o);
    c = load(D "app.toml", &o, &err);
    check(c == NULL, "the options' defaults are the same");
    check_text(err_text, first, "with the same message");

    /* and on, the same file reads */
    options(&o, CF_EXT_INCLUDE);
    c = load(D "app.toml", &o, &err);
    check(c != NULL, "the same file reads with the extension on");
    if (c != NULL) {
        cf_config_free(c);
    }
    /* include on, import off: an '$import' member is still refused */
    check(spill(D "imp.toml", "\"$import\" = \"base.toml\"\n"), "wrote imp");
    c = load(D "imp.toml", &o, &err);
    check(c == NULL, "'$import' is its own switch");
}

static void test_double_extension(void) {
    static cf_error err = CF_ERROR_INIT;
    cf_config*      c;

    check(spill(D "app.cfx.toml", "\"$include\" = \"base.toml\"\nport = 9000\n"),
          "wrote app.cfx.toml");
    c = load(D "app.cfx.toml", NULL, &err);
    check(c != NULL, "app.cfx.toml includes with no options");
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "h", "the included key");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
    check(load(D "app.toml", NULL, &err) == NULL, "app.toml does not");
}

#if CF_WITH_JSON && CF_WITH_YAML
static void test_across_formats(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_config*             c;

    options(&o, CF_EXT_INCLUDE);
    check(spill(D "bye.yaml", "host: y\nport: 7\n"), "wrote yaml");
    check(spill(D "a.json", "{\"$include\": \"base.toml\", \"port\": 9000}"),
          "wrote json");
    check(spill(D "b.json", "{\"$include\": \"bye.yaml\"}"), "wrote json 2");
    c = load(D "a.json", &o, &err);
    check(c != NULL, "JSON includes TOML");
    if (c != NULL) {
        check(cf_get_int(c, "port", 0) == 9000, "its own key wins");
        check_text(cf_get_text(c, "host", ""), "h", "TOML's key");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
    c = load(D "b.json", &o, &err);
    check(c != NULL, "JSON includes YAML");
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "y", "YAML's key");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
    /* a YAML file with the member as a plain key */
    check(spill(D "c.yaml", "$include: base.toml\nport: 9000\n"), "wrote yaml 2");
    c = load(D "c.yaml", &o, &err);
    check(c != NULL, "YAML includes TOML");
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "h", "TOML's key into YAML");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
}
#endif

static void test_include_in_table(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_config*             c;

    options(&o, CF_EXT_INCLUDE);
    check(spill(D "db.toml", "host = \"dbh\"\nport = 5432\n"), "wrote db");
    check(spill(D "t.toml", "[db]\n\"$include\" = \"db.toml\"\n"), "wrote t");
    c = load(D "t.toml", &o, &err);
    check(c != NULL, "an include in a table reads");
    if (c != NULL) {
        check_text(cf_get_text(c, "db.host", ""), "dbh", "under the table");
        check(cf_get_int(c, "db.port", 0) == 5432, "every key of it");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
}

#if CF_WITH_YAML
static void test_import(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_config*             c;

    options(&o, CF_EXT_INCLUDE | CF_EXT_IMPORT);
    check(spill(D "shared.yaml", "database:\n  host: sh\n  port: 5432\n"
                                 "tags:\n  - alpha\n  - beta\n"),
          "wrote shared");
    check(spill(D "i1.toml", "[db]\n\"$import\" = \"shared.yaml#/database\"\n"),
          "wrote i1");
    c = load(D "i1.toml", &o, &err);
    check(c != NULL, "a part is imported");
    if (c != NULL) {
        check_text(cf_get_text(c, "db.host", ""), "sh", "without the pointer's path");
        check(cf_get_int(c, "db.port", 0) == 5432, "every key of the part");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }

    check(spill(D "i2.toml", "[db]\n\"$import\" = \"shared.yaml#/tags/0\"\n"),
          "wrote i2");
    check(load(D "i2.toml", &o, &err) == NULL, "a pointer to a scalar is refused");
    has(err_text, "is a value", "and says so");
    has(err_text, "i2.toml:2", "naming the including file and line");

    check(spill(D "i3.toml", "[db]\n\"$import\" = \"shared.yaml#/nope\"\n"),
          "wrote i3");
    check(load(D "i3.toml", &o, &err) == NULL, "a pointer that matches nothing");
    has(err_text, "matches nothing", "is refused");

    check(spill(D "i4.toml", "[db]\n\"$import\" = \"shared.yaml#/a~1b\"\n"),
          "wrote i4");
    check(load(D "i4.toml", &o, &err) == NULL, "a segment the key rules refuse");
    has(err_text, "not a valid key", "with the key rules' message");

    check(spill(D "i5.toml", "[db]\n\"$import\" = \"shared.yaml#/tags\"\n"),
          "wrote i5");
    c = load(D "i5.toml", &o, &err);
    check(c != NULL, "an array is a part too");
    if (c != NULL) {
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }

    check(spill(D "i6.toml", "\"$import\" = \"base.toml\"\n"), "wrote i6");
    c = load(D "i6.toml", &o, &err);
    check(c != NULL, "a bare path is the whole document");
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "h", "as an include");
        cf_config_free(c);
    }

    check(spill(D "i7.toml", "\"$include\" = \"shared.yaml#/database\"\n"), "wrote i7");
    check(load(D "i7.toml", &o, &err) == NULL, "'$include' takes no pointer");
    has(err_text, "use '$import' for a part", "and points to $import");
}
#endif

static void test_paths(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_config*             c;

    options(&o, CF_EXT_INCLUDE);
    check(spill(D "x.toml", "host = \"x\"\n"), "wrote x");
    check(spill(D "z.toml", "host = \"z\"\n"), "wrote z");
    check(spill(D "sub/y.toml", "host = \"y\"\n"), "wrote sub/y");

    check(spill(D "deep/up.toml", "\"$include\" = \"../x.toml\"\n"), "wrote up");
    check(load(D "deep/up.toml", &o, &err) == NULL, "a path that leaves the directory");
    has(err_text, "outside the directory this file may include from", "is refused");
    has(err_text, "../x.toml", "naming the reference as written");
    has(err_text, "up.toml:1", "and the file and line");

    o.root = "cf_inc";
    c      = load(D "deep/up.toml", &o, &err);
    check(c != NULL, "with root set to the parent it is read");
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "x", "the parent's file");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
    options(&o, CF_EXT_INCLUDE);

    check(spill(D "abs.toml", "\"$include\" = \"/etc/x.toml\"\n"), "wrote abs");
    check(load(D "abs.toml", &o, &err) == NULL, "an absolute path is refused");
    has(err_text, "outside the directory", "as outside");
#ifdef _WIN32
    check(spill(D "drv.toml", "\"$include\" = 'C:\\x.toml'\n"), "wrote drv");
    check(load(D "drv.toml", &o, &err) == NULL, "a drive prefix is refused");
    check(spill(D "unc.toml", "\"$include\" = '\\\\h\\s\\x.toml'\n"), "wrote unc");
    check(load(D "unc.toml", &o, &err) == NULL, "a UNC path is refused");
    check(spill(D "bs.toml", "\"$include\" = 'sub\\y.toml'\n"), "wrote bs");
    c = load(D "bs.toml", &o, &err);
    check(c != NULL, "a backslash is a separator on Windows");
    if (c != NULL) {
        cf_config_free(c);
    }
    check(spill(D "bsup.toml", "\"$include\" = '..\\x.toml'\n"), "wrote bsup");
    check(load(D "deep/bsup.toml", &o, &err) == NULL, "and leaving by one is refused");
#endif

    check(spill(D "s1.toml", "\"$include\" = \"sub/y.toml\"\n"), "wrote s1");
    c = load(D "s1.toml", &o, &err);
    check(c != NULL, "a path below is read");
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "y", "the file below");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
    check(spill(D "s2.toml", "\"$include\" = \"sub/../z.toml\"\n"), "wrote s2");
    c = load(D "s2.toml", &o, &err);
    check(c != NULL, "a path that dips and returns stays under root");
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "z", "z");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
    check(spill(D "s3.toml", "\"$include\" = \"https://h/x.toml\"\n"), "wrote s3");
    check(load(D "s3.toml", &o, &err) == NULL, "a scheme is refused");
    has(err_text, "reads only files; a cf_include_loader can add others",
        "with the loader sentence");
}

static void chain(int n, const char* prefix) {
    char path[64], text[96];
    int  i;

    for (i = 0; i <= n; ++i) {
        sprintf(path, D "%s%d.toml", prefix, i);
        if (i < n) {
            sprintf(text, "\"$include\" = \"%s%d.toml\"\n", prefix, i + 1);
        } else {
            strcpy(text, "port = 3\n");
        }
        check(spill(path, text), "wrote a link");
    }
}

static void test_depth(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_config*             c;

    chain(17, "ch");
    options(&o, CF_EXT_INCLUDE);
    check(load(D "ch0.toml", &o, &err) == NULL, "17 includes nest too deep");
    has(err_text, "includes nest deeper than 16", "by default");
    o.max_depth = 20;
    c           = load(D "ch0.toml", &o, &err);
    check(c != NULL, "read with max_depth 20");
    if (c != NULL) {
        check(cf_get_int(c, "port", 0) == 3, "to the end of the chain");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
    o.max_depth = 0;
    c           = load(D "ch0.toml", &o, &err);
    check(c != NULL, "read with no bound, chosen explicitly");
    if (c != NULL) {
        cf_config_free(c);
    }
    chain(16, "ci");
    options(&o, CF_EXT_INCLUDE);
    c = load(D "ci0.toml", &o, &err);
    check(c != NULL, "16 includes are within the default");
    if (c != NULL) {
        cf_config_free(c);
    }
}

static void test_cycle(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;

    check(spill(D "ya.toml", "\"$include\" = \"yb.toml\"\n"), "wrote ya");
    check(spill(D "yb.toml", "\"$include\" = \"ya.toml\"\n"), "wrote yb");
    options(&o, CF_EXT_INCLUDE);
    check(load(D "ya.toml", &o, &err) == NULL, "a cycle is refused");
    has(err_text, "includes itself", "by name");
    has(err_text, "ya.toml -> " D "yb.toml -> " D "ya.toml", "with its chain");
    o.max_depth = 0;
    check(load(D "ya.toml", &o, &err) == NULL, "also with no depth bound");
    has(err_text, "includes itself", "still by name");
    check(spill(D "yself.toml", "\"$include\" = \"yself.toml\"\n"), "wrote yself");
    check(load(D "yself.toml", &o, &err) == NULL, "a file that includes itself");
}

static cf_bool mem_load(void* ctx, const char* from, const char* ref, cf_arena* ar,
                        cf_blob* out, const char** name, cf_error* err) {
    static const char text[] = "host = \"from-memory\"\nport = 77\n";
    (void)ar;
    ++*(int*)ctx;
    if (strcmp(ref, "mem:base") != 0) {
        return cf_error_set(err, CF_E_SOURCE, NULL, from, "no such document '%s'", ref);
    }
    cf_blob_mem(out, text, sizeof text - 1, "mem:base");
    *name = "mem:base";
    return CF_TRUE;
}

static void test_loader(void) {
    static cf_error        err   = CF_ERROR_INIT;
    int                    calls = 0;
    cf_include_loader      ld;
    cf_file_source_options o;
    cf_config*             c;
    static char            buf[2048];

    memset(&ld, 0, sizeof ld);
    ld.size = sizeof ld;
    ld.load = mem_load;
    ld.ctx  = &calls;
    options(&o, CF_EXT_INCLUDE);
    o.loader = &ld;
    check(spill(D "m.toml", "\"$include\" = \"mem:base\"\n"), "wrote m");
    c = load(D "m.toml", &o, &err);
    check(c != NULL, "a loader of the program's own serves a document");
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "from-memory", "from memory");
        check(calls == 1, "called once");
        cf_explain(c, "host", buf, sizeof buf);
        has(buf, "mem:base:", "and its name is where the key came from");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
}

static void test_missing(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;

    options(&o, CF_EXT_INCLUDE);
    check(spill(D "mi.toml", "port = 2\n\"$include\" = \"nope.toml\"\n"), "wrote mi");
    check(load_flags(D "mi.toml", &o, CF_OPTIONAL, &err) == NULL,
          "a missing included file is refused, CF_OPTIONAL or not");
    has(err_text, "nope.toml", "naming it");
    has(err_text, "mi.toml:2", "and the including file and line");
}

static void test_sensitive(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_builder*            b;
    cf_config*             c;

    options(&o, CF_EXT_INCLUDE);
    check(spill(D "sec.toml", "token = \"hunter2hunter2\"\n"), "wrote sec");
    check(spill(D "s.toml", "\"$include\" = \"sec.toml\"\n"), "wrote s");
    b = cf_build(NULL);
    (void)cf_builder_file_with(b, "app", CF_RANK_USER_FILE, D "s.toml", &o);
    cf_builder_int(b, "token", 0, 0, 10, CF_SENSITIVE);
    c = cf_builder_create(b, &err);
    check(c == NULL, "a value that does not convert is refused");
    lacks(err.message, "hunter2", "and its value is not in the message");
    if (c != NULL) {
        cf_config_free(c);
    }
}

static void test_watch_and_derive(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_config*             c;
    cf_config*             d;
    cf_pair                pair;
    cf_stamp               st;

    if (!cf_platform_stamp(".", &st)) {
        puts("skipped: no file stamps");
        return;
    }
    options(&o, CF_EXT_INCLUDE);
    check(spill(D "wbase.toml", "port = 1\n"), "wrote wbase");
    check(spill(D "w.toml", "\"$include\" = \"wbase.toml\"\n"), "wrote w");
    c = load(D "w.toml", &o, &err);
    check(c != NULL, "builds");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(cf_watch_count(c) == 2, "the including and the included file are watched");
    check(!cf_changed(c), "nothing has changed");
    pair.key   = "port";
    pair.value = "5";
    d          = cf_derive(c, "run", &pair, 1, &err);
    check(d != NULL, "derives");
    if (d != NULL) {
        check(cf_watch_count(d) == 2, "a derived configuration keeps both");
        check(!cf_changed(d), "and is quiet");
    }
    check(spill(D "wbase.toml", "port = 1\n# changed, and longer\n"), "rewrote wbase");
    check(cf_changed(c), "a changed included file is noticed");
    if (d != NULL) {
        check(cf_changed(d), "also by the derived one");
        cf_config_free(d);
    }
    cf_config_free(c);
}

static void test_memory_document(void) {
    static cf_error   err = CF_ERROR_INIT;
    cf_builder*       b   = cf_build(NULL);
    cf_config*        c;
    static const char doc[] = "\"$include\" = \"base.toml\"\n";

    (void)cf_builder_document(b, "mem.cfx.toml", CF_RANK_USER_FILE, doc, sizeof doc - 1,
                              NULL, 0);
    c = cf_builder_create(b, &err);
    check(c == NULL, "an include in a document held in memory is refused");
    has(err.message, "has no directory to include from; set root", "saying why");
    check(err.code == CF_E_CAPABILITY, "as a capability");
    if (c != NULL) {
        cf_config_free(c);
    }
}

static void test_options_refused(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_builder*            b;

    cf_file_source_options_init(&o);
    check(o.size == sizeof o, "the init sets the size");
    check(o.extensions == CF_EXT_REF, "references on, include and import off");
    check(o.max_depth == 16, "sixteen deep");
    check(o.root == NULL && o.loader == NULL && o.format == NULL && o.flags == 0,
          "and nothing else");
    o.extensions = CF_EXT_INCLUDE; /* clears CF_EXT_REF */
    b            = cf_build(NULL);
    (void)cf_builder_file_with(b, "app", CF_RANK_USER_FILE, D "base.toml", &o);
    check(cf_builder_create(b, &err) == NULL, "references cannot be turned off yet");
    has(err.message, "references cannot be turned off yet", "saying so");
    check(err.code == CF_E_CAPABILITY, "as a capability");
    o.extensions = CF_EXT_REF | CF_EXT_EXPR;
    b            = cf_build(NULL);
    (void)cf_builder_file_with(b, "app", CF_RANK_USER_FILE, D "base.toml", &o);
    check(cf_builder_create(b, &err) == NULL, "expressions are not built");
    has(err.message, "'expr' is not built yet", "saying so");
    cf_file_source_options_init(&o);
    o.size = 3;
    b      = cf_build(NULL);
    (void)cf_builder_file_with(b, "app", CF_RANK_USER_FILE, D "base.toml", &o);
    check(cf_builder_create(b, &err) == NULL, "an options size below the floor");
    /* NULL options are the plain call */
    b = cf_build(NULL);
    (void)cf_builder_file_with(b, "app", CF_RANK_USER_FILE, D "base.toml", NULL);
    {
        cf_config* c = cf_builder_create(b, &err);
        check(c != NULL, "NULL options read the file as cf_builder_file does");
        if (c != NULL) {
            cf_config_free(c);
        }
    }
}

static void test_parse(void) {
    static cf_error err = CF_ERROR_INIT;
    unsigned        bits;

    bits = 99;
    check(cf_extensions_parse("include,import", &bits, &err), "include,import");
    check(bits == (CF_EXT_REF | CF_EXT_INCLUDE | CF_EXT_IMPORT), "are both, and refs");
    check(cf_extensions_parse("all", &bits, &err), "all");
    check(bits == (CF_EXT_REF | CF_EXT_INCLUDE | CF_EXT_IMPORT),
          "is include and import");
    check(cf_extensions_parse(" include , ref ", &bits, &err), "spaces are ignored");
    check(bits == (CF_EXT_REF | CF_EXT_INCLUDE), "ref adds nothing");
    check(cf_extensions_parse("", &bits, &err), "the empty text");
    check(bits == CF_EXT_REF, "is the default");
    bits = 99;
    check(!cf_extensions_parse("expr", &bits, &err), "expr is refused");
    check(err.code == CF_E_CAPABILITY, "as a capability");
    has(err.message, "extension 'expr' is not built yet", "by name");
    check(bits == 99, "and leaves the bits alone");
    check(!cf_extensions_parse("nope", &bits, &err), "an unknown name is refused");
    check(err.code == CF_E_DEFINITION, "as a definition error");
    has(err.message, "unknown extension 'nope': ref, include, import, expr",
        "listing the names");
    check(!cf_extensions_parse("Include", &bits, &err), "names are lowercase");
}

#if CF_WITH_DIR
static void test_dropin(void) {
    static cf_error err = CF_ERROR_INIT;
    cf_builder*     b;
    cf_config*      c;

    if (!cf_platform_has_dir_list()) {
        puts("skipped: no directory listing");
        return;
    }
    check(spill(D "conf.d/10-app.cfx.toml", "\"$include\" = \"frag/f.toml\"\n"),
          "wrote the drop-in");
    check(spill(D "conf.d/frag/f.toml", "host = \"frag\"\n"), "wrote the fragment");
    b = cf_build(NULL);
    cf_builder_dir(b, "conf.d", CF_RANK_SYS_FILE, D "conf.d", NULL, 0);
    cf_builder_text(b, "host", "none", 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, "a drop-in with the double extension includes");
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "frag", "its fragment");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
}
#endif

static void test_budget(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    FILE*                  f;
    int                    i;

    f = fopen(D "big.toml", "wb");
    check(f != NULL, "wrote big");
    if (f == NULL) {
        return;
    }
    for (i = 0; i < 87000; ++i) {
        fprintf(f, "k%06d = 1\n", i);
    }
    fclose(f);
    f = fopen(D "many.toml", "wb");
    check(f != NULL, "wrote many");
    if (f == NULL) {
        return;
    }
    for (i = 0; i < 100; ++i) {
        fprintf(f, "[t%d]\n\"$include\" = \"big.toml\"\n", i);
    }
    fclose(f);
    options(&o, CF_EXT_INCLUDE);
    check(load(D "many.toml", &o, &err) == NULL,
          "a file that includes a big one often");
    check(err.code == CF_E_SOURCE, "is refused as a source");
    has(err_text, "more than", "by the decode budget");
}

int main(void) {
    if (!cf_platform_has_files() || !spill(D "probe", "x")) {
        puts("skipped: no files to write here");
        return 0;
    }
    test_include_basic();
    test_default_off();
    test_double_extension();
#if CF_WITH_JSON && CF_WITH_YAML
    test_across_formats();
#endif
    test_include_in_table();
#if CF_WITH_YAML
    test_import();
#endif
    test_paths();
    test_depth();
    test_cycle();
    test_loader();
    test_missing();
    test_sensitive();
    test_watch_and_derive();
    test_memory_document();
    test_options_refused();
    test_parse();
#if CF_WITH_DIR
    test_dropin();
#endif
    test_budget();
    return cf_test_done();
}

#else /* !CF_WITH_TOML */

int main(void) {
    puts("skipped: no TOML in this build");
    return cf_test_done();
}

#endif
