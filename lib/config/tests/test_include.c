/*
 * test_include.c - "$include" and "$import" in a file's own syntax (Y-42, D-228).
 *
 * The files are written under cf_inc/, which CMake makes in the test's
 * working directory (with cf_inc/sub, cf_inc/deep and cf_inc/conf.d).
 */

#include <configforge/configforge.h>

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_test.h"

/* The cases need TOML for the including file, and JSON and YAML for the
   ones across formats. */
#if CF_WITH_TOML

#define D "cf_inc/"

#ifndef _WIN32
/* Where the test runs, for the absolute names (the declaration is the
   system's; C89 with -pedantic does not expose it from a header). */
extern char* getcwd(char* buf, size_t size);
#endif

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
    cf_builder_int(b, "db.count", -1, -1, 100000, 0);
    cf_builder_text(b, "db.name", "none", 0);
    cf_builder_text(b, "db.0", "none", 0);
    cf_builder_text(b, "db.1", "none", 0);
    cf_builder_text(b, "db.0.name", "none", 0);
    cf_builder_text(b, "db.1.name", "none", 0);
    cf_builder_text(b, "db.deep.k", "none", 0);
    cf_builder_int(b, "db.deep.inner.z", 0, 0, 100, 0);
    cf_builder_text(b, "db.arr.1", "none", 0);
    cf_builder_text(b, "a.host", "none", 0);
    cf_builder_text(b, "b.host", "none", 0);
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

static void test_reopened_include_order(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_config*             c;
    const char*            key = "p.a.0.s.x";

    options(&o, CF_EXT_INCLUDE);
    check(spill(D "order_child.toml", "\"a.0.s.x\" = 1\n"), "wrote order child");
    check(spill(D "order_before.toml",
                "[[p.a]]\n[p]\n\"$include\" = \"order_child.toml\"\n[p.a.s]\nx = 2\n"),
          "wrote include before reopened child");
    c = load(D "order_before.toml", &o, &err);
    check(c != NULL, "read include before reopened child");
    if (c != NULL) {
        check(cf_get_int(c, key, 0) == 2, "local value after include wins");
        cf_config_free(c);
    }
    check(spill(D "order_after.toml",
                "[[p.a]]\n[p.a.s]\nx = 2\n[p]\n\"$include\" = \"order_child.toml\"\n"),
          "wrote include after child");
    c = load(D "order_after.toml", &o, &err);
    check(c != NULL, "read include after child");
    if (c != NULL) {
        check(cf_get_int(c, key, 0) == 1, "include after local value wins");
        cf_config_free(c);
    }

    check(spill(D "order_outer.toml", "\"$include\" = \"order_before.toml\"\n"),
          "wrote outer include");
    c = load(D "order_outer.toml", &o, &err);
    check(c != NULL, "nested include loads a reordered document");
    if (c != NULL) {
        check(cf_get_int(c, key, 0) == 2,
              "the included document retains its own assignment order");
        cf_config_free(c);
    }
    (void)remove(D "order_outer.toml");
    (void)remove(D "order_after.toml");
    (void)remove(D "order_before.toml");
    (void)remove(D "order_child.toml");
}

/* A direct observer sees the import adapter's generated count at the
   root of the selected array, not the skipped neighbouring table. */
static void test_reopened_import_array(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_config*             c;

    options(&o, CF_EXT_IMPORT);
    check(spill(D "ordered_import_src.toml",
                "[[workers]]\nid = 4\n[unused]\nid = 98\n[[workers]]\nid = 6\n"
                "[workers.flags]\nlevel = 3\n"),
          "wrote a reordered source with an unselected table");
    check(spill(D "ordered_import_dst.toml",
                "[chosen]\n\"$import\" = \"ordered_import_src.toml#/workers\"\n"),
          "wrote the array selection");
    c = load(D "ordered_import_dst.toml", &o, &err);
    check(c != NULL, "a reordered array can be imported directly");
    if (c != NULL) {
        check(cf_get_int(c, "chosen.count", -1) == 2,
              "selected array's generated count");
        check(cf_get_int(c, "chosen.0.id", -1) == 4, "first selected element");
        check(cf_get_int(c, "chosen.1.id", -1) == 6, "second selected element");
        check(cf_get_int(c, "chosen.1.flags.level", -1) == 3, "late nested table");
        check(cf_get_int(c, "unused.id", -1) == -1, "unselected neighbour is absent");
        cf_config_free(c);
    }
    (void)remove(D "ordered_import_src.toml");
    (void)remove(D "ordered_import_dst.toml");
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

    /* A root above the working directory is left the same way. */
    o.root = "..";
    check(spill(D "up2.toml", "\"$include\" = \"../../../x.toml\"\n"), "wrote up2");
    check(load(D "up2.toml", &o, &err) == NULL, "a path above a root of '..'");
    has(err_text, "outside the directory this file may include from (..)",
        "is refused, too");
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

/* `text` is read as a document with CF_EXT_INCLUDE and CF_EXT_IMPORT: its port, or
   -1 with the message in err_text. */
static int port_of(const char* path, const char* text) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_config*             c;
    int                    port = -1;

    options(&o, CF_EXT_INCLUDE | CF_EXT_IMPORT);
    check(spill(path, text), "wrote the document");
    c = load(path, &o, &err);
    if (c != NULL) {
        port = (int)cf_get_int(c, "port", 0);
        cf_config_free(c);
    }
    return port;
}

/* A `?` behind the name (D-287): the document may be absent, and nothing else is
   forgiven. */
static void test_optional(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_config*             c;
    cf_stamp               st;

    (void)remove(D "local.toml");
    check(port_of(D "op.toml", "port = 2\n\"$include\" = \"local.toml?\"\n") == 2,
          "an absent one is no error");
    check(port_of(D "op.toml", "port = 2\n\"$import\" = \"local.toml?#/a\"\n") == 2,
          "nor for an import");
    check(port_of(D "op.toml", "port = 2\n\"$include\" = \"no/such/dir.toml?\"\n") == 2,
          "nor with its directory absent");
    check(port_of(D "op.toml", "port = 2\n\"$include\" = \"local.toml\"\n") == -1,
          "without the mark it is one");
    check(port_of(D "op.toml", "\"$include\" = \"?\"\n") == -1, "a mark is no name");
    check(port_of(D "op.toml", "\"$include\" = \"../local.toml?\"\n") == -1,
          "the root holds");
    has(err_text, "outside the directory", "and says so");

    options(&o, CF_EXT_INCLUDE);
    check(spill(D "op.toml", "port = 2\n\"$include\" = \"local.toml?\"\n"), "wrote op");
    c = load(D "op.toml", &o, &err);
    check(c != NULL, "reads without it");
    if (cf_platform_stamp(".", &st)) {
        check(cf_watch_count(c) == 2, "the absent file is watched");
        check(!cf_changed(c), "and quiet");
        check(spill(D "local.toml", "port = 3\n"), "the file comes");
        check(cf_changed(c), "which is seen");
    }
    cf_config_free(c);
    check(spill(D "local.toml", "port = 3\n"), "wrote local");
    check(port_of(D "op.toml", "port = 2\n\"$include\" = \"local.toml?\"\n") == 3,
          "one that is there is read");
    check(spill(D "local.toml", "port = = 3\n"), "broke local");
    check(port_of(D "op.toml", "port = 2\n\"$include\" = \"local.toml?\"\n") == -1,
          "and a broken one refused");
    has(err_text, "local.toml:1", "at its place");
    check(spill(D "local.toml", "b = 3\n"), "wrote local");
    check(port_of(D "op.toml", "\"$import\" = \"local.toml?#/a\"\n") == -1,
          "a part that is not in one that is there");
    has(err_text, "matches nothing", "is refused");
    (void)remove(D "local.toml");
}

/* `path` holds `port`. */
static void put_port(const char* path, const char* text) {
    check(spill(path, text), "wrote one of the directory");
}

#define STAR(x) "port = 9\n\"$include\" = \"" x "\"\n"

/* A `*` in the last part of the name (D-287). */
static void test_star(void) {
    static cf_error        err = CF_ERROR_INIT;
    static char            buf[2048];
    cf_file_source_options o;
    cf_config*             c;
    cf_stamp               st;

    if (!cf_platform_has_dir_list()) {
        check(port_of(D "gl.toml", STAR("star/*.toml")) == -1, "no listing here");
        return;
    }
    (void)remove(D "star/10-a.toml");
    (void)remove(D "star/9-b.toml");
    (void)remove(D "star/a.toml");
    (void)remove(D "star/.a.toml");
    (void)remove(D "star/a.tomlx");
    (void)remove(D "star/loop.toml");
    check(port_of(D "gl.toml", STAR("star/*.toml")) == 9, "no file that fits");
    put_port(D "star/10-a.toml", "port = 10\n");
    check(port_of(D "gl.toml", STAR("star/*.toml")) == 10, "one");
    put_port(D "star/9-b.toml", "port = 11\nhost = \"b\"\n");
    check(port_of(D "gl.toml", STAR("star/*.toml")) == 11, "the last by bytes wins");
    put_port(D "star/.a.toml", "port = 12\n");
    put_port(D "star/a.tomlx", "port = 13\n");
    check(port_of(D "gl.toml", STAR("star/*.toml")) == 11,
          "a dot name, another ending and a directory do not fit");
    check(port_of(D "gl.toml", STAR("star/10*.toml")) == 10, "a longer start");
    check(port_of(D "gl.toml", STAR("star/*0*a*.toml")) == 10, "several of them");
    check(port_of(D "gl.toml", STAR("star/*0**l")) == 10, "two together");
    check(port_of(D "gl.toml", STAR("./star/../star/1*")) == 10, "a path with steps");
    check(port_of(D "gl.toml", STAR("star/x*")) == 9, "none that fits");

    check(port_of(D "gl.toml", STAR("nowhere/*.toml")) == -1, "no directory");
    has(err_text, "gl.toml:2", "is refused at its line");
    has(err_text, "nowhere", "by its name");
    check(port_of(D "gl.toml", STAR("nowhere/*.toml?")) == 9,
          "unless it may be absent");
    check(port_of(D "gl.toml", STAR("st*/a.toml")) == -1, "a '*' for a directory");
    has(err_text, "not for a directory's", "is refused");
    check(port_of(D "gl.toml", STAR("../*.toml")) == -1, "above the root");
    has(err_text, "outside the directory", "too");
    check(port_of(D "gl.toml", "\"$import\" = \"star/*.toml#/a\"\n") == -1,
          "an import of several");
    has(err_text, "a part of one document", "is refused");
    put_port(D "star/loop.toml", "\"$include\" = \"*.toml\"\n");
    check(port_of(D "gl.toml", STAR("star/*.toml")) == -1, "a cycle through it");
    has(err_text, "includes itself", "is refused");
    (void)remove(D "star/loop.toml");

    options(&o, CF_EXT_INCLUDE);
    c = load(D "gl.toml", &o, &err);
    cf_config_free(c);
    check(spill(D "gl.toml", STAR("star/*.toml")), "wrote gl");
    c = load(D "gl.toml", &o, &err);
    check(c != NULL, "reads");
    if (c != NULL) {
        cf_explain(c, "host", buf, sizeof buf);
        has(buf, "star/9-b.toml:2", "explain names the file");
        if (cf_platform_stamp(".", &st)) {
            check(!cf_changed(c), "quiet");
            put_port(D "star/a.toml", "port = 14\n");
            check(cf_changed(c), "a file that comes is seen");
        }
    }
    cf_config_free(c);
    c = load(D "gl.toml", &o, &err);
    if ((c != NULL) && cf_platform_stamp(".", &st)) {
        (void)remove(D "star/a.toml");
        check(cf_changed(c), "and one that goes");
    }
    cf_config_free(c);
    (void)remove(D "star/a.toml");
    (void)remove(D "star/.a.toml");
    (void)remove(D "star/a.tomlx");
}

/* More files than the first listing holds, and more than a source may take. */
static void test_star_many(void) {
    char path[64];
    char text[64];
    int  i;

    if (!cf_platform_has_dir_list()) {
        return;
    }
    for (i = 0; i < 100; ++i) {
        (void)cf_fmt(path, sizeof path, D "star/m%d%d.toml", i / 10, i % 10);
        (void)cf_fmt(text, sizeof text, "port = %d\n", 100 + i);
        if (!spill(path, text)) {
            check(0, "wrote one of many");
        }
    }
    check(port_of(D "gl.toml", STAR("star/m*.toml")) == 199, "a hundred files");
    for (i = 0; i < 100; ++i) {
        (void)cf_fmt(path, sizeof path, D "star/m%d%d.toml", i / 10, i % 10);
        (void)remove(path);
    }
    /* Sixty-five files that each take the sixty-five of the level below. */
    for (i = 0; i < 130; ++i) {
        (void)cf_fmt(path, sizeof path, D "star/%s%d.toml", (i < 65) ? "p" : "q",
                     100 + (i % 65));
        if (!spill(path, (i < 65) ? "\"$include\" = \"q*.toml\"\n" : "port = 1\n")) {
            check(0, "wrote one of a tree");
        }
    }
    check(port_of(D "gl.toml", STAR("star/p*.toml")) == -1, "too many in all");
    has(err_text, "at most 4096 files of one source", "is refused");
    {
        static char many[128u * 1024u];
        size_t      n = 0;

        for (i = 0; i < 2100; ++i) {
            n += cf_fmt(many + n, sizeof many - n,
                        "[t%d]\n\"$include\" = \"star/none*.toml\"\n", i);
        }
        check(port_of(D "gl.toml", many) == -1, "a directory that is asked too often");
        has(err_text, "look at 262144 names at most", "is refused, too");
    }
    for (i = 0; i < 130; ++i) {
        (void)cf_fmt(path, sizeof path, D "star/%s%d.toml", (i < 65) ? "p" : "q",
                     100 + (i % 65));
        (void)remove(path);
    }
}

/* A loader of the program's own: absence is no name, and a `*` is its own affair. */
static cf_bool absent_load(void* ctx, const char* from, const char* ref, cf_arena* ar,
                           cf_blob* out, const char** name, cf_error* err) {
    (void)from;
    (void)ar;
    (void)out;
    (void)name;
    (void)err;
    (void)cf_fmt((char*)ctx, 32, "%s", ref);
    return CF_TRUE;
}

static void test_optional_loader(void) {
    static cf_error        err = CF_ERROR_INIT;
    char                   asked[32];
    cf_include_loader      ld;
    cf_file_source_options o;
    cf_config*             c;

    memset(&ld, 0, sizeof ld);
    ld.size = sizeof ld;
    ld.load = absent_load;
    ld.ctx  = asked;
    options(&o, CF_EXT_INCLUDE);
    o.loader = &ld;
    check(spill(D "ol.toml", "port = 2\n\"$include\" = \"db:*?\"\n"), "wrote ol");
    c = load(D "ol.toml", &o, &err);
    check((c != NULL) && (cf_get_int(c, "port", 0) == 2), "absence by no name");
    check_text(asked, "db:*", "the loader gets the '*' and not the mark");
    cf_config_free(c);
    check(spill(D "ol.toml", "\"$include\" = \"db:x\"\n"), "wrote ol");
    check(load(D "ol.toml", &o, &err) == NULL, "without the mark");
    has(err_text, "'db:x' is no document that the loader has", "it is refused");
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
    o.extensions = CF_EXT_REF | CF_EXT_EXPR; /* built by Y-41-m: test_expr */
    b            = cf_build(NULL);
    (void)cf_builder_file_with(b, "app", CF_RANK_USER_FILE, D "base.toml", &o);
    {
        cf_config* ce = cf_builder_create(b, &err);

        check(ce != NULL, "expressions are accepted");
        if (ce != NULL) {
            cf_config_free(ce);
        }
    }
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
    check(cf_extensions_parse("expr", &bits, &err), "expr is a name (Y-41-m)");
    check(bits == (CF_EXT_REF | CF_EXT_EXPR), "adding CF_EXT_EXPR");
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
    /* a second drop-in names the same fragment again and a dozen others:
       the directory notes each file once, however many drop-ins read it */
    {
        static char text[1024];
        char        name[64];
        int         i;

        text[0] = '\0';
        strcat(text, "\"$include\" = \"frag/f.toml\"\n");
        for (i = 0; i < 12; ++i) {
            sprintf(name, D "conf.d/frag/m%d.toml", i);
            check(spill(name, "v = \"many\"\n"), "wrote a fragment");
            sprintf(text + strlen(text), "[s%d]\n\"$include\" = \"frag/m%d.toml\"\n", i,
                    i);
        }
        check(spill(D "conf.d/20-many.cfx.toml", text), "wrote the second drop-in");
    }
    b = cf_build(NULL);
    cf_builder_dir(b, "conf.d", CF_RANK_SYS_FILE, D "conf.d", NULL, 0);
    cf_builder_text(b, "host", "none", 0);
    cf_builder_text(b, "s0.v", "none", 0);
    cf_builder_text(b, "s11.v", "none", 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, "a drop-in with the double extension includes");
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "frag", "its fragment");
        check_text(cf_get_text(c, "s0.v", ""), "many", "and the first of a dozen");
        check_text(cf_get_text(c, "s11.v", ""), "many", "and the last");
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

/* `file` holding `"$include" = '<ref>'` (or $import), read with `o`. */
static cf_config* member_of(const char* file, const char* key, const char* ref,
                            const cf_file_source_options* o, cf_error* err) {
    char text[512];

    sprintf(text, "\"%s\" = '%s'\n", key, ref);
    if (!spill(file, text)) {
        return NULL;
    }
    return load(file, o, err);
}

static void test_refs(void) {
    static cf_error          err = CF_ERROR_INIT;
    cf_file_source_options   o;
    cf_config*               c;
    size_t                   i;
    static const char* const schemes[] = {"HTTPS://h/x.toml", "Zz://h/x",
                                          "x1+-.y://h/x", "aa://h/x"};
    static const char* const plain[]   = {"1x://h/x", "_x://h/x", "{x://h/x", "a://h/x",
                                          "ab:/x",    "ab:x",     "ab"};

    options(&o, CF_EXT_INCLUDE);
    for (i = 0; i < sizeof schemes / sizeof schemes[0]; ++i) {
        c = member_of(D "rs.toml", "$include", schemes[i], &o, &err);
        check(c == NULL, "a reference with a scheme is refused");
        has(err_text, "reads only files; a cf_include_loader can add others",
            "with the loader sentence");
        has(err_text, schemes[i], "naming the reference");
    }
    for (i = 0; i < sizeof plain / sizeof plain[0]; ++i) {
        c = member_of(D "rp.toml", "$include", plain[i], &o, &err);
        check(c == NULL, "a name that is no scheme is a file, and is missing");
        lacks(err_text, "reads only files", "so the loader sentence is not said");
        has(err_text, "rp.toml:1", "naming the including file and line");
        if (c != NULL) {
            cf_config_free(c);
        }
    }
    c = member_of(D "re.toml", "$include", "", &o, &err);
    check(c == NULL, "an empty name is refused");
    has(err_text, "an empty name includes nothing", "and says so");
}

static void test_names(void) {
    static cf_error          err = CF_ERROR_INIT;
    cf_config*               c;
    size_t                   i;
    static const char* const nocfx[] = {D "n1.cfy.toml", D "n2.cfxx.toml",
                                        D ".cfx.toml", D "n3.cfx.", D "n4.toml"};

    /* only a name ending `.cfx.<format>` turns the extensions on */
    for (i = 0; i < sizeof nocfx / sizeof nocfx[0]; ++i) {
        check(spill(nocfx[i], "\"$include\" = \"base.toml\"\n"), "wrote a name");
        c = load(nocfx[i], NULL, &err);
        check(c == NULL, "a name that is not double-extension includes nothing");
        if (c != NULL) {
            cf_config_free(c);
        }
    }
    check(spill(D "n5.cfx.toml", "\"$include\" = \"base.toml\"\n"), "wrote n5");
    c = load(D "n5.cfx.toml", NULL, &err);
    check(c != NULL, "while `.cfx.toml` after a name does");
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "h", "its include is read");
        cf_config_free(c);
    }
}

static void test_lexical(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_config*             c;

    options(&o, CF_EXT_INCLUDE);
    /* a file in the working directory: its root is "." */
    check(spill("cf_top.toml", "\"$include\" = \"cf_inc/base.toml\"\n"), "wrote top");
    c = load("cf_top.toml", &o, &err);
    check(c != NULL, "a file in the working directory includes below it");
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "h", "the file below");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
    c = member_of("cf_topup.toml", "$include", "../x.toml", &o, &err);
    check(c == NULL, "and not above");
    has(err_text, "outside the directory this file may include from (.)",
        "naming the working directory as '.'");
    c = member_of("cf_topdd.toml", "$include", "..", &o, &err);
    check(c == NULL, "'..' alone is above");
    has(err_text, "outside the directory", "so outside");
    c = member_of("cf_topdot.toml", "$include", ".", &o, &err);
    check(c == NULL, "'.' is the directory itself");
    has(err_text, "outside the directory", "no file");
    check(spill("..cf_dots.toml", "host = \"dots\"\n"), "wrote dots");
    c = member_of("cf_topdots.toml", "$include", "..cf_dots.toml", &o, &err);
    check(c != NULL, "a name that merely starts with two dots is below");
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "dots", "and read");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }

    /* the lexical collapse */
    c = member_of(D "lx1.toml", "$include", "./sub//./y.toml", &o, &err);
    check(c != NULL, "'.' and repeated separators collapse");
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "y", "to the file");
        cf_config_free(c);
    }
    c = member_of(D "lx2.toml", "$include", "q/../base.toml", &o, &err);
    check(c != NULL, "a one-letter directory is left again by '..'");
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "h", "to the file");
        cf_config_free(c);
    }
    c = member_of(D "lx3.toml", "$include", ".x/../ab/../base.toml", &o, &err);
    check(c != NULL, "so are names of two characters");
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "h", "to the file");
        cf_config_free(c);
    }

    /* '..' above a relative start is kept, and stays outside a root of "." */
    o.root = ".";
    c      = member_of(D "deep/lx4.toml", "$include", "../../../../x.toml", &o, &err);
    check(c == NULL, "a path that climbs out of the working directory");
    has(err_text, "outside the directory this file may include from (.)", "is outside");
    c = member_of(D "deep/lx5.toml", "$include", "../../../x.toml", &o, &err);
    check(c == NULL, "also by one level less");
    has(err_text, "../../../x.toml", "naming the reference as written");

    /* the root's own spelling */
    o.root = "cf_inc/sub/..";
    c      = member_of(D "lx6.toml", "$include", "base.toml", &o, &err);
    check(c != NULL, "a root that is spelt with '..' is collapsed");
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "h", "and holds its files");
        cf_config_free(c);
    }
    o.root = "cf_inc/sub";
    c      = member_of(D "lx7.toml", "$include", "base.toml", &o, &err);
    check(c == NULL, "a sibling of the root is outside it");
    has(err_text, "outside the directory this file may include from (cf_inc/sub)",
        "and the message names the root");
    o.root = "cf_inc/su";
    c      = member_of(D "lx8.toml", "$include", "sub/y.toml", &o, &err);
    check(c == NULL, "a name that starts as the root but is not below it");
    has(err_text, "(cf_inc/su)", "is outside");
    o.root = "cf_inc/deep";
    c      = member_of(D "deep/lx9.toml", "$include", ".", &o, &err);
    check(c == NULL, "the root itself is no file");
    has(err_text, "outside the directory", "so outside");
}

#ifndef _WIN32
static void test_absolute(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_config*             c;
    static char            cwd[600];
    static char            path[900], ref[1200], ups[200];
    int                    i;

    if (getcwd(cwd, sizeof cwd) == NULL || cwd[0] != '/') {
        return;
    }
    options(&o, CF_EXT_INCLUDE);
    /* the including file's own name is absolute */
    sprintf(path, "%s/" D "base.toml", cwd);
    sprintf(ref, "%s/" D "abs2.toml", cwd);
    check(spill(ref, "\"$include\" = \"base.toml\"\n"), "wrote abs2");
    c = load(ref, &o, &err);
    check(c != NULL, "a file named by an absolute path includes below its directory");
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "h", "its sibling");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
    sprintf(ref, "%s/" D "abs3.toml", cwd);
    check(spill(ref, "\"$include\" = \"../x.toml\"\n"), "wrote abs3");
    c = load(ref, &o, &err);
    check(c == NULL, "and not above it");
    has(err_text, cwd, "the message names the absolute root");

    /* with the root at "/", '..' cannot climb out of it */
    ups[0] = '\0';
    for (i = 0; i < 60; ++i) {
        strcat(ups, "../");
    }
    sprintf(ref, "%s/" D "abs4.toml", cwd);
    sprintf(path, "\"$include\" = \"%s%s/" D "x.toml\"\n", ups, cwd + 1);
    check(spill(ref, path), "wrote abs4");
    o.root = "/";
    c      = load(ref, &o, &err);
    check(c != NULL, "'..' above '/' stays at '/'");
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "x", "and reads the file");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
    o.root = NULL;
    c      = load(ref, &o, &err);
    check(c != NULL, "from the file's own directory the same name is below it");
    if (c != NULL) {
        cf_config_free(c);
    }
    sprintf(path, "%s/" D "sub", cwd);
    o.root = path;
    c      = load(ref, &o, &err);
    check(c == NULL, "with the root at a sibling directory it is outside");
    has(err_text, "abs4.toml:1", "naming the including file and line");
    check(err.code == CF_E_SOURCE, "as a source error");
    /* a root of "." is relative: an absolute name is never below it */
    o.root = ".";
    c      = load(ref, &o, &err);
    check(c == NULL, "an absolute file name with a relative root");
    check(err.code == CF_E_SOURCE, "includes nothing");
    o.root = "";
    c      = member_of(D "deep/abs5.toml", "$include", "../x.toml", &o, &err);
    check(c != NULL, "a root of the empty text is the working directory");
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "x", "and holds the parent");
        cf_config_free(c);
    }
}
#endif

static cf_bool nameless_load(void* ctx, const char* from, const char* ref, cf_arena* ar,
                             cf_blob* out, const char** name, cf_error* err) {
    static const char text[] = "host = \"anon\"\n";
    (void)ctx;
    (void)from;
    (void)ref;
    (void)ar;
    (void)name;
    (void)err;
    cf_blob_mem(out, text, sizeof text - 1, "anon");
    return CF_TRUE;
}

static void test_loader_edges(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_include_loader      ld;
    cf_file_source_options o;
    cf_config*             c;

    memset(&ld, 0, sizeof ld);
    ld.size = sizeof ld;
    ld.load = nameless_load;
    options(&o, CF_EXT_INCLUDE);
    o.loader = &ld;
    c        = member_of(D "ld1.toml", "$include", "anything", &o, &err);
    check(c == NULL, "a loader that names no document is refused");
    has(err_text, "ld1.toml:1", "naming the including file and line");
    has(err_text, "anything", "and the reference");
    if (c != NULL) {
        cf_config_free(c);
    }
}

static void test_cycle_below_top(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;

    check(spill(D "ytop.toml", "\"$include\" = \"ya.toml\"\n"), "wrote ytop");
    options(&o, CF_EXT_INCLUDE);
    check(load(D "ytop.toml", &o, &err) == NULL, "a cycle that does not hold the file");
    has(err_text, "includes itself: " D "ya.toml -> " D "yb.toml -> " D "ya.toml",
        "names only the links of the cycle");
    lacks(err_text, "ytop.toml ->", "and not the way in");
}

static void test_deep_hard(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;

    chain(260, "cd");
    options(&o, CF_EXT_INCLUDE);
    o.max_depth = 0;
    check(load(D "cd0.toml", &o, &err) == NULL, "260 nested includes with no bound");
    has(err_text, "includes nest deeper than 256", "stop at the hard limit");
    o.max_depth = 1000;
    check(load(D "cd0.toml", &o, &err) == NULL, "and a bound above it");
    has(err_text, "includes nest deeper than 256", "does not raise it");
}

static void test_documents(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_config*             c;

    options(&o, CF_EXT_INCLUDE);
    /* the included file's own mistakes name it, with their line */
    check(spill(D "bad.toml", "host = \"h\"\n= = =\n"), "wrote bad");
    c = member_of(D "doc1.toml", "$include", "bad.toml", &o, &err);
    check(c == NULL, "an included file with a syntax error is refused");
    has(err_text, "bad.toml", "naming it");
    has(err_text, ":2", "and the line of the mistake");
    /* a name with no format is read by its content */
    check(spill(D "bycontent.conf", "host = \"byc\"\n"), "wrote bycontent");
    c = member_of(D "doc2.toml", "$include", "bycontent.conf", &o, &err);
    if (c != NULL) {
        check_text(cf_get_text(c, "host", ""), "byc", "a document read by its content");
        cf_config_free(c);
    } else {
        check(c != NULL, "a document with no extension is read by its content");
        printf("  %s\n", err_text);
    }
    /* what has no format at all is refused, naming the includer */
    check(spill_n(D "junk.zzz", "\x01\x02\x03\x04\x05\x06", 6), "wrote junk");
    c = member_of(D "doc3.toml", "$include", "junk.zzz", &o, &err);
    check(c == NULL, "bytes of no format are refused");
    has(err_text, "doc3.toml:1", "naming the including file and line");
    if (c != NULL) {
        cf_config_free(c);
    }
    /* limits are the including document's: a key that is too long */
    {
        static char longkey[3000];

        memset(longkey, 'k', 2500);
        strcpy(longkey + 2500, " = 1\n");
        check(spill(D "longkey.toml", longkey), "wrote longkey");
        c = member_of(D "doc4.toml", "$include", "longkey.toml", &o, &err);
        check(c == NULL, "an included key over the key limit is refused");
        has(err_text, "longkey.toml:1", "naming the included file and line");
        has(err_text, "the key is too long", "and why");
        if (c != NULL) {
            cf_config_free(c);
        }
    }
    /* the same file twice is read twice and noted once */
    check(spill(D "dup.toml", "[a]\n\"$include\" = \"base.toml\"\n[b]\n\"$include\" = "
                              "\"base.toml\"\n"),
          "wrote dup");
    c = load(D "dup.toml", &o, &err);
    check(c != NULL, "a file included twice");
    if (c != NULL) {
        check_text(cf_get_text(c, "a.host", ""), "h", "is there at its first place");
        check_text(cf_get_text(c, "b.host", ""), "h", "and at its second");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
}

#if CF_WITH_YAML
static void test_import_edges(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_config*             c;
    size_t                 i;
    static const struct {
        const char* ptr;
        const char* msg;
    } bad[] = {
        {"shared2.yaml#x", "is not a JSON Pointer"},
        {"shared2.yaml#/a~2", "'~' is followed by 0 or 1"},
        {"shared2.yaml#/a~", "'~' is followed by 0 or 1"},
        {"shared2.yaml#/a.b", "is not a valid key"},
        {"shared2.yaml#/a~0b", "'a~b' in '/a~0b' is not a valid key"},
        {"shared2.yaml#/list/0/n", "is a value"},
        {"shared2.yaml#/list/9", "matches nothing"},
        {"shared2.yaml#/list/x", "matches nothing"},
        {"shared2.yaml#/list/01", "matches nothing"},
        {"shared2.yaml#/database/host/x", "matches nothing"},
        {"toparr.yaml", "a configuration is a mapping at the top, not a sequence"},
        {"topscalar.yaml",
         "a configuration is a mapping at the top, not a single value"}};

    options(&o, CF_EXT_INCLUDE | CF_EXT_IMPORT);
    check(spill(D "shared2.yaml",
                "other:\n  deep:\n    k: v\n    inner:\n      z: 1\n  arr: [1, 2]\n"
                "database:\n  host: sh2\n  port: 7\n"
                "a~b:\n  host: tilde\n"
                "list:\n  - name: a\n    n: 1\n  - name: b\n"
                "matrix:\n  - [1, 2]\n  - [3]\n"
                "zeta:\n  q: 1\ntail: 5\n"),
          "wrote shared2");
    check(spill(D "toparr.yaml", "- a\n- b\n"), "wrote toparr");
    check(spill(D "topscalar.yaml", "just text\n"), "wrote topscalar");
    for (i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        c = member_of(D "ie.toml", "$import", bad[i].ptr, &o, &err);
        check(c == NULL, bad[i].ptr);
        has(err_text, bad[i].msg, "is refused with its reason");
        has(err_text,
            strstr(bad[i].msg, "mapping") != NULL ? "cf_inc/top" : "ie.toml:1",
            "naming the including file and line");
        if (c != NULL) {
            cf_config_free(c);
        }
    }

    check(spill(D "ie1.toml", "[db]\n\"$import\" = \"shared2.yaml#/database\"\n"),
          "wrote ie1");
    c = load(D "ie1.toml", &o, &err);
    check(c != NULL, "a part between siblings that are skipped");
    if (c != NULL) {
        check_text(cf_get_text(c, "db.host", ""), "sh2", "has its keys");
        check(cf_get_int(c, "db.port", 0) == 7, "all of them");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
    check(spill(D "ie6.toml", "[db]\n\"$import\" = \"shared2.yaml#/other\"\n"),
          "wrote ie6");
    c = load(D "ie6.toml", &o, &err);
    check(c != NULL, "a part with tables and arrays inside it");
    if (c != NULL) {
        check_text(cf_get_text(c, "db.deep.k", ""), "v", "keeps its depth");
        check(cf_get_int(c, "db.deep.inner.z", 0) == 1, "to the bottom");
        check_text(cf_get_text(c, "db.arr.1", ""), "2", "and its arrays");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
    check(spill(D "ie2.toml", "[db]\n\"$import\" = \"shared2.yaml#/list\"\n"),
          "wrote ie2");
    c = load(D "ie2.toml", &o, &err);
    check(c != NULL, "an array of tables is a part");
    if (c != NULL) {
        check_text(cf_get_text(c, "db.0.name", ""), "a",
                   "its elements are named by index");
        check_text(cf_get_text(c, "db.1.name", ""), "b", "in order");
        check(cf_get_int(c, "db.count", 0) == 2, "and counted");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
    check(spill(D "ie3.toml", "[db]\n\"$import\" = \"shared2.yaml#/list/1\"\n"),
          "wrote ie3");
    c = load(D "ie3.toml", &o, &err);
    check(c != NULL, "one element of an array is a part");
    if (c != NULL) {
        check_text(cf_get_text(c, "db.name", ""), "b", "with its own keys");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
    check(spill(D "ie4.toml", "[db]\n\"$import\" = \"shared2.yaml#/matrix\"\n"),
          "wrote ie4");
    c = load(D "ie4.toml", &o, &err);
    check(c != NULL, "an array of arrays is a part");
    if (c != NULL) {
        check(cf_get_int(c, "db.count", 0) == 2, "counted at its top");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
    check(spill(D "ie5.toml", "[db]\n\"$import\" = \"shared2.yaml#/matrix/0\"\n"),
          "wrote ie5");
    c = load(D "ie5.toml", &o, &err);
    check(c != NULL, "a scalar array is a part");
    if (c != NULL) {
        check_text(cf_get_text(c, "db.1", ""), "2", "its elements by index");
        check(cf_get_int(c, "db.count", 0) == 2, "and counted");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
}
#endif

#if CF_WITH_CBOR
/* "key": (_ <len bytes of fill>) appended to a CBOR map: a text of
   indefinite length, in one chunk. */
static size_t put_chunked(unsigned char* doc, size_t n, char key, size_t len,
                          int fill) {
    doc[n++] = 0x61;
    doc[n++] = (unsigned char)key;
    doc[n++] = 0x7F;
    doc[n++] = 0x79;
    doc[n++] = (unsigned char)(len >> 8);
    doc[n++] = (unsigned char)(len & 0xFF);
    memset(doc + n, fill, len);
    n += len;
    doc[n++] = 0xFF;
    return n;
}

static void test_chunked_text(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_builder*            b;
    cf_config*             c;
    static unsigned char   doc[1500];
    size_t                 n = 0;

    /* a map of texts of indefinite length, which a reader joins in storage
       the sink gives: short, then long (the storage grows once), then long
       again (it is reused), then longer (it grows again) */
    doc[n++] = 0xA4;
    n        = put_chunked(doc, n, 'a', 3, 'x');
    n        = put_chunked(doc, n, 'b', 300, 'q');
    n        = put_chunked(doc, n, 'c', 280, 'r');
    n        = put_chunked(doc, n, 'd', 600, 's');
    check(spill_n(D "chunks.cbor", (const char*)doc, n), "wrote chunks");
    check(spill(D "ck.toml", "\"$include\" = \"chunks.cbor\"\n"), "wrote ck");
    options(&o, CF_EXT_INCLUDE);
    b = cf_build(NULL);
    (void)cf_builder_file_with(b, "app", CF_RANK_USER_FILE, D "ck.toml", &o);
    cf_builder_text(b, "a", "none", 0);
    cf_builder_text(b, "b", "none", 0);
    cf_builder_text(b, "c", "none", 0);
    cf_builder_text(b, "d", "none", 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, "a binary document with chunked text is included");
    if (c != NULL) {
        check_text(cf_get_text(c, "a", ""), "xxx", "a short text");
        check(strlen(cf_get_text(c, "b", "")) == 300, "a long one");
        check(cf_get_text(c, "c", "")[279] == 'r', "one that reuses the storage");
        check(strlen(cf_get_text(c, "d", "")) == 600 &&
                  cf_get_text(c, "d", "")[599] == 's',
              "and one that outgrows it");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
#if !CF_FIXED_LIMITS
    /* a text over the sizing cap is refused as a value of the including
       document is */
    n        = 0;
    doc[n++] = 0xA1;
    n        = put_chunked(doc, n, 'e', 1100, 't');
    check(spill_n(D "chunks2.cbor", (const char*)doc, n), "wrote chunks2");
    check(spill(D "ck2.toml", "\"$include\" = \"chunks2.cbor\"\n"), "wrote ck2");
    {
        cf_sizing_options so;

        cf_sizing_options_init(&so);
        so.mode = CF_SIZING_SEMI;
        so.cap  = 1000;
        b       = cf_build(NULL);
        check(cf_builder_sizing(b, &so), "the builder accepts the sizing cap");
        (void)cf_builder_file_with(b, "app", CF_RANK_USER_FILE, D "ck2.toml", &o);
        cf_builder_text(b, "e", "none", 0);
        c = cf_builder_create(b, &err);
        check(c == NULL, "a chunked text over the cap is refused");
        has(err.message, "a value is longer than the sizing cap", "saying why");
        has(err.message, "ck2.toml", "and naming the including file");
        if (c != NULL) {
            cf_config_free(c);
        }
    }
#endif
}
#endif

/* A options struct that ends where the program's was built: the members past
   its size keep their defaults (D-51). */
static void test_options_sizes(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_include_loader      ld;
    cf_builder*            b;
    cf_config*             c;
    int                    calls = 0;

    /* flags: past the size of `flags`, CF_OPTIONAL is not read */
    cf_file_source_options_init(&o);
    o.flags = CF_OPTIONAL;
    o.size  = offsetof(cf_file_source_options, flags);
    b       = cf_build(NULL);
    (void)cf_builder_file_with(b, "app", CF_RANK_USER_FILE, D "absent.toml", &o);
    check(cf_builder_create(b, &err) == NULL,
          "an options size that stops before flags");
    o.size = offsetof(cf_file_source_options, extensions);
    b      = cf_build(NULL);
    (void)cf_builder_file_with(b, "app", CF_RANK_USER_FILE, D "absent.toml", &o);
    c = cf_builder_create(b, &err);
    check(c != NULL, "and one that reaches them reads the missing file as optional");
    if (c != NULL) {
        cf_config_free(c);
    }

    /* extensions */
    options(&o, CF_EXT_INCLUDE);
    o.size = offsetof(cf_file_source_options, extensions);
    c      = load(D "app.toml", &o, &err);
    check(c == NULL, "an options size that stops before extensions includes nothing");
    has(err_text, "not a valid key", "the member is refused as a key");
    o.size = offsetof(cf_file_source_options, max_depth);
    c      = load(D "app.toml", &o, &err);
    check(c != NULL, "and one that reaches them includes");
    if (c != NULL) {
        cf_config_free(c);
    }

    /* max_depth */
    options(&o, CF_EXT_INCLUDE);
    o.max_depth = 0;
    o.size      = offsetof(cf_file_source_options, max_depth);
    check(load(D "ch0.toml", &o, &err) == NULL, "a size before max_depth keeps 16");
    has(err_text, "includes nest deeper than 16", "as the default says");
    o.size = offsetof(cf_file_source_options, root);
    c      = load(D "ch0.toml", &o, &err);
    check(c != NULL, "and one that reaches it reads 0 as unlimited");
    if (c != NULL) {
        cf_config_free(c);
    }

    /* root */
    options(&o, CF_EXT_INCLUDE);
    o.root = "cf_inc/sub";
    o.size = offsetof(cf_file_source_options, root);
    c      = load(D "app.toml", &o, &err);
    check(c != NULL, "a size before root keeps the file's directory");
    if (c != NULL) {
        cf_config_free(c);
    }
    o.size = offsetof(cf_file_source_options, loader);
    check(load(D "app.toml", &o, &err) == NULL, "and one that reaches it uses it");
    has(err_text, "outside the directory this file may include from (cf_inc/sub)",
        "naming it");

    /* loader */
    memset(&ld, 0, sizeof ld);
    ld.size = sizeof ld;
    ld.load = mem_load;
    ld.ctx  = &calls;
    options(&o, CF_EXT_INCLUDE);
    o.loader = &ld;
    check(spill(D "ldz.toml", "\"$include\" = \"mem:base\"\n"), "wrote ldz");
    o.size = offsetof(cf_file_source_options, loader);
    check(load(D "ldz.toml", &o, &err) == NULL, "a size before loader keeps the files");
    has(err_text, "cannot open", "the file loader looks for a file of that name");
    o.size = sizeof o;
    c      = load(D "ldz.toml", &o, &err);
    check(c != NULL, "and the whole struct uses the loader");
    check(calls == 1, "which was called once");
    if (c != NULL) {
        cf_config_free(c);
    }

    /* what a struct may not hold */
    options(&o, CF_EXT_INCLUDE | 0x80u);
    check(load(D "app.toml", &o, &err) == NULL, "an extension bit nobody knows");
    check(err.code == CF_E_DEFINITION, "is a definition error");
    has(err_text, "extensions 0x80 are not extensions this library knows", "naming it");
    options(&o, CF_EXT_INCLUDE);
    ld.size  = 1;
    o.loader = &ld;
    check(load(D "app.toml", &o, &err) == NULL, "a loader with no size");
    has(err_text, "the include loader has no size or no load function", "is refused");
    ld.size = sizeof ld;
    ld.load = NULL;
    check(load(D "app.toml", &o, &err) == NULL, "a loader with no load function");
    has(err_text, "the include loader has no size or no load function", "also");
}

static void test_document_refusals(void) {
    static cf_error err = CF_ERROR_INIT;
    cf_builder*     b;

    b = cf_build(NULL);
    (void)cf_builder_document(b, NULL, CF_RANK_USER_FILE, "a = 1\n", 6, NULL, 0);
    check(cf_builder_create(b, &err) == NULL, "a document with no name");
    has(err.message, "a document needs a name, and bytes where it has a length",
        "is refused");
    b = cf_build(NULL);
    (void)cf_builder_document(b, "nobytes.toml", CF_RANK_USER_FILE, NULL, 6, NULL, 0);
    check(cf_builder_create(b, &err) == NULL, "a length with no bytes");
    has(err.message, "a document needs a name, and bytes where it has a length",
        "is refused too");
    b = cf_build(NULL);
    (void)cf_builder_env_document(b, "env", CF_RANK_USER_FILE, "A=B", NULL, 0);
    check(cf_builder_create(b, &err) == NULL, "a variable name with '='");
    has(err.message, "'A=B' is not the name of an environment variable", "is refused");
}

static void test_options_edges(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    unsigned               bits = 99;

    check(!cf_builder_file_with(NULL, "app", CF_RANK_USER_FILE, D "base.toml", NULL),
          "no builder, no source");
    cf_file_source_options_init(&o);
    {
        cf_config* c = member_of(D "dx.cfx.toml", "$include", "base.toml", &o, &err);

        check(c != NULL, "the double extension turns include on over default options");
        if (c != NULL) {
            check_text(cf_get_text(c, "host", ""), "h", "and the file is read");
            cf_config_free(c);
        }
    }
    cf_file_source_options_init(NULL); /* ignored */
    cf_file_source_options_init(&o);
    check(o.size == sizeof o, "init after a NULL call still sets the size");
    check(!o.writable, "full initializer defaults to read-only");
    o.writable = CF_TRUE;
    (cf_file_source_options_init)(&o);
    check(o.size == offsetof(cf_file_source_options, writable),
          "legacy symbol reports the original extent");
    check(o.extensions == CF_EXT_REF && o.max_depth == 16 && o.expr_max_ops == 256,
          "legacy symbol keeps the original defaults");
    check(o.writable, "legacy symbol never touches the appended field");
    cf_file_source_options_init_sized(&o, sizeof o);
    check(o.size == sizeof o && !o.writable, "sized initializer handles new callers");
    check(!cf_extensions_parse(NULL, &bits, &err), "no text is refused");
    check(err.code == CF_E_DEFINITION, "as a definition");
    has(err.message, "no extensions text to read", "saying so");
    check(!cf_extensions_parse("include", NULL, &err), "no bits to write is refused");
    check(err.code == CF_E_DEFINITION, "also as a definition");
    check(bits == 99, "and nothing is written");
    check(!cf_extensions_parse("impart", &bits, &err), "a near miss of 'import'");
    has(err.message, "unknown extension 'impart'", "is unknown");
    check(!cf_extensions_parse("inclode", &bits, &err), "a near miss of 'include'");
    has(err.message, "unknown extension 'inclode'", "is unknown");
    check(!cf_extensions_parse("alk", &bits, &err), "a near miss of 'all'");
    check(!cf_extensions_parse("rex", &bits, &err), "a near miss of 'ref'");
    check(!cf_extensions_parse("exps", &bits, &err), "a near miss of 'expr'");
    check(!cf_extensions_parse("includes", &bits, &err), "'include' with more");
    check(!cf_extensions_parse("imports", &bits, &err), "'import' with more");
    check(cf_extensions_parse("include,,import ,", &bits, &err), "empty items");
    check(bits == (CF_EXT_REF | CF_EXT_INCLUDE | CF_EXT_IMPORT), "are skipped");
}

/* A number's literal through an include and a derived configuration
   (K-10a, D-241): what the included file spelt, and kept by cf_derive. */
static void test_number_text(void) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_number_options      no;
    cf_builder*            b;
    cf_config*             c;
    cf_config*             d;
    cf_pair                pair;
    const char*            t;

    check(spill(D "nt_base.toml", "port = 1_000\n"), "wrote nt_base");
    check(spill(D "nt.toml", "\"$include\" = \"nt_base.toml\"\nhost = \"h\"\n"),
          "wrote nt");
    options(&o, CF_EXT_INCLUDE);
    cf_number_options_init(&no);
    no.keep_text = CF_TRUE;
    b            = cf_build(NULL);
    (void)cf_builder_numbers(b, &no);
    (void)cf_builder_file_with(b, "app", CF_RANK_USER_FILE, D "nt.toml", &o);
    cf_builder_int(b, "port", 1, 0, 100000, 0);
    cf_builder_text(b, "host", "none", 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, "the including file builds");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    t = cf_get_number_text(c, "port", NULL);
    check(t != NULL && strcmp(t, "1_000") == 0, "the included file's literal is kept");
    pair.key   = "host";
    pair.value = "x";
    d          = cf_derive(c, "run", &pair, 1, &err);
    check(d != NULL, "derives");
    if (d != NULL) {
        t = cf_get_number_text(d, "port", NULL);
        check(t != NULL && strcmp(t, "1_000") == 0,
              "and a derived configuration keeps it");
        cf_config_free(d);
    }
    cf_config_free(c);
}

/* A build without the layer reads no document that asks for it, and every
   other one as before. */
static int without_include(void) {
    cf_file_source_options o;
    cf_error               err = CF_ERROR_INIT;
    cf_builder*            b;
    cf_config*             c;

    check(spill(D "asks.cfx.toml", "a = 1\n") && spill(D "plain.toml", "a = 1\n"),
          "two files");
    b = cf_build(NULL);
    cf_builder_file(b, "f", CF_RANK_USER_FILE, D "asks.cfx.toml", NULL, 0u);
    c = cf_builder_create(b, &err);
    check(c == NULL && err.code == CF_E_CAPABILITY, "a .cfx. file is refused");
    has(err.message, "CF_WITH_INCLUDE", "the option is named");
    cf_file_source_options_init(&o);
    o.extensions |= CF_EXT_EXPR;
    b = cf_build(NULL);
    (void)cf_builder_file_with(b, "f", CF_RANK_USER_FILE, D "plain.toml", &o);
    c = cf_builder_create(b, &err);
    check(c == NULL && err.code == CF_E_CAPABILITY, "so is one read with expr");
    b = cf_build(NULL);
    cf_builder_file(b, "f", CF_RANK_USER_FILE, D "plain.toml", NULL, 0u);
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_get_int(c, "a", 0) == 1, "and a plain one is read");
    cf_config_free(c);
    return cf_test_done();
}

int main(void) {
    if (!cf_platform_has_files() || !spill(D "probe", "x")) {
        puts("skipped: no files to write here");
        return 0;
    }
    if (!cf_has_feature("include")) {
        return without_include();
    }
    test_include_basic();
    puts("include: reopened TOML order");
    (void)fflush(stdout);
    test_reopened_include_order();
    test_reopened_import_array();
    puts("include: standard cases");
    (void)fflush(stdout);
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
    test_refs();
    test_names();
    test_lexical();
#ifndef _WIN32
    test_absolute();
#endif
    puts("include: requested depth limit");
    (void)fflush(stdout);
    test_depth();
    puts("include: hard depth limit");
    (void)fflush(stdout);
    test_deep_hard();
    puts("include: cycle and remaining cases");
    (void)fflush(stdout);
    test_cycle();
    test_cycle_below_top();
    test_loader_edges();
    test_documents();
#if CF_WITH_YAML
    test_import_edges();
#endif
#if CF_WITH_CBOR
    test_chunked_text();
#endif
    test_options_edges();
    test_options_sizes();
    test_document_refusals();
    test_loader();
    test_missing();
    test_optional();
    test_star();
    test_star_many();
    test_optional_loader();
    test_sensitive();
    test_watch_and_derive();
    test_memory_document();
    test_options_refused();
    test_parse();
#if CF_WITH_DIR
    test_dropin();
#endif
    test_budget();
    test_number_text();
    return cf_test_done();
}

#else /* !CF_WITH_TOML */

int main(void) {
    puts("skipped: no TOML in this build");
    return cf_test_done();
}

#endif
