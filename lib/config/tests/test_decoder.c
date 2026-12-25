/*
 * test_decoder.c - ${name::text}, a text that the program's own function
 * decodes (D-300): where it may stand, what the function gives, what is
 * refused, and that no message, report or explanation has the text decoded.
 */

#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

typedef struct counts {
    int calls;
    int lie; /* asks for more, and then for more again */
} counts;

/* Each byte one up, so "IBM" is "HAL"; "x3" is three times what follows it, "!"
   refuses, and "~" gives a byte that is not UTF-8. */
static cf_bool undo(const char* text, size_t n, char* out, size_t cap, size_t* need,
                    void* user, char* why, size_t whycap) {
    counts* k = (counts*)user;
    size_t  i;

    ++k->calls;
    if (k->lie != 0) {
        *need = cap + 1u;
        return CF_TRUE;
    }
    if (n > 0u && text[0] == '!') {
        cf_fmt(why, whycap, "%s", (n > 1u) ? "the key does not fit" : "");
        return CF_FALSE;
    }
    if (n > 1u && text[0] == '#') { /* '#' and a digit: that many thousand 'z' */
        *need = (size_t)(text[1] - '0') * 1000u;
        if (*need <= cap) {
            memset(out, 'z', *need);
        }
        return CF_TRUE;
    }
    *need = n;
    if (n <= cap) {
        for (i = 0; i < n; ++i) {
            out[i] = (char)(text[i] - 1);
        }
        if (n > 0u && text[0] == '~') {
            out[0] = (char)0xff;
        }
    }
    return CF_TRUE;
}

static counts     seen;
static cf_config* parent;

static cf_builder* builder(const char* text, unsigned flags) {
    static cf_pair pairs[2];
    cf_builder*    b = cf_build(NULL);

    pairs[0].key   = "plain";
    pairs[0].value = text;
    pairs[1].key   = "secret";
    pairs[1].value = text;
    cf_builder_memory(b, "file", CF_RANK_USER_FILE,
                      ((flags & CF_DECODES_PLAIN) != 0u) ? pairs : pairs + 1, 1);
    cf_builder_text(b, "plain", "", 0);
    cf_builder_text(b, "secret", "", CF_SENSITIVE);
    cf_builder_text(b, "name", "web", 0);
    cf_builder_text(b, "none", NULL, 0);
    seen.calls = 0;
    seen.lie   = 0;
    check(cf_builder_decoder(b, "up", undo, &seen, flags), "a decoder is taken");
    return b;
}

static void gives(const char* text, const char* want) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = cf_builder_create(builder(text, 0), &err);

    check_text((c != NULL) ? cf_get_text(c, "secret", "(none)") : err.message, want,
               text);
    cf_config_free(c);
    c = cf_builder_create(builder(text, CF_DECODES_PLAIN), &err);
    check_text((c != NULL) ? cf_get_text(c, "plain", "(none)") : err.message, want,
               text);
    cf_config_free(c);
}

static void refuses(const char* text, const char* says, int reason) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = cf_builder_create(builder(text, CF_DECODES_PLAIN), &err);

    check(c == NULL, text);
    has(err.message, says, text);
    check(reason == 0 || err.reason == reason, "and its reason is the decoder");
    cf_config_free(c);
}

static void test_values(void) {
    gives("${up::IBM}", "HAL");
    gives("a ${up::IBM} and ${up::xf}!", "a HAL and we!");
    gives("${up::}", "");
    gives("$${up::IBM}", "${up::IBM}");
    gives("${up::%|}", "${"); /* what it gives is not read again */
    gives("${none:-${up::IBM}}", "HAL");
    gives("${name:-${up::IBM}}", "web");
    check(seen.calls == 0, "what is not used is not decoded");
    gives("${up::a:-b::c}", "`9,a99b");
}

static void test_refusals(void) {
    refuses("${down::IBM}", "${down::", CF_REASON_DECODER);
    refuses("${up::!no}", "the key does not fit", CF_REASON_DECODER);
    refuses("${up::!}", "its decoder refuses it", CF_REASON_DECODER);
    refuses("${up::~}", "not UTF-8", CF_REASON_DECODER);
    refuses("${up::IBM", "has no '}'", 0);
    refuses("${up::${name}}", "has no '}'", 0);
    refuses("${::IBM}", "refers to no key", 0);
    refuses("${UP::IBM}", "refers to no key", 0);
}

static void test_room(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b;
    cf_config*  c = cf_builder_create(builder("${up::#5}", 0), &err);

    check(c != NULL && strlen(cf_get_text(c, "secret", "")) == 5000u,
          "a decoder gets the room that it asks for");
    check(seen.calls == 2, "in a second call");
    cf_config_free(c);

    b        = builder("${up::IBM}", 0);
    seen.lie = 1;
    c        = cf_builder_create(b, &err);
    check(c == NULL && seen.calls == 2, "and is not asked a third time");
    has(err.message, "more room", "which the message says");
    cf_config_free(c);
}

/* Nothing that is shown has what was decoded, nor the text of a sensitive key. */
static void test_shown(void) {
    static char buf[1024];
    cf_error    err = CF_ERROR_INIT;
    cf_pair     p;
    cf_builder* b;
    cf_config*  c = cf_builder_create(builder("${up::IBM}", 0), &err);

    cf_explain(c, "secret", buf, sizeof buf);
    lacks(buf, "HAL", "explain() does not show what was decoded");
    lacks(buf, "IBM", "nor what it was decoded from");
    cf_config_free(c);

    c = cf_builder_create(builder("${down::IBM}", 0), &err);
    check(c == NULL, "no such decoder");
    lacks(err.message, "down", "a sensitive key's text is not quoted");
    cf_config_free(c);

    b       = builder("${up::IBM}", 0);
    p.key   = "plain";
    p.value = "${up::IBM}";
    cf_builder_memory(b, "cli", CF_RANK_CLI, &p, 1);
    c = cf_builder_create(b, &err);
    check(c == NULL && seen.calls == 0, "a plain key may not have a secret");
    has(err.message, "not sensitive", "which the message says");
    cf_config_free(c);
}

/* A derived configuration has the decoders of the one it is made from. */
static void test_derived(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_pair    p;
    cf_config* c;

    parent  = cf_builder_create(builder("${up::IBM}", 0), &err);
    p.key   = "secret";
    p.value = "other";
    c       = cf_derive(parent, "change", &p, 1, &err);
    cf_config_free(parent);
    check_text(cf_get_text(c, "secret", err.message), "other", "derived");
    parent = c;
    c      = cf_derive(parent, "again", NULL, 0, &err);
    check_text(cf_get_text(c, "secret", err.message), "other", "and again");
    cf_config_free(c);
    cf_config_free(parent);
}

static void test_registering(void) {
    static const char* const bad[] = {"", "a.b", "Up", "a b", "up"};
    cf_error                 err   = CF_ERROR_INIT;
    size_t                   i;

    for (i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        cf_builder* b = builder("x", 0);

        check(!cf_builder_decoder(b, bad[i], undo, &seen, 0), bad[i]);
        check(cf_builder_create(b, &err) == NULL && err.code == CF_E_POLICY,
              "the builder holds it");
    }
    {
        cf_builder* b = builder("x", 0);
        check(!cf_builder_decoder(b, "none", NULL, NULL, 0), "no function");
        cf_builder_abort(b);
        b = builder("x", 0);
        check(!cf_builder_decoder(b, "flags", undo, NULL, 2u), "no such flag");
        cf_builder_abort(b);
    }
    check(!cf_builder_decoder(NULL, "up", undo, &seen, 0), "no builder");
}

int main(void) {
    test_values();
    test_refusals();
    test_room();
    test_shown();
    test_derived();
    test_registering();
    return cf_test_done();
}
