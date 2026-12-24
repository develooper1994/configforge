/*
 * test_number_text.c - a number's text, kept when the program asks (K-10a).
 *
 * With cf_number_options.keep_text set, cf_get_number_text returns an
 * integer's or a real's literal as the document spelt it: JSON's exponent,
 * an integer past 64 bits that JSON reads as a real, TOML's underscores,
 * YAML's trailing zero. A default has no literal: its text is the
 * shortest form that reads back. With the defaults the text is NULL and
 * the arena holds not one byte more.
 */

#include <configforge/configforge.h>

#include <stddef.h>
#include <string.h>

#include "cf_test.h"

/* A build without reals refuses a real by name: integers only there. A
   codec left out of the build has no document here. */
#if CF_WITH_JSON && CF_WITH_REAL
static const char nt_json[] = "{\"a\": 6.62607015e-34, \"b\": 12345678901234567890}";
#elif CF_WITH_JSON
static const char nt_json[] = "{\"a\": -0}";
#endif
#if CF_WITH_YAML && CF_WITH_REAL
static const char nt_yaml[] = "d: 1.50\ne: 1.0e+3\nt: !!int +12\nu: !!float 2.50\n";
#elif CF_WITH_YAML
static const char nt_yaml[] = "d: 15\nt: !!int +12\n";
#endif
#if CF_WITH_TOML
static const char nt_toml[] = "c = 1_000\n";
#endif

/* The arena of the last build: the caller's (cf_build_in), freed after
   the configuration by nt_free. */
static cf_arena* g_ar = NULL;

static void nt_free(cf_config* c) {
    cf_config_free(c);
    cf_arena_free(g_ar);
    g_ar = NULL;
}

/* One build of the same documents; `o` NULL makes no cf_builder_numbers
   call. The arena's use after create goes to *used. */
static cf_config* nt_build(const cf_number_options* o, cf_bool call, size_t* used) {
    cf_error    err = CF_ERROR_INIT;
    cf_arena*   ar = g_ar = cf_arena_new(NULL, 0);
    cf_builder* b         = cf_build_in(ar);
    cf_config*  c;

    if (call) {
        check(cf_builder_numbers(b, o), "the number options are accepted");
    }
#if CF_WITH_JSON
    cf_builder_document(b, "n.json", CF_RANK_USER_FILE, nt_json, sizeof nt_json - 1,
                        "json", 0);
#endif
#if CF_WITH_TOML
    cf_builder_document(b, "n.toml", CF_RANK_USER_FILE, nt_toml, sizeof nt_toml - 1,
                        "toml", 0);
#endif
#if CF_WITH_YAML
    cf_builder_document(b, "n.yaml", CF_RANK_USER_FILE, nt_yaml, sizeof nt_yaml - 1,
                        "yaml", 0);
#endif
    cf_builder_int(b, "f", 42, 0, 100, 0);
#if CF_WITH_REAL
    cf_builder_real(b, "g", 0.1, 0.0, 1.0, 0);
#endif
    c = cf_builder_create(b, &err);
    check(c != NULL, "the documents build");
    if (c == NULL) {
        printf("    %s\n", err.message);
    }
    *used = cf_arena_used(ar);
    cf_error_clear(&err);
    return c;
}

static void nt_expect(const cf_config* c, const char* key, const char* want) {
    size_t      len = 99;
    const char* got = cf_get_number_text(c, key, &len);

    if (want == NULL) {
        check(got == NULL, key);
        return;
    }
    check(got != NULL && strcmp(got, want) == 0 && len == strlen(want), key);
    if (got != NULL && strcmp(got, want) != 0) {
        printf("    %s: '%s', expected '%s'\n", key, got, want);
    }
}

static void nt_init(void) {
    cf_number_options o;

    memset(&o, 0xAB, sizeof o);
    cf_number_options_init(&o);
    check(o.size == sizeof(cf_number_options), "init sets the size");
    check(o.keep_text == CF_FALSE, "keep_text is off by default");
    check(o.underflow == CF_UNDERFLOW_ZERO, "underflow reads as zero by default");
    check(o.nonfinite == CF_NONFINITE_REFUSE, "infinity is refused by default");
    cf_number_options_init(NULL);
}

static void nt_kept(void) {
    cf_number_options o;
    size_t            used = 0;
    cf_config*        c;

    cf_number_options_init(&o);
    o.keep_text = CF_TRUE;
    c           = nt_build(&o, CF_TRUE, &used);
#if CF_WITH_REAL
    nt_expect(c, "g", "0.1");
#endif
#if CF_WITH_JSON && CF_WITH_REAL
    nt_expect(c, "a", "6.62607015e-34");
    nt_expect(c, "b", "12345678901234567890");
#elif CF_WITH_JSON
    nt_expect(c, "a", "-0");
#endif
#if CF_WITH_YAML && CF_WITH_REAL
    nt_expect(c, "d", "1.50");
    nt_expect(c, "e", "1.0e+3");
    nt_expect(c, "u", "2.50");
#elif CF_WITH_YAML
    nt_expect(c, "d", "15");
#endif
#if CF_WITH_YAML
    nt_expect(c, "t", "+12");
#endif
#if CF_WITH_TOML
    nt_expect(c, "c", "1_000");
    check(cf_get_int(c, "c", 0) == 1000, "the value is unchanged");
#endif
    nt_expect(c, "f", "42");
    nt_expect(c, "missing", NULL);
    check(cf_get_number_text(c, "f", NULL) != NULL, "the length may be NULL");
    nt_free(c);
}

static void nt_defaults(void) {
    cf_number_options o;
    size_t            none = 0, dflt = 0, null = 0, kept = 0;
    cf_config*        c;

    c = nt_build(NULL, CF_FALSE, &none);
    nt_expect(c, "a", NULL);
    nt_expect(c, "c", NULL);
    nt_expect(c, "f", NULL);
    nt_free(c);

    cf_number_options_init(&o);
    c = nt_build(&o, CF_TRUE, &dflt);
    nt_expect(c, "c", NULL);
    nt_free(c);

    c = nt_build(NULL, CF_TRUE, &null);
    nt_expect(c, "c", NULL);
    nt_free(c);

    o.keep_text = CF_TRUE;
    c           = nt_build(&o, CF_TRUE, &kept);
    nt_free(c);

    check(none == dflt && none == null, "the defaults add no byte to the arena");
    check(kept > none, "the texts are kept in the arena");
    if (none != dflt || none != null) {
        printf("    arena: %lu with no call, %lu with the defaults, %lu with NULL\n",
               (unsigned long)none, (unsigned long)dflt, (unsigned long)null);
    }
}

#if CF_WITH_TOML
/* A table opened again is read with its first part: each number keeps its
   own text. */
static void nt_reordered(void) {
    static const char doc[] = "[[a]]\nx = 1_111\n[b]\ny = 2_222\n[[a]]\nx = 3_333\n";
    cf_number_options o;
    cf_builder*       b = cf_build(NULL);
    cf_config*        c;

    cf_number_options_init(&o);
    o.keep_text = CF_TRUE;
    (void)cf_builder_numbers(b, &o);
    cf_builder_document(b, "n.toml", CF_RANK_USER_FILE, doc, strlen(doc), "toml", 0);
    c = cf_builder_create(b, NULL);
    nt_expect(c, "a.0.x", "1_111");
    nt_expect(c, "a.1.x", "3_333");
    nt_expect(c, "b.y", "2_222");
    nt_free(c);
}
#endif

/* The languages that are read to a tree, and a property list, send the literal too, and
   a number that has no place as one (D-241). */
#if CF_WITH_HCL || CF_WITH_HOCON || CF_WITH_KDL || (CF_WITH_PLIST && CF_WITH_REAL)
static void nt_language(const char* format, const char* doc, const char* small,
                        const char* big) {
    cf_number_options o;
    cf_error          err = CF_ERROR_INIT;
    cf_builder*       b   = cf_build(NULL);
    cf_config*        c;

    cf_number_options_init(&o);
    o.keep_text = CF_TRUE;
    o.overflow  = CF_OVERFLOW_TEXT;
    check(cf_builder_numbers(b, &o), "the options are taken");
    cf_builder_document(b, "n", CF_RANK_USER_FILE, doc, strlen(doc), format, 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, format);
    if (c != NULL) {
        nt_expect(c, "a", small);
        nt_expect(c, "b", "-12");
        nt_expect(c, "big", big);
        nt_expect(c, "t", NULL);
        cf_config_free(c);
    } else {
        printf("    %s\n", err.message);
    }
    cf_error_clear(&err);
}

#if CF_WITH_REAL
#define NT_SMALL "1.10"
#else
#define NT_SMALL "110"
#endif
#define NT_BIG "123456789012345678901234567890"
#endif

static void nt_languages(void) {
#if CF_WITH_HCL
    nt_language("hcl",
                "a = " NT_SMALL " # c\nb = -12\nbig = " NT_BIG "\nt = \"1.10\"\n",
                NT_SMALL, NT_BIG);
#endif
#if CF_WITH_HOCON
    nt_language("hocon", "{a = " NT_SMALL ", b = -12, big = " NT_BIG "\nt = \"1.10\"}",
                NT_SMALL, NT_BIG);
#endif
#if CF_WITH_KDL
    nt_language("kdl", "a " NT_SMALL "; b -12\nbig " NT_BIG "\nt \"1.10\"\n", NT_SMALL,
                NT_BIG);
    nt_language("kdl", "a 1_000\nb -12\nbig 0x1_0000_0000_0000_0000\nt x\n", "1_000",
                "0x1_0000_0000_0000_0000");
#endif
#if CF_WITH_PLIST && CF_WITH_REAL
    nt_language("plist",
                "<plist><dict><key>a</key><real> 1.10 </real><key>b</key>"
                "<integer>-12</integer><key>big</key><integer>" NT_BIG "</integer>"
                "<key>t</key><string>1.10</string></dict></plist>",
                NT_SMALL, NT_BIG);
    nt_language("plist",
                "<plist><dict><key>a</key><integer>0x1F</integer><key>b</key>"
                "<integer>-12</integer><key>big</key><integer>0x10000000000000000"
                "</integer><key>t</key><real>nan</real></dict></plist>",
                "0x1F", "0x10000000000000000");
#endif
}

static void nt_refused(void) {
    cf_number_options o;
    cf_error          err = CF_ERROR_INIT;
    cf_builder*       b;

    cf_number_options_init(&o);
    check(!cf_builder_numbers(NULL, &o), "a NULL builder is refused");
    o.size = 1;
    b      = cf_build(NULL);
    check(!cf_builder_numbers(b, &o), "options of an unknown size are refused");
    check(cf_builder_create(b, &err) == NULL && err.code == CF_E_POLICY,
          "and create reports it");
    cf_error_clear(&err);
    check(cf_get_number_text(NULL, "a", NULL) == NULL, "a NULL configuration");
}

int main(void) {
    nt_init();
    nt_kept();
    nt_defaults();
#if CF_WITH_TOML
    nt_reordered();
#endif
    nt_languages();
    nt_refused();
    return cf_test_done();
}
