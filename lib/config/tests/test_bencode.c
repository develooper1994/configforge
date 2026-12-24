/*
 * test_bencode.c - Bencode (BEP 3, D-142), read: the document's own examples, a
 * torrent's shape, the numbers' one spelling, the places and the refusals by name.
 */

#include <configforge/cf_serialize.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_BENCODE

static cf_config* read_n(const char* p, size_t n, cf_error* err) {
    cf_builder* b = cf_build(NULL);

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, p, n, "bencode", 0);
    return cf_builder_create(b, err);
}

static cf_config* reads(const char* text) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = read_n(text, strlen(text), &err);

    check(c != NULL, err.message);
    cf_error_clear(&err);
    return c;
}

static void refused_n(const char* p, size_t n, const char* words) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = read_n(p, n, &err);

    check(c == NULL, words);
    has(err.message, words, words);
    cf_config_free(c);
    cf_error_clear(&err);
}

static void refused(const char* text, const char* words) {
    refused_n(text, strlen(text), words);
}

/* BEP 3's own, a lone value put in a dictionary. */
static void test_examples(void) {
    cf_config* c = reads("d1:a4:spam1:bi3e1:ci-3e1:di0ee");

    if (c != NULL) {
        check_text(cf_get_text(c, "a", ""), "spam", "4:spam");
        check(cf_get_int(c, "b", 0) == 3 && cf_get_int(c, "c", 0) == -3 &&
                  cf_get_int(c, "d", 1) == 0,
              "i3e, i-3e, i0e");
    }
    cf_config_free(c);
    c = reads("d1:vl4:spam4:eggsee");
    if (c != NULL) {
        check_text(cf_get_text(c, "v.0", ""), "spam", "l4:spam4:eggse, its first");
        check_text(cf_get_text(c, "v.1", ""), "eggs", "and its second");
    }
    cf_config_free(c);
    c = reads("d3:cow3:moo4:spam4:eggse");
    if (c != NULL) {
        check_text(cf_get_text(c, "cow", ""), "moo", "cow");
        check_text(cf_get_text(c, "spam", ""), "eggs", "spam");
    }
    cf_config_free(c);
    c = reads("d4:spaml1:a1:bee");
    if (c != NULL) {
        check_text(cf_get_text(c, "spam.1", ""), "b", "a list in a dictionary");
    }
    cf_config_free(c);
    c = reads("de");
    check(c != NULL, "an empty dictionary");
    cf_config_free(c);
}

static void test_values(void) {
    static char ex[256];
    cf_config*  c = reads("d1:zi1e1:a0:1:kd1:xi1ee1:zi2e5:leasti-9223372036854775808e"
                          "4:mosti9223372036854775807e2:llllelee2:t1l4:true2:12ee");

    if (c == NULL) {
        return;
    }
    check(cf_get_int(c, "z", 0) == 2, "keys out of order; the later of two wins");
    check_text(cf_get_text(c, "a", "x"), "", "an empty string");
    check(cf_get_int(c, "k.x", 0) == 1, "a dictionary in one");
    check(cf_get_int(c, "least", 0) == CF_I64_MIN, "the least integer");
    check(cf_get_int(c, "most", 0) == CF_I64_MAX, "and the greatest");
    check_text(cf_get_text(c, "t1.0", ""), "true",
               "a string is text, whatever it says");
    cf_explain(c, "a", ex, sizeof ex);
    has(ex, "doc, byte 10", "a value is placed by its first byte");
    cf_config_free(c);
}

/* A torrent has the hashes of its pieces, bytes that are no text. */
static void test_torrent(void) {
    static const char head[] =
        "d8:announce35:http://tracker.example.org/announce7:comment5:notes"
        "4:infod6:lengthi20000e4:name9:notes.txt";
    char        doc[256];
    char        path[] = "cf_test_small.torrent";
    size_t      n      = sizeof head - 1u;
    cf_builder* b;
    cf_config*  c;
    cf_error    err = CF_ERROR_INIT;

    memcpy(doc, head, n);
    memcpy(doc + n, "ee", 2u);
    spill_n(path, doc, n + 2u);
    b = cf_build(NULL);
    cf_builder_file(b, "torrent", CF_RANK_USER_FILE, path, NULL, 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, err.message);
    if (c != NULL) {
        check_text(cf_get_text(c, "info.name", ""), "notes.txt", "by its extension");
        check(cf_get_int(c, "info.length", 0) == 20000, "and its length");
    }
    cf_config_free(c);
    remove(path);
    memcpy(doc + n,
           "6:pieces4:\xde\xad\xbe\xef"
           "ee",
           16u);
    refused_n(doc, n + 16u, "a string that is not UTF-8");
    /* A name with a space is no key of a configuration, in every format. */
    refused("d13:creation datei1700000000ee", "'creation date' is not a valid key");
}

static void test_refusals(void) {
    static char deep[CF_MAX_DEPTH * 5 + 8];
    size_t      n = 0;
    int         i;

    refused("", "the document is empty");
    refused("i3e",
            "a configuration is a dictionary at the top, and this begins with 'i'");
    refused("l1:ae", "begins with 'l'");
    refused("\n", "begins with of byte 10");
    refused("d1:ai-0ee", "byte 4: a number that is not canonical, a negative zero");
    refused("d1:ai03ee", "a number that is not canonical, with a leading zero");
    refused("d1:ai00ee", "with a leading zero");
    refused("d1:ai-01ee", "with a leading zero");
    refused("d02:abi1ee", "byte 1: a number that is not canonical");
    refused("d1:aiee", "an integer without digits, but with 'e'");
    refused("d1:ai-ee", "an integer without digits, but with 'e'");
    refused("d1:ai+1ee", "an integer without digits, but with '+'");
    refused("d1:ai1.5ee", "an integer that ends with '.'");
    refused("d1:ai9223372036854775808ee", "an integer past 64 bits signed");
    refused("d1:ai-9223372036854775809ee", "an integer past 64 bits signed");
    refused("d1:ai18446744073709551616ee", "a number past 64 bits");
    refused("d1:a18446744073709551616:", "a number past 64 bits");
    refused("d1:a18446744073709551615:", "a length of 18446744073709551615 bytes");
    refused("d1:a9:spame", "a length of 9 bytes, 5 bytes are left");
    refused("d1:a4spam", "a string's length that ends with 's'");
    refused("d1:ax", "a value that begins with 'x'");
    refused("d1:a-1:e", "a value that begins with '-'");
    refused("di1e1:ae", "a dictionary's key is a string, and this begins with 'i'");
    refused("d1:ae", "byte 4: a dictionary with a key and no value");
    refused("d1:a1:bee", "data after the document");
    refused("d1:a1:be\n", "data after the document");
    refused("d", "the document ends inside a value");
    refused("d1:a", "the document ends inside a value");
    refused("d1:ai1", "the document ends inside a value");
    refused("d1:al", "the document ends inside a value");
    for (i = 1; i < CF_MAX_DEPTH; ++i) {
        memcpy(deep + n, "d1:a", 4u);
        n += 4u;
    }
    memcpy(deep + n, "de", 3u);
    {
        cf_error   err = CF_ERROR_INIT;
        cf_config* c;

        n += 2u;
        for (i = 1; i < CF_MAX_DEPTH; ++i) {
            deep[n++] = 'e';
        }
        c = read_n(deep, n, &err);
        check(c != NULL, err.message);
        cf_config_free(c);
        cf_error_clear(&err);
    }
    n = 0;
    for (i = 0; i < CF_MAX_DEPTH; ++i) {
        memcpy(deep + n, "d1:a", 4u);
        n += 4u;
    }
    deep[n++] = 'd';
    refused_n(deep, n, "nests deeper than");
}

static void test_not_written(void) {
#if CF_WITH_EMIT
    char       buf[64];
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = reads("d1:ai1ee");

    check(cf_emit(c, "bencode", CF_EMIT_ALL, 0, buf, sizeof buf, &err) == 0,
          "Bencode is not written");
    has(err.message, "bencode", "and that is said");
    cf_config_free(c);
    cf_error_clear(&err);
#endif
}

int main(void) {
    test_examples();
    test_values();
    test_torrent();
    test_refusals();
    test_not_written();
    return cf_test_done();
}

#else /* !CF_WITH_BENCODE */

int main(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, "de", 2, "bencode", 0);
    c = cf_builder_create(b, &err);
    check(c == NULL, "a build without Bencode refuses it");
    has(err.message, "CF_WITH_BENCODE", "by the option's name");
    cf_config_free(c);
    cf_error_clear(&err);
    return cf_test_done();
}

#endif
