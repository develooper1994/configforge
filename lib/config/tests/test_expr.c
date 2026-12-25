/*
 * test_expr.c - "${= 8000 + 80}": simple expressions in a string (Y-41-m, D-228).
 *
 * The files are written under cf_expr/, which CMake makes in the test's
 * working directory.
 */

#include <configforge/cf_port.h>
#include <configforge/configforge.h>

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_TOML

#define D "cf_expr/"

static char err_text[CF_MESSAGE_MAX];
static int  err_reason;

/* `body` as a TOML file read with `ext` on (and `max_ops`), the keys the
   cases look at defined. NULL, with the message kept, when it is refused. */
static cf_config* load(const char* body, unsigned ext, size_t max_ops,
                       const char* name) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_builder*            b = cf_build(NULL);
    cf_config*             c;
    char                   path[64];

    cf_fmt(path, sizeof path, "%s%s", D, name);
    check(spill(path, body), "wrote the file");
    cf_file_source_options_init(&o);
    o.extensions   = CF_EXT_REF | ext;
    o.expr_max_ops = max_ops;
    (void)cf_builder_file_with(b, "app", CF_RANK_USER_FILE, path, &o);
    cf_builder_int(b, "n", 0, -1000000, 1000000, 0);
#if CF_WITH_REAL
    cf_builder_real(b, "r", 0.0, -1e9, 1e9, 0);
#endif
    cf_builder_text(b, "s", "none", 0);
    cf_builder_text(b, "url", "none", 0);
    cf_builder_text(b, "host", "none", 0);
    cf_builder_int(b, "base.port", 0, 0, 100000, 0);
    cf_builder_text(b, "secret", "none", CF_SENSITIVE);
    cf_builder_int(b, "big", 0, 0, 0, 0);
    c           = cf_builder_create(b, &err);
    err_text[0] = '\0';
    err_reason  = 0;
    if (c == NULL) {
        strncpy(err_text, err.message, sizeof err_text - 1);
        err_text[sizeof err_text - 1] = '\0';
        err_reason                    = err.reason;
    }
    return c;
}

static void refused(const char* body, const char* text, const char* what) {
    cf_config* c = load(body, CF_EXT_EXPR, 256, "bad.toml");

    check(c == NULL, what);
    if (c != NULL) {
        cf_config_free(c);
        return;
    }
    has(err_text, text, what);
    check(err_reason == CF_REASON_EXPRESSION, "the reason is 'expression'");
}

static void test_values(void) {
    cf_config* c;

    c = load("n = \"${= 8000 + 80}\"\n", CF_EXT_EXPR, 256, "a.toml");
    check(c != NULL, "an expression reads");
    if (c != NULL) {
        check(cf_get_int(c, "n", 0) == 8080, "8000 + 80 is the integer 8080");
        cf_config_free(c);
    }
    c = load("n = \"${= 1 + 2 * 3}\"\n", CF_EXT_EXPR, 256, "a.toml");
    check(c != NULL && cf_get_int(c, "n", 0) == 7, "precedence: 7");
    if (c != NULL) {
        cf_config_free(c);
    }
    c = load("n = \"${= (1 + 2) * 3}\"\n", CF_EXT_EXPR, 256, "a.toml");
    check(c != NULL && cf_get_int(c, "n", 0) == 9, "parentheses: 9");
    if (c != NULL) {
        cf_config_free(c);
    }
    c = load("n = \"${= -4 - -6 + 10 / 5}\"\n", CF_EXT_EXPR, 256, "a.toml");
    check(c != NULL && cf_get_int(c, "n", 0) == 4, "negatives and exact division");
    if (c != NULL) {
        cf_config_free(c);
    }
#if CF_WITH_REAL
    c = load("r = \"${= 7.0 / 2}\"\n", CF_EXT_EXPR, 256, "a.toml");
    check(c != NULL && cf_get_real(c, "r", 0.0) == 3.5, "7.0 / 2 is 3.5");
    if (c != NULL) {
        cf_config_free(c);
    }
    c = load("r = \"${= 1 + 0.5e1}\"\n", CF_EXT_EXPR, 256, "a.toml");
    check(c != NULL && cf_get_real(c, "r", 0.0) == 6.0,
          "an int and a real give a real");
    if (c != NULL) {
        cf_config_free(c);
    }
#endif
    c = load("s = \"${= 'a' + 'b'}\"\n", CF_EXT_EXPR, 256, "a.toml");
    check(c != NULL, "texts concatenate");
    if (c != NULL) {
        check_text(cf_get_text(c, "s", ""), "ab", "'a' + 'b' is ab");
        cf_config_free(c);
    }
    c = load("s = \"${= 'it''s' + ' }'}\"\n", CF_EXT_EXPR, 256, "a.toml");
    check(c != NULL, "a doubled quote and a brace in a text");
    if (c != NULL) {
        check_text(cf_get_text(c, "s", ""), "it's }", "the text is it's }");
        cf_config_free(c);
    }
}

static void test_in_text(void) {
    cf_config* c;

    c = load("host = \"h\"\nurl = \"http://${host}:${= ${base.port} + 80}/x\"\n"
             "[base]\nport = 8000\n",
             CF_EXT_EXPR, 256, "a.toml");
    check(c != NULL, "an expression among text and references reads");
    if (c != NULL) {
        check_text(cf_get_text(c, "url", ""), "http://h:8080/x", "the text");
        cf_config_free(c);
    }
    /* a reference's text cannot end a text in the expression */
    c = load("host = \"a'b\"\ns = \"${= '${host}' + '!'}\"\n", CF_EXT_EXPR, 256,
             "a.toml");
    check(c != NULL, "a quote in a referenced text stays in its text");
    if (c != NULL) {
        check_text(cf_get_text(c, "s", ""), "a'b!", "and is kept");
        cf_config_free(c);
    }
    /* $${= is a literal */
    c = load("s = \"$${= 1}\"\n", CF_EXT_EXPR, 256, "a.toml");
    check(c != NULL, "an escaped start reads");
    if (c != NULL) {
        check_text(cf_get_text(c, "s", ""), "${= 1}", "as a literal");
        cf_config_free(c);
    }
}

static void test_refusals(void) {
    static char body[4096];
    int         i;
    char*       p;

    refused("n = \"${= 7 / 2}\"\n", "remainder", "7 / 2 leaves a remainder");
    refused("s = \"${= 'a' + 1}\"\n", "cannot add text and int", "text and a number");
    refused("s = \"${= 'a' * 2}\"\n", "does not apply to text",
            "other operators on text");
    refused("n = \"${= 1 / 0}\"\n", "division by zero", "division by zero");
#if CF_WITH_REAL
    refused("r = \"${= 1.0 / 0}\"\n", "division by zero", "real division by zero");
#endif
    refused("big = \"${= 9223372036854775807 + 1}\"\n", "integer overflow", "overflow");
    refused("big = \"${= 4611686018427387904 * 2}\"\n", "integer overflow",
            "overflow *");
#if CF_WITH_REAL
    refused("r = \"${= 1e308 * 10}\"\n", "not a finite number", "not finite");
#else
    refused("n = \"${= 1.5}\"\n", "reals are not built", "a real without reals");
#endif
    refused("n = \"${= 1 +}\"\n", "column", "a syntax error names the column");
    refused("n = \"${= 1 + 2\"\n", "no closing", "no closing brace");
    refused("n = \"${= (1 + 2}\"\n", "')'", "no closing parenthesis");
    refused("s = \"${= 'abc}\"\n", "no closing", "no closing quote");
    /* a sensitive key's message holds no operand */
    {
        cf_config* c =
            load("secret = \"${= 'hunter2' + 1}\"\n", CF_EXT_EXPR, 256, "bad.toml");

        check(c == NULL, "a sensitive key's bad expression is refused");
        check(strstr(err_text, "hunter2") == NULL, "and does not quote its operands");
        check(strstr(err_text, "secret") != NULL, "it names the key");
    }
    /* the place: the key and the file */
    refused("n = \"${= 1 / 0}\"\n", "n:", "the message names the key");

    /* 300 literals: refused with the default bound, read with none */
    p = body;
    p += sprintf(p, "n = \"${= 1");
    for (i = 1; i < 300; ++i) {
        p += sprintf(p, " + 1");
    }
    memcpy(p, "}\"\n", sizeof "}\"\n");
    {
        cf_config* c = load(body, CF_EXT_EXPR, 256, "many.toml");

        check(c == NULL, "an expression of 300 operations is refused by default");
        has(err_text, "more than 256 operations", "and says why");
        c = load(body, CF_EXT_EXPR, 0, "many.toml");
        check(c != NULL, "with expr_max_ops 0 it is read");
        if (c != NULL) {
            check(cf_get_int(c, "n", 0) == 300, "and is 300");
            cf_config_free(c);
        }
    }
    /* parentheses nest to 32 and no more */
    p = body;
    p += sprintf(p, "n = \"${= ");
    for (i = 0; i < 40; ++i) {
        *p++ = '(';
    }
    *p++ = '1';
    for (i = 0; i < 40; ++i) {
        *p++ = ')';
    }
    memcpy(p, "}\"\n", sizeof "}\"\n");
    refused(body, "nested deeper than 32", "nesting is bounded");
}

/* Each source keeps its own expr_max_ops: `first` is read before `second`,
   each with its bound, and the key space must not let the source read last
   decide for both (Y-41-m, review of #162). */
static cf_config* load_two(const char* first, size_t first_ops, const char* second,
                           size_t second_ops) {
    static cf_error        err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_builder*            b = cf_build(NULL);
    cf_config*             c;

    check(spill(D "one.toml", first), "wrote the first file");
    check(spill(D "two.toml", second), "wrote the second file");
    cf_file_source_options_init(&o);
    o.extensions   = CF_EXT_REF | CF_EXT_EXPR;
    o.expr_max_ops = first_ops;
    (void)cf_builder_file_with(b, "one", CF_RANK_USER_FILE, D "one.toml", &o);
    o.expr_max_ops = second_ops;
    (void)cf_builder_file_with(b, "two", CF_RANK_USER_FILE, D "two.toml", &o);
    cf_builder_int(b, "n", 0, -1000000, 1000000, 0);
    cf_builder_int(b, "base.port", 0, 0, 100000, 0);
    c           = cf_builder_create(b, &err);
    err_text[0] = '\0';
    if (c == NULL) {
        strncpy(err_text, err.message, sizeof err_text - 1);
        err_text[sizeof err_text - 1] = '\0';
    }
    return c;
}

static void test_bound_per_source(void) {
    static const char big_n[] = "n = \"${= 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1}\"\n";
    static const char big_p[] =
        "base.port = \"${= 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1 + 1}\"\n";
    static const char small_p[] = "base.port = 1\n";
    cf_config*        c;

    /* The tight source holds its own big expression, read first or last. */
    c = load_two(big_n, 4, small_p, 0);
    check(c == NULL, "a tight source read first keeps its bound");
    has(err_text, "more than 4 operations", "and is refused by its own bound");
    if (c != NULL) {
        cf_config_free(c);
    }
    c = load_two(small_p, 0, big_n, 4);
    check(c == NULL, "a tight source read last keeps its bound");
    has(err_text, "more than 4 operations", "and is refused by its own bound");
    if (c != NULL) {
        cf_config_free(c);
    }
    /* The unbounded source's big expression reads, whatever came last. */
    c = load_two(big_p, 0, "n = \"${= 1 + 1}\"\n", 4);
    check(c != NULL, "an unbounded source read first keeps its bound");
    if (c != NULL) {
        check(cf_get_int(c, "base.port", 0) == 10, "and its expression is 10");
        cf_config_free(c);
    }
    c = load_two("n = \"${= 1 + 1}\"\n", 4, big_p, 0);
    check(c != NULL, "an unbounded source read last keeps its bound");
    if (c != NULL) {
        static cf_error err = CF_ERROR_INIT;
        cf_config*      d;

        check(cf_get_int(c, "base.port", 0) == 10, "and its expression is 10");
        /* A derived configuration replays the candidates with their bounds. */
        d = cf_derive(c, "again", NULL, 0, &err);
        check(d != NULL, "it derives");
        if (d != NULL) {
            check(cf_get_int(d, "base.port", 0) == 10, "the derived one keeps 10");
            check(cf_get_int(d, "n", 0) == 2, "and the tight source's 2");
            cf_config_free(d);
        }
        cf_config_free(c);
    }
}

/* A "${" inside an expression that opens no reference is refused at its own
   column; what an expression makes on the way counts as expanded text; and a
   value keeps what follows a NUL. */
static void test_bounds(void) {
    static char big[600000];
    cf_builder* b;
    cf_config*  c;
    size_t      i, n;

    refused("n = \"${= ${= 1} }\"\n", "opens no reference", "one inside another");
    refused("s = \"${= '${=' }\"\n", "opens no reference", "one inside a text");
    refused("s = \"${= '${= 1}' }\"\n", "opens no reference", "a whole one in a text");

    /* Forty expressions over a text of half a megabyte: 20 MB, for 40 ones. */
    n = cf_fmt(big, sizeof big, "host = \"");
    memset(big + n, ' ', 500000u);
    n += 500000u;
    n += cf_fmt(big + n, sizeof big - n, "\"\n");
    for (i = 0; i < 40; ++i) {
        n += cf_fmt(big + n, sizeof big - n, "k%u = \"${= ${host} 1}\"\n", (unsigned)i);
    }
    c = load(big, CF_EXT_EXPR, 256, "big.toml");
    check(c == NULL, "expressions past the whole bound");
    has(err_text, "in all", "and why");
    cf_config_free(c);

    /* What an expression took and what it makes fit what is left one by one,
       and not together. */
    n = cf_fmt(big, sizeof big, "host = \"");
    memset(big + n, 'h', 500000u);
    n += 500000u;
    n += cf_fmt(big + n, sizeof big - n, "\"\n");
    for (i = 0; i < 10; ++i) {
        n += cf_fmt(big + n, sizeof big - n, "k%u = \"${= '${host}'}\"\n", (unsigned)i);
    }
    n += cf_fmt(big + n, sizeof big - n, "m = \"${host}\"\nz = \"${= '${host}'}\"\n");
    c = load(big, CF_EXT_EXPR, 256, "both.toml");
    check(c == NULL, "an expression and its text past the whole bound");
    has(err_text, "in all", "and why");
    cf_config_free(c);

    /* A text joined over and over, each time a copy. */
    n = cf_fmt(big, sizeof big, "host = \"");
    memset(big + n, 'h', 500000u);
    n += 500000u;
    n += cf_fmt(big + n, sizeof big - n, "\"\ns = \"${= '${host}'");
    for (i = 0; i < 40; ++i) {
        n += cf_fmt(big + n, sizeof big - n, " + ''");
    }
    cf_fmt(big + n, sizeof big - n, "}\"\n");
    refused(big, "too long", "joins past their bound");

    check(spill(D "zero.toml", "k = \"K\"\na = \"x-${k}\\u0000tail\"\n"), "wrote");
    b = cf_build(NULL);
    cf_builder_file(b, "app", CF_RANK_USER_FILE, D "zero.toml", NULL, 0);
    c = cf_builder_create(b, NULL);
    n = 0;
    check(c != NULL && memcmp(cf_get_text_n(c, "a", &n, ""), "x-K\0tail", 8) == 0 &&
              n == 8,
          "a NUL ends nothing");
    cf_config_free(c);
}

static void test_off(void) {
    cf_config* c;
    char       first[CF_MESSAGE_MAX];

    c = load("n = \"${= 8000 + 80}\"\n", 0, 256, "off.toml");
    check(c == NULL, "with the extension off a '${=' is refused as before");
    has(err_text, "refers to no key", "as a reference to a key");
    memcpy(first, err_text, sizeof first);
    c = load("n = \"${= 8000 + 80}\"\n", CF_EXT_INCLUDE, 256, "off.toml");
    check(c == NULL, "include alone does not turn it on");
    check_text(err_text, first, "the same message");
}

static void test_double_extension(void) {
    cf_config*  c;
    cf_builder* b   = cf_build(NULL);
    cf_error    err = CF_ERROR_INIT;

    check(spill(D "app.cfx.toml", "n = \"${= 8000 + 80}\"\n"), "wrote app.cfx.toml");
    (void)cf_builder_file(b, "app", CF_RANK_USER_FILE, D "app.cfx.toml", NULL, 0);
    cf_builder_int(b, "n", 0, 0, 100000, 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, "app.cfx.toml turns expressions on");
    if (c != NULL) {
        check(cf_get_int(c, "n", 0) == 8080, "and evaluates");
        cf_config_free(c);
    }
}

static void test_parse(void) {
    unsigned bits = 0;
    cf_error err  = CF_ERROR_INIT;

    check(cf_extensions_parse("expr", &bits, &err), "'expr' is a known extension");
    check(bits == (CF_EXT_REF | CF_EXT_EXPR), "it is CF_EXT_EXPR");
    check(cf_extensions_parse("include, expr", &bits, &err), "with include");
    check(bits == (CF_EXT_REF | CF_EXT_INCLUDE | CF_EXT_EXPR), "both bits");
}

/* A text for an absent key, in an expression and around one (D-299). */
static void test_absent(void) {
    cf_config* c;

    c = load("n = \"${= ${no.key:-20} * 2 + ${base.port:-7}}\"\n[base]\nport = 1\n",
             CF_EXT_EXPR, 256, "a.toml");
    check(c != NULL && cf_get_int(c, "n", 0) == 41, "in an expression");
    cf_config_free(c);

    c = load("s = \"${no.key:-${= 1 + 1} and ${= '}'}}!\"\n", CF_EXT_EXPR, 256,
             "a.toml");
    check_text(cf_get_text(c, "s", err_text), "2 and }!", "an expression in the text");
    cf_config_free(c);

    c = load("s = \"${host:-${= '}'}}!\"\nhost = \"h\"\n", CF_EXT_EXPR, 256, "a.toml");
    check_text(cf_get_text(c, "s", err_text), "h!", "and one that is passed by");
    cf_config_free(c);

    c = load("s = \"${= 'http://${no.key:-local}/'}\"\n", CF_EXT_EXPR, 256, "a.toml");
    check_text(cf_get_text(c, "s", err_text), "http://local/", "in a quoted text");
    cf_config_free(c);

    refused("s = \"${= '${no.key:-x' }\"\n", "has no '}'", "a text with no end");
    refused("s = \"${= ${no.key:-${= 1}} }\"\n", "opens no reference",
            "an expression in an expression");
}

/* Pieces put together at random: what is built never has the secret in it. */
static void test_absent_random(void) {
    static const char* const pieces[] = {"${secret", "${secret:-", "${host", "${host:-",
                                         "${no",     "${no:-",     ":-",     "}",
                                         "}",        "}",          "$${",    "'",
                                         "'",        "${= ",       "${= '",  "1+1",
                                         " ",        "a",          "${url",  "${= ${",
                                         "'}"};
    unsigned long            seed     = 777;
    int                      built    = 0;
    int                      bad      = 0;
    int                      round;

    for (round = 0; round < 6000; ++round) {
        char       body[512];
        cf_config* c;
        int        k;

        strcpy(body, "secret = \"S3CR3T\"\nhost = \"h'}\"\n"
                     "url = \"${no:-${host:-x}}\"\ns = \"");
        for (k = 0; k < 2 + round % 9; ++k) {
            seed = (seed * 1103515245UL + 12345UL) & 0x7fffffffUL;
            CF_ANALYZER_COUNTED; /* the rest of a division by their count */
            strcat(body, pieces[(seed >> 16) % (sizeof pieces / sizeof pieces[0])]);
        }
        strcat(body, "\"\n");
        c = load(body, CF_EXT_EXPR, 256, "random.toml");
        if (c != NULL) {
            ++built;
            if (strstr(cf_get_text(c, "s", ""), "S3CR3T") != NULL) {
                puts(body);
                ++bad;
            }
        }
        cf_config_free(c);
    }
    check(built > 100 && bad == 0, "no secret in what is built");
}

int main(void) {
    if (!cf_platform_has_files() || !spill(D "probe", "x")) {
        puts("skipped: no files to write here");
        return 0;
    }
    if (!cf_has_feature("include")) {
        puts("skipped: no expressions in this build");
        return 0;
    }
    test_values();
    test_in_text();
    test_refusals();
    test_bounds();
    test_off();
    test_bound_per_source();
    test_double_extension();
    test_absent();
    test_absent_random();
    test_parse();
    return cf_test_done();
}

#else

int main(void) {
    puts("skipped: no TOML in this build");
    return cf_test_done();
}

#endif
