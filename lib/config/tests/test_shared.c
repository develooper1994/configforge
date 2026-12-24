/*
 * test_shared.c - strings that a document has once and names again by a number: what
 * they make is bounded by the reader itself (cfi_bin_share), so that a tree, which has
 * no bound of its own, is not made of a few bytes. The bound is that of a
 * configuration (D-82): 64 times the document and 1 MiB.
 */

#include <configforge/cf_dom.h>
#include <configforge/cf_serialize.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_DOM && (CF_WITH_SMILE || CF_WITH_ION || CF_WITH_AVRO)

#define NAME 9000u /* the bytes of the string that is shared */

static char   g_doc[40000];
static size_t g_len;

static void put(const char* p, size_t n) {
    memcpy(g_doc + g_len, p, n);
    g_len += n;
}

#define PUT(text) put(text, sizeof(text) - 1u)

static void fill(char c, size_t n) {
    memset(g_doc + g_len, c, n);
    g_len += n;
}

/* The document as a tree: refused by its reader when `words` is not NULL. */
static void tree(const char* codec, const char* words) {
    cf_error err = CF_ERROR_INIT;
    cf_blob  in;
    cf_dom*  dom;

    cf_blob_mem(&in, g_doc, g_len, "doc");
    dom = cf_dom_read(cf_codec_by_name(codec), &in, NULL, &err);
    if (words == NULL) {
        check(dom != NULL, err.message);
    } else {
        check(dom == NULL, codec);
        has(err.message, words, codec);
    }
    cf_dom_free(dom);
    cf_error_clear(&err);
}

#define TOO_MANY "strings shared to more bytes than"

#if CF_WITH_SMILE
/* A list of objects, each of one member, whose name is a reference. */
static void smile(size_t times) {
    size_t i;

    g_len = 0;
    PUT(":)\n\1\xFA\x80\x61\xF8\xFA\x34");
    fill('n', NAME);
    PUT("\xFC\x21\xFB");
    for (i = 0; i < times; ++i) {
        PUT("\xFA\x41\x21\xFB");
    }
    PUT("\xF9\xFB");
}
#endif

#if CF_WITH_ION
/* A list of symbols, of a table of one: {name: [$10, $10, ...]}. */
static void ion(size_t times) {
    const size_t list = 2u * times;
    size_t       i;

    g_len = 0;
    PUT("\xE0\1\0\xEA");
    /* $ion_symbol_table::{symbols: ["n..."]}, each length in two bytes of seven bits */
    PUT("\xEE\x46\xB4\x81\x83\xDE\x46\xAF\x87\xBE\x46\xAB\x8E\x46\xA8");
    fill('n', NAME);
    PUT("\xDE");
    g_doc[g_len++] = (char)(unsigned char)((list + 4u) >> 7);
    g_doc[g_len++] = (char)(unsigned char)(0x80u | ((list + 4u) & 0x7Fu));
    PUT("\x84\xBE");
    g_doc[g_len++] = (char)(unsigned char)(list >> 7);
    g_doc[g_len++] = (char)(unsigned char)(0x80u | (list & 0x7Fu));
    for (i = 0; i < times; ++i) {
        PUT("\x71\x0A");
    }
}
#endif

#if CF_WITH_AVRO
/* A list of an enum of one symbol; or of a record of one null and one int. */
static void avro(const char* before, const char* after, size_t times) {
    const size_t schema = strlen(before) + NAME + strlen(after);

    g_len = 0;
    PUT("Obj\1\2\x16"
        "avro.schema");
    g_doc[g_len++] = (char)(unsigned char)(0x80u | ((2u * schema) & 0x7Fu));
    g_doc[g_len++] = (char)(unsigned char)(0x80u | (((2u * schema) >> 7) & 0x7Fu));
    g_doc[g_len++] = (char)(unsigned char)((2u * schema) >> 14);
    put(before, strlen(before));
    fill('n', NAME);
    put(after, strlen(after));
    PUT("\0");
    fill('s', 16u);
    /* a block of one record: a list of `times` items of a byte, and its end */
    g_doc[g_len++] = 2;
    g_doc[g_len++] = (char)(unsigned char)(0x80u | ((2u * (times + 3u)) & 0x7Fu));
    g_doc[g_len++] = (char)(unsigned char)((2u * (times + 3u)) >> 7);
    g_doc[g_len++] = (char)(unsigned char)(0x80u | ((2u * times) & 0x7Fu));
    g_doc[g_len++] = (char)(unsigned char)((2u * times) >> 7);
    fill('\0', times);
    PUT("\0");
    fill('s', 16u);
}
#endif

int main(void) {
#if CF_WITH_SMILE
    smile(100u);
    tree("smile", NULL);
    smile(2000u);
    tree("smile", TOO_MANY);
#endif
#if CF_WITH_ION
    ion(100u);
    tree("ion", NULL);
    ion(2000u);
    tree("ion", TOO_MANY);
#endif
#if CF_WITH_AVRO
    avro("{\"type\":\"record\",\"name\":\"R\",\"fields\":[{\"name\":\"a\",\"type\":"
         "{\"type\":\"array\",\"items\":{\"type\":\"enum\",\"name\":\"E\",\"symbols\":"
         "[\"",
         "\"]}}}]}", 100u);
    tree("avro", NULL);
    avro("{\"type\":\"record\",\"name\":\"R\",\"fields\":[{\"name\":\"a\",\"type\":"
         "{\"type\":\"array\",\"items\":{\"type\":\"enum\",\"name\":\"E\",\"symbols\":"
         "[\"",
         "\"]}}}]}", 2000u);
    tree("avro", TOO_MANY);
    avro("{\"type\":\"record\",\"name\":\"R\",\"fields\":[{\"name\":\"a\",\"type\":"
         "{\"type\":\"array\",\"items\":{\"type\":\"record\",\"name\":\"I\",\"fields\":"
         "[{\"name\":\"",
         "\",\"type\":\"int\"}]}}}]}", 2000u);
    tree("avro", TOO_MANY);
#endif
    return cf_test_done();
}

#else

int main(void) {
    check(1, "a build with no such format, or no tree");
    return cf_test_done();
}

#endif
