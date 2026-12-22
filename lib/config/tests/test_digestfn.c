/*
 * test_digestfn.c - a fingerprint by the program's own function (D-185).
 *
 * cf_builder_digest_fn with a function simple enough to redo by hand (each
 * byte XORed into eight): the bytes it is given are SHA-256's stream, the
 * report carries its name, it runs at create and nowhere else, a derived
 * configuration keeps it, and every bad function is refused.
 */

#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

typedef struct xor8 {
    unsigned char d[64];
    size_t        at;
    size_t        len;
    int           inits;
    int           finals;
} xor8;

static void xor8_init(void* ctx) {
    xor8* x = (xor8*)ctx;

    memset(x->d, 0, sizeof x->d);
    x->at = 0;
    ++x->inits;
}

static void xor8_update(void* ctx, const void* p, size_t n) {
    xor8*                x = (xor8*)ctx;
    const unsigned char* s = (const unsigned char*)p;
    size_t               i;

    for (i = 0; i < n; ++i) {
        x->d[x->at % x->len] = (unsigned char)(x->d[x->at % x->len] ^ s[i]);
        ++x->at;
    }
}

static void xor8_final(void* ctx, unsigned char* out) {
    xor8* x = (xor8*)ctx;

    memcpy(out, x->d, x->len);
    ++x->finals;
}

static void own(cf_digest_fn* fn, xor8* x, const char* name, size_t len) {
    memset(x, 0, sizeof *x);
    x->len      = len;
    fn->size    = sizeof *fn;
    fn->name    = name;
    fn->out_len = len;
    fn->init    = xor8_init;
    fn->update  = xor8_update;
    fn->final   = xor8_final;
    fn->ctx     = x;
}

static cf_builder* recipe(int port) {
    static char    v[16]; /* a memory source keeps the pointers */
    static cf_pair p[2];
    cf_builder*    b = cf_build(NULL);

    sprintf(v, "%d", port);
    p[0].key   = "a.name";
    p[0].value = "x";
    p[1].key   = "a.port";
    p[1].value = v;
    cf_builder_memory(b, "mem", CF_RANK_USER_FILE, p, 2);
    cf_builder_text(b, "a.name", NULL, 0);
    cf_builder_int(b, "a.port", 0, 0, 0, 0);
    return b;
}

/* D-184's stream for a.name = x and a.port = 8080, written out. */
static void by_hand(char* out) {
    static const char hx[]     = "0123456789abcdef";
    static const char stream[] = "ConfigForge/fingerprint/sha256/v1"
                                 "\006a.name\004text\001x"
                                 "\006a.port\003int\004"
                                 "8080";
    unsigned char     d[8];
    size_t            i;

    memset(d, 0, sizeof d);
    for (i = 0; i + 1u < sizeof stream; ++i) {
        d[i % 8u] = (unsigned char)(d[i % 8u] ^ (unsigned char)stream[i]);
    }
    strcpy(out, "xor8:");
    for (i = 0; i < 8u; ++i) {
        out[5u + (2u * i)] = hx[d[i] >> 4];
        out[6u + (2u * i)] = hx[d[i] & 15u];
    }
    out[21] = '\0';
}

static void text_and_calls(void) {
    static xor8  x;
    cf_digest_fn fn;
    cf_error     err     = CF_ERROR_INIT;
    char         name[8] = "xor8";
    char         want[24], got[160];
    cf_builder*  b = recipe(8080);
    cf_config *  c, *d;
    cf_pair      p[1];

    own(&fn, &x, name, 8);
    check(cf_builder_digest_fn(b, &fn), "a function of the program's own is taken");
    memset(name, 'Z', sizeof name - 1u); /* the name and the struct are copied */
    memset(&fn, 0, sizeof fn);
    c = cf_builder_create(b, &err);
    check(c != NULL, err.message);
    if (c == NULL) {
        return;
    }
    check(x.inits == 1 && x.finals == 1, "it runs once at create");
    by_hand(want);
    check(cf_fingerprint_text(c, got, sizeof got) == 21, "the length needed is 21");
    check_text(got, want, "it is given SHA-256's bytes");
    memset(got, 'Z', sizeof got);
    check(cf_fingerprint_text(c, got, 21) == 21 && strlen(got) == 20 && got[21] == 'Z',
          "cap 21 holds 20 and a NUL");
    got[0] = 'Z';
    check(cf_fingerprint_text(c, got, 0) == 21 && got[0] == 'Z',
          "cap 0 writes nothing");
    (void)cf_fingerprint_format(cf_fingerprint(c), got, sizeof got);
    check(strncmp(got, "fnv1a:", 6) == 0, "cf_fingerprint stays FNV-1a");
#if CF_WITH_REPORT
    {
        static char    rep[16384];
        char           field[64];
        cf_report_info info = CF_REPORT_INFO_INIT;

        (void)cf_report(c, &info, rep, sizeof rep);
        sprintf(field, "\"fingerprint\": \"%s\"", want);
        has(rep, field, "the report carries the name and the digits");
    }
#endif
    check(x.inits == 1, "and never when it is read");

    p[0].key   = "a.port";
    p[0].value = "8081";
    d          = cf_derive(c, "ui", p, 1, &err);
    cf_config_free(c); /* the derived one points at nothing in it */
    check(d != NULL && x.inits == 2 && x.finals == 2, "it runs once for a derivation");
    if (d != NULL) {
        (void)cf_fingerprint_text(d, got, sizeof got);
        check(strncmp(got, "xor8:", 5) == 0 && strcmp(got, want) != 0,
              "which keeps the function and gives another digest");
        cf_config_free(d);
    }
}

static void longest(void) {
    static xor8  x;
    cf_digest_fn fn;
    cf_error     err = CF_ERROR_INIT;
    char         got[160];
    cf_builder*  b = recipe(1);
    cf_config*   c;

    own(&fn, &x, "abcdefghij-01289", 64);
    check(cf_builder_digest_fn(b, &fn), "sixteen letters and 64 bytes are taken");
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_fingerprint_text(c, got, sizeof got) == 145 &&
              strlen(got) == 145 && got[16] == ':',
          "145 characters at most");
    cf_config_free(c);
}

/* One refusal: the builder holds it, and create reports it. */
static void refused(const cf_digest_fn* fn, const char* what) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = recipe(1);
    cf_config*  c;

    check(!cf_builder_digest_fn(b, fn), what);
    c = cf_builder_create(b, &err);
    check(c == NULL && err.code == CF_E_POLICY, what);
    cf_config_free(c);
}

static void refusals(void) {
    static const char* const names[] = {
        "", "Xor8", "xor 8", "xor:8", "fnv1a", "sip24", "sha256", "abcdefghijklmnopq"};
    static xor8  x;
    cf_digest_fn fn;
    cf_error     err = CF_ERROR_INIT;
    cf_builder*  b;
    size_t       i;

    for (i = 0; i < sizeof names / sizeof names[0]; ++i) {
        own(&fn, &x, names[i], 8);
        refused(&fn, "a name out of its class, or the library's own");
    }
    own(&fn, &x, NULL, 8);
    refused(&fn, "no name");
    own(&fn, &x, "xor8", 7);
    refused(&fn, "seven bytes");
    own(&fn, &x, "xor8", 65);
    refused(&fn, "65 bytes");
    own(&fn, &x, "xor8", 8);
    fn.size = sizeof fn - 1u;
    refused(&fn, "a size that is not the struct's");
    own(&fn, &x, "xor8", 8);
    fn.init = NULL;
    refused(&fn, "no init");
    own(&fn, &x, "xor8", 8);
    fn.update = NULL;
    refused(&fn, "no update");
    own(&fn, &x, "xor8", 8);
    fn.final = NULL;
    refused(&fn, "no final");
    refused(NULL, "no function");
    own(&fn, &x, "xor8", 8);
    check(!cf_builder_digest_fn(NULL, &fn), "no builder");

    b = recipe(1);
    check(cf_builder_fingerprint(b, CF_FP_SHA256), "SHA-256 is asked for");
    check(!cf_builder_digest_fn(b, &fn), "then a function is one kind too many");
    check(cf_builder_create(b, &err) == NULL && err.code == CF_E_POLICY,
          "and create says so");
    cf_error_clear(&err);
    b = recipe(1);
    check(cf_builder_digest_fn(b, &fn), "a function first");
    check(!cf_builder_fingerprint(b, CF_FP_SHA256), "then SHA-256 is one too many");
    check(cf_builder_create(b, &err) == NULL && err.code == CF_E_POLICY,
          "and create says so again");
    check(x.inits == 0, "no refused function ever ran");
}

int main(void) {
    text_and_calls();
    longest();
    refusals();
    return cf_test_done();
}
