/*
 * test_yaml.c - YAML, through the built-in parser, libfyaml or libyaml
 * (D-39, D-62, D-63, D-69):
 * what it reads, what it refuses by name, and that what it writes reads
 * back as the same configuration.
 */

#include <configforge/configforge.h>
#include <configforge/cf_serialize.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_YAML

/* A configuration from one YAML file, with no definitions. */
static cf_config* load(const char* text, cf_error* err) {
    cf_builder* b = cf_build(NULL);
    if (!spill("cf_yaml.yaml", text)) {
        return NULL;
    }
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_yaml.yaml", NULL, 0);
    return cf_builder_create(b, err);
}

static const char g_doc[] = "# a comment\n"
                            "title: ConfigForge\n"
                            "server:\n"
                            "  host: \"0.0.0.0\"\n"
                            "  port: 8080\n"
                            "  tls: {enabled: true, cert: 'c\xc3\xa9rt.pem'}\n"
                            "  tags: [a, \"b\"]\n"
                            "country: no\n"
                            "version: \"3.10\"\n"
                            "nothing: ~\n"
                            "empty:\n"
                            "upstream:\n"
                            "  - host: a\n"
                            "  - host: b\n"
                            "    weight: 2\n"
                            "motd: |\n"
                            "  two\n"
                            "  lines\n";

static void test_reads(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c   = load(g_doc, &err);
    static char ex[4096];

    check(c != NULL, "a YAML document builds");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(strcmp(cf_get_text(c, "title", ""), "ConfigForge") == 0, "a plain scalar");
    check(cf_get_int(c, "server.port", 0) == 8080, "a number, by Tier 0 inference");
    check(strcmp(cf_get_text(c, "server.host", ""), "0.0.0.0") == 0, "a quoted string");
    check(cf_get_bool(c, "server.tls.enabled", CF_FALSE), "a flow mapping");
    check(strcmp(cf_get_text(c, "server.tls.cert", ""), "c\xc3\xa9rt.pem") == 0,
          "with UTF-8 in it");
    check(cf_array_count(c, "server.tags") == 2, "a flow sequence");
    check(strcmp(cf_get_text(c, "server.tags.1", ""), "b") == 0,
          "its elements by index");
    check(cf_array_count(c, "upstream") == 2, "a block sequence of mappings");
    check(cf_get_int(c, "upstream.1.weight", 0) == 2, "and the keys inside them");
    check(strcmp(cf_get_text(c, "motd", ""), "two\nlines\n") == 0, "a literal block");

    /* The YAML problem, which the library's one spelling of a boolean
       (D-24) answers for every version of YAML at once. */
    check(cf_type_of(c, "country") == CF_TYPE_TEXT, "no is the text \"no\", not false");
    check(strcmp(cf_get_text(c, "version", ""), "3.10") == 0,
          "and a quoted 3.10 keeps its zero");
    check(cf_type_of(c, "nothing") == CF_TYPE_NULL, "~ is null");
    check(cf_type_of(c, "empty") == CF_TYPE_NULL, "and so is nothing at all");

    cf_explain(c, "server.port", ex, sizeof ex);
    has(ex, "cf_yaml.yaml:5:9", "explain() names the line and column");
    cf_config_free(c);
}

#if (!defined(CF_YAML_LIBYAML) || !CF_YAML_LIBYAML) &&                                 \
    (!defined(CF_YAML_LIBFYAML) || !CF_YAML_LIBFYAML)
/* An actual final line feed, unlike EOF alone, is subject to chomping
   (YAML 1.2.2, section 8.1.1.2). A header that ends the input has no
   line after it, so keep has no break to keep (yaml-test-suite 2G84);
   a last line of spaces is an empty line (JEF9). */
static void test_block_scalar_final_break(void) {
    static const struct {
        const char* doc;
        const char* text;
        const char* label;
    } cases[] = {
        {"note: |-\n  ready", "ready", "literal strip, no final line feed"},
        {"note: |\n  ready", "ready", "literal clip, no final line feed"},
        {"note: |+\n  ready", "ready", "literal keep, no final line feed"},
        {"note: |-\n  ready\n", "ready", "literal strip, final line feed"},
        {"note: |\n  ready\n", "ready\n", "literal clip, final line feed"},
        {"note: |+\n  ready\n", "ready\n", "literal keep, final line feed"},
        {"note: >-\n  all\n  ready", "all ready", "folded strip, no final line feed"},
        {"note: >\n  all\n  ready", "all ready", "folded clip, no final line feed"},
        {"note: >+\n  all\n  ready", "all ready", "folded keep, no final line feed"},
        {"note: >-\n  all\n  ready\n", "all ready", "folded strip, final line feed"},
        {"note: >\n  all\n  ready\n", "all ready\n", "folded clip, final line feed"},
        {"note: >+\n  all\n  ready\n", "all ready\n", "folded keep, final line feed"},
        {"note: |+\n  ready\n\n", "ready\n\n", "literal keep, trailing empty line"},
        {"note: >+\n  all\n  ready\n\n", "all ready\n\n",
         "folded keep, trailing empty line"},
        {"note: |+", "", "literal keep, the header ends the input"},
        {"note: >+ # c", "", "folded keep, the header and a comment end the input"},
        {"note: |+\n  ", "\n", "literal keep, a last line of spaces"},
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        cf_error   err = CF_ERROR_INIT;
        cf_config* c   = load(cases[i].doc, &err);

        check(c != NULL && strcmp(cf_get_text(c, "note", "-"), cases[i].text) == 0,
              cases[i].label);
        cf_config_free(c);
    }
}

#endif

/* With a contract, the definition types a plain scalar - and a quoted
   one says it is text, which a number definition refuses. */
static void test_types(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b;
    cf_config*  c;

    check(spill("cf_yaml.yaml", "port: 9000\nname: 42\n"), "wrote a file");
    b = cf_build(NULL);
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_yaml.yaml", NULL, 0);
    cf_builder_int(b, "port", 1, 1, 65535, 0);
    cf_builder_text(b, "name", "x", 0);
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_get_int(c, "port", 0) == 9000,
          "a plain scalar becomes an int");
    check(c != NULL && strcmp(cf_get_text(c, "name", ""), "42") == 0,
          "or text, as the definition says");
    cf_config_free(c);

    check(spill("cf_yaml.yaml", "port: \"9000\"\n"), "wrote a quoted number");
    b = cf_build(NULL);
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_yaml.yaml", NULL, 0);
    cf_builder_int(b, "port", 1, 1, 65535, 0);
    c = cf_builder_create(b, &err);
    check(c == NULL, "a quoted number is text, and an int definition refuses it");
    cf_config_free(c);
}

static void refused(const char* text, const char* needle, const char* what) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load(text, &err);
    check(c == NULL, what);
    has(err.message, needle, what);
    cf_config_free(c);
}

/* An anchor name is ns-anchor-char+ (YAML 1.2, 6.9.2): any non-space
   character but a flow indicator, `:` included. `&a:ssrss:` is the name
   `a:ssrss:` on an empty node, not a mapping whose key is `:ssrss` (libyaml
   keeps the 1.1 rule; tests/fuzz/yamldiff.known). */
static void test_anchor_names(void) {
#if (defined(CF_YAML_LIBYAML) && CF_YAML_LIBYAML) ||                                   \
    (defined(CF_YAML_LIBFYAML) && CF_YAML_LIBFYAML)
    printf("  skipped: the YAML reader of this build is not the built-in parser, "
           "whose anchor-name rule this tests\n");
#else
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load("a: &x:y one\nb: *x:y\nc: &k: two\nd: *k:\n", &err);

    check(c != NULL, "anchor names with a colon read");
    if (c != NULL) {
        check(strcmp(cf_get_text(c, "b", ""), "one") == 0, "an alias of x:y");
        check(strcmp(cf_get_text(c, "d", ""), "two") == 0, "an alias of k:");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
    c = load("&a:ssrss:", &err);
    check(c != NULL, "a document of an anchored empty node reads");
    if (c != NULL) {
        check(!cf_has(c, ":ssrss") && cf_count(c) == 0, "and holds no key");
        cf_config_free(c);
    }
#endif
}

/* A byte order mark before the first key, under every YAML reader: the
   libyaml one was told the encoding and so read the mark as a character of
   the first line, which put `a` a column right of `b` ("did not find
   expected <document start>"; found by fuzz_yamldiff, K-4b). */
static void test_bom_start(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load("\xef\xbb\xbf"
                          "a: 1\nb: 2\n",
                          &err);

    check(c != NULL, "a document after a byte order mark reads");
    if (c != NULL) {
        check(cf_get_int(c, "a", 0) == 1 && cf_get_int(c, "b", 0) == 2,
              "and both keys stand at its first column");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
}

/* Anchors and aliases (D-63): the alias is the anchored node again, and
   each value it holds explains itself at the place it was written. */
static void test_anchors(void) {
    cf_error    err = CF_ERROR_INIT;
    static char ex[1024];
    cf_config*  c = load("base: &b\n"
                         "  host: a\n"
                         "  ports: [1, 2]\n"
                         "other: *b\n"
                         "name: &n plain\n"
                         "again: *n\n"
                         "list: [*n, *n]\n",
                         &err);

    check(c != NULL, "anchors and aliases read");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(strcmp(cf_get_text(c, "other.host", ""), "a") == 0, "an aliased mapping");
    check(cf_array_count(c, "other.ports") == 2 &&
              cf_get_int(c, "other.ports.1", 0) == 2,
          "with its sequence");
    check(strcmp(cf_get_text(c, "again", ""), "plain") == 0, "an aliased scalar");
    check(cf_array_count(c, "list") == 2, "aliases as elements");
    cf_explain(c, "other.host", ex, sizeof ex);
    has(ex,
        "cf_yaml.yaml:2:", "and an aliased value is explained where it was written");
    cf_config_free(c);
}

/* Replay the longest accepted tag both directly and while recording
   an enclosing anchor. The latter can grow the replay pool. */
static void test_anchor_tags(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load("value: &v !!float .inf\n"
                          "direct: *v\n"
                          "map: &m !!map\n"
                          "  again: *v\n"
                          "  items: !!seq [!!str 01234, *v]\n"
                          "copy: *m\n",
                          &err);

    check(c != NULL, "tagged anchors replay");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(strcmp(cf_get_text(c, "direct", ""), ".inf") == 0,
          "the longest core tag survives direct replay");
    check(strcmp(cf_get_text(c, "copy.again", ""), ".inf") == 0 &&
              strcmp(cf_get_text(c, "copy.items.1", ""), ".inf") == 0 &&
              strcmp(cf_get_text(c, "copy.items.0", ""), "01234") == 0,
          "nested replay keeps the scalar and collection tags");
    cf_config_free(c);
}

/* The core schema's tags type a value as YAML 1.2 says. */
static void test_tags(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load("port: !!int \"80\"\n"
                          "zip: !!str 01234\n"
                          "on: !!bool true\n"
                          "none: !!null ~\n"
                          "t: !!map {a: 1}\n"
                          "plain: ! 12\n",
                          &err);

    check(c != NULL, "core tags read");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(cf_type_of(c, "port") == CF_TYPE_INT && cf_get_int(c, "port", 0) == 80,
          "!!int on a quoted scalar is an int");
    check(cf_type_of(c, "zip") == CF_TYPE_TEXT &&
              strcmp(cf_get_text(c, "zip", ""), "01234") == 0,
          "!!str keeps the zero");
    check(cf_get_bool(c, "on", CF_FALSE), "!!bool");
    check(cf_type_of(c, "none") == CF_TYPE_NULL, "!!null");
    check(cf_get_int(c, "t.a", 0) == 1, "!!map");
    check(cf_type_of(c, "plain") == CF_TYPE_TEXT, "the non-specific ! is text");
    cf_config_free(c);
}

static void test_refuses(void) {
    refused("other: *b\n", "not defined before it", "an alias of no anchor");
    refused("a: &a [1, *a]\n", "inside the node", "an alias inside its own anchor");
    refused("a: &a [x, x, x, x, x, x, x, x]\n"
            "b: &b [*a, *a, *a, *a, *a, *a, *a, *a]\n"
            "c: &c [*b, *b, *b, *b, *b, *b, *b, *b]\n"
            "d: &d [*c, *c, *c, *c, *c, *c, *c, *c]\n"
            "e: &e [*d, *d, *d, *d, *d, *d, *d, *d]\n"
            "f: &f [*e, *e, *e, *e, *e, *e, *e, *e]\n",
            "far more than the document", "a billion laughs, refused in linear time");
    refused("port: !!int eighty\n", "not a !!int", "a core tag on the wrong value");
    refused("port: !custom 80\n", "a tag that this library does not resolve",
            "a tag of the writing application's");
    refused("a: 1\n---\nb: 2\n", "a second document", "a second document is refused");
    refused("- a\n- b\n", "a mapping at the top", "a top-level sequence is refused");
    refused("just text\n", "a mapping at the top", "a top-level scalar is refused");
    refused("? [a, b]\n: 1\n", "a key has to be a scalar", "a complex key is refused");
    refused("a: [1, 2\n", "cf_yaml.yaml:", "a syntax error names the place");
    refused("Bad Key: 1\n", "not a valid key", "a key the library cannot hold");
    refused("motd: |# comment: b\n  two\n", "block scalar's header",
            "a comment glued to a block scalar's header, with a ': ' in it");
    refused(":sw #1: 0\nb:1: 0\nb::\n", "a mapping at the top",
            "a ' #' ends a plain scalar: the first line is one value");
}

#if (!defined(CF_YAML_LIBYAML) || !CF_YAML_LIBYAML) &&                                 \
    (!defined(CF_YAML_LIBFYAML) || !CF_YAML_LIBFYAML)
/* Three differences fuzz_yamldiff found on 2026-12-12 (CI of #199, #200
   and #206), each judged by YAML 1.2.2, fixed, and its libyaml side
   documented in tests/fuzz/yamldiff.known. */
static void test_fuzz_finds(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c;

    /* A '%' in a tag escapes two hexadecimal digits (ns-uri-char, 5.6);
       one at the tag's end, or one digit before it, was kept as text. */
    refused("%TAG ! tag:c%rm,\n---\na: b\n",
            "an escape in a tag is two hexadecimal digits",
            "nor one in a TAG directive's prefix, used or not");
    refused("%TAG ! tag:c%4\n---\na: b\n",
            "an escape in a tag is two hexadecimal digits", "nor one cut short there");
    refused("a: !!x%=\n", "an escape in a tag is two hexadecimal digits",
            "a '%' and one byte at a tag's end");
    refused("a: !!x%4\n", "an escape in a tag is two hexadecimal digits",
            "a '%' and one digit at a tag's end");
    refused("a: !!x%\n", "an escape in a tag is two hexadecimal digits",
            "a '%' at a tag's end");
    /* A handle between two '!' is letters, digits and '-' (6.8.2.2), and a
       suffix holds no '!' (ns-tag-char): `!%00aw!` is neither. */
    refused("a: !%00aw!\n", "a tag's handle between two '!' holds only letters",
            "a handle of other characters");
    refused("%TAG !e! tag:e.com,2000:\n---\na: !e!x 1\n",
            "a tag that this library does not",
            "a declared handle still resolves (refused only as an unknown tag)");
    /* A byte order mark (D-248, YAML 1.2.2): kept inside a quoted scalar,
       as JSON may hold one (5.2, nb-json), and equal to the escape; refused
       in a plain or block scalar, a key's plain start and a comment
       (nb-char); before a document, after "..." or straight before "---",
       a document starts (9.2 [211]). */
    c = load("a: '\xef\xbb\xbf"
             "x'\nb: \"\xef\xbb\xbf"
             "x\"\ne: \"\\uFEFFx\"\n",
             &err);
    check(c != NULL, "a BOM inside quoted scalars is read");
    if (c != NULL) {
        check_text(cf_get_text(c, "a", ""), cf_get_text(c, "e", "?"),
                   "a single-quoted BOM equals the escape");
        check_text(cf_get_text(c, "b", ""), cf_get_text(c, "e", "?"),
                   "a double-quoted BOM equals the escape");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
    /* A quoted value's line that starts with a BOM and then "---" is the
       value's text, not a document's start: c-forbidden is "---" itself at
       the line's start (the Codex review on #220; libyaml reads it). */
    c = load("{a: \"first\n\xef\xbb\xbf--- second\",\n"
             " b: 'first\n\xef\xbb\xbf--- second',\n"
             " e: \"first \\uFEFF--- second\"}\n",
             &err);
    check(c != NULL, "a BOM then --- inside a quoted value is the value's text");
    if (c != NULL) {
        check_text(cf_get_text(c, "a", ""), cf_get_text(c, "e", "?"),
                   "double-quoted: folded, the BOM kept, as its escape");
        check_text(cf_get_text(c, "b", ""), cf_get_text(c, "e", "?"),
                   "single-quoted: the same");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
    refused("{a: \"first\n--- second\"}\n", "a document marker inside a quoted value",
            "--- itself at a quoted value's line start is still refused");
    refused("a: 1\n\xef\xbb\xbf"
            "b: 2\n",
            "a byte order mark may stand only before", "a BOM at a key's start");
    refused(" a: 1\n\xef\xbb\xbf b: 2\n", "a byte order mark may stand only before",
            "a BOM at a line's start, left of its mapping");
    refused("a: x\xef\xbb\xbfy\n", "a byte order mark may stand only before",
            "a BOM inside a plain value");
    refused("a: |\n  x\xef\xbb\xbfy\n", "a byte order mark may stand only before",
            "a BOM inside a block scalar");
    refused("a: [x\xef\xbb\xbf]\n", "a byte order mark may stand only before",
            "a BOM inside a flow plain value");
    refused("a: 1 # c\xef\xbb\xbf\n", "a byte order mark may stand only before",
            "a BOM inside a comment");
    refused("a: &n\xef\xbb\xbf"
            "x 1\n",
            "a byte order mark may stand only before", "a BOM inside an anchor's name");
    refused("a: &\xef\xbb\xbf"
            "n 1\n",
            "a byte order mark may stand only before",
            "a BOM as an anchor's first byte");
    refused("a: &n 1\nb: *n\xef\xbb\xbf\n", "a byte order mark may stand only before",
            "a BOM inside an alias's name");
    refused("a: &n 1\nb: [*n\xef\xbb\xbf]\n", "a byte order mark may stand only before",
            "a BOM inside a flow alias's name");
    refused("a: 1\n\xef\xbb\xbf\nb: 2\n", "expected a key",
            "a BOM alone on a line, with no document after it");
    /* The loader takes one document, so "a second document" is the proof
       that the BOM began one. */
    refused("a: 1\n\xef\xbb\xbf---\nb: 2\n", "second document",
            "a BOM straight before the next \"---\"");
    refused("a: 1\n\xef\xbb\xbf# c\n\n---\nb: 2\n", "second document",
            "a BOM, comment lines, then \"---\"");
    refused("a: |\n  x\n\xef\xbb\xbf---\nb: 2\n", "second document",
            "a BOM ends a block scalar's document");
    refused("a: 1\n...\n\xef\xbb\xbf---\nb: 2\n", "second document",
            "a BOM after \"...\"");
    /* "\L" is two bytes for three: twenty of them make a value longer than
       the document, which the reader used to refuse (found by yamldiff). */
    c = load("a: \"\\L\\L\\L\\L\\L\\L\\L\\L\\L\\L\\L\\L\\L\\L\\L\\L\\L\\L\\L\\L\"\n",
             &err);
    check(c != NULL, "a value of escapes longer than its document is read");
    if (c != NULL) {
        const char* v = cf_get_text(c, "a", "");
        check(strlen(v) == 60u, "twenty U+2028, three bytes each");
    }
    cf_config_free(c);
    /* 9.2 [211]: a mark and comment lines may close the stream with no
       "---" after them (found by yamldiff, libyaml reads it the same way). */
    c = load("a: 1\n\xef\xbb\xbf \n", &err);
    check(c != NULL, "a BOM and a blank to the stream's end are read");
    cf_config_free(c);
    c = load("a: 1\n\xef\xbb\xbf# c\n\n", &err);
    check(c != NULL, "a BOM and comment lines to the stream's end are read");
    cf_config_free(c);
    c = load("a: |\n  x\n\xef\xbb\xbf", &err);
    check(c != NULL, "a BOM at the stream's end ends a block scalar's document");
    cf_config_free(c);
    /* A block scalar of blank lines alone ends at a line that is not indented
       more than its key: the line is no content, so no blank line is indented
       too far for it (YAML 1.2.2 8.1.1.1; found by the editor's fuzzer). */
    c = load("a: |\n   \nb: 1\n", &err);
    check(c != NULL && cf_get_text(c, "a", "-")[0] == '\0' &&
              cf_get_int(c, "b", 0) == 1,
          "a block scalar of a blank line, and a key after it");
    cf_config_free(c);
    refused("a: |\n   \n x\n", "is indented more than the content",
            "a blank line indented more than the content");
    c = load("\xef\xbb\xbf"
             "a: \"\\uFEFFx\"\n",
             &err);
    check(c != NULL, "a BOM at the start, and an escaped U+FEFF in a value, read");
    if (c != NULL) {
        check_text(cf_get_text(c, "a", ""),
                   "\xef\xbb\xbf"
                   "x",
                   "the escape gives U+FEFF");
        cf_config_free(c);
    } else {
        printf("  %s\n", err.message);
    }
}

/* Refusals the built-in parser makes where libyaml reads YAML 1.1 (K-8,
   tests/fuzz/yamldiff.known), each with a message that says why. */
static void test_k8_messages(void) {
    /* A block scalar's header on the line after its key is indented more
       than the key (s-l+block-scalar, YAML 1.2.2 8.2.3). */
    refused("motd :\n|\n  two\n",
            "a block scalar's header is not indented more than its key",
            "a literal header at its key's column");
    refused("a: 1\nmotd:\n>\n  two\n",
            "a block scalar's header is not indented more than its key",
            "a folded header at its key's column");
    refused("x:\n  motd: # c\n  |\n    two\n",
            "a block scalar's header is not indented more than its key",
            "a header at a nested key's column");
    refused("? k\n:\n|\n  two\n",
            "a block scalar's header is not indented more than its key",
            "a header at an explicit key's column");
    refused("motd:\nfoo\n", "expected a key and ':'",
            "a plain line after a key stays as it was");
    /* An anchor's name ends at a flow indicator (ns-anchor-char, 6.9.2) and
       a property is separated from its node by white space (6.9.3). */
    refused("&a:]:\n", "a property is not followed by white space",
            "an anchor followed by a flow indicator outside flow");
    refused("k: &a]\n", "a property is not followed by white space",
            "a value's anchor followed by a flow indicator");
}
#endif

/* The external scanners and the built-in reader agree on the
   distinction between a header's comment and the same bytes as text. */
static void test_block_header_comment(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load("quoted: \"|# literal text\"\n"
                          "# >-# ordinary comment\n"
                          "motd: >- # >2-# just comment text\n"
                          "  hello\n",
                          &err);

    check(c != NULL && strcmp(cf_get_text(c, "quoted", ""), "|# literal text") == 0 &&
              strcmp(cf_get_text(c, "motd", ""), "hello") == 0,
          "real header comments and indicator-like text stay distinct");
    cf_config_free(c);
    refused("title: \"caf\303\251\"\r\n"
            "motd: &greeting >-2# comment\r\n  hello\r\n",
            "block scalar's header",
            "a folded header still needs separation after properties and indicators");
    refused("title: \"caf\303\251\"\r"
            "motd: &greeting >2-# comment\r  hello\r",
            "block scalar's header",
            "the other indicator order also needs separation after a lone CR");
    refused("parts:\n  - >-# attached comment\n    hello\n", "block scalar's header",
            "a list item uses the same header separation rule");
    refused("motd: |-2# trailing comment", "block scalar's header",
            "a header comment needs separation even without a final newline");
}

/* "base: &b" and a quoted scalar of `len` A's, then `uses` aliases of it
   in one flow sequence. */
static const char* big_anchor(size_t len, unsigned uses) {
    static char doc[96 * 1024];
    size_t      n = 0;
    unsigned    i;

    if (len + uses * 4u + 64u > sizeof doc) {
        return "";
    }
    memcpy(doc, "base: &b \"", 10);
    n = 10;
    memset(doc + n, 'A', len);
    n += len;
    memcpy(doc + n, "\"\nuse: [", 8);
    n += 8;
    for (i = 0; i < uses; ++i) {
        memcpy(doc + n, (i > 0) ? ", *b" : "*b", (i > 0) ? 4u : 2u);
        n += (i > 0) ? 4u : 2u;
    }
    memcpy(doc + n, "]\n", 3);
    return doc;
}

/* The bound on aliases counts bytes as well as events: one large scalar
   aliased many times is a few events and a great deal of memory, since
   each replay copies the text into the configuration. Shared defaults of
   a few kilobytes reused dozens of times are what anchors are for, and
   still load. */
static void test_alias_bytes(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load(big_anchor(4096, 48), &err);

    check(c != NULL, "a 4 KiB anchor aliased 48 times loads");
    if (c == NULL) {
        printf("  %s\n", err.message);
    }
    check(c != NULL && cf_array_count(c, "use") == 48 &&
              strlen(cf_get_text(c, "use.47", "")) == 4096,
          "and every alias holds the whole text");
    cf_config_free(c);

    c = load(big_anchor(64u * 1024u, 40), &err);
    check(c != NULL, "a 64 KiB anchor aliased 40 times loads");
    if (c == NULL) {
        printf("  %s\n", err.message);
    }
    check(c != NULL && strlen(cf_get_text(c, "use.39", "")) == 64u * 1024u,
          "with the text whole");
    cf_config_free(c);

    /* Two bounds on the same bytes, and whichever trips first is right:
       YAML's own (it counts only the replayed text) and the flattener's
       (D-82, which also counts the first copy and each key, so for a
       large scalar it can come a few aliases sooner). */
    {
        cf_error   e2 = CF_ERROR_INIT;
        cf_config* c2 = load(big_anchor(64u * 1024u, 200), &e2);

        check(c2 == NULL, "a 64 KiB anchor aliased 200 times is refused by its bytes");
        check(strstr(e2.message, "far more than the document") != NULL ||
                  strstr(e2.message, "makes more than") != NULL,
              "by one of the two byte bounds, YAML's or the flattener's");
        cf_config_free(c2);
    }
}

/* A name anchored again: an alias means the latest definition, the inner
   one when an anchor is anchored again inside its own node. */
static void test_reanchor(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load("a: &x one\n"
                          "b: *x\n"
                          "b2: *x\n"
                          "c: &x two\n"
                          "d: *x\n"
                          "e: &x [&x in, *x]\n"
                          "f: *x\n"
                          "g: &x three longer words\n"
                          "h: *x\n"
                          "h2: *x\n",
                          &err);

    check(c != NULL, "a name anchored again reads");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check_text(cf_get_text(c, "b", ""), "one", "an alias of the first definition");
    check_text(cf_get_text(c, "b2", ""), "one", "a repeated alias of the first anchor");
    check_text(cf_get_text(c, "d", ""), "two", "and of the second, after it");
    check_text(cf_get_text(c, "e.1", ""), "in",
               "inside an anchored node, the inner one");
    check_text(cf_get_text(c, "f", ""), "in", "which stays the latest after the node");
    check_text(cf_get_text(c, "h", ""), "three longer words",
               "a third, differently sized definition replaces it");
    check_text(cf_get_text(c, "h2", ""), "three longer words",
               "the new definition also survives repeated replay");
    cf_config_free(c);
}

/* A sink that accepts every event and counts the workspace asked of it. */
static char   g_ws[1024 * 1024];
static size_t g_ws_used;

static cf_bool ws_open(void* ctx, const char* name, size_t n) {
    (void)ctx;
    (void)name;
    (void)n;
    return CF_TRUE;
}
static cf_bool ws_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* at) {
    (void)ctx;
    (void)name;
    (void)n;
    (void)v;
    (void)textual;
    (void)at;
    return CF_TRUE;
}
static cf_bool ws_end(void* ctx) {
    (void)ctx;
    return CF_TRUE;
}
static void* ws_work(void* ctx, size_t n) {
    char* p;
    (void)ctx;
    n = (n + 15u) & ~(size_t)15u;
    if (n > sizeof g_ws - g_ws_used) {
        return NULL;
    }
    p = g_ws + g_ws_used;
    g_ws_used += n;
    return p;
}

static char* ws_text(void* ctx, size_t n) {
    return (char*)ws_work(ctx, n);
}

/* Isolate the reader's byte limit from the flattener's. The first anchor
   was used twice before its name was redefined with longer text. */
static void test_reanchor_byte_budget(void) {
    static const char start[] = "a: &x small\nb: *x\nc: *x\nd: &x \"";
    static const char mid[]   = "\"\nuse:\n";
    static const char row[]   = "  - *x\n";
    static char       doc[sizeof start + 20000u + sizeof mid + 125u * sizeof row];
    size_t            n = sizeof start - 1u;
    unsigned          i;
    cf_doc_sink       out;
    cf_blob           in;
    cf_error          err  = CF_ERROR_INIT;
    const cf_codec*   yaml = cf_codec_by_name("yaml");

    memcpy(doc, start, n);
    memset(doc + n, 'v', 20000u);
    n += 20000u;
    memcpy(doc + n, mid, sizeof mid - 1u);
    n += sizeof mid - 1u;
    for (i = 0u; i < 125u; ++i) {
        memcpy(doc + n, row, sizeof row - 1u);
        n += sizeof row - 1u;
    }

    memset(&out, 0, sizeof out);
    out.size         = sizeof out;
    out.begin_table  = ws_open;
    out.begin_array  = ws_open;
    out.scalar       = ws_scalar;
    out.end          = ws_end;
    out.reserve_work = ws_work;
    out.reserve_text = ws_text;
    cf_blob_mem(&in, doc, n, "reanchor.yaml");
    g_ws_used = 0u;
    check(yaml != NULL && !cf_codec_decode(yaml, &in, &out, &err),
          "a cached byte count is not reused for a redefined anchor");
    check(err.reason == CF_REASON_BUDGET && err.where.line == 125u,
          "the byte limit stops replay at the same alias");
    cf_error_clear(&err);
}

/* The workspace a document's anchors take: 1000 definitions of one name,
   or of 1000 names. */
static size_t ws_of(cf_bool one_name) {
    static char     doc[32 * 1024];
    size_t          n = 0;
    unsigned        i;
    cf_doc_sink     out;
    cf_blob         in;
    cf_error        err  = CF_ERROR_INIT;
    const cf_codec* yaml = cf_codec_by_name("yaml");

    for (i = 0; i < 1000; ++i) {
        n +=
            (size_t)sprintf(doc + n, one_name ? "k%u: &x %u\n" : "k%u: &x%u 1\n", i, i);
    }
    memset(&out, 0, sizeof out);
    out.size         = sizeof out;
    out.begin_table  = ws_open;
    out.begin_array  = ws_open;
    out.scalar       = ws_scalar;
    out.end          = ws_end;
    out.reserve_work = ws_work;
    memset(&in, 0, sizeof in);
    in.p      = doc;
    in.n      = n;
    in.name   = "ws.yaml";
    g_ws_used = 0;
    if (yaml == NULL || !yaml->decode(&in, &out, &err)) {
        printf("  %s\n", err.message);
        return 0;
    }
    return g_ws_used;
}

/* A name anchored again replaces its entry rather than adding one, so a
   lookup's chain stays as long as the names are many, not the
   definitions. Seen from outside as workspace: an entry per definition
   costs as much again as the recordings themselves. */
static void test_reanchor_entries(void) {
    size_t one  = ws_of(CF_TRUE);
    size_t many = ws_of(CF_FALSE);
    check(one > 0 && many > 0, "both documents decode");
    check(one * 4u < many * 3u, "one name anchored 1000 times keeps one entry");
    if (!(one * 4u < many * 3u)) {
        printf("  workspace: one name %lu, many names %lu\n", (unsigned long)one,
               (unsigned long)many);
    }
}

/* 149 bytes beginning with '%' and malformed UTF-8 in the directive,
   which libfyaml 0.8 loops on forever (libfyaml issue 101): refused, by
   either parser, rather than read or hung on. */
static void test_hostile_directive(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    cf_builder_file_codec(b, "file", CF_RANK_USER_FILE,
                          CF_CONFORM_DATA "/libfyaml-0.8-hang.yaml.bin",
                          cf_codec_by_name("yaml"), 0);
    c = cf_builder_create(b, &err);
    check(c == NULL, "a malformed directive is refused, not hung on");
    has(err.message, "libfyaml-0.8-hang.yaml.bin", "and the refusal names the file");
    cf_config_free(c);
}

static void test_empty(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load("# nothing but a comment\n", &err);
    check(c != NULL && cf_count(c) == 0, "an empty file is an empty configuration");
    cf_config_free(c);
}

#if CF_WITH_EMIT
/* A document with nothing in it is written as nothing, which the reader
   takes as an empty configuration; written as `{}` it refused its own
   writer's file (found by the chain fuzzer, D-109). */
static void test_empty_written(void) {
    static union {
        cf_i64 align;
        char   b[CF_ENCODER_STATE_MAX];
    } state;
    const cf_codec* c   = cf_codec_by_name("yaml");
    cf_error        err = CF_ERROR_INIT;
    cf_doc_sink     sink;
    cf_sink         out;
    char            text[64];
    cf_config*      back;

    if (c == NULL || c->encoder == NULL) {
        return;
    }
    memset(&sink, 0, sizeof sink);
    cf_sink_init(&out, text, sizeof text);
    check(c->encoder(&out, state.b, &sink), "the encoder starts");
    check(sink.begin_table(sink.ctx, NULL, 0) && sink.end(sink.ctx),
          "an empty document is written");
    check(out.len < sizeof text, "and fits");
    text[out.len < sizeof text ? out.len : sizeof text - 1u] = '\0';
    back                                                     = load(text, &err);
    check(back != NULL, "and what was written parses");
    if (back == NULL) {
        printf("  %s\n--- written:\n%s\n", err.message, text);
        return;
    }
    check(cf_count(back) == 0, "as an empty configuration");
    cf_config_free(back);
}

/* What YAML writes, YAML reads, and it is the same configuration. */
static void test_round_trip(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_config*  a   = load(g_doc, &err);
    cf_config*  b;
    static char out[8192];
    size_t      n;

    if (a == NULL) {
        check(0, "round trip: the original builds");
        return;
    }
    n = cf_emit(a, "yaml", CF_EMIT_ALL, 0, out, sizeof out, &err);
    check(n > 0 && n < sizeof out, "the configuration is written as YAML");
    has(out, "country: \"no\"\n", "a string that looks like a word is quoted");
    has(out, "  port: 8080\n", "a number is not");
    cf_config_free(a);
    if (n == 0) {
        printf("  %s\n", err.message);
        return;
    }
    a = load(g_doc, &err);
    b = load(out, &err);
    check(b != NULL, "and what was written parses");
    if (b == NULL) {
        printf("  %s\n--- written:\n%s\n", err.message, out);
        cf_config_free(a);
        return;
    }
    check(a != NULL && cf_digest(a) == cf_digest(b), "as the same configuration");
    if (a != NULL && cf_digest(a) != cf_digest(b)) {
        static char ia[8192], ib[8192];
        cf_inspect(a, ia, sizeof ia);
        cf_inspect(b, ib, sizeof ib);
        printf("--- written:\n%s\n--- original:\n%s\n--- read back:\n%s\n", out, ia,
               ib);
    }
    cf_config_free(a);
    cf_config_free(b);
}
#endif

#if CF_WITH_EMIT && (!defined(CF_YAML_LIBYAML) || !CF_YAML_LIBYAML) &&                 \
    (!defined(CF_YAML_LIBFYAML) || !CF_YAML_LIBFYAML)
/* U+FEFF in a value is written as the escape \uFEFF, which the reader takes
   back; written as it is, the reader would refuse it (test_fuzz_finds). */
static void test_bom_written(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_config*  a   = load("a: \"x\\uFEFFy\"\nb: [\"\\uFEFF\"]\n", &err);
    cf_config*  b;
    static char out[512];
    size_t      n;

    check(a != NULL, "values that hold U+FEFF are read");
    if (a == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    n = cf_emit(a, "yaml", CF_EMIT_ALL, 0, out, sizeof out, &err);
    check(n > 0 && n < sizeof out, "and written as YAML");
    has(out, "\"x\\uFEFFy\"", "U+FEFF in a value is written escaped");
    lacks(out, "\xef\xbb\xbf", "and never as its bytes");
    b = load(out, &err);
    check(b != NULL && cf_digest(a) == cf_digest(b),
          "what was written reads back the same");
    if (b == NULL) {
        printf("  %s\n--- written:\n%s\n", err.message, out);
    }
    cf_config_free(a);
    cf_config_free(b);
}
#endif

#include "cf_seeded_codec_test.h"

static const char g_seeded_doc[] = "base: &b\n  host: a\n  ports: [1, 2]\n"
                                   "other: *b\n"
                                   "name: &n plain\n"
                                   "name2: &m plain\n"
                                   "again: *n\n"
                                   "more: *m\n"
                                   "name3: &n again\n"
                                   "list: [*n, *n]\n";

static void test_seeded(void) {
    seeded_same("yaml", g_seeded_doc, "YAML read twice is the same");
}

/* A lone CR ends a comment, as it ends any YAML line: the next line is read. */
/* A quote inside a plain scalar is part of it (YAML 1.2.2 7.3.3): in
   `[s', ']: ']` the first `'` does not open a quoted scalar, so the line
   holds no key (found by yamldiff, 2026-12-11). */
static void test_flow_quote_in_plain(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load("v: [s', ']: ']\n", &err);

    check(c != NULL, "a quote inside a plain flow scalar opens nothing");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(strcmp(cf_get_text(c, "v.0", ""), "s'") == 0 &&
              strcmp(cf_get_text(c, "v.1", ""), "]: ") == 0,
          "and the quoted scalar after it is read whole");
    cf_config_free(c);
    c = load("w: ['it''s: x', b]\n", &err);
    check(c != NULL && strcmp(cf_get_text(c, "w.0", ""), "it's: x") == 0,
          "'' inside single quotes does not end them");
    cf_config_free(c);
}

static void test_flow_comment_in_scan(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load("a: [x, #c]: \n b]\n", &err);

    check(c != NULL, "a ']: ' inside a flow's comment makes no key");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(strcmp(cf_get_text(c, "a.0", ""), "x") == 0 &&
              strcmp(cf_get_text(c, "a.1", ""), "b") == 0,
          "and the flow goes on after the comment");
    cf_config_free(c);
#if (!defined(CF_YAML_LIBYAML) || !CF_YAML_LIBYAML) &&                                 \
    (!defined(CF_YAML_LIBFYAML) || !CF_YAML_LIBFYAML)
    /* The built-in reader's own refusal; libyaml reads the '#' as a
       comment (yamldiff's documented rule). */
    c = load("a: [x,#L]: \n b]\n", &err);
    check(c == NULL &&
              strstr(err.message, "a value cannot start with this character") != NULL,
          "a '#' straight after ',' is refused as a value, not as a key");
    cf_config_free(c);
    /* A '#' straight after a node inside a flow is no comment either: a
       comment needs white space before it (YAML 1.2.2 6.6). */
    c = load("a: [[z]#\n ]\n", &err);
    check(c == NULL &&
              strstr(err.message, "a comment needs white space before it") != NULL,
          "a '#' straight after a flow node is refused as a comment without space");
    cf_config_free(c);
    /* An implicit key is on one line (YAML 1.2.2 7.4.2): an escaped line
       break in a double-quoted scalar carries it to the next. */
    c = load("b: [\"y\\\n\":1\nac]\n", &err);
    check(c == NULL && strstr(err.message, "expected ',' or ']'") != NULL,
          "a double-quoted key over an escaped line break is no implicit key");
    cf_config_free(c);
#endif
}

static void test_cr_comment(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load("# c\ra: 1\r", &err);

    check(c != NULL && cf_get_int(c, "a", 0) == 1, "a lone CR ends a comment line");
    cf_config_free(c);
    c = load("a: 1 # c\rb: 2\r", &err);
    check(c != NULL && cf_get_int(c, "a", 0) == 1 && cf_get_int(c, "b", 0) == 2,
          "a lone CR ends a comment after a value");
    cf_config_free(c);
    c = load("a: [1, # c\r 2]\r", &err);
    check(c != NULL && cf_get_int(c, "a.0", 0) == 1,
          "a lone CR ends a comment in a flow");
    cf_config_free(c);
}

#else /* !CF_WITH_YAML */

/* Without it, a .yaml file is not read as nothing: the build says which
   option it needs. */
static void test_disabled(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    check(spill("cf_yaml.yaml", "port: 1\n"), "wrote a YAML file");
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_yaml.yaml", NULL, 0);
    c = cf_builder_create(b, &err);
    check(c == NULL, "a YAML file is refused without CF_WITH_YAML");
    has(err.message, "CF_WITH_YAML", "and the error names the option");
    cf_config_free(c);
}

#endif /* CF_WITH_YAML */

int main(void) {
#if CF_WITH_YAML
    test_reads();
#if (!defined(CF_YAML_LIBYAML) || !CF_YAML_LIBYAML) &&                                 \
    (!defined(CF_YAML_LIBFYAML) || !CF_YAML_LIBFYAML)
    test_block_scalar_final_break();
#endif
    test_types();
    test_anchors();
    test_anchor_tags();
    test_anchor_names();
    test_bom_start();
    test_tags();
    test_refuses();
    test_block_header_comment();
#if (!defined(CF_YAML_LIBYAML) || !CF_YAML_LIBYAML) &&                                 \
    (!defined(CF_YAML_LIBFYAML) || !CF_YAML_LIBFYAML)
    test_k8_messages();
    test_fuzz_finds();
#endif
    test_cr_comment();
    test_flow_quote_in_plain();
    test_flow_comment_in_scan();
    test_alias_bytes();
    test_reanchor();
    test_reanchor_entries();
    test_reanchor_byte_budget();
    test_hostile_directive();
    test_empty();
    test_seeded();
#if CF_WITH_EMIT
    test_empty_written();
    test_round_trip();
#endif
#if CF_WITH_EMIT && (!defined(CF_YAML_LIBYAML) || !CF_YAML_LIBYAML) &&                 \
    (!defined(CF_YAML_LIBFYAML) || !CF_YAML_LIBFYAML)
    test_bom_written();
#endif
#else
    test_disabled();
#endif
    remove("cf_yaml.yaml");
    return cf_test_done();
}
