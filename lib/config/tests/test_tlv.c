/*
 * test_tlv.c - TLV by a layout the program gives (D-93): a layout's
 * checks, a flat document read through the codec made of it, each value
 * placed by the byte its tag starts at, and the refusals by name. Every
 * document is written here from the layout; no device's bytes are kept.
 */

#include <configforge/cf_serialize.h>
#include <configforge/configforge.h>

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#define FILE_NAME "cf_tlv_test.bin"

/* One cf_error for the whole test, made fresh for each use: kept off the
   frames, which -O3 inlines into main past the stack budget, as the
   documents are kept static. */
static cf_error* fresh_error(void) {
    static const cf_error fresh = CF_ERROR_INIT;
    static cf_error       err;

    err = fresh;
    return &err;
}

#if CF_WITH_TLV

/* A device's layout: two-byte tags and lengths, little-endian, ending at
   FFFF. Its tags in ascending order. */
static const cf_tlv_tag dev_tags[] = {
    {0x0001, "name", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {0x0002, "net.port", CF_TLV_UINT, 2, 0, 0, NULL, 0, NULL},
    {0x0003, "net.dhcp", CF_TLV_BOOL, 1, 0, 0, NULL, 0, NULL},
    {0x0004, "offset", CF_TLV_INT, 4, CF_TLV_BIG, 0, NULL, 0, NULL},
#if CF_WITH_REAL
    {0x0005, "gain", CF_TLV_REAL, 4, 0, 0, NULL, 0, NULL},
#endif
    {0x0010, NULL, CF_TLV_RECORD, 12, 0, CF_TLV_SKIP, NULL, 0, NULL},
    {0x0011, NULL, CF_TLV_RECORD, 8, 0, 0, NULL, 0, NULL}};

static cf_tlv_layout dev_layout(void) {
    cf_tlv_layout l = CF_TLV_LAYOUT_INIT;

    l.name         = "devcfg";
    l.tag_width    = 2;
    l.length_width = 2;
    l.order        = CF_TLV_LITTLE;
    l.flags        = CF_TLV_END;
    l.end_tag      = 0xFFFFu;
    l.tags         = dev_tags;
    l.ntags        = sizeof dev_tags / sizeof dev_tags[0];
    return l;
}

/* One element: the tag and the length little-endian, then the value. */
static void put(unsigned char* doc, size_t* n, cf_u32 tag, const void* value,
                size_t len) {
    doc[(*n)++] = (unsigned char)(tag & 0xFFu);
    doc[(*n)++] = (unsigned char)((tag >> 8) & 0xFFu);
    doc[(*n)++] = (unsigned char)(len & 0xFFu);
    doc[(*n)++] = (unsigned char)((len >> 8) & 0xFFu);
    if (len > 0) {
        memcpy(doc + *n, value, len);
    }
    *n += len;
}

static void put_end(unsigned char* doc, size_t* n) {
    doc[(*n)++] = 0xFF;
    doc[(*n)++] = 0xFF;
}

/* The document every reading test starts from. */
static size_t dev_document(unsigned char* doc) {
    static const unsigned char name[]   = {'u', 'n', 'i', 't', '-', '7', 0, 0};
    static const unsigned char port[]   = {0x90, 0x01};
    static const unsigned char dhcp[]   = {0x01};
    static const unsigned char offset[] = {0xFF, 0xFF, 0xFF, 0xFE};
    static const unsigned char record[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    size_t                     n        = 0;

    put(doc, &n, 0x0001, name, sizeof name);
    put(doc, &n, 0x0002, port, sizeof port);
    put(doc, &n, 0x0003, dhcp, sizeof dhcp);
    put(doc, &n, 0x0004, offset, sizeof offset);
#if CF_WITH_REAL
    {
        static const unsigned char gain[] = {0x00, 0x00, 0xC0, 0x3F};
        put(doc, &n, 0x0005, gain, sizeof gain);
    }
#endif
    put(doc, &n, 0x0010, record, sizeof record);
    put_end(doc, &n);
    return n;
}

static cf_codec      g_devcfg;
static cf_tlv_layout g_dev;

static cf_config* read_doc(const unsigned char* doc, size_t n, cf_error* err) {
    cf_builder* b = cf_build(NULL);

    cf_builder_codec(b, &g_devcfg);
    cf_builder_document(b, "dev.cfg", CF_RANK_USER_FILE, (const char*)doc, n, "devcfg",
                        0);
    return cf_builder_create(b, err);
}

static void check_dev(cf_config* c, const char* what) {
    static char ex[512];

    check(c != NULL, what);
    if (c == NULL) {
        return;
    }
    check_text(cf_get_text(c, "name", ""), "unit-7", "text, its padding dropped");
    check(cf_get_int(c, "net.port", 0) == 400, "an unsigned integer, little-endian");
    check(cf_get_bool(c, "net.dhcp", CF_FALSE) == CF_TRUE, "a bool");
    check(cf_get_int(c, "offset", 0) == -2, "a signed integer in its own order");
#if CF_WITH_REAL
    check(cf_get_real(c, "gain", 0.0) == 1.5, "a single-precision real");
#endif
    cf_explain(c, "net.port", ex, sizeof ex);
    has(ex, "dev.cfg, byte 12", "explain names the byte of the value's tag");
}

static void test_flat(void) {
    cf_error*            err = fresh_error();
    static unsigned char doc[128];
    size_t               n = dev_document(doc);
    cf_config*           c = read_doc(doc, n, err);

    if (c == NULL) {
        printf("  %s\n", err->message);
    }
    check_dev(c, "a flat document reads");
    cf_config_free(c);
}

static void test_file(void) {
    cf_error*            err = fresh_error();
    static unsigned char doc[128];
    size_t               n = dev_document(doc);
    FILE*                f = fopen(FILE_NAME, "wb");
    cf_builder*          b;
    cf_config*           c;

    check(f != NULL, "the file opens");
    if (f == NULL) {
        return;
    }
    fwrite(doc, 1, n, f);
    fclose(f);
    b = cf_build(NULL);
    cf_builder_codec(b, &g_devcfg);
    cf_builder_file(b, "file", CF_RANK_USER_FILE, FILE_NAME, "devcfg", 0);
    c = cf_builder_create(b, err);
    if (c == NULL) {
        printf("  %s\n", err->message);
    } else {
        check(cf_get_int(c, "net.port", 0) == 400, "a file named for the layout reads");
    }
    cf_config_free(c);
    remove(FILE_NAME);
}

/* One document refused, and the words its message holds. */
static void refused(const unsigned char* doc, size_t n, const char* words,
                    const char* what) {
    cf_error*  err = fresh_error();
    cf_config* c   = read_doc(doc, n, err);

    check(c == NULL, what);
    has(err->message, words, what);
    cf_config_free(c);
}

static void test_read_refusals(void) {
    static const unsigned char eight[] = {1, 2, 3, 4, 5, 6, 7, 8};
    static const unsigned char three[] = {1, 2, 3};
    static const unsigned char two[]   = {2};
    static const unsigned char bad[]   = {0xC3, 0x28};
    static const unsigned char nul[]   = {0x61, 0x00, 0x62};
    static unsigned char       doc[64];
    size_t                     n;

    n = 0;
    put(doc, &n, 0x0011, eight, sizeof eight);
    put_end(doc, &n);
    refused(doc, n, "a record of 8 bytes", "a record the layout does not read");

    n = 0;
    put(doc, &n, 0x0099, two, sizeof two);
    put_end(doc, &n);
    refused(doc, n, "tag 0x0099 is not in the layout 'devcfg'",
            "a tag not in the layout");

    n = 0;
    put(doc, &n, 0x0002, three, sizeof three);
    put_end(doc, &n);
    refused(doc, n, "is 3 bytes, and its entry says 2", "a fixed width not kept");

    n = 0;
    put(doc, &n, 0x0001, eight, 4);
    doc[2] = 0x2C; /* a length of 300 */
    doc[3] = 0x01;
    refused(doc, n, "says 300 bytes, and 4 are left", "a length past the end");

    n = 0;
    put(doc, &n, 0x0003, two, sizeof two);
    put_end(doc, &n);
    refused(doc, n, "a bool is 0 or 1", "a bool that is neither");

    n = 0;
    put(doc, &n, 0x0001, bad, sizeof bad);
    put_end(doc, &n);
    refused(doc, n, "not UTF-8", "text that is not UTF-8");

    n = 0;
    put(doc, &n, 0x0001, nul, sizeof nul);
    put_end(doc, &n);
    refused(doc, n, "a NUL inside", "text with a NUL inside");

    n = 0;
    put(doc, &n, 0x0003, eight, 1);
    refused(doc, n, "without the end tag 0xFFFF", "no end tag");

    n = 0;
    put_end(doc, &n);
    doc[n++] = 0;
    refused(doc, n, "1 bytes after the end tag", "a byte after the end");

    refused(doc, 0, "the document is empty", "an empty document");

    doc[0] = 0x01;
    refused(doc, 1, "a tag cut short", "a tag cut short");
}

/* One layout refused, and the words its message holds. */
static void bad_layout(const cf_tlv_layout* l, const char* words, const char* what) {
    cf_error* err = fresh_error();
    cf_codec  c;

    check(!cf_tlv_codec(&c, l, err), what);
    has(err->message, words, what);
}

static void test_layout_refusals(void) {
    cf_tlv_layout l;
    cf_tlv_tag    t[2];
    cf_codec      old;
    cf_error*     err = fresh_error();

    l           = dev_layout();
    l.tag_width = 5;
    bad_layout(&l, "a tag is 1 to 4 bytes wide, not 5", "a tag five bytes wide");
    l.tag_width = 0;
    bad_layout(&l, "a tag is 1 to 4 bytes wide, not 0", "a tag of no width");
    l              = dev_layout();
    l.length_width = 5;
    bad_layout(&l, "a length is 1 to 4 bytes wide, not 5", "a length of five bytes");

    l       = dev_layout();
    t[0]    = dev_tags[1];
    t[1]    = dev_tags[0];
    l.tags  = t;
    l.ntags = 2;
    bad_layout(&l, "is listed after", "tags out of order");

    t[0] = dev_tags[1];
    t[1] = dev_tags[1];
    bad_layout(&l, "is listed after", "a tag listed twice");

    t[0]     = dev_tags[0];
    t[1]     = dev_tags[1];
    t[1].key = "Net.Port";
    bad_layout(&l, "is not a valid key", "a key that is not one");

    t[1]       = dev_tags[1];
    t[1].type  = CF_TLV_INT;
    t[1].width = 3;
    bad_layout(&l, "an int of 3 bytes", "an integer three bytes wide");

    t[1]      = dev_tags[1];
    t[1].more = &l;
    bad_layout(&l, "has `more` set", "a tag with more");

    l      = dev_layout();
    l.size = 0;
    bad_layout(&l, "CF_TLV_LAYOUT_INIT", "a layout without its size");

    l = dev_layout();
    check(!cf_tlv_codec_sized(&old, offsetof(cf_codec, decode_self), &l, err),
          "a codec from before 1.5");
    has(err->message, "from before 1.5", "has no room for a layout");
}

/* ------------------------------------------------------------------ *
 * Nesting, lists and unknown tags: a network layout of one-byte tags
 * and lengths, big-endian, with no end tag.
 * ------------------------------------------------------------------ */

static const cf_tlv_tag servers_tags[] = {
    {0x01, "addr", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {0x02, "port", CF_TLV_UINT, 2, 0, 0, NULL, 0, NULL}};

static const cf_tlv_tag net_tags[] = {
    {0x01, "host", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {0x02, "servers", CF_TLV_NEST, 0, 0, CF_TLV_LIST, servers_tags, 2, NULL},
    {0x03, "amount", CF_TLV_BCD, 0, 0, 0, NULL, 0, NULL},
    {0x04, "mac", CF_TLV_HEX, 6, 0, 0, NULL, 0, NULL}};

static cf_tlv_layout net_layout(int unknown) {
    cf_tlv_layout l = CF_TLV_LAYOUT_INIT;

    l.name         = "net";
    l.tag_width    = 1;
    l.length_width = 1;
    l.order        = CF_TLV_BIG;
    l.unknown      = unknown;
    l.tags         = net_tags;
    l.ntags        = sizeof net_tags / sizeof net_tags[0];
    return l;
}

/* One element of one-byte tag and length. */
static void put1(unsigned char* doc, size_t* n, unsigned tag, const void* value,
                 size_t len) {
    doc[(*n)++] = (unsigned char)tag;
    doc[(*n)++] = (unsigned char)len;
    if (len > 0) {
        memcpy(doc + *n, value, len);
    }
    *n += len;
}

/* A server's nest: its address and its port. */
static void put_server(unsigned char* doc, size_t* n, const char* addr, unsigned port) {
    static unsigned char inner[32];
    unsigned char        p[2];
    size_t               k = 0;

    p[0] = (unsigned char)(port >> 8);
    p[1] = (unsigned char)(port & 0xFFu);
    put1(inner, &k, 0x01, addr, strlen(addr));
    put1(inner, &k, 0x02, p, 2);
    put1(doc, n, 0x02, inner, k);
}

static size_t net_document(unsigned char* doc, cf_bool apart) {
    static const unsigned char amount[] = {0x00, 0x00, 0x00, 0x01, 0x23, 0x45};
    static const unsigned char mac[]    = {0x00, 0x1A, 0x2B, 0x3C, 0x4D, 0x5E};
    size_t                     n        = 0;

    put1(doc, &n, 0x01, "web", 3);
    put_server(doc, &n, "10.0.0.1", 8080);
    if (apart) {
        put1(doc, &n, 0x03, amount, sizeof amount);
    }
    put_server(doc, &n, "10.0.0.2", 9104);
    put1(doc, &n, 0x03, amount, sizeof amount);
    put1(doc, &n, 0x04, mac, sizeof mac);
    return n;
}

static cf_config* read_with(const cf_tlv_layout* l, const unsigned char* doc, size_t n,
                            cf_error* err) {
    static cf_codec codec;
    cf_builder*     b = cf_build(NULL);

    if (!cf_tlv_codec(&codec, l, err)) {
        cf_builder_abort(b);
        return NULL;
    }
    cf_builder_codec(b, &codec);
    cf_builder_document(b, "net.bin", CF_RANK_USER_FILE, (const char*)doc, n, l->name,
                        0);
    return cf_builder_create(b, err);
}

/* Apply the signed-width boundary contract to both binary byte orders.
   Variable-width integer fields also accept a seven-byte payload. */
static void test_integer_widths(void) {
    static const unsigned widths[] = {1, 2, 4, 7, 8};
    static const int      orders[] = {CF_TLV_BIG, CF_TLV_LITTLE};
    cf_tlv_layout         layout   = net_layout(CF_TLV_UNKNOWN_REFUSE);
    cf_tlv_tag            tag      = {1, "value", CF_TLV_INT, 0, 0, 0, NULL, 0, NULL};
    size_t                o;
    size_t                w;

    layout.tags  = &tag;
    layout.ntags = 1;
    for (o = 0; o < sizeof orders / sizeof orders[0]; ++o) {
        layout.order = orders[o];
        for (w = 0; w < sizeof widths / sizeof widths[0]; ++w) {
            unsigned      n     = widths[w];
            unsigned      high  = (orders[o] == CF_TLV_BIG) ? 2u : n + 1u;
            cf_u64        limit = (cf_u64)1u << (8u * n - 1u);
            unsigned char doc[10];
            cf_config*    cfg;

            doc[0] = 1;
            doc[1] = (unsigned char)n;
            memset(doc + 2, 0xFF, n);
            doc[high] = 0x7F;
            cfg       = read_with(&layout, doc, n + 2u, fresh_error());
            check(cfg != NULL && cf_get_int(cfg, "value", -1) == (cf_i64)(limit - 1u),
                  "maximum signed TLV value at the declared byte width");
            cf_config_free(cfg);

            memset(doc + 2, 0, n);
            doc[high] = 0x80;
            cfg       = read_with(&layout, doc, n + 2u, fresh_error());
            check(cfg != NULL && cf_get_int(cfg, "value", 0) ==
                                     ((n == 8u) ? CF_I64_MIN : -(cf_i64)limit),
                  "minimum signed TLV value at the declared byte width");
            cf_config_free(cfg);
        }
        {
            unsigned char doc[10];
            cf_error*     err = fresh_error();
            cf_config*    cfg;

            tag.type = CF_TLV_UINT;
            doc[0]   = 1;
            doc[1]   = 8;
            memset(doc + 2, 0xFF, 8);
            cfg = read_with(&layout, doc, sizeof doc, err);
            check(cfg == NULL, "unsigned TLV past the signed storage limit is refused");
            if (cfg == NULL) {
                has(err->message, "past the largest integer", "unsigned range reason");
            }
            cf_config_free(cfg);
            tag.type = CF_TLV_INT;
        }
    }
}

static void test_nested(void) {
    cf_tlv_layout        l   = net_layout(CF_TLV_UNKNOWN_REFUSE);
    cf_error*            err = fresh_error();
    static unsigned char doc[128];
    size_t               n = net_document(doc, CF_FALSE);
    cf_config*           c = read_with(&l, doc, n, err);
    static char          ex[512];

    check(c != NULL, "nests, a list, BCD and hex read");
    if (c == NULL) {
        printf("  %s\n", err->message);
        return;
    }
    check_text(cf_get_text(c, "host", ""), "web", "text beside them");
    check(cf_get_int(c, "servers.count", 0) == 2, "a list of nests is an array");
    check(cf_get_int(c, "servers.1.port", 0) == 9104, "each a table");
    check_text(cf_get_text(c, "servers.0.addr", ""), "10.0.0.1", "with its members");
    check(cf_get_int(c, "amount", 0) == 12345, "BCD, its leading zeros digits");
    check_text(cf_get_text(c, "mac", ""), "001a2b3c4d5e", "hex, lowercase");
    cf_explain(c, "servers.0.addr", ex, sizeof ex);
    has(ex, "net.bin, byte 7", "a member is placed in the document, not in its nest");
    cf_config_free(c);
}

static void net_refused(const cf_tlv_layout* l, const unsigned char* doc, size_t n,
                        const char* words, const char* what) {
    cf_error*  err = fresh_error();
    cf_config* c   = read_with(l, doc, n, err);

    check(c == NULL, what);
    has(err->message, words, what);
    cf_config_free(c);
}

/* A nest whose tags are its own table: as deep as the document makes it. */
static const cf_tlv_tag deep_tags[1] = {
    {0x01, "d", CF_TLV_NEST, 0, 0, 0, deep_tags, 1, NULL}};

static void test_nested_refusals(void) {
    static const unsigned char nibble[] = {0x0A};
    static const unsigned char two[]    = {0x01, 0x02};
    cf_tlv_layout              l        = net_layout(CF_TLV_UNKNOWN_REFUSE);
    cf_error*                  err      = fresh_error();
    static unsigned char       doc[128];
    size_t                     n = net_document(doc, CF_TRUE);
    cf_config*                 c;
    int                        i;

    net_refused(&l, doc, n, "continues a list that ended at byte",
                "a list in two runs");

    n = 0;
    put1(doc, &n, 0x03, nibble, 1);
    net_refused(&l, doc, n, "a nibble that is not a digit", "BCD that is not decimal");

    n = 0;
    put1(doc, &n, 0x09, two, 2);
    net_refused(&l, doc, n, "tag 0x09 is not in the layout 'net'",
                "an unknown tag refused");
    l = net_layout(CF_TLV_UNKNOWN_SKIP);
    c = read_with(&l, doc, n, err);
    check(c != NULL && !cf_has(c, "tag-09"), "skipped");
    cf_config_free(c);
    l = net_layout(CF_TLV_UNKNOWN_KEEP);
    c = read_with(&l, doc, n, err);
    check(c != NULL, "or kept");
    if (c != NULL) {
        check_text(cf_get_text(c, "tag-09", ""), "0102", "under tag-<hex>, as hex");
    }
    cf_config_free(c);

    /* 33 nests, each the only member of the one around it. */
    l.unknown = CF_TLV_UNKNOWN_REFUSE;
    l.tags    = deep_tags;
    l.ntags   = 1;
    n         = 0;
    for (i = 0; i < 33; ++i) {
        doc[n++] = 0x01;
        doc[n++] = (unsigned char)(2 * (32 - i));
    }
    net_refused(&l, doc, n, "nests deeper than", "nests past the depth");
}

/* ------------------------------------------------------------------ *
 * BER-TLV, as a payment card's record has it. The numbers are made up
 * for the test: a PAN no card has.
 * ------------------------------------------------------------------ */

static const cf_tlv_tag emv_issuer[] = {
    {0x50, "label", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL}};

static const cf_tlv_tag emv_record[] = {
    {0x5A, "pan", CF_TLV_BCD, 0, 0, 0, NULL, 0, NULL},
    {0x5F24, "expiry", CF_TLV_BCD, 3, 0, 0, NULL, 0, NULL},
    {0x9F02, "amount", CF_TLV_BCD, 6, 0, 0, NULL, 0, NULL},
    {0xBF0C, "issuer", CF_TLV_NEST, 0, 0, 0, emv_issuer, 1, NULL}};

static const cf_tlv_tag emv_tags[] = {
    {0x70, "record", CF_TLV_NEST, 0, 0, 0, emv_record, 4, NULL}};

static cf_tlv_layout emv_layout(void) {
    cf_tlv_layout l = CF_TLV_LAYOUT_INIT;

    l.name  = "emv";
    l.kind  = CF_TLV_BER;
    l.flags = CF_TLV_PADDING;
    l.tags  = emv_tags;
    l.ntags = 1;
    return l;
}

static size_t emv_document(unsigned char* doc) {
    static const unsigned char record[] = {
        0x5A, 0x08, 0x47, 0x61, 0x73, 0x90, 0x01, 0x01, 0x00, 0x10, /* pan    */
        0x5F, 0x24, 0x03, 0x25, 0x12, 0x31,                         /* expiry */
        0x9F, 0x02, 0x06, 0x00, 0x00, 0x00, 0x01, 0x23, 0x45,       /* amount */
        0xBF, 0x0C, 0x06, 0x50, 0x04, 'T',  'E',  'S',  'T'};       /* issuer */
    size_t n = 0;

    doc[n++] = 0x00; /* padding */
    doc[n++] = 0x00;
    doc[n++] = 0x70;
    doc[n++] = 0x81; /* a long-form length, on purpose */
    doc[n++] = (unsigned char)sizeof record;
    memcpy(doc + n, record, sizeof record);
    n += sizeof record;
    doc[n++] = 0xFF; /* padding */
    return n;
}

static void test_ber(void) {
    cf_tlv_layout        l   = emv_layout();
    cf_error*            err = fresh_error();
    static unsigned char doc[64];
    size_t               n = emv_document(doc);
    cf_config*           c = read_with(&l, doc, n, err);
    static char          ex[512];

    check(c != NULL, "a BER-TLV record reads");
    if (c == NULL) {
        printf("  %s\n", err->message);
        return;
    }
    /* 4761739001010010, as an expression: C89 has no long long literal */
    check(cf_get_int(c, "record.pan", 0) == (cf_i64)47617390 * 100000000 + 1010010,
          "a BCD PAN");
    check(cf_get_int(c, "record.expiry", 0) == 251231, "a two-byte tag");
    check(cf_get_int(c, "record.amount", 0) == 12345, "EMV's amount");
    check_text(cf_get_text(c, "record.issuer.label", ""), "TEST",
               "a constructed tag inside");
    cf_explain(c, "record.amount", ex, sizeof ex);
    has(ex, "net.bin, byte 21", "a value placed at its tag's first byte");
    cf_config_free(c);
}

static void test_ber_refusals(void) {
    static const unsigned char long_tag[] = {0x9F, 0x82, 0x80, 0x80, 0x80, 0x01};
    static const unsigned char indef[]    = {0x70, 0x80, 0x00, 0x00};
    static const unsigned char wide[]     = {0x5A, 0x85, 0x00, 0x00,
                                             0x00, 0x00, 0x01, 0x00};
    cf_tlv_layout              l          = emv_layout();
    cf_tlv_tag                 prim[1];
    cf_codec                   codec;
    cf_error*                  err = fresh_error();
    static unsigned char       doc[64];
    size_t                     n;

    net_refused(&l, long_tag, sizeof long_tag, "a tag longer than 4 bytes",
                "a long tag");
    net_refused(&l, indef, sizeof indef, "an indefinite length",
                "an indefinite length");
    net_refused(&l, wide, sizeof wide, "a length of 5 bytes",
                "a length past four bytes");

    prim[0]        = emv_tags[0];
    prim[0].type   = CF_TLV_TEXT;
    prim[0].inner  = NULL;
    prim[0].ninner = 0;
    l.tags         = prim;
    check(!cf_tlv_codec(&codec, &l, err), "a constructed tag that is not a nest");
    has(err->message, "constructed bit", "is refused by its constructed bit");

    l       = emv_layout();
    l.flags = 0;
    n       = emv_document(doc);
    net_refused(&l, doc, n, "tag 0x00 is not in the layout",
                "padding without the flag");
}

/* ------------------------------------------------------------------ *
 * The standards on top of BER (X-12, D-147)
 * ------------------------------------------------------------------ */

/* EMV Book 3, annex B: the file control information of the payment
   system directory, 1PAY.SYS.DDF01. BER-TLV with padding, and no code of
   its own. */
static const cf_tlv_tag fci_pt[] = {
    {0x88, "sfi", CF_TLV_UINT, 1, 0, 0, NULL, 0, NULL},
    {0x5F2D, "lang", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL}};

static const cf_tlv_tag fci_inner[] = {
    {0x84, "df_name", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {0xA5, "pt", CF_TLV_NEST, 0, 0, 0, fci_pt, 2, NULL}};

static const cf_tlv_tag fci_tags[] = {
    {0x6F, "fci", CF_TLV_NEST, 0, 0, 0, fci_inner, 2, NULL}};

static void test_emv_fci(void) {
    /* The 28 bytes of the specification's example, two 00 bytes of
       padding before them and after. */
    static const unsigned char doc[] = {0x00, 0x00, 0x6F, 0x1A, 0x84, 0x0E, '1',  'P',
                                        'A',  'Y',  '.',  'S',  'Y',  'S',  '.',  'D',
                                        'D',  'F',  '0',  '1',  0xA5, 0x08, 0x88, 0x01,
                                        0x01, 0x5F, 0x2D, 0x02, 'e',  'n',  0x00, 0x00};
    cf_tlv_layout              l     = CF_TLV_LAYOUT_INIT;
    cf_error*                  err   = fresh_error();
    cf_config*                 c;

    l.name  = "emvfci";
    l.kind  = CF_TLV_BER;
    l.flags = CF_TLV_PADDING;
    l.tags  = fci_tags;
    l.ntags = 1;
    c       = read_with(&l, doc, sizeof doc, err);
    check(c != NULL, "EMV's FCI reads as BER-TLV with padding");
    if (c == NULL) {
        printf("  %s\n", err->message);
        return;
    }
    check_text(cf_get_text(c, "fci.df_name", ""), "1PAY.SYS.DDF01", "the DF name");
    check(cf_get_int(c, "fci.pt.sfi", 0) == 1, "the SFI inside the template");
    check_text(cf_get_text(c, "fci.pt.lang", ""), "en", "a two-byte tag, 5F2D");
    cf_config_free(c);
}

/* DER: the shortest forms only. A small layout: a sequence (30) holding
   an integer (02) and a boolean (01). */
static const cf_tlv_tag der_inner[] = {
    {0x01, "on", CF_TLV_BOOL, 1, 0, 0, NULL, 0, NULL},
    {0x02, "n", CF_TLV_UINT, 0, 0, 0, NULL, 0, NULL}};

static const cf_tlv_tag der_tags[] = {
    {0x30, "s", CF_TLV_NEST, 0, 0, 0, der_inner, 2, NULL}};

static cf_tlv_layout der_layout(unsigned flags) {
    cf_tlv_layout l = CF_TLV_LAYOUT_INIT;

    l.name  = "der";
    l.kind  = CF_TLV_BER;
    l.flags = flags;
    l.tags  = der_tags;
    l.ntags = 1;
    return l;
}

/* `doc` read both ways: BER takes it, DER refuses it with `words`. */
static void der_only(const unsigned char* doc, size_t n, const char* words,
                     const char* what) {
    cf_tlv_layout ber = der_layout(0);
    cf_tlv_layout der = der_layout(CF_TLV_DER);
    cf_error*     err = fresh_error();
    cf_config*    c   = read_with(&ber, doc, n, err);
    char          line[160];

    sprintf(line, "%s: BER reads it", what);
    check(c != NULL, line);
    if (c == NULL) {
        printf("  %s\n", err->message);
    }
    cf_config_free(c);
    sprintf(line, "%s: DER refuses it", what);
    net_refused(&der, doc, n, words, line);
}

static void test_der(void) {
    static const unsigned char good[]      = {0x30, 0x06, 0x02, 0x01,
                                              0x05, 0x01, 0x01, 0xFF};
    static const unsigned char short_len[] = {0x30, 0x81, 0x03, 0x02, 0x01, 0x05};
    static const unsigned char zero_byte[] = {0x30, 0x82, 0x00, 0x03, 0x02, 0x01, 0x05};
    static const unsigned char inner_len[] = {0x30, 0x04, 0x02, 0x81, 0x01, 0x05};
    static const unsigned char long_tag[]  = {0x30, 0x04, 0x1F, 0x02, 0x01, 0x05};
    static const unsigned char padded_tag[] = {0x30, 0x05, 0x9F, 0x80,
                                               0x05, 0x01, 0x05};
    static const unsigned char bool_one[]   = {0x30, 0x03, 0x01, 0x01, 0x01};
    static const unsigned char bool_two[]   = {0x30, 0x03, 0x01, 0x01, 0x02};
    cf_tlv_layout              der          = der_layout(CF_TLV_DER);
    cf_error*                  err          = fresh_error();
    cf_config*                 c            = read_with(&der, good, sizeof good, err);

    check(c != NULL, "a DER document reads with CF_TLV_DER");
    if (c != NULL) {
        check(cf_get_int(c, "s.n", 0) == 5, "its integer");
        check(cf_get_bool(c, "s.on", CF_FALSE) == CF_TRUE, "and FF is true");
    } else {
        printf("  %s\n", err->message);
    }
    cf_config_free(c);

    der_only(short_len, sizeof short_len,
             "net.bin, byte 0: a length that is not the "
             "shortest form",
             "81 03, a long form the short one holds");
    der_only(zero_byte, sizeof zero_byte, "a length that is not the shortest form",
             "82 00 03, a leading zero byte");
    der_only(inner_len, sizeof inner_len, "byte 2: a length that is not the shortest",
             "the same inside a nest, at its own byte");
    net_refused(&der, long_tag, sizeof long_tag, "a tag that is not the shortest form",
                "1F 02, a long-form tag for a number below 31");
    net_refused(&der, padded_tag, sizeof padded_tag,
                "a tag that is not the shortest form",
                "9F 80 05, a long-form tag with a leading 80");
    net_refused(&der, bool_one, sizeof bool_one,
                "a boolean that is not 00 and not FF, which DER does not allow",
                "a DER boolean of 01");
    {
        cf_tlv_layout ber = der_layout(0);

        c = read_with(&ber, bool_one, sizeof bool_one, err);
        check(c != NULL && cf_get_bool(c, "s.on", CF_FALSE) == CF_TRUE,
              "without DER, a bool of 01 reads as before");
        cf_config_free(c);
    }
    net_refused(&der, bool_two, sizeof bool_two, "not 00 and not FF", "02 either");

    der.kind         = CF_TLV_FIXED;
    der.tag_width    = 1;
    der.length_width = 1;
    der.order        = CF_TLV_BIG;
    bad_layout(&der, "CF_TLV_DER is BER-TLV's", "DER on a fixed layout");
}

/* SIMPLE-TLV, ISO/IEC 7816-4 section 5.4.2: a tag of one byte, 01 to FE,
   and a length of one byte, or FF and two more. */
static const cf_tlv_tag simple_tags[] = {
    {0x01, "id", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {0x05, "name", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {0x07, "inner", CF_TLV_NEST, 0, 0, 0, simple_tags, 3, NULL}};

static cf_tlv_layout simple_layout(unsigned flags) {
    cf_tlv_layout l = CF_TLV_LAYOUT_INIT;

    l.name  = "simple";
    l.kind  = CF_TLV_SIMPLE;
    l.flags = flags;
    l.tags  = simple_tags;
    l.ntags = 3;
    return l;
}

static void test_simple(void) {
    static const unsigned char basic[]   = {0x01, 0x02, 0x41, 0x42, 0x05, 0xFF,
                                            0x00, 0x03, 0x61, 0x62, 0x63};
    static const unsigned char nested[]  = {0x07, 0x04, 0x01, 0x02, 0x6F, 0x6B};
    static const unsigned char zero[]    = {0x00, 0x01, 0x41};
    static const unsigned char ff_tag[]  = {0xFF, 0x01, 0x41};
    static const unsigned char padded[]  = {0x00, 0xFF, 0x01, 0x01, 0x41, 0x00};
    static const unsigned char cut_len[] = {0x01, 0xFF, 0x00};
    cf_tlv_layout              l         = simple_layout(0);
    cf_error*                  err       = fresh_error();
    cf_config*                 c         = read_with(&l, basic, sizeof basic, err);
    static char                ex[512];

    check(c != NULL, "SIMPLE-TLV reads");
    if (c == NULL) {
        printf("  %s\n", err->message);
        return;
    }
    check_text(cf_get_text(c, "id", ""), "AB", "a one-byte tag and length");
    check_text(cf_get_text(c, "name", ""), "abc", "a length in the FF form");
    cf_explain(c, "name", ex, sizeof ex);
    has(ex, "net.bin, byte 4", "placed at its tag's byte");
    cf_config_free(c);

    c = read_with(&l, nested, sizeof nested, err);
    check(c != NULL && strcmp(cf_get_text(c, "inner.id", ""), "ok") == 0,
          "a nest is the layout's: SIMPLE-TLV has no constructed bit");
    cf_config_free(c);

    net_refused(&l, zero, sizeof zero, "a SIMPLE-TLV tag of 00 or FF", "a tag of 00");
    net_refused(&l, ff_tag, sizeof ff_tag, "a SIMPLE-TLV tag of 00 or FF",
                "a tag of FF");
    net_refused(&l, cut_len, sizeof cut_len, "a length cut short",
                "an FF length with one byte after it");

    l = simple_layout(CF_TLV_PADDING);
    c = read_with(&l, padded, sizeof padded, err);
    check(c != NULL && strcmp(cf_get_text(c, "id", ""), "A") == 0,
          "with CF_TLV_PADDING, 00 and FF between elements are passed over");
    cf_config_free(c);
}

static void test_simple_layouts(void) {
    cf_tlv_layout l = simple_layout(0);
    cf_tlv_tag    t;

    l.tag_width = 2;
    bad_layout(&l, "SIMPLE-TLV has no widths to set", "a tag width on SIMPLE-TLV");
    l       = simple_layout(0);
    l.order = CF_TLV_BIG;
    bad_layout(&l, "SIMPLE-TLV has no widths to set", "a byte order on SIMPLE-TLV");
    l = simple_layout(CF_TLV_DER);
    bad_layout(&l, "CF_TLV_DER is BER-TLV's", "DER on SIMPLE-TLV");
    t       = simple_tags[0];
    t.tag   = 0x0100;
    l       = simple_layout(0);
    l.tags  = &t;
    l.ntags = 1;
    bad_layout(&l, "is not a SIMPLE-TLV tag", "a tag past one byte");
    t.tag = 0xFF;
    bad_layout(&l, "is not a SIMPLE-TLV tag", "the tag FF");
    l.kind = 7;
    bad_layout(&l, "CF_TLV_SIMPLE", "a kind no layout has names the three");
}

/* A layout from before X-12, its size ending at `ntags`: read as before,
   and CF_TLV_DER in a layout of today's size is the strict reading. */
static void test_layout_from_before(void) {
    static const unsigned char doc[] = {0x30, 0x81, 0x03, 0x02, 0x01, 0x05};
    cf_tlv_layout              l     = der_layout(0);
    cf_error*                  err   = fresh_error();
    cf_config*                 c;

    l.size = offsetof(cf_tlv_layout, ntags) + sizeof(size_t);
    c      = read_with(&l, doc, sizeof doc, err);
    check(c != NULL, "a layout of the size before X-12 reads a long-form length");
    cf_config_free(c);
}

/* ------------------------------------------------------------------ *
 * What a fixed layout may say beyond its widths (D-147)
 * ------------------------------------------------------------------ */

static const cf_tlv_tag free_tags[] = {
    {0x01, "a", CF_TLV_UINT, 2, 0, 0, NULL, 0, NULL},
    {0x02, "b", CF_TLV_HEX, 2, 0, 0, NULL, 0, NULL},
    {0x03, "l", CF_TLV_UINT, 1, 0, CF_TLV_LIST, NULL, 0, NULL},
    {0x04, NULL, CF_TLV_RECORD, 3, 0, CF_TLV_SKIP, NULL, 0, NULL}};
static const cf_tlv_tag free_inner[] = {
    {0x01, "x", CF_TLV_UINT, 1, 0, 0, NULL, 0, NULL}};
static const cf_tlv_tag free_any[] = {
    {0x01, "a", CF_TLV_UINT, 1, 0, 0, NULL, 0, NULL},
    {0x02, "t", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {0x05, "n", CF_TLV_NEST, 0, 0, 0, free_inner, 1, NULL}};

static cf_tlv_layout free_layout(const cf_tlv_tag* tags, size_t n) {
    cf_tlv_layout l = CF_TLV_LAYOUT_INIT;

    l.name         = "free";
    l.tag_width    = 1;
    l.length_width = 1;
    l.order        = CF_TLV_BIG;
    l.tags         = tags;
    l.ntags        = n;
    return l;
}

/* The document under the layout, and an integer and a text of it. */
static void free_reads(const cf_tlv_layout* l, const unsigned char* doc, size_t n,
                       const char* key, int i, const char* text_key, const char* text) {
    cf_error*  err = fresh_error();
    cf_config* c   = read_with(l, doc, n, err);

    check(c != NULL, err->message);
    check(cf_get_int(c, key, -1) == i, key);
    if (text_key != NULL) {
        check_text(cf_get_text(c, text_key, "?"), text, text_key);
    }
    cf_config_free(c);
}

static void free_refused(const cf_tlv_layout* l, const unsigned char* doc, size_t n,
                         const char* words) {
    cf_error*  err = fresh_error();
    cf_config* c   = read_with(l, doc, n, err);

    check(c == NULL, words);
    has(err->message, words, words);
    cf_config_free(c);
}

static void test_wide(void) {
    static const cf_tlv_tag tags[] = {
        {0x000102, "t", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
        {0x000103, "i", CF_TLV_UINT, 0, 0, 0, NULL, 0, NULL}};
    static const unsigned char doc[]  = {0,   1,   2, 5, 'A', 'B', 'C',
                                         'D', 'E', 0, 1, 3,   1,   7};
    static const unsigned char len3[] = {3, 1, 0, 1, 0, 0, 7};
    cf_tlv_layout              l      = free_layout(tags, 2);

    l.tag_width = 3;
    free_reads(&l, doc, sizeof doc, "i", 7, "t", "ABCDE");
    free_refused(&l, doc, 2u, "byte 0: a tag cut short: 2 bytes are left");
    free_refused(&l, (const unsigned char*)"\0\1\4\0", 4u, "tag 0x000104 is not in");
    l.length_width = 3;
    l.order        = CF_TLV_LITTLE;
    free_reads(&l, len3, sizeof len3, "i", 7, NULL, NULL);
    free_refused(&l, len3, 5u, "a length cut short: 2 bytes are left");
}

static void test_ltv(void) {
    static const unsigned char doc[] = {2, 1, 1, 0, 2, 2, 0xAA, 0xBB, 1, 3, 5, 1, 3, 6};
    static const unsigned char again[] = {1, 3, 5, 2, 1, 0, 0, 1, 3, 6};
    static const unsigned char ended[] = {2, 1, 0, 9, 0, 0xFF};
    static const unsigned char worse[] = {1, 0xFF, 0};
    static const unsigned char nest[]  = {3, 5, 1, 1, 8, 1, 1, 9};
    cf_tlv_layout              l       = free_layout(free_tags, 4);

    l.field_order = CF_TLV_ORDER_LTV;
    free_reads(&l, doc, sizeof doc, "a", 256, "b", "aabb");
    free_reads(&l, doc, sizeof doc, "l.1", 6, NULL, NULL);
    free_refused(&l, doc, 1u, "a tag cut short: 0 bytes are left");
    free_refused(&l, doc, 3u, "byte 0: tag 0x01 says 2 bytes, and 1 are left");
    free_refused(&l, again, sizeof again, "byte 7: tag 0x03 continues a list that");
    l.flags   = CF_TLV_END;
    l.end_tag = 0xFF;
    bad_layout(&l, "set CF_TLV_END_LENGTH", "an end tag behind its length");
    l.flags = CF_TLV_END | CF_TLV_END_LENGTH;
    free_reads(&l, ended, sizeof ended, "a", 9, NULL, NULL);
    free_refused(&l, worse, sizeof worse, "the end tag has a length of 1");
    free_refused(&l, ended, 4u, "without the end tag 0xFF");
    l             = free_layout(free_any, 3);
    l.field_order = CF_TLV_ORDER_LTV;
    free_reads(&l, nest, sizeof nest, "n.x", 8, NULL, NULL);
}

static void test_tvl(void) {
    static const unsigned char doc[]  = {2, 0xAA, 0xBB, 0, 2, 4, 9, 9,
                                         9, 0,    3,    1, 1, 0, 0, 2};
    static const unsigned char list[] = {3, 5, 0, 1, 3, 6, 0, 1};
    static const unsigned char says[] = {1, 0, 9, 0, 3};
    static const unsigned char what[] = {9, 0, 0, 1};
    cf_tlv_layout              l      = free_layout(free_tags, 4);

    l.length_width = 2;
    l.field_order  = CF_TLV_ORDER_TVL;
    free_reads(&l, doc, sizeof doc, "a", 256, "b", "aabb");
    free_reads(&l, list, sizeof list, "l.1", 6, NULL, NULL);
    free_refused(&l, says, sizeof says, "byte 0: the length says 3, the tag is 2 wide");
    free_refused(&l, says, 4u, "byte 0: a length cut short: 1 bytes are left");
    free_refused(&l, says, 2u,
                 "byte 0: a value cut short: 1 bytes are left, the tag is 2 wide");
    free_refused(&l, what, sizeof what, "byte 0: tag 0x09 is not in the layout 'free'");
    l.tags  = free_any;
    l.ntags = 3;
    bad_layout(&l, "tag 0x02 has no width, and TVL needs each tag's width",
               "TVL with a tag of any width");
}

static void test_implied(void) {
    static const unsigned char doc[]   = {1, 7, 2, 3, 'a', 'b', 'c', 5, 2, 1, 8};
    static const unsigned char ended[] = {1, 7, 0xFF};
    cf_tlv_layout              l       = free_layout(free_any, 3);

    l.flags = CF_TLV_IMPLIED_LENGTH;
    free_reads(&l, doc, sizeof doc, "a", 7, "t", "abc");
    free_reads(&l, doc, sizeof doc, "n.x", 8, NULL, NULL);
    free_refused(&l, doc, 1u,
                 "byte 0: a value cut short: 0 bytes are left, the tag is 1 wide");
    free_refused(&l, ended, sizeof ended, "byte 2: tag 0xFF is not in the layout");
    l.flags |= CF_TLV_END;
    l.end_tag = 0xFF;
    free_reads(&l, ended, sizeof ended, "a", 7, NULL, NULL);
    l.flags |= CF_TLV_END_LENGTH;
    bad_layout(&l, "contradict each other", "an implied length and an end's length");
    l.flags   = CF_TLV_IMPLIED_LENGTH;
    l.unknown = CF_TLV_UNKNOWN_SKIP;
    bad_layout(&l, "a tag that is not listed cannot be passed over",
               "an unknown tag's width");
}

static void test_packed(void) {
    static const cf_tlv_tag tags[] = {{0x02, "t", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
                                      {0x07, "i", CF_TLV_UINT, 0, 0, 0, NULL, 0, NULL}};
    static const cf_tlv_tag low[]  = {{0x0A, "t", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
                                      {0x1F, "i", CF_TLV_UINT, 0, 0, 0, NULL, 0, NULL}};
    static const unsigned char doc[]  = {0x4A, '0', '1', '2',  '3', '4', '5',  '6',
                                         '7',  '8', '9', 0xE2, 1,   0,   0x20, 9};
    static const unsigned char docl[] = {0x4A, '0', '1', 0x5F, 1, 0};
    cf_tlv_layout              l      = free_layout(tags, 2);

    l.tag_width    = 0;
    l.length_width = 0;
    l.order        = 0;
    l.tag_bits     = 3;
    l.length_bits  = 5;
    free_reads(&l, doc, 14u, "i", 256, "t", "0123456789");
    free_refused(&l, doc, sizeof doc, "byte 14: tag 0x01 is not in the layout");
    free_refused(&l, doc, 8u, "byte 0: tag 0x02 says 10 bytes, and 7 are left");
    l.unknown = CF_TLV_UNKNOWN_KEEP;
    free_reads(&l, (const unsigned char*)"\x21\x09\xE1\x05", 4u, "i", 5, "tag-01",
               "09");
    l.unknown = CF_TLV_UNKNOWN_REFUSE;
    l.flags   = CF_TLV_END;
    l.end_tag = 0;
    bad_layout(&l, "set CF_TLV_END_LENGTH", "an end tag with its length in it");
    l.flags = CF_TLV_END | CF_TLV_END_LENGTH;
    free_reads(&l, (const unsigned char*)"\xE1\x05\0", 3u, "i", 5, NULL, NULL);
    free_refused(&l, (const unsigned char*)"\1\0", 2u, "the end tag has a length of 1");

    l.flags       = CF_TLV_TAG_LOW;
    l.tag_bits    = 5;
    l.length_bits = 3;
    l.tags        = low;
    free_reads(&l, docl, sizeof docl, "i", 256, "t", "01");
    l.tags        = free_tags;
    l.ntags       = 4;
    l.tags        = tags;
    l.ntags       = 2;
    l.tag_bits    = 2;
    l.length_bits = 6;
    bad_layout(&l, "tag 0x00000007 is wider than a tag", "a tag past its bits");
    l.length_bits = 5;
    bad_layout(&l, "a packed head is one byte: the bits are 2 and 5", "seven bits");
    l.length_bits = 0;
    bad_layout(&l, "the bits are 2 and 0", "bits of a tag alone");
    l.tag_bits    = 3;
    l.length_bits = 5;
    l.order       = CF_TLV_BIG;
    bad_layout(&l, "a packed head has no byte order", "a packed head's order");
    l.order     = 0;
    l.tag_width = 1;
    bad_layout(&l, "a packed head has no widths", "a packed head's widths");
}

static void test_free_layouts(void) {
    static const char together[] = "do not go together";
    cf_tlv_layout     l          = free_layout(free_tags, 4);

    l.flags = CF_TLV_TAG_LOW;
    bad_layout(&l, "CF_TLV_TAG_LOW is a packed head's", "a low tag of no packed head");
    l.flags       = 0;
    l.field_order = 3;
    bad_layout(&l, "field_order is 3, not a CF_TLV_ORDER_ value", "a fourth order");
    l.field_order = CF_TLV_ORDER_LTV;
    l.flags       = CF_TLV_IMPLIED_LENGTH;
    bad_layout(&l, together, "an implied length before its tag");
    l.field_order = CF_TLV_ORDER_TVL;
    bad_layout(&l, together, "an implied length after its value");
    l.flags        = 0;
    l.tag_width    = 0;
    l.length_width = 0;
    l.order        = 0;
    l.tag_bits     = 4;
    l.length_bits  = 4;
    bad_layout(&l, together, "a packed head in another order");
    l             = der_layout(0);
    l.field_order = CF_TLV_ORDER_LTV;
    bad_layout(&l, "are the fixed layout's", "BER in another order");
    l          = simple_layout(0);
    l.tag_bits = 4;
    bad_layout(&l, "are the fixed layout's", "SIMPLE-TLV with a packed head");
    l       = der_layout(0);
    l.flags = CF_TLV_IMPLIED_LENGTH;
    bad_layout(&l, "are the fixed layout's", "BER with an implied length");

    /* The fields of a layout from before them are not looked at. */
    l             = free_layout(free_any, 3);
    l.size        = offsetof(cf_tlv_layout, ntags) + sizeof(size_t);
    l.field_order = 77;
    l.tag_bits    = 77;
    free_reads(&l, (const unsigned char*)"\1\1\7", 3u, "a", 7, NULL, NULL);
}

/* ------------------------------------------------------------------ *
 * KLV (SMPTE ST 336)
 * ------------------------------------------------------------------ */

#define KLV_LABEL 0x06, 0x0E, 0x2B, 0x34

/* MISB ST 0601's local set: tags as an identifier's parts, BER lengths. */
static const unsigned char   klv_uas_k[16] = {KLV_LABEL, 0x02, 0x0B, 1, 1,
                                              0x0E,      1,    3,    1, 1};
static const cf_tlv_tag_more klv_uas       = CF_TLV_TAG_MORE_INIT(klv_uas_k);
/* An MXF set: tags and lengths of two bytes. */
static const unsigned char   klv_mxf_k[16] = {KLV_LABEL, 0x02, 0x53, 1, 1,
                                              0x0D,      1,    1,    1, 1};
static const cf_tlv_tag_more klv_mxf       = CF_TLV_TAG_MORE_INIT(klv_mxf_k);
/* A universal set, whose members have whole keys. */
static const unsigned char klv_uni_k[16] = {KLV_LABEL, 0x02, 0x01, 1, 1, 0x0E, 1, 1, 2};
static const cf_tlv_tag_more klv_uni     = CF_TLV_TAG_MORE_INIT(klv_uni_k);
/* Two items whose keys differ in the eighth byte alone. */
static const unsigned char   klv_one_k[16] = {KLV_LABEL, 0x01, 0x01, 1, 1, 7, 2};
static const cf_tlv_tag_more klv_one       = CF_TLV_TAG_MORE_INIT(klv_one_k);
static const unsigned char   klv_two_k[16] = {KLV_LABEL, 0x01, 0x01, 1, 2, 7, 2};
static const cf_tlv_tag_more klv_two       = CF_TLV_TAG_MORE_INIT(klv_two_k);

static const cf_tlv_tag klv_security[] = {
    {1, "class", CF_TLV_UINT, 1, 0, 0, NULL, 0, NULL}};
static const cf_tlv_tag klv_uas_tags[] = {
    {2, "time", CF_TLV_UINT, 8, 0, 0, NULL, 0, NULL},
    {3, "mission", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {48, "security", CF_TLV_NEST, 0, 0, 0, klv_security, 1, NULL},
    {129, "wide", CF_TLV_INT, 0, 0, CF_TLV_LIST, NULL, 0, NULL}};
static const cf_tlv_tag klv_mxf_tags[] = {
    {0x3C0A, "id", CF_TLV_HEX, 0, 0, 0, NULL, 0, NULL},
    {0x4B01, "rate", CF_TLV_INT, 4, 0, 0, NULL, 0, NULL}};
static const cf_tlv_tag klv_uni_tags[] = {
    {0, "one", CF_TLV_UINT, 0, 0, 0, NULL, 0, &klv_one},
    {0, "two", CF_TLV_UINT, 0, 0, 0, NULL, 0, &klv_two}};
static const cf_tlv_tag klv_tags[] = {
    {0, "one", CF_TLV_UINT, 0, 0, CF_TLV_LIST, NULL, 0, &klv_one},
    {0, "two", CF_TLV_UINT, 0, 0, 0, NULL, 0, &klv_two},
    {0, "uni", CF_TLV_NEST, 0, 0, 0, klv_uni_tags, 2, &klv_uni},
    {0, "uas", CF_TLV_NEST, 0, 0, 0, klv_uas_tags, 4, &klv_uas},
    {0, "mxf", CF_TLV_NEST, 0, 0, CF_TLV_LIST, klv_mxf_tags, 2, &klv_mxf}};

static cf_tlv_layout klv_layout(const cf_tlv_tag* tags, size_t n) {
    cf_tlv_layout l = CF_TLV_LAYOUT_INIT;

    l.name  = "klv";
    l.kind  = CF_TLV_KLV;
    l.tags  = tags;
    l.ntags = n;
    return l;
}

/* `n` bytes after `doc`'s, and its new size. */
static size_t klv_put(unsigned char* doc, size_t at, const void* p, size_t n) {
    memcpy(&doc[at], p, n);
    return at + n;
}

static void test_klv(void) {
    /* the time is ST 0601's own example: 2008-10-24T00:13:29.913Z */
    static const unsigned char uas[] = {
        2,    8, 0, 4, 0x59, 0xF4, 0xA6, 0xAA, 0x4A, 0xA8, 3,    2,    'M', '1',
        0x30, 3, 1, 1, 5,    0x81, 1,    1,    0xFE, 0x81, 0x01, 0x81, 1,   7};
    static const unsigned char mxf[] = {0x3C, 0x0A, 0, 2, 0xAB, 0xCD, 0x4B,
                                        0x01, 0,    4, 0, 0,    0,    25};
    unsigned char              doc[256];
    unsigned char              other[64];
    cf_tlv_layout              l   = klv_layout(klv_tags, 5);
    cf_error*                  err = fresh_error();
    cf_config*                 c;
    size_t                     n = 0;
    size_t                     m;
    size_t                     again;

    n = klv_put(doc, n, klv_one_k, 16);
    n = klv_put(doc, n, "\1\5", 2);
    n = klv_put(doc, n, klv_one_k, 16);
    n = klv_put(doc, n, "\1\6", 2);
    n = klv_put(doc, n, klv_uas_k, 16);
    n = klv_put(doc, n, "\x1C", 1);
    n = klv_put(doc, n, uas, sizeof uas);
    n = klv_put(doc, n, klv_mxf_k, 16);
    /* an MXF writer's length: room for eight bytes of it */
    n     = klv_put(doc, n, "\x88\0\0\0\0\0\0\0\x0E", 9);
    n     = klv_put(doc, n, mxf, sizeof mxf);
    again = n;
    n     = klv_put(doc, n, klv_two_k, 16);
    n     = klv_put(doc, n, "\2\1\0", 3);
    n     = klv_put(doc, n, klv_uni_k, 16);
    n     = klv_put(doc, n, "\x24", 1);
    n     = klv_put(doc, n, klv_two_k, 16);
    n     = klv_put(doc, n, "\1\2", 2);
    n     = klv_put(doc, n, klv_one_k, 16);
    n     = klv_put(doc, n, "\1\1", 2);

    c = read_with(&l, doc, n, err);
    check(c != NULL, err->message);
    check(cf_get_int(c, "one.0", -1) == 5 && cf_get_int(c, "one.1", -1) == 6,
          "a list of items with one key");
    check(cf_get_int(c, "two", -1) == 256, "a key that differs in its eighth byte");
    check(cf_get_int(c, "uas.time", 0) ==
              ((cf_i64)0x000459F4 << 32) + (cf_i64)0xA6AA4AA8u,
          "ST 0601's example time");
    check_text(cf_get_text(c, "uas.mission", "?"), "M1", "a local set's text");
    check(cf_get_int(c, "uas.security.class", -1) == 5, "a set in a local set");
    check(cf_get_int(c, "uas.wide.0", 0) == -2 && cf_get_int(c, "uas.wide.1", 0) == 7,
          "a tag of two bytes: 129");
    check(cf_get_int(c, "mxf.0.rate", -1) == 25, "tags and lengths of two bytes");
    check_text(cf_get_text(c, "mxf.0.id", "?"), "abcd", "and any bytes");
    check(cf_get_int(c, "uni.one", -1) == 1 && cf_get_int(c, "uni.two", -1) == 2,
          "a universal set has whole keys inside");
    cf_config_free(c);

    m = klv_put(doc, again, klv_one_k, 16);
    m = klv_put(doc, m, "\1\7", 2);
    free_refused(&l, doc, m, "continues a list that ended at byte 36");
    free_refused(&l, doc, 15u, "byte 0: a tag cut short: 15 bytes are left");
    free_refused(&l, doc, 16u, "byte 0: a length cut short: 0 bytes are left");
    free_refused(&l, doc, 17u,
                 "byte 0: tag 0x060E2B34010101010702000000000000 says 1 bytes, and 0 "
                 "are left");

    m = klv_put(other, 0, "0123456789abcdef\2hi", 19);
    free_refused(&l, other, m,
                 "byte 0: tag 0x30313233343536373839616263646566 is not in");
    l.unknown = CF_TLV_UNKNOWN_KEEP;
    free_reads(&l, other, m, "none", -1, "tag-30313233343536373839616263646566",
               "6869");

    m = klv_put(other, 0, klv_uas_k, 16);
    m = klv_put(other, m, "\4\x87\x68\1\x09", 5);
    free_reads(&l, other, m, "none", -1, "uas.tag-03e8", "09");
    other[17] = 0x80;
    free_refused(&l, other, m, "byte 17: a tag that begins with 80");
    other[17] = 0x81;
    other[18] = 0x81;
    free_refused(&l, other, m, "byte 17: tag 0x4081 says 9 bytes, and 0 are left");
    other[19] = 0x81;
    other[20] = 0x81;
    free_refused(&l, other, m, "byte 17: a tag cut short: 4 bytes are left");
    other[16] = 6;
    m         = klv_put(other, m, "\1\0", 2);
    free_refused(&l, other, m, "byte 17: a tag longer than 4 bytes");
    other[16] = 0x89;
    free_refused(&l, other, m, "byte 0: a length of 9 bytes");
    other[16] = 0x80;
    free_refused(&l, other, m, "an indefinite length");
}

static void test_klv_layouts(void) {
    static const unsigned char   pack_k[16]  = {KLV_LABEL, 0x02, 0x05, 1, 1};
    static const cf_tlv_tag_more pack        = CF_TLV_TAG_MORE_INIT(pack_k);
    static const unsigned char   short_k[15] = {KLV_LABEL};
    static const cf_tlv_tag_more brief       = CF_TLV_TAG_MORE_INIT(short_k);
    static cf_tlv_tag self[1] = {{0, "in", CF_TLV_NEST, 0, 0, 0, NULL, 1, &klv_uni}};
    static cf_tlv_tag two_ways[1] = {
        {0, "in", CF_TLV_NEST, 0, 0, 0, NULL, 1, &klv_uas}};
    cf_tlv_tag    t[2];
    cf_tlv_layout l;
    cf_codec      c;
    cf_error*     err = fresh_error();

    t[0] = klv_tags[1];
    t[1] = klv_tags[0];
    l    = klv_layout(t, 2);
    bad_layout(&l,
               "0x060E2B34010101010702000000000000 is listed after "
               "0x060E2B34010101020702000000000000",
               "keys out of order");
    t[1] = t[0];
#if CF_MESSAGE_MAX >= 256 /* a short message is cut before its end */
    bad_layout(&l, "in ascending order, each once", "a key listed twice");
#else
    bad_layout(&l, " is listed after ", "a key listed twice");
#endif
    l.ntags  = 1;
    t[0].tag = 9;
    bad_layout(&l, "entry 0 has a tag beside its key", "a key and a number");
    t[0].tag  = 0;
    t[0].more = NULL;
    bad_layout(&l, "entry 0 has no 16-byte key", "no key");
    t[0].more = &brief;
    bad_layout(&l, "entry 0 has no 16-byte key", "a key of 15 bytes");
    t[0]      = klv_tags[2];
    t[0].more = &pack;
    bad_layout(&l, "its key is not a universal or local set's", "a pack as a nest");
    t[0]        = klv_tags[3];
    t[1]        = klv_uas_tags[0];
    t[1].more   = &klv_one;
    t[0].inner  = &t[1];
    t[0].ninner = 1;
    bad_layout(&l, "tag 0x02 has `more` set", "a key in a local set");
    t[1]     = klv_uas_tags[0];
    t[1].tag = 0x10000000u;
    bad_layout(&l, "tag 0x10000000 is wider than a tag", "a tag past four bytes");
    t[1].tag  = 0x10000u;
    t[0].more = &klv_mxf;
    bad_layout(&l, "tag 0x00010000 is wider than a tag", "a tag past two bytes");
    l       = klv_layout(klv_tags, 5);
    l.order = CF_TLV_BIG;
    bad_layout(&l, "KLV has no widths to set", "a byte order");
    l.order = 0;
    l.flags = CF_TLV_END;
    bad_layout(&l, "KLV has no end tag", "an end tag");
    l.flags = CF_TLV_PADDING;
    bad_layout(&l, "CF_TLV_PADDING is BER-TLV's", "padding");
    l.flags       = 0;
    l.field_order = CF_TLV_ORDER_LTV;
    bad_layout(&l, "are the fixed layout's", "another field order");
    l      = klv_layout(self, 1);
    l.kind = 4;
    bad_layout(&l, "kind 4 is not", "a fifth kind");

    self[0].inner = self;
    l.kind        = CF_TLV_KLV;
    check(cf_tlv_codec(&c, &l, err), "a universal set that holds itself");
    two_ways[0].inner = two_ways;
    l.tags            = two_ways;
    bad_layout(&l, "has `more` set", "one table as keys and as a local set's tags");
}

/* A layout refuses the same keys as cf_key_valid. The long test keys
   live off the stack. */
static void layout_key_rule(const char* key, const char* what) {
    cf_tlv_layout l = dev_layout();
    cf_tlv_tag    t;
    cf_codec      c;
    cf_error*     err = fresh_error();
    cf_bool       accepted;

    t       = dev_tags[0];
    t.key   = key;
    l.tags  = &t;
    l.ntags = 1;

    accepted = cf_tlv_codec(&c, &l, err) ? CF_TRUE : CF_FALSE;
    check(accepted == (cf_key_valid(key, strlen(key)) ? CF_TRUE : CF_FALSE), what);
}

static void test_layout_key_rule(void) {
    static char longest[CF_KEY_MAX];
    static char too_long[CF_KEY_MAX + 1];

    memset(longest, 'k', CF_KEY_MAX - 1);
    longest[CF_KEY_MAX - 1] = '\0';
    memset(too_long, 'k', CF_KEY_MAX);
    too_long[CF_KEY_MAX] = '\0';

    layout_key_rule("a", "a one-letter key is judged as the key space judges it");
    layout_key_rule("a.b", "a dotted key is judged as the key space judges it");
    layout_key_rule("a-b_c.9",
                    "dash, underscore and digit are judged as the key space does");
    layout_key_rule("A", "an uppercase key is judged as the key space judges it");
    layout_key_rule("a..b", "an empty segment is judged as the key space judges it");
    layout_key_rule(".a", "a leading dot is judged as the key space judges it");
    layout_key_rule("a.", "a trailing dot is judged as the key space judges it");
    layout_key_rule("a b", "a space is judged as the key space judges it");
    layout_key_rule(longest, "the longest key is judged as the key space judges it");
    layout_key_rule(too_long,
                    "one byte past the longest is judged as the key space does");
}

int main(void) {
    cf_error* err = fresh_error();

    g_dev = dev_layout();
    check(cf_tlv_codec(&g_devcfg, &g_dev, err), "the layout makes a codec");
    if (err->message[0] != '\0') {
        printf("  %s\n", err->message);
    }
    {
        char kind[160];
        cf_codec_kind(&g_devcfg, kind, sizeof kind);
        check_text(kind, "binary, schema-bound, typed, arrays, read",
                   "a layout's codec is a binary one that needs the layout");
    }
    test_flat();
    test_file();
    test_read_refusals();
    test_layout_refusals();
    test_integer_widths();
    test_nested();
    test_nested_refusals();
    test_ber();
    test_ber_refusals();
    test_emv_fci();
    test_der();
    test_simple();
    test_simple_layouts();
    test_layout_from_before();
    test_wide();
    test_ltv();
    test_tvl();
    test_implied();
    test_packed();
    test_free_layouts();
    test_klv();
    test_klv_layouts();
    test_layout_key_rule();
    return cf_test_done();
}

#else /* !CF_WITH_TLV */

static void test_off(void) {
    cf_tlv_layout l   = CF_TLV_LAYOUT_INIT;
    cf_error*     err = fresh_error();
    cf_codec      c;

    l.name = "devcfg";
    check(!cf_tlv_codec(&c, &l, err), "a build without TLV makes no codec");
    has(err->message, "CF_WITH_TLV", "and names the option");
}

int main(void) {
    test_off();
    return cf_test_done();
}

#endif /* CF_WITH_TLV */
