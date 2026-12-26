/*
 * test_command.c - what the command line has beside --key=value (Y-74, D-295): more
 * names for an option, letters in one word, counted options and arguments. C89.
 */

#include "configforge/configforge.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_define.h"
#include "configforge/cf_error.h"
#include "configforge/cf_fields.h"
#include "configforge/cf_port.h"
#include "configforge/cf_text.h"

#include "cf_test.h"

#include <string.h>

#define MAX_ARGS 12

static cf_error g_err = CF_ERROR_INIT;

/* The contract of every line here: -x -v -p <int> -o <text>. */
static cf_builder* letters(void) {
    static const char* const p[] = {"p", "port", NULL};
    cf_builder*              b   = cf_build(NULL);
    cf_def                   d;

    (void)cf_builder_bool(b, "extract", CF_FALSE, 0u);
    (void)cf_builder_alias(b, "extract", "x");
    cf_def_init(&d, CF_TYPE_INT, "verbose");
    d.flags       = CF_COUNTED;
    d.has_default = CF_TRUE;
    cf_value_int(&d.default_value, 0);
    (void)cf_builder_define(b, &d);
    (void)cf_builder_alias(b, "verbose", "v");
    cf_def_init(&d, CF_TYPE_INT, "server.port");
    d.has_default = CF_TRUE;
    d.aliases     = p;
    cf_value_int(&d.default_value, 0);
    (void)cf_builder_define(b, &d);
    (void)cf_builder_text(b, "out", "", 0u);
    (void)cf_builder_alias(b, "out", "o");
    (void)cf_builder_alias(b, "out", "output");
    return b;
}

/* `line` is the arguments with a blank between; "''" is an empty one. */
static cf_config* run(cf_builder* b, const char* line) {
    static char text[256];
    char*       argv[MAX_ARGS];
    int         n = 0;
    char*       p = text;

    argv[n++] = text;
    (void)cf_fmt(text, sizeof text, "prog %s", line);
    while ((p = strchr(p, ' ')) != NULL && n < MAX_ARGS) {
        *p++ = '\0';
        if (*p == '\0') {
            break;
        }
        argv[n++] = p;
    }
    if (n > 1 && strcmp(argv[n - 1], "''") == 0) {
        argv[n - 1][0] = '\0';
    }
    cf_error_clear(&g_err);
    (void)cf_builder_cli(b, "cli", CF_RANK_CLI, n, argv);
    return cf_builder_create(b, &g_err);
}

static void expect(const char* line, int extract, int verbose, int port,
                   const char* out) {
    cf_config* c = run(letters(), line);

    check(c != NULL, line);
    if (c == NULL) {
        printf("  %s\n", g_err.message);
        return;
    }
    check((cf_get_bool(c, "extract", CF_FALSE) != CF_FALSE) == (extract != 0), line);
    check(cf_get_int(c, "verbose", -1) == verbose, line);
    check(cf_get_int(c, "server.port", -1) == port, line);
    check_text(cf_get_text(c, "out", "(none)"), out, line);
    cf_config_free(c);
}

static void refuse(cf_builder* b, const char* line, const char* why) {
    cf_config* c = run(b, line);

    check(c == NULL, line);
    has(g_err.message, why, line);
    cf_config_free(c);
}

static void test_letters(void) {
    expect("", 0, 0, 0, "");
    expect("-x", 1, 0, 0, "");
    expect("-xv", 1, 1, 0, "");
    expect("-vvv", 0, 3, 0, "");
    expect("-v -v --verbose", 0, 3, 0, "");
    expect("--verbose=5 -v", 0, 6, 0, "");
    expect("-vv --no-verbose -v", 0, 1, 0, "");
    expect("-p80", 0, 0, 80, "");
    expect("-p 80", 0, 0, 80, "");
    expect("-p=80", 0, 0, 80, "");
    expect("--port 80", 0, 0, 80, "");
    expect("-port=80", 0, 0, 80, ""); /* a whole name with one dash, as before */
    expect("-xvp80", 1, 1, 80, "");
    expect("-xvp 80", 1, 1, 80, "");
    expect("-xvp=80 -v", 1, 2, 80, "");
    expect("-xofile", 1, 0, 0, "file");
    expect("-ox", 0, 0, 0, "x");
    expect("-xo-", 1, 0, 0, "-");
    expect("--output a=b", 0, 0, 0, "a=b");
    expect("-xv=false", 1, 0, 0, "");
    expect("-xv file -- -v", 1, 1, 0, ""); /* arguments are the program's */

    refuse(letters(), "-xq",
           "argv[1]: '-x' is an option, and the letter behind it is none");
    refuse(letters(), "-xo", "needs a value");
    refuse(letters(), "-xo -v", "needs a value");
    refuse(letters(), "-pv", "port");
    refuse(letters(), "--a..b=secret", "argv[1]: '--a..b' is not a valid option");
    refuse(letters(), "-z://user:secret", "argv[1]: '-z' is not a valid option");
    refuse(letters(), "--verbose=many", "verbose");
}

static void test_alias_refused(void) {
    static const struct {
        const char* key;
        const char* name;
        const char* why;
    } bad[] = {{"nothing", "n", "'nothing', which is no key"},
               {"out", "", "is not empty"},
               {"out", "-q", "begins with no '-'"},
               {"out", "a=b", "has no '='"},
               {"out", "x", "gives 'extract', and cannot give 'out' too"},
               {"out", "o", "gives 'out'"}};
    size_t i;

    for (i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        cf_builder* b = letters();

        check(!cf_builder_alias(b, bad[i].key, bad[i].name), bad[i].why);
        refuse(b, "", bad[i].why);
    }
    check(!cf_builder_alias(NULL, "out", "o"), "no builder");
}

/* A count is the command line's own: it replaces a lower source, and adds nothing. */
static void test_counted_alone(void) {
    cf_builder* b = cf_build(NULL);
    cf_config*  c;
    cf_def      d;

    cf_def_init(&d, CF_TYPE_INT, "verbose");
    d.flags       = CF_COUNTED;
    d.has_default = CF_TRUE;
    cf_value_int(&d.default_value, 5);
    (void)cf_builder_define(b, &d);
    c = run(b, "--verbose --verbose");
    check(c != NULL && cf_get_int(c, "verbose", -1) == 2, "two, and not seven");
    cf_config_free(c);
}

static void test_counted_refused(void) {
    cf_builder* b = cf_build(NULL);
    cf_def      d;

    cf_def_init(&d, CF_TYPE_TEXT, "t");
    d.flags = CF_COUNTED;
    (void)cf_builder_define(b, &d);
    refuse(b, "", "CF_COUNTED is for one int");
}

/* copy <from> [<to>] */
static cf_builder* copy(void) {
    cf_builder* b = letters();
    cf_def      d;

    cf_def_init(&d, CF_TYPE_TEXT, "from");
    d.flags = CF_REQUIRED;
    (void)cf_builder_define(b, &d);
    (void)cf_builder_text(b, "to", ".", 0u);
    (void)cf_builder_argument(b, "from");
    (void)cf_builder_argument(b, "to");
    return b;
}

static void copied(const char* line, const char* from, const char* to) {
    cf_config* c = run(copy(), line);

    check(c != NULL, line);
    if (c != NULL) {
        check_text(cf_get_text(c, "from", "(none)"), from, line);
        check_text(cf_get_text(c, "to", "(none)"), to, line);
    } else {
        printf("  %s\n", g_err.message);
    }
    cf_config_free(c);
}

static void test_arguments(void) {
    copied("a", "a", ".");
    copied("a b", "a", "b");
    copied("-v a -p 80 b", "a", "b");
    copied("- b", "-", "b");
    copied("-- -a --b", "-a", "--b");
    copied("a -- -b", "a", "-b");
    copied("a ''", "a", "");
    copied("--from=x --to y", "x", "y");
    copied("a --from=x", "x", "."); /* of one key the last wins */
    refuse(copy(), "a b c", "argv[3] is one argument too many");
    refuse(copy(), "", "from");
    refuse(copy(), "-p 1 -- a b --", "one argument too many");
}

static cf_builder* listed(cf_bool then) {
    cf_builder* b = copy();
    cf_def      d;

    cf_def_init(&d, CF_TYPE_INT, "n");
    d.list_mode = CF_LIST_REPLACE;
    (void)cf_builder_define(b, &d);
    (void)cf_builder_int(b, "last", 0, 0, 9, 0u);
    (void)cf_builder_argument(b, "n");
    if (then) {
        (void)cf_builder_argument(b, "last");
    }
    return b;
}

static void test_arguments_list(void) {
    cf_config* c = run(listed(CF_FALSE), "a b 1 -v 2 --n=3 4");

    check(c != NULL, g_err.message);
    if (c != NULL) {
        check(cf_get_int(c, "n.count", 0) == 4 && cf_get_int(c, "n.0", 0) == 1 &&
                  cf_get_int(c, "n.2", 0) == 3 && cf_get_int(c, "n.3", 0) == 4,
              "a list takes what is left, in order");
    }
    cf_config_free(c);
    c = run(listed(CF_FALSE), "a");
    check(c != NULL && cf_get_int(c, "n.count", 0) == 0, "a list of none");
    cf_config_free(c);
    refuse(listed(CF_FALSE), "a b 1 x", "\"x\" is not a valid int");
    refuse(listed(CF_TRUE), "a", "behind a list");
}

static void test_argument_refused(void) {
    cf_builder* b = copy();

    check(!cf_builder_argument(b, "to"), "twice");
    refuse(b, "a", "two arguments of one key");
    b = copy();
    check(!cf_builder_argument(b, "nothing"), "no key");
    refuse(b, "a", "'nothing', which is no key");
    check(!cf_builder_argument(NULL, "to"), "no builder");
}

static void test_derived(void) {
    static const cf_pair more[] = {{"to", "z"}};
    cf_config*           c      = run(copy(), "a b");
    cf_config*           two;
    static char          text[2048];

    check(c != NULL, g_err.message);
    if (c == NULL) {
        return;
    }
    two = cf_derive(c, "more", more, 1, &g_err);
    check(two != NULL, g_err.message);
    if (two != NULL) {
        check_text(cf_get_text(two, "from", ""), "a", "the argument stays");
#if CF_WITH_REPORT
        (void)cf_usage(two, "copy", NULL, text, sizeof text);
        has(text, "Usage: copy [options] <from> [<to>]\n", "usage: the first line");
        has(text, "  -v, --verbose[=<int>]\n", "usage: a counted option");
        has(text, "counted", "usage: says so");
        has(text, "  -o, --output, --out <text>\n", "usage: two names");
        has(text, "required; argument 1\n", "usage: which argument");
#else
        (void)text;
#endif
    }
    cf_config_free(two);
    cf_config_free(c);
}

typedef struct job {
    int      level;
    char     from[16];
    char     files[4][8];
    unsigned files_count;
} job;

static const cf_field job_fields[] = {
    CF_FIELD_INT(job, level, "level", 0, 0, 9),
    CF_FIELD_ALIAS(job, "l"),
    CF_FIELD_TEXT(job, from, "from", ""),
    CF_FIELD_ARGUMENT(job),
    CF_FIELD_TEXT(job, files[0], "files", ""),
    CF_FIELD_LIST(job, files, files_count),
    CF_FIELD_ARGUMENT(job),
    CF_FIELD_ALIAS(job, "f"),
};

static void test_struct(void) {
    char  a0[] = "prog", a1[] = "-l3", a2[] = "here", a3[] = "x", a4[] = "-fy";
    char* argv[6];
    job   j;

    argv[0] = a0;
    argv[1] = a1;
    argv[2] = a2;
    argv[3] = a3;
    argv[4] = a4;
    argv[5] = NULL;
    memset(&j, 0, sizeof j);
    check(cf_load("cf_test_command", 5, argv, job_fields,
                  sizeof job_fields / sizeof job_fields[0], sizeof job_fields[0], &j,
                  &g_err),
          g_err.message);
    check(j.level == 3 && strcmp(j.from, "here") == 0 && j.files_count == 2 &&
              strcmp(j.files[0], "x") == 0 && strcmp(j.files[1], "y") == 0,
          "a struct has them");
}

#if CF_WITH_JSON && CF_WITH_SCHEMA
static cf_builder* from_schema(const char* text) {
    cf_builder* b = cf_build(NULL);

    (void)cf_builder_schema(b, text, strlen(text), "s.json");
    return b;
}

static const char schema_text[] =
    "{\"properties\": {"
    "\"v\": {\"type\": \"integer\", \"x-alias\": [\"V\"], \"x-counted\": true},"
    "\"b\": {\"type\": \"array\", \"items\": {\"type\": \"string\"}, "
    "\"x-argument\": 2},"
    "\"c\": {\"type\": \"string\", \"x-argument\": 1}}}";

static void test_schema(void) {
    static char written[4096];
    cf_config*  c = run(from_schema(schema_text), "one -VV two three");
    int         i;

    for (i = 0; i < 2; ++i) {
        check(c != NULL, g_err.message);
        if (c == NULL) {
            return;
        }
        check(cf_get_int(c, "v", 0) == 2, "counted");
        check_text(cf_get_text(c, "c", ""), "one", "the first by its number");
        check_text(cf_get_text(c, "b.1", ""), "three", "and the list behind it");
#if CF_WITH_REPORT
        if (i == 0) {
            (void)cf_schema(c, NULL, written, sizeof written);
            cf_config_free(c);
            c = run(from_schema(written), "one -VV two three");
        }
#else
        (void)written;
#endif
    }
    cf_config_free(c);
    refuse(from_schema("{\"properties\": {\"a\": {\"type\": \"string\", "
                       "\"x-argument\": 0}}}"),
           "", "from 1");
    refuse(from_schema("{\"properties\": {\"a\": {\"type\": \"string\", "
                       "\"x-alias\": [\"-a\"]}}}"),
           "", "begins with no '-'");
    refuse(from_schema("{\"properties\": {\"a\": {\"type\": \"string\", "
                       "\"x-argument\": 1}, \"b\": {\"type\": \"string\", "
                       "\"x-argument\": 1}}}"),
           "", "two keys of one argument");
    refuse(from_schema("{\"properties\": {\"a\": {\"type\": \"string\", "
                       "\"x-counted\": true}}}"),
           "", "x-counted");
}
#endif

int main(void) {
    test_letters();
    test_alias_refused();
    test_counted_alone();
    test_counted_refused();
    test_arguments();
    test_arguments_list();
    test_argument_refused();
    test_derived();
    test_struct();
#if CF_WITH_JSON && CF_WITH_SCHEMA
    test_schema();
#endif
    return cf_test_done();
}
