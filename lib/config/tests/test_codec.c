/*
 * test_codec.c - a codec written outside the library (cf_kv_codec.h),
 * handed to one file, and registered on a builder (D-68) so that its
 * extension chooses it, its name finds it and cf_emit writes it.
 */

#include <configforge/configforge.h>

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "cf_kv_codec.h"
#include "cf_test.h"

/* ------------------------------------------------------------------ */

static void test_reads_through_it(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;
    static char ex[2048];

    check(spill("cf_codec.kv", "# written for a codec the library does not have\n"
                               "server.port: 9443\n"
                               "server.host: example.org\n"),
          "wrote a file in a foreign format");
    cf_builder_file_codec(b, "file", CF_RANK_USER_FILE, "cf_codec.kv", &kv_codec, 0);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cf_builder_text(b, "server.host", "0.0.0.0", 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, "a codec handed to the builder is used");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(cf_get_int(c, "server.port", 0) == 9443,
          "its text is typed by the definition, like any textual format");
    check(strcmp(cf_get_text(c, "server.host", ""), "example.org") == 0, "all of it");
    cf_explain(c, "server.port", ex, sizeof ex);
    has(ex, "cf_codec.kv:2:", "and the locations it reports reach explain()");
    cf_config_free(c);
}

static void test_the_contract_still_applies(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    check(spill("cf_codec.kv", "server.port: 99999\n"), "wrote an out-of-range value");
    cf_builder_file_codec(b, "file", CF_RANK_USER_FILE, "cf_codec.kv", &kv_codec, 0);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    c = cf_builder_create(b, &err);
    check(c == NULL, "a value from a foreign codec is validated like any other");
    has(err.source, "cf_codec.kv:1", "and the error names the place");
    cf_config_free(c);
}

/* The name of a table or a list explains what it holds. */
static void test_explain_held(void) {
    static const char doc[] = "{\"a\": {\"b\": [1, 2]}, \"ab\": 3}";
    cf_error          err   = CF_ERROR_INIT;
    cf_builder*       b     = cf_build(NULL);
    cf_config*        c;
    static char       ex[1024];
    static char       part[1024];
    size_t            whole, cap;

    if (!cf_has_feature("json")) {
        cf_builder_abort(b);
        return;
    }
    cf_builder_document(b, "a.json", CF_RANK_USER_FILE, doc, sizeof doc - 1, "json", 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, "a list in a table");
    whole = cf_explain(c, "a.b", ex, sizeof ex);
    check(whole == strlen(ex) && whole == cf_explain(c, "a.b", NULL, 0),
          "its length, with a buffer and without");
    has(ex, "a.b.0 = 1", "the first element");
    has(ex, "\n\na.b.1 = 2", "and the second, a blank line between");
    cf_explain(c, "a", part, sizeof part);
    check_text(part, ex, "the table over it holds the same");
    lacks(part, "ab = 3", "and not a key that only begins so");
    for (cap = 1; cap <= whole; ++cap) {
        memset(part, '!', sizeof part);
        if (cf_explain(c, "a.b", part, cap) != whole || strlen(part) != cap - 1 ||
            memcmp(part, ex, cap - 1) != 0 || part[cap] != '!') {
            break;
        }
    }
    check(cap == whole + 1, "cut anywhere, it is the beginning of the whole");
    whole = cf_explain(c, "a.c", ex, sizeof ex);
    check(whole == strlen(ex) && whole == cf_explain(c, "a.c", NULL, 0),
          "the length of the missing key's explanation");
    has(ex, "a.c: not defined and not given", "a key without a value is explained");
    check(cf_explain(c, "", ex, sizeof ex) == 0 && ex[0] == '\0',
          "and no name explains nothing");
    cf_config_free(c);
}

/* A reader that has a line and no file, as most of a program's own have. */
static cf_bool lines_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    cf_value v;
    cf_loc   at;

    (void)in;
    (void)err;
    at.file = NULL;
    at.line = 3;
    at.col  = 0;
    cf_value_text(&v, "99999", 5);
    return (out->begin_table(out->ctx, NULL, 0) &&
            out->scalar(out->ctx, "prot", 4, &v, CF_TRUE, &at) && out->end(out->ctx))
               ? CF_TRUE
               : CF_FALSE;
}

static void test_no_file(void) {
    static const cf_codec lines = {sizeof(cf_codec),
                                   "lines",
                                   NULL,
                                   CF_CODEC_READ,
                                   lines_decode,
                                   NULL,
                                   0,
                                   NULL,
                                   NULL,
                                   NULL,
                                   NULL};
    cf_error              err   = CF_ERROR_INIT;
    cf_builder*           b     = cf_build(NULL);
    cf_config*            c;

    cf_builder_file_codec(b, "file", CF_RANK_USER_FILE, "cf_codec.kv", &lines, 0);
    cf_builder_int(b, "port", 8080, 1, 65535, 0);
    cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    c = cf_builder_create(b, &err);
    check(c == NULL, "the key is not the contract's");
    check_text(err.source, "cf_codec.kv:3",
               "the file a reader left out is the document's, a column is not made up");
    has(err.message, "did you mean 'port'?", "and a short key swapped is suggested");
    cf_config_free(c);
}

static void test_without_it(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    /* The same file by extension: the library does not know ".kv", so the
       content decides (D-73); a file no format reads is refused, and the
       error says so rather than reading it as something else. */
    check(spill("cf_codec.kv", "no format reads this\n"), "wrote text no format reads");
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_codec.kv", NULL, 0);
    c = cf_builder_create(b, &err);
    check(c == NULL, "without the codec the format is unknown");
    has(err.message, "cannot tell the format", "and the error says so");
    cf_config_free(c);

    b = cf_build(NULL);
    cf_builder_file_codec(b, "file", CF_RANK_USER_FILE, "cf_codec.kv", NULL, 0);
    c = cf_builder_create(b, &err);
    check(c == NULL, "a missing codec is refused at construction");
    has(err.message, "no codec", "and named");
    cf_config_free(c);
}

/* Registered on the builder: the extension chooses it, a named format
   finds it, cf_config_codec and cf_emit know it, and a derived
   configuration keeps it. */
static void test_registered(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;
    cf_config*  d;
    static char out[1024];
    size_t      n;

    check(spill("cf_codec.kv", "server.port: 9443\n") &&
              spill("cf_codec.conf", "server.host: example.org\n"),
          "wrote two files in the foreign format");
    check(cf_builder_codec(b, &kv_codec), "a codec is registered on the builder");
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_codec.kv", NULL, 0);
    cf_builder_file(b, "named", CF_RANK_SYS_FILE, "cf_codec.conf", "kv", 0);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cf_builder_text(b, "server.host", "0.0.0.0", 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, "its extension chooses it, and its name finds it");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(cf_get_int(c, "server.port", 0) == 9443, "the .kv file is read through it");
    check_text(cf_get_text(c, "server.host", ""), "example.org",
               "and the .conf file it was named for, ahead of INI's extension");
    check(cf_config_codec(c, "kv") == &kv_codec, "the configuration knows it by name");
    check(cf_config_codec(c, "nonsense") == NULL, "and no codec it was not given");
#if CF_WITH_JSON
    check(cf_config_codec(c, "json") == cf_codec_by_name("json"),
          "and the built-in ones still");
#endif
#if CF_WITH_EMIT
    n = cf_emit(c, "kv", CF_EMIT_ALL, 0, out, sizeof out, &err);
    check(n > 0, "cf_emit writes through it");
    has(out, "server.port: 9443\n", "line by line");
    has(out, "server.host: example.org\n", "every key");
#else
    (void)n;
    (void)out;
#endif
    d = cf_derive(c, "override", NULL, 0, &err);
    check(d != NULL && cf_config_codec(d, "kv") == &kv_codec,
          "a derived configuration keeps the codecs");
    cf_config_free(d);
    cf_config_free(c);
    remove("cf_codec.conf");
}

/* A codec of the program's own that is called as a built-in one is asked for by that
   name, and what the built-in one cannot hold is not refused in its place. */
static void test_named_as_a_built_in(void) {
#if CF_WITH_EMIT
    static char out[1024];
    cf_error    err  = CF_ERROR_INIT;
    cf_codec    mine = kv_codec;
    cf_builder* b    = cf_build(NULL);
    cf_config*  c;

    mine.name = "csv";
    check(cf_builder_codec(b, &mine), "a codec of the program's own, called csv");
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, "a configuration with it");
    if (c == NULL) {
        return;
    }
    check(cf_emit(c, "csv", CF_EMIT_ALL, 0, out, sizeof out, &err) > 0,
          "is written through it");
    has(out, "server.port: 8080\n", "in its own syntax");
    cf_config_free(c);
#if CF_WITH_CSV
    c = cf_builder_create(cf_build(NULL), &err);
    check(c != NULL && cf_emit(c, "CSV", CF_EMIT_ALL, 0, out, sizeof out, &err) == 0,
          "the built-in one holds no configuration, by any spelling");
    has(err.message, "one list of tables", "and says so");
    cf_config_free(c);
#endif
#endif
}

/* The conflicts a registry for the whole process could not show. */
static void test_registered_refusals(void) {
    static const cf_codec nameless = {sizeof(cf_codec),
                                      "",
                                      ".x",
                                      CF_CODEC_READ,
                                      kv_decode,
                                      NULL,
                                      0,
                                      NULL,
                                      NULL,
                                      NULL,
                                      NULL};
    static const cf_codec mute     = {
        sizeof(cf_codec), "mute", ".m", 0, NULL, NULL, 0, NULL, NULL, NULL, NULL};
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    check(cf_builder_codec(b, &kv_codec), "the first codec called kv");
    check(!cf_builder_codec(b, &kv_codec), "a second one by that name is refused");
    c = cf_builder_create(b, &err);
    check(c == NULL, "and the builder does not build");
    has(err.message, "already has a codec called 'kv'", "and says why");
    cf_config_free(c);

    b = cf_build(NULL);
    check(!cf_builder_codec(b, &nameless), "a codec without a name is refused");
    cf_builder_abort(b);
    b = cf_build(NULL);
    check(!cf_builder_codec(b, &mute), "and one that can neither read nor write");
    cf_builder_abort(b);
    b = cf_build(NULL);
    check(!cf_builder_codec(b, NULL), "and none at all");
    cf_builder_abort(b);
}

#if CF_WITH_DIR
/* A directory's files are chosen by the same codecs. */
static void test_registered_dir(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    remove("cf_codec.d/a.kvs"); /* a run that was stopped may leave it */
    check(spill("cf_codec.d/10-base.kv", "server.port: 9000\n"),
          "a .kv file in a drop-in directory");
    cf_builder_codec(b, &kv_codec);
    cf_builder_dir(b, "conf.d", CF_RANK_USER_FILE, "cf_codec.d", NULL, 0);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_get_int(c, "server.port", 0) == 9000,
          "is read through the builder's codec");
    if (c == NULL) {
        printf("  %s\n", err.message);
    }
    cf_config_free(c);
    remove("cf_codec.d/10-base.kv");
}
#endif

/* ------------------------------------------------------------------ *
 * A codec that carries its own data (D-92): cf_kv_self_codec reads
 * through decode_self and puts its data, "self", before every key.
 * ------------------------------------------------------------------ */

/* The text of `key`, defined as text, in a configuration built from `b`;
   "" when it was refused or none was read. The configuration is freed. */
static const char* self_text(cf_builder* b, const char* key) {
    static char out[64];
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c;

    cf_builder_text(b, key, "", 0);
    c      = cf_builder_create(b, &err);
    out[0] = '\0';
    if (c == NULL) {
        printf("  %s\n", err.message);
        return out;
    }
    strncpy(out, cf_get_text(c, key, ""), sizeof out - 1);
    out[sizeof out - 1] = '\0';
    cf_config_free(c);
    return out;
}

static void test_self_file(void) {
    cf_builder* b = cf_build(NULL);

    check(spill("cf_self.kvs", "port: 9443\n"), "wrote a .kvs file");
    check(cf_builder_codec(b, &cf_kv_self_codec),
          "a codec with only decode_self registers");
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_self.kvs", NULL, 0);
    check_text(self_text(b, "self.port"), "9443", "a file is read through decode_self");
    remove("cf_self.kvs");
}

static void test_self_document(void) {
    cf_builder* b = cf_build(NULL);

    cf_builder_codec(b, &cf_kv_self_codec);
    cf_builder_document(b, "doc", CF_RANK_USER_FILE, "port: 1\n", 8, "kvs", 0);
    check_text(self_text(b, "self.port"), "1", "and so is a document named for it");
}

#if CF_WITH_DIR
static void test_self_dir(void) {
    cf_builder* b = cf_build(NULL);

    remove("cf_codec.d/10-base.kv");
    check(spill("cf_codec.d/a.kvs", "x: 1\n"), "a .kvs file in a drop-in directory");
    cf_builder_codec(b, &cf_kv_self_codec);
    cf_builder_dir(b, "conf.d", CF_RANK_USER_FILE, "cf_codec.d", NULL, 0);
    check_text(self_text(b, "self.x"), "1", "and a directory's file");
    remove("cf_codec.d/a.kvs");
}
#endif

/* Named only: never taken from content, where a copy without the flag,
   a builder's own codec, is taken first (D-73). */
static void test_named_only(void) {
    cf_codec    plain = cf_kv_self_codec;
    cf_builder* b     = cf_build(NULL);

    check(spill("cf_self_plain", "port: 9443\n"), "wrote a file with no extension");
    cf_builder_codec(b, &cf_kv_self_codec);
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_self_plain", NULL, CF_OPTIONAL);
    check_text(self_text(b, "self.port"), "",
               "a named-only codec is not chosen from content");

    plain.name       = "kvs2";
    plain.extensions = ".kvs2";
    plain.caps       = CF_CODEC_READ;
    b                = cf_build(NULL);
    cf_builder_codec(b, &plain);
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_self_plain", NULL, CF_OPTIONAL);
    check_text(self_text(b, "self.port"), "9443", "and the same codec without it is");
    remove("cf_self_plain");
}

/* A codec compiled against 1.4, before decode_self: 1.0's size is still
   taken, and it reads through decode. */
static void test_old_size(void) {
    cf_codec    old = kv_codec;
    cf_builder* b   = cf_build(NULL);

    old.size = offsetof(cf_codec, decode_self);
    check(cf_builder_codec(b, &old), "a codec of 1.0's size is accepted");
    cf_builder_document(b, "doc", CF_RANK_USER_FILE, "server.port: 2\n", 15, "kv", 0);
    check_text(self_text(b, "server.port"), "2", "and reads through decode");
}

static void test_no_reader(void) {
    cf_codec none = kv_codec;
    cf_error err  = CF_ERROR_INIT;
    cf_blob  in;

    none.decode = NULL;
    cf_blob_mem(&in, "a: 1\n", 5, "bytes");
    check(!cf_codec_can_read(&none), "a codec with neither decoder does not read");
    check(!cf_codec_decode(&none, &in, NULL, &err), "and refuses to");
    has(err.message, "can be written but not read", "saying so");
}

int main(void) {
    test_reads_through_it();
    test_the_contract_still_applies();
    test_no_file();
    test_explain_held();
    test_without_it();
    test_registered();
    test_named_as_a_built_in();
    test_registered_refusals();
#if CF_WITH_DIR
    if (cf_platform_has_dir_list()) {
        test_registered_dir();
    } else {
        puts("skipped: no directory listing");
    }
#endif
    test_self_file();
    test_self_document();
#if CF_WITH_DIR
    if (cf_platform_has_dir_list()) {
        test_self_dir();
    } else {
        puts("skipped: no directory listing");
    }
#endif
    test_named_only();
    test_old_size();
    test_no_reader();
    remove("cf_codec.kv");
    return cf_test_done();
}
