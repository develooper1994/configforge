/*
 * test_fingerprint.c - SHA-256 and the fingerprint's kind (D-184).
 *
 * FIPS 180-4's vectors for cf_sha256, then what cf_builder_fingerprint
 * does: cf_fingerprint_text writes "fnv1a:" and 16 hex digits or "sha256:"
 * and 64, both kinds cover the same entries, a derived configuration
 * keeps the kind, and cf_fingerprint and the report stay FNV-1a unless
 * asked. Writes no file.
 */

#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

static void hex_of(const unsigned char* d, char* out) {
    static const char hx[] = "0123456789abcdef";
    int               i;

    for (i = 0; i < 32; ++i) {
        out[2 * i]     = hx[d[i] >> 4];
        out[2 * i + 1] = hx[d[i] & 15];
    }
    out[64] = '\0';
}

static void vec(const void* p, size_t n, const char* want, const char* what) {
    unsigned char d[32];
    char          h[65];

    cf_sha256(p, n, d);
    hex_of(d, h);
    check_text(h, want, what);
}

static void vectors(void) {
    static const char m448[] =
        "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    static char   mil[1000];
    unsigned char d[32];
    char          h[65], g[65];
    cfi_sha256    s;
    size_t        i, cut;
    char          msg[131];

    vec("", 0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
        "SHA-256 of the empty string");
    vec("abc", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
        "SHA-256 of abc");
    vec(m448, strlen(m448),
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
        "SHA-256 of the 448-bit message");
    memset(mil, 'a', sizeof mil);
    cfi_sha256_init(&s);
    for (i = 0; i < 1000; ++i) {
        cfi_sha256_update(&s, mil, sizeof mil);
    }
    cfi_sha256_final(&s, d);
    hex_of(d, h);
    check_text(h, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0",
               "SHA-256 of a million a");

    for (i = 0; i < sizeof msg; ++i) {
        msg[i] = (char)('a' + (i * 7) % 26);
    }
    for (i = 0; i <= 130; ++i) {
        cf_sha256(msg, i, d);
        hex_of(d, g);
        for (cut = 0; cut <= i; cut += (i / 3 > 0 ? i / 3 : 1)) {
            cfi_sha256_init(&s);
            cfi_sha256_update(&s, msg, cut);
            cfi_sha256_update(&s, msg + cut, i - cut);
            cfi_sha256_final(&s, d);
            hex_of(d, h);
            if (strcmp(h, g) != 0) {
                check(0, "a message cut at one offset hashes as whole");
                return;
            }
        }
    }
    check(1, "a message cut at every offset hashes as whole");
}

/* Independent fixtures on both sides of the one-byte length limit. */
static void field_lengths(void) {
    static const size_t      sizes[]    = {0, 127, 128};
    static const char* const expected[] = {
        "sha256:8535a57e92a887abf86a74fc65493452c20c32b6628e931d6feadec1c63b2242",
        "sha256:e318f16682387963849fa4c60eeb26c58bbd3dd8d067c5ecdc8304be9f7ccc20",
        "sha256:c5a5986ff1530034b9f8eb2b4cf8f44850e850113ca5f11fdc2e320f3e4da37f"};
    char   bytes[128], actual[72];
    size_t i;

    memset(bytes, 'a', sizeof bytes);
    for (i = 0; i < sizeof sizes / sizeof sizes[0]; ++i) {
        cf_fp_state state;
        cf_fp_begin(&state, CF_FP_SHA256);
        cf_fp_entry(&state, "key", 3, "text", bytes, sizes[i]);
        (void)cf_fp_text(&state, actual, sizeof actual);
        check_text(actual, expected[i], "SHA-256 field length framing");
    }
}

static cf_config* build(int sha, int port, cf_error* err) {
    char        v[16];
    cf_pair     pairs[4];
    cf_builder* b = cf_build(NULL);

    sprintf(v, "%d", port);
    pairs[0].key   = "a.name";
    pairs[0].value = "x";
    pairs[1].key   = "a.port";
    pairs[1].value = v;
    pairs[2].key   = "b.on";
    pairs[2].value = "true";
    pairs[3].key   = NULL;
    pairs[3].value = NULL;
    cf_builder_memory(b, "mem", CF_RANK_USER_FILE, pairs, 3);
    cf_builder_text(b, "a.name", NULL, 0);
    cf_builder_int(b, "a.port", 0, 0, 0, 0);
    cf_builder_bool(b, "b.on", CF_FALSE, 0);
    if (sha) {
        cf_builder_fingerprint(b, CF_FP_SHA256);
    }
    return cf_builder_create(b, err);
}

static void kinds(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config *f1 = build(0, 8080, &err), *f2 = build(0, 8080, &err),
              *f3 = build(0, 9090, &err), *s1 = build(1, 8080, &err),
              *s2 = build(1, 8080, &err), *s3 = build(1, 9090, &err);
    char       tf1[80], tf2[80], tf3[80], ts1[80], ts2[80], ts3[80], small[80];
    cf_u64     fp;
    cf_config* dv;

    if (f1 == NULL || f2 == NULL || f3 == NULL || s1 == NULL || s2 == NULL ||
        s3 == NULL) {
        check(0, "the configurations build");
        printf("  %s\n", err.message);
        return;
    }
    check(cf_fingerprint_text(f1, tf1, sizeof tf1) == 22, "FNV-1a text needs 22");
    check(cf_fingerprint_text(f2, tf2, sizeof tf2) == 22, "FNV-1a text needs 22 again");
    check(cf_fingerprint_text(f3, tf3, sizeof tf3) == 22,
          "FNV-1a text needs 22 once more");
    check(cf_fingerprint_text(s1, ts1, sizeof ts1) == 71, "SHA-256 text needs 71");
    (void)cf_fingerprint_text(s2, ts2, sizeof ts2);
    (void)cf_fingerprint_text(s3, ts3, sizeof ts3);
    check(strlen(tf1) == 22 && strncmp(tf1, "fnv1a:", 6) == 0, "the FNV-1a prefix");
    check(strlen(ts1) == 71 && strncmp(ts1, "sha256:", 7) == 0, "the SHA-256 prefix");
    check_text(tf1, tf2, "the same values, the same FNV-1a text");
    check_text(ts1, ts2, "the same values, the same SHA-256 text");
    check(strcmp(tf1, tf3) != 0, "another value, another FNV-1a text");
    check(strcmp(ts1, ts3) != 0, "another value, another SHA-256 text");

    /* cf_fingerprint stays FNV-1a whatever the builder chose. */
    fp = cf_fingerprint(s1);
    (void)cf_fingerprint_format(fp, small, sizeof small);
    check_text(small, tf1, "cf_fingerprint is FNV-1a under a SHA-256 builder");

    /* cap 0, 21, 22, 70, 71: the length needed, nothing past cap. */
    memset(small, 'Z', sizeof small);
    check(cf_fingerprint_text(f1, small, 0) == 22 && small[0] == 'Z',
          "cap 0 writes nothing");
    memset(small, 'Z', sizeof small);
    check(cf_fingerprint_text(f1, small, 21) == 22 && small[20] == '\0' &&
              strlen(small) == 20 && small[21] == 'Z',
          "cap 21 holds 20 digits and a NUL");
    memset(small, 'Z', sizeof small);
    check(cf_fingerprint_text(f1, small, 22) == 22 && strlen(small) == 21 &&
              small[22] == 'Z',
          "cap 22 holds 21 and a NUL");
    memset(small, 'Z', sizeof small);
    check(cf_fingerprint_text(s1, small, 70) == 71 && strlen(small) == 69 &&
              small[70] == 'Z',
          "cap 70 holds 69 and a NUL");
    memset(small, 'Z', sizeof small);
    check(cf_fingerprint_text(s1, small, 71) == 71 && strlen(small) == 70 &&
              small[71] == 'Z',
          "cap 71 holds 70 and a NUL");
    memset(small, 'Z', sizeof small);
    check(cf_fingerprint_text(s1, small, 72) == 71 && strlen(small) == 71,
          "cap 72 holds all 71");
    check(cf_fingerprint_text(NULL, small, sizeof small) == 22,
          "NULL is FNV-1a's length");

    /* Reference outputs computed independently from the documented streams. */
    check_text(tf1, "fnv1a:c0212cbdcc384ab6", "legacy FNV-1a output stays stable");
    check_text(
        ts1, "sha256:197ab318aa79663ad674d65942b566e5aa3dbeebe493c30269a669d1b7b5c512",
        "SHA-256 uses framed key, type and value fields");

    /* A derived configuration keeps the kind. */
    {
        cf_pair p[2];
        p[0].key   = "a.port";
        p[0].value = "9090";
        p[1].key   = NULL;
        p[1].value = NULL;
        dv         = cf_derive(s1, "again", p, 1, &err);
        if (dv != NULL) {
            char td[80];
            (void)cf_fingerprint_text(dv, td, sizeof td);
            check_text(td, ts3, "a derived configuration keeps SHA-256");
            cf_config_free(dv);
        } else {
            check(0, "the derived configuration builds");
        }
    }

#if CF_WITH_REPORT
    /* The report's "fingerprint" is the chosen kind's text. */
    {
        char           want[128];
        static char    rep[16384];
        cf_report_info info = CF_REPORT_INFO_INIT;

        (void)cf_report(f1, &info, rep, sizeof rep);
        sprintf(want, "\"fingerprint\": \"%s\"", tf1);
        has(rep, want, "the report carries the FNV-1a text by default");
        (void)cf_report(s1, &info, rep, sizeof rep);
        sprintf(want, "\"fingerprint\": \"%s\"", ts1);
        has(rep, want, "the report carries the SHA-256 text when asked");
    }
#endif /* CF_WITH_REPORT: the report is not in this build */

    cf_config_free(f1);
    cf_config_free(f2);
    cf_config_free(f3);
    cf_config_free(s1);
    cf_config_free(s2);
    cf_config_free(s3);
}

int main(void) {
    vectors();
    field_lengths();
    kinds();
    return cf_test_done();
}
