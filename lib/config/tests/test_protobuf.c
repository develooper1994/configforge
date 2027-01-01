/*
 * test_protobuf.c - Protocol Buffers by a descriptor set (D-262): what Google's own
 * library writes and reads (protobuf_vectors.h); the freedoms of the wire format, in
 * messages made here; the refusals, each at its byte; schemas that are none; and what
 * a hostile message may cost.
 */

#include <configforge/cf_dom.h>
#include <configforge/cf_serialize.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_test.h"

/* The name says what the codec is for. */
static cf_codec_schema named(int kind, const void* bytes, size_t n, const char* top) {
    cf_codec_schema s = CF_CODEC_SCHEMA_INIT;

    s.kind    = kind;
    s.name    = "settings";
    s.bytes   = bytes;
    s.n       = n;
    s.message = top;
    return s;
}

static void no_codec(const cf_codec_schema* s, int code, const char* words) {
    cf_codec c;
    cf_error err = CF_ERROR_INIT;

    check(!cf_schema_codec(&c, s, &err), words);
    has(err.message, words, words);
    check(err.code == code, words);
    check(c.decode_self == NULL && c.caps == 0u, "and `out` reads nothing");
    cf_error_clear(&err);
}

/* What is no description of a codec, in every build. */
static void test_definitions(void) {
    static const unsigned char one[] = {0x0A, 0x00};
    cf_codec_schema            s     = named(9, one, sizeof one, "t.All");
    cf_codec                   c;
    cf_error                   err = CF_ERROR_INIT;

    no_codec(&s, CF_E_DEFINITION, "schema 'settings': no kind of schema is numbered 9");
    no_codec(NULL, CF_E_DEFINITION, "no schema");
    s      = named(CF_SCHEMA_PROTOBUF, one, sizeof one, "t.All");
    s.size = 8;
    no_codec(&s, CF_E_DEFINITION, "CF_CODEC_SCHEMA_INIT");
    s      = named(CF_SCHEMA_PROTOBUF, one, sizeof one, "t.All");
    s.name = NULL;
    no_codec(&s, CF_E_DEFINITION, "without a name for its codec");
    s = named(CF_SCHEMA_PROTOBUF, one, sizeof one, NULL);
    no_codec(&s, CF_E_DEFINITION, "without its bytes or the name of its message");
    s = named(CF_SCHEMA_PROTOBUF, NULL, 4u, "t.All");
    no_codec(&s, CF_E_DEFINITION, "without its bytes");
    s         = named(CF_SCHEMA_PROTOBUF, one, sizeof one, "t.All");
    s.unknown = 7;
    no_codec(&s, CF_E_DEFINITION, "`unknown` is neither");
    s.unknown = 0;
    s.extend  = 2u;
    no_codec(&s, CF_E_DEFINITION,
             "schema 'settings': `extend` is neither CF_SCHEMA_EXTEND_REFUSE nor "
             "CF_SCHEMA_EXTEND_READ");
    s.extend = CF_SCHEMA_EXTEND_READ;
    s.kind   = CF_SCHEMA_THRIFT_BINARY;
    no_codec(&s, CF_E_DEFINITION, "schema 'settings': only Protocol Buffers has ext");
    s.extend = CF_SCHEMA_EXTEND_REFUSE;
    s.kind   = CF_SCHEMA_PROTOBUF;
    check(!cf_schema_codec_sized(&c, offsetof(cf_codec, data), &s, &err),
          "a cf_codec from before 1.5");
    has(err.message, "no room for a schema", "and says so");
    cf_error_clear(&err);
#if !CF_WITH_PROTOBUF
    no_codec(&s, CF_E_CAPABILITY, "compiled without CF_WITH_PROTOBUF");
#endif
}

#if CF_WITH_PROTOBUF

#include "protobuf_vectors.h"

#include "schema_sink.h"

/* The codec of a message of the vectors' schema. */
static cf_codec_schema g_s[4];
static cf_codec        g_all;  /* t.All */
static cf_codec        g_skip; /* and one that passes over what it does not have */
static cf_codec        g_old;  /* t.base.Old */
static cf_codec        g_in;   /* t.All.Inner, named with the dot */

static void codecs(void) {
    cf_error err = CF_ERROR_INIT;

    g_s[0] = named(CF_SCHEMA_PROTOBUF, pv_schema, sizeof pv_schema, "t.All");
    g_s[1] = named(CF_SCHEMA_PROTOBUF, pv_schema, sizeof pv_schema, "t.All");
    g_s[2] = named(CF_SCHEMA_PROTOBUF, pv_schema, sizeof pv_schema, "t.base.Old");
    g_s[3] = named(CF_SCHEMA_PROTOBUF, pv_schema, sizeof pv_schema, ".t.All.Inner");
    g_s[0].extensions = ".pb";
    g_s[1].unknown    = CF_SCHEMA_UNKNOWN_SKIP;
    check(cf_schema_codec(&g_all, &g_s[0], &err), err.message);
    check(cf_schema_codec(&g_skip, &g_s[1], &err), err.message);
    check(cf_schema_codec(&g_old, &g_s[2], &err), err.message);
    check(cf_schema_codec(&g_in, &g_s[3], &err), err.message);
    check(strcmp(g_all.name, "settings") == 0 && strcmp(g_all.extensions, ".pb") == 0,
          "the codec has the schema's name and extensions");
    check((g_all.caps &
           (CF_CODEC_READ | CF_CODEC_SCHEMA | CF_CODEC_NAMED_ONLY | CF_CODEC_BINARY)) ==
              (CF_CODEC_READ | CF_CODEC_SCHEMA | CF_CODEC_NAMED_ONLY | CF_CODEC_BINARY),
          "it reads, by its name only");
#if CF_WITH_EMIT && CF_WITH_DOM
    check((g_all.caps & CF_CODEC_WRITE) != 0u && g_all.encode_tree != NULL,
          "and writes a whole document");
#else
    check((g_all.caps & CF_CODEC_WRITE) == 0u, "and writes none");
#endif
    cf_error_clear(&err);
}

/* `text`, a "path=value" and a newline for each value, in any order. */
static void test_vectors(void) {
    size_t i;

    for (i = 0; i < sizeof pv_vectors / sizeof pv_vectors[0]; ++i) {
        const pv_vector* v     = &pv_vectors[i];
        cf_error         err   = CF_ERROR_INIT;
        long             lines = 0;
        size_t           k;

#if !CF_WITH_REAL
        if (i < 2) {
            continue; /* which have reals */
        }
#endif
        check(read_by(&g_all, v->p, v->n, &err), err.message);
        for (k = 0; v->is[k] != NULL; ++k) {
            char want[512];

            sprintf(want, "%s\n", v->is[k]);
            has(g_h.lines, want, want);
            ++lines;
        }
        check(g_h.values + g_h.empties == lines,
              "no value that the reference does not read");
        cf_error_clear(&err);
    }
}

#if CF_WITH_DOM && CF_WITH_EMIT
/* A message read into a tree and written by its codec: how many bytes, in `to`; 0 with
   the error. */
static size_t written(const cf_codec* c, const void* p, size_t n, char* to, size_t cap,
                      cf_error* err) {
    cf_blob in;
    cf_sink out;
    cf_dom* tree;
    cf_bool ok = CF_FALSE;

    memset(&in, 0, sizeof in);
    in.p    = (const char*)p;
    in.n    = n;
    in.name = "<message>";
    cf_sink_init(&out, to, cap);
    tree = cf_dom_read(c, &in, NULL, err);
    if (tree != NULL) {
        ok = cf_dom_write(tree, c, &out, err);
    }
    cf_dom_free(tree);
    return (ok && !cf_sink_overflowed(&out)) ? out.len : 0u;
}

/* What Google's protobuf wrote is written again to the same bytes. */
static void test_written(void) {
    size_t i;

    for (i = 0; i < sizeof pv_vectors / sizeof pv_vectors[0]; ++i) {
        const pv_vector* v   = &pv_vectors[i];
        cf_error         err = CF_ERROR_INIT;
        static char      first[2048];
        static char      again[2048];
        size_t           n;

#if !CF_WITH_REAL
        if (i < 2) {
            continue; /* which have reals */
        }
#endif
        n = written(&g_all, v->p, v->n, first, sizeof first, &err);
        check(n != 0u, err.message);
        if (v->p != pv_merged) { /* two messages, one behind the other */
            check(n == v->n && memcmp(first, v->p, n) == 0, "the reference's bytes");
        }
        check(written(&g_all, first, n, again, sizeof again, &err) == n &&
                  memcmp(first, again, n) == 0,
              "and written once more, the same");
        cf_error_clear(&err);
    }
}
#endif

#if CF_WITH_DOM && CF_WITH_EMIT && CF_WITH_JSON
/* A JSON document written by `c`: `want` its bytes, or NULL and the words of the
   refusal. */
static void from_json(const cf_codec* c, const char* json, const char* want, size_t n,
                      const char* words) {
    cf_error err = CF_ERROR_INIT;
    cf_blob  in;
    cf_sink  out;
    cf_dom*  tree;
    char     to[256];

    memset(&in, 0, sizeof in);
    in.p    = json;
    in.n    = strlen(json);
    in.name = "<json>";
    cf_sink_init(&out, to, sizeof to);
    tree = cf_dom_read(cf_codec_by_name("json"), &in, NULL, &err);
    check(tree != NULL, err.message);
    if (want != NULL) {
        check(cf_dom_write(tree, c, &out, &err), err.message);
        check(out.len == n && memcmp(to, want, n) == 0, json);
    } else {
        check(!cf_dom_write(tree, c, &out, &err), json);
        has(err.message, words, words);
        check(out.len == 0u, "nothing is written of what is refused");
    }
    cf_dom_free(tree);
    cf_error_clear(&err);
}

#define GIVES(c, json, bytes) from_json(c, json, bytes, sizeof(bytes) - 1u, NULL)
#define NOT(c, json, words) from_json(c, json, NULL, 0u, words)

static void test_from_json(void) {
    char deep[256];
    int  i;

    /* By number, whatever the order; a proto3 field of its type's own value is not
       written, one that is optional is, and a null is not there. */
    GIVES(&g_all, "{\"s\": \"a\", \"i32\": 1}",
          "\x28\x01\x4A\x01"
          "a");
    GIVES(&g_all, "{\"s\": \"\", \"i32\": 0, \"b\": false, \"level\": \"DEBUG\"}", "");
    GIVES(&g_all, "{\"maybe\": 0, \"s\": null}", "\xA0\x01\x00");
    GIVES(&g_all, "{\"level\": \"NOTE\"}", "\x70\x01");
    GIVES(&g_all, "{\"level\": -7}", "\x70\xF9\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\x01");
    GIVES(&g_all, "{\"s32\": -1, \"list\": [1, 2], \"parts\": []}",
          "\x88\x01\x01\xC2\x01\x02\x01\x02");
    GIVES(&g_all, "{\"by_id\": {\"-5\": \"\"}}",
          "\xFA\x01\x0D\x08\xFB\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\x01\x12\x00");
    GIVES(&g_old, "{\"port\": 0, \"host\": \"\", \"rule\": [{}]}",
          "\x0A\x00\x10\x00\x1B\x1C");
    GIVES(&g_all, "{}", "");
#if CF_WITH_REAL
    GIVES(&g_all, "{\"f\": 2}", "\x15\x00\x00\x00\x40");
    NOT(&g_all, "{\"f\": 1e39}", "'f': a number past what a float holds");
    NOT(&g_all, "{\"d\": 9007199254740993}",
        "'d': a whole number that no double holds");
    NOT(&g_all, "{\"i32\": 1.5}", "'i32': its type is a whole number");
#endif

    NOT(&g_all, "{\"nope\": 1}",
        "settings: 'nope': the schema has no field of that name here");
    NOT(&g_all, "{\"one\": {\"more\": [{}, {\"n\": \"x\"}]}}",
        "'one.more[1].n': its type is a whole number");
    NOT(&g_all, "{\"by_flag\": {\"true\": {\"in\": {\"x\": 1}}}}",
        "'by_flag.true.in.x': the schema");
    NOT(&g_all, "{\"by_flag\": {\"yes\": {}}}",
        "'by_flag.yes': a map's key that is neither");
    NOT(&g_all, "{\"by_id\": {\"01\": \"\"}}",
        "'by_id.01': a map's key that is no whole");
    NOT(&g_all, "{\"by_id\": {\"2147483648\": \"\"}}", "a number past 32 bits");
    NOT(&g_all, "{\"by_id\": []}", "'by_id': its type is a map");
    /* One name twice, among a few and among many. */
    NOT(&g_all, "{\"by_id\": {\"1\": \"\", \"2\": \"\", \"1\": \"\"}}",
        "'by_id.1': it is given twice");
    NOT(&g_all,
        "{\"by_id\": {\"1\": \"\", \"2\": \"\", \"3\": \"\", \"4\": \"\", \"5\": \"\", "
        "\"6\": \"\", \"7\": \"\", \"8\": \"\", \"9\": \"\", \"4\": \"\"}}",
        "'by_id.4': it is given twice");
    NOT(&g_all, "{\"list\": 1}", "'list': its type is a list");
    NOT(&g_all, "{\"list\": [1, [2]]}",
        "'list[1]': a table or a list, and its type is a");
    NOT(&g_all, "{\"texts\": [\"a\", null]}", "'texts[1]': its type is a text");
    NOT(&g_all, "{\"one\": 1}", "'one': its type is a message");
    NOT(&g_all, "{\"b\": 1}", "'b': its type is a boolean");
    NOT(&g_all, "{\"s\": 1}", "'s': its type is a text");
    NOT(&g_all, "{\"i32\": 2147483648}", "'i32': a number past 32 bits");
    NOT(&g_all, "{\"u32\": -1}", "'u32': a number below 0");
    NOT(&g_all, "{\"u64\": -1}", "'u64': a number below 0");
    NOT(&g_all, "{\"level\": \"LOUD\"}", "'level': no value of its enum has that name");
    NOT(&g_all, "{\"raw\": \"x\"}",
        "'raw': bytes, which a configuration has no type for");
    NOT(&g_all, "{\"name\": \"a\", \"number\": 1}",
        "'number': another member of its oneof");
    NOT(&g_old, "{\"port\": 1}", "settings: '': it has to have 'host'");
    NOT(&g_all, "{\"old\": {}}", "settings: 'old': it has to have 'host'");

    /* One level more than is allowed. */
    strcpy(deep, "{\"one\":");
    for (i = 0; i < 3; ++i) {
        strcat(deep, "{\"in\":");
    }
    strcat(deep, "{}}}}}");
    {
        cf_error err = CF_ERROR_INIT;
        cf_blob  in;
        cf_sink  out;
        cf_dom*  tree;
        char     to[64];

        memset(&in, 0, sizeof in);
        in.p = deep;
        in.n = strlen(deep);
        tree = cf_dom_read(cf_codec_by_name("json"), &in, NULL, &err);
        check(tree != NULL, err.message);
        cf_sink_init(&out, to, sizeof to);
        check(cf_dom_write_within(tree, &g_all, 5u, &out, &err), err.message);
        check(!cf_dom_write_within(tree, &g_all, 4u, &out, &err), "a fifth level");
        has(err.message, "nests deeper than 4 levels", "the levels are said");
        cf_dom_free(tree);
        cf_error_clear(&err);
    }
}
#endif

#define READS(c, bytes, lines) reads(c, bytes, sizeof(bytes) - 1u, lines)
#define REFUSED(c, bytes, words) refused(c, bytes, sizeof(bytes) - 1u, words)

static void reads(const cf_codec* c, const void* p, size_t n, const char* lines) {
    cf_error err = CF_ERROR_INIT;

    check(read_by(c, p, n, &err), err.message);
    check_text(g_h.lines, lines, lines);
    cf_error_clear(&err);
}

static void refused(const cf_codec* c, const void* p, size_t n, const char* words) {
    cf_error err = CF_ERROR_INIT;

    check(!read_by(c, p, n, &err), words);
    has(err.message, words, words);
    cf_error_clear(&err);
}

/* A message may be written in more ways than one. */
static void test_freedoms(void) {
    READS(&g_all, "", "{}\n");
    /* the last of a field, and lists apart, packed and not */
    READS(&g_all, "\x28\x01\x28\x02", "i32=2\n");
    READS(&g_all, "\xC0\x01\x05\x28\x01\xC2\x01\x02\x06\x07\xC0\x01\x08",
          "list/0=5\nlist/1=6\nlist/2=7\nlist/3=8\ni32=1\n");
    READS(&g_all, "\xC2\x01\x00\xC2\x01\x01\x05", "list/0=5\n");
    /* a message in pieces is one */
    READS(&g_all, "\xC2\x02\x02\x08\x01\x28\x03\xC2\x02\x04\x12\x02\x08\x02",
          "one/n=1\none/in/n=2\ni32=3\n");
    /* the last member of a oneof, and nothing of one that came back */
    READS(&g_all, "\xAA\x01\x01\x61\xB0\x01\x05", "number=5\n");
    READS(&g_all, "\xBA\x01\x02\x08\x01\xB0\x01\x05\xBA\x01\x02\x12\x00",
          "inner/in/{}\n");
    /* an entry without a value, and without a key */
    READS(&g_all, "\xF2\x01\x03\x0A\x01\x61", "counts/a=0\n");
    READS(&g_all, "\xF2\x01\x02\x10\x07\xFA\x01\x02\x08\x01\x8A\x02\x00",
          "counts/=7\nby_id/1=\nby_num/0=DEBUG\n");
    READS(&g_all, "\x82\x02\x02\x08\x01", "by_flag/true/{}\n");
    /* a tag and a number in more bytes than they need */
    READS(&g_all, "\xA8\x80\x00\x81\x80\x80\x00", "i32=1\n");
    /* a message that is a group, and a group that is a message */
    READS(&g_all, "\xC3\x02\x08\x01\xC4\x02", "one/n=1\n");
    READS(&g_old, "\x0A\x01h\x1A\x03\x22\x01/", "host=h\nrule/0/path=/\n");
    READS(&g_in, "\x12\x02\x08\x01", "in/n=1\n");
    /* what a schema of today does not have */
    READS(&g_skip,
          "\x28\x01\xA0\x06\x01\xA1\x06\x01\x02\x03\x04\x05\x06\x07\x08"
          "\xA2\x06\x01x\xA3\x06\x08\x01\x0B\x0C\xA4\x06\xA5\x06\x01\x02\x03\x04",
          "i32=1\n");
}

static void test_refusals(void) {
    REFUSED(&g_all, "\xA0\x06\x01",
            "doc, byte 0: a field numbered 100, which the message 'All' does not have");
    REFUSED(&g_all, "\x28", "byte 0: the message ends inside a value");
    REFUSED(&g_all, "\x28\x80", "byte 0: the message ends inside a value");
    REFUSED(&g_all, "\x28\x01\x39\x01\x02\x03", "byte 2: the message ends inside a");
    REFUSED(&g_all, "\x4A\x05hi", "byte 0: a length past the end of its message");
    REFUSED(&g_all, "\xC2\x02\x02\x4A\x05", "byte 3: a length past the end of its");
    REFUSED(&g_all, "\x00\x01", "a field numbered 0, or past the most there is");
    REFUSED(&g_all, "\x80\x80\x80\x80\x10\x01", "a field numbered 0, or past the most");
    REFUSED(&g_all, "\x2F\x01", "a wire type that there is not");
    REFUSED(&g_all, "\x2C", "the end of a group that is not open");
    REFUSED(&g_all, "\xC3\x02\x08\x01\xCC\x02", "a group that another's end closes");
    REFUSED(&g_all, "\xC3\x02\x08\x01", "the message ends inside a value");
    REFUSED(&g_all, "\x2D\x01\x02\x03\x04", "of another type than the schema's");
    REFUSED(&g_all, "\x2A\x01\x01", "of another type than the schema's");
    REFUSED(&g_all, "\x18\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\x02", "past 64 bits");
    REFUSED(&g_all, "\x20\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\x01",
            "byte 1: an integer past 64 bits signed");
    REFUSED(&g_all, "\x28\x80\x80\x80\x80\x08", "byte 1: a number past 32 bits");
    REFUSED(&g_all, "\x28\xFF\xFF\xFF\xFF\xF7\xFF\xFF\xFF\xFF\x01", "past 32 bits");
    REFUSED(&g_all, "\x68\x80\x80\x80\x80\x10", "a number past 32 bits");
    REFUSED(&g_all, "\x88\x01\x80\x80\x80\x80\x10", "a number past 32 bits");
    REFUSED(&g_all, "\x40\x02", "byte 1: a boolean of 2");
    REFUSED(&g_all, "\x4A\x01\xFF", "UTF-8");
    REFUSED(&g_all, "\x9A\x01\x01x",
            "byte 3: bytes, which a configuration has no type");
    REFUSED(&g_all, "\xC2\x01\x02\x01\x80", "byte 4: the message ends inside a value");
    REFUSED(&g_all, "\x82\x02\x02\x08\x02", "a boolean of 2");
    REFUSED(&g_old, "\x0A\x01\xFF", "UTF-8"); /* proto2 */
    REFUSED(&g_old, "\x10\x50", "a message without 'host', which it has to have");
    REFUSED(&g_all, "\xCA\x02\x02\x10\x50", "byte 3: a message without 'host'");
}

/* No message costs more than its bytes; and one nested too deep is refused. */
static void test_costs(void) {
    static unsigned char doc[60000];
    cf_error             err = CF_ERROR_INIT;
    size_t               i;
    size_t               n;

    for (i = 0; i + 1u < sizeof doc; i += 2u) {
        doc[i]      = 0x28; /* i32, over and over: one value is kept */
        doc[i + 1u] = 0x01;
    }
    check(read_by(&g_all, doc, sizeof doc, &err), err.message);
    check(g_h.values == 1 && g_h.lent < 200000u, "a field that repeats is one value");
    for (i = 0; i + 2u < sizeof doc; i += 3u) {
        doc[i]      = 0xD2; /* parts, a message of nothing in three bytes */
        doc[i + 1u] = 0x01;
        doc[i + 2u] = 0x00;
    }
    check(read_by(&g_all, doc, sizeof doc, &err), err.message);
    check(g_h.empties == 20000 && g_h.lent < 40u * sizeof doc,
          "what is gathered is bounded by the bytes");

    /* one.in.in...: each a length around the next */
    i = sizeof doc;
    for (n = 0; n < 100u; ++n) {
        const size_t len = sizeof doc - i;

        doc[--i] = (unsigned char)((len < 128u) ? len : (len >> 7));
        if (len >= 128u) {
            doc[--i] = (unsigned char)((len & 0x7Fu) | 0x80u);
        }
        doc[--i] = 0x12;
    }
    check(!read_by(&g_in, doc + i, sizeof doc - i, &err), "a hundred deep");
    has(err.message, "nests deeper than", "and says so");
    for (i = 0; i < 100u; ++i) {
        doc[i] = 0x13; /* groups in one another, in a field that is passed over */
    }
    check(!read_by(&g_in, doc, 100u, &err), "a hundred groups");
    has(err.message, "groups nested deeper than the limit", "and says so");
    cf_error_clear(&err);
}

/* ------------------------------------------------------------------ *
 * Schemas
 * ------------------------------------------------------------------ */

static unsigned char g_set[4096];

/* `n` bytes at g_set + 512, with the tag and the length of what they are in. */
static size_t wrap(size_t n, unsigned tag) {
    memmove(g_set + 515, g_set + 512, n);
    g_set[512] = (unsigned char)tag;
    g_set[513] = (unsigned char)((n & 0x7Fu) | 0x80u);
    g_set[514] = (unsigned char)(n >> 7);
    return n + 3u;
}

/* A set of one file, whose body is `file`. */
static cf_codec_schema set_of(const char* file, size_t n) {
    memcpy(g_set + 512, file, n);
    return named(CF_SCHEMA_PROTOBUF, g_set + 512, wrap(n, 0x0A), "M");
}

#define NOT_A_SET(file, words) not_a_set(file, sizeof(file) - 1u, words)
static void not_a_set(const char* file, size_t n, const char* words) {
    const cf_codec_schema s = set_of(file, n);

    no_codec(&s, CF_E_DEFINITION, words);
}

/* A set that is one, whose message cannot be read by: the first document says so. */
#define SENSELESS(file, words) senseless(file, sizeof(file) - 1u, words)
static void senseless(const char* file, size_t n, const char* words) {
    const cf_codec_schema s   = set_of(file, n);
    cf_error              err = CF_ERROR_INIT;
    cf_codec              c;

    check(cf_schema_codec(&c, &s, &err), err.message);
    check(!read_by(&c, "", 0u, &err), words);
    has(err.message, words, words);
    has(err.message, "schema 'settings', byte ", "it is the schema's fault");
    check(err.code == CF_E_DEFINITION, "and the program's");
    cf_error_clear(&err);
}

static void test_schemas(void) {
    cf_codec_schema s =
        named(CF_SCHEMA_PROTOBUF, pv_schema, sizeof pv_schema, "t.Nothing");
    size_t i;

    no_codec(&s, CF_E_DEFINITION, "it does not define the message 't.Nothing'");
    s.message = "t.Level"; /* an enum */
    no_codec(&s, CF_E_DEFINITION, "does not define the message");
    s.message = "All"; /* the package is a part of the name */
    no_codec(&s, CF_E_DEFINITION, "does not define the message");
    s.message = "t.Al";
    no_codec(&s, CF_E_DEFINITION, "does not define the message");
    s.message = "";
    no_codec(&s, CF_E_DEFINITION, "does not define the message");
    s = named(CF_SCHEMA_PROTOBUF, "{\"a\":1}", 7u, "M");
    no_codec(&s, CF_E_DEFINITION, "byte ");
    s = named(CF_SCHEMA_PROTOBUF, "\x12\x01x", 3u, "M"); /* a file and not a set */
    no_codec(&s, CF_E_DEFINITION, "this is no FileDescriptorSet");
    /* cut anywhere, it is no schema, or one that has the message whole */
    for (i = 1; i < sizeof pv_schema; ++i) {
        cf_error err = CF_ERROR_INIT;
        cf_codec c;

        s = named(CF_SCHEMA_PROTOBUF, pv_schema, i, "t.All");
        check(!cf_schema_codec(&c, &s, &err), "a schema that was cut");
        cf_error_clear(&err);
    }

    NOT_A_SET("\x22\x00", "a message or an enum without a name");
    NOT_A_SET("\x22\x03\x0A\x01N", "does not define the message 'M'");
    NOT_A_SET("\x22\x03\x0A\x01\xFF", "a name that is not UTF-8");
    NOT_A_SET("\x22\x05\x0A\x01M\x12\x05", "a length past the end of its message");

    /* M's one field, in a descriptor of its own */
    SENSELESS("\x22\x05\x0A\x01M\x12\x00", "a field without a name or a number");
    SENSELESS("\x22\x0A\x0A\x01M\x12\x05\x0A\x01"
              "a\x18\x01",
              "a field without a type");
    SENSELESS("\x22\x0C\x0A\x01M\x12\x07\x0A\x01"
              "a\x18\x01\x28\x13",
              "a field without a type");
    SENSELESS("\x22\x0C\x0A\x01M\x12\x07\x0A\x01"
              "a\x18\x01\x28\x0B",
              "a field without a type");
    SENSELESS("\x22\x0C\x0A\x01M\x12\x07\x0A\x01"
              "\xFF\x18\x01\x28\x05",
              "a name that is not UTF-8");
    SENSELESS("\x22\x0F\x0A\x01M\x12\x0A\x0A\x01"
              "a\x18\x01\x28\x0B\x32\x01M",
              "by less than its full name");
    SENSELESS("\x22\x10\x0A\x01M\x12\x0B\x0A\x01"
              "a\x18\x01\x28\x0B\x32\x02.N",
              "a type that the set does not define; protoc --include_imports");
    SENSELESS("\x22\x0E\x0A\x01M\x12\x09\x0A\x01"
              "a\x18\x01\x28\x05\x48\x00",
              "a oneof that the message does not have");
    SENSELESS("\x22\x15\x0A\x01M\x12\x07\x0A\x01"
              "a\x18\x01\x28\x05\x12\x07\x0A\x01"
              "b\x18\x01\x28\x05",
              "two fields of one number");
    SENSELESS("\x22\x15\x0A\x01M\x12\x07\x0A\x01"
              "a\x18\x01\x28\x05\x12\x07\x0A\x01"
              "a\x18\x02\x28\x05",
              "two fields of one name");
    SENSELESS("\x2A\x03\x0A\x01"
              "E\x22\x10\x0A\x01M\x12\x0B\x0A\x01"
              "a\x18\x01\x28\x0E\x32\x02.E",
              "an enum without a value");
    SENSELESS("\x2A\x05\x0A\x01"
              "E\x12\x00\x22\x10\x0A\x01M\x12\x0B\x0A\x01"
              "a\x18\x01\x28\x0E\x32\x02.E",
              "an enum's value without a name");
    SENSELESS("\x2A\x08\x0A\x01"
              "E\x12\x03\x0A\x01\xFF\x22\x10\x0A\x01M\x12\x0B\x0A\x01"
              "a\x18\x01\x28\x0E\x32\x02.E",
              "a name that is not UTF-8");
    SENSELESS("\x22\x07\x0A\x01M\x3A\x02\x38\x01", "a map that is no key and value");
}

/* Of package t: enum E { nine = 9; five = 5; cinq = 5; one = 1; less = -1; two = 2; },
   message V { y = 2; x = 1 }, message R { required x = 1 }, and message M, its fields
   in falling numbers: repeated E e = 9; map<int32, V> i = 7; map<string, R> r = 4;
   map<string, V> v = 3. Written by Google's library, as the next one. */
static const unsigned char g_maps[] = {
    0x0A, 0xFA, 0x02, 0x0A, 0x07, 0x61, 0x2E, 0x70, 0x72, 0x6F, 0x74, 0x6F, 0x12, 0x01,
    0x74, 0x22, 0x19, 0x0A, 0x01, 0x56, 0x12, 0x09, 0x0A, 0x01, 0x79, 0x18, 0x02, 0x20,
    0x01, 0x28, 0x05, 0x12, 0x09, 0x0A, 0x01, 0x78, 0x18, 0x01, 0x20, 0x01, 0x28, 0x05,
    0x22, 0x0E, 0x0A, 0x01, 0x52, 0x12, 0x09, 0x0A, 0x01, 0x78, 0x18, 0x01, 0x20, 0x02,
    0x28, 0x05, 0x22, 0xEC, 0x01, 0x0A, 0x01, 0x4D, 0x12, 0x0F, 0x0A, 0x01, 0x65, 0x18,
    0x09, 0x20, 0x03, 0x28, 0x0E, 0x32, 0x04, 0x2E, 0x74, 0x2E, 0x45, 0x12, 0x16, 0x0A,
    0x01, 0x69, 0x18, 0x07, 0x20, 0x03, 0x28, 0x0B, 0x32, 0x0B, 0x2E, 0x74, 0x2E, 0x4D,
    0x2E, 0x49, 0x45, 0x6E, 0x74, 0x72, 0x79, 0x12, 0x16, 0x0A, 0x01, 0x72, 0x18, 0x04,
    0x20, 0x03, 0x28, 0x0B, 0x32, 0x0B, 0x2E, 0x74, 0x2E, 0x4D, 0x2E, 0x52, 0x45, 0x6E,
    0x74, 0x72, 0x79, 0x12, 0x16, 0x0A, 0x01, 0x76, 0x18, 0x03, 0x20, 0x03, 0x28, 0x0B,
    0x32, 0x0B, 0x2E, 0x74, 0x2E, 0x4D, 0x2E, 0x56, 0x45, 0x6E, 0x74, 0x72, 0x79, 0x1A,
    0x2E, 0x0A, 0x06, 0x49, 0x45, 0x6E, 0x74, 0x72, 0x79, 0x12, 0x0B, 0x0A, 0x03, 0x6B,
    0x65, 0x79, 0x18, 0x01, 0x20, 0x01, 0x28, 0x05, 0x12, 0x13, 0x0A, 0x05, 0x76, 0x61,
    0x6C, 0x75, 0x65, 0x18, 0x02, 0x20, 0x01, 0x28, 0x0B, 0x32, 0x04, 0x2E, 0x74, 0x2E,
    0x56, 0x3A, 0x02, 0x38, 0x01, 0x1A, 0x2E, 0x0A, 0x06, 0x52, 0x45, 0x6E, 0x74, 0x72,
    0x79, 0x12, 0x0B, 0x0A, 0x03, 0x6B, 0x65, 0x79, 0x18, 0x01, 0x20, 0x01, 0x28, 0x09,
    0x12, 0x13, 0x0A, 0x05, 0x76, 0x61, 0x6C, 0x75, 0x65, 0x18, 0x02, 0x20, 0x01, 0x28,
    0x0B, 0x32, 0x04, 0x2E, 0x74, 0x2E, 0x52, 0x3A, 0x02, 0x38, 0x01, 0x1A, 0x2E, 0x0A,
    0x06, 0x56, 0x45, 0x6E, 0x74, 0x72, 0x79, 0x12, 0x0B, 0x0A, 0x03, 0x6B, 0x65, 0x79,
    0x18, 0x01, 0x20, 0x01, 0x28, 0x09, 0x12, 0x13, 0x0A, 0x05, 0x76, 0x61, 0x6C, 0x75,
    0x65, 0x18, 0x02, 0x20, 0x01, 0x28, 0x0B, 0x32, 0x04, 0x2E, 0x74, 0x2E, 0x56, 0x3A,
    0x02, 0x38, 0x01, 0x2A, 0x4A, 0x0A, 0x01, 0x45, 0x12, 0x08, 0x0A, 0x04, 0x6E, 0x69,
    0x6E, 0x65, 0x10, 0x09, 0x12, 0x08, 0x0A, 0x04, 0x66, 0x69, 0x76, 0x65, 0x10, 0x05,
    0x12, 0x08, 0x0A, 0x04, 0x63, 0x69, 0x6E, 0x71, 0x10, 0x05, 0x12, 0x07, 0x0A, 0x03,
    0x6F, 0x6E, 0x65, 0x10, 0x01, 0x12, 0x11, 0x0A, 0x04, 0x6C, 0x65, 0x73, 0x73, 0x10,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x01, 0x12, 0x07, 0x0A, 0x03,
    0x74, 0x77, 0x6F, 0x10, 0x02, 0x1A, 0x02, 0x10, 0x01, 0x62, 0x06, 0x70, 0x72, 0x6F,
    0x74, 0x6F, 0x32};

/* Edition 2023: string host = 1 [features.field_presence = LEGACY_REQUIRED];
   int32 port = 2; */
static const unsigned char g_legacy[] = {
    0x0A, 0x41, 0x0A, 0x07, 0x61, 0x2E, 0x70, 0x72, 0x6F, 0x74, 0x6F, 0x12, 0x01, 0x74,
    0x22, 0x26, 0x0A, 0x01, 0x4D, 0x12, 0x13, 0x0A, 0x04, 0x68, 0x6F, 0x73, 0x74, 0x18,
    0x01, 0x20, 0x01, 0x28, 0x09, 0x42, 0x05, 0xAA, 0x01, 0x02, 0x08, 0x03, 0x12, 0x0C,
    0x0A, 0x04, 0x70, 0x6F, 0x72, 0x74, 0x18, 0x02, 0x20, 0x01, 0x28, 0x05, 0x62, 0x08,
    0x65, 0x64, 0x69, 0x74, 0x69, 0x6F, 0x6E, 0x73, 0x70, 0xE8, 0x07};

static void test_orders(void) {
    cf_codec_schema s   = named(CF_SCHEMA_PROTOBUF, g_maps, sizeof g_maps, "t.M");
    cf_error        err = CF_ERROR_INIT;
    cf_codec        c;

    check(cf_schema_codec(&c, &s, &err), err.message);
    /* the numbers of a schema may fall, and the first of two names is a number's */
    READS(&c,
          "\x48\x09\x48\x05\x48\x01\x48\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\x01"
          "\x48\x02\x48\x03",
          "e/0=nine\ne/1=five\ne/2=one\ne/3=less\ne/4=two\ne/5=3\n");
    /* the later of two entries with one key is the value, and not their union */
    READS(&c,
          "\x1A\x07\x0A\x01\x61\x12\x02\x08\x01\x1A\x07\x0A\x01\x62\x12\x02\x08\x03"
          "\x1A\x07\x0A\x01\x61\x12\x02\x10\x02\x1A\x04\x12\x02\x08\x04"
          "\x1A\x06\x0A\x00\x12\x02\x10\x05",
          "v/b/x=3\nv/a/y=2\nv//y=5\n");
    READS(&c,
          "\x3A\x06\x08\x07\x12\x02\x08\x01\x3A\x02\x08\x08"
          "\x3A\x06\x08\x07\x12\x02\x10\x02",
          "i/8/{}\ni/7/y=2\n");
    /* keys that fall, and two of them twice */
    READS(&c,
          "\x3A\x06\x08\x05\x12\x02\x08\x01\x3A\x06\x08\x03\x12\x02\x08\x02"
          "\x3A\x06\x08\x03\x12\x02\x08\x03\x3A\x06\x08\x01\x12\x02\x08\x04"
          "\x3A\x06\x08\x05\x12\x02\x08\x05",
          "i/3/x=3\ni/1/x=4\ni/5/x=5\n");
    /* one that is replaced is read all the same, and what is wrong with it is said */
    REFUSED(&c,
            "\x1A\x06\x0A\x01\x61\x12\x01\x08"
            "\x1A\x07\x0A\x01\x61\x12\x02\x08\x01",
            "byte 7: ");
    REFUSED(&c,
            "\x1A\x07\x0A\x01\x61\x12\x02\x38\x01"
            "\x1A\x07\x0A\x01\x61\x12\x02\x08\x01",
            "a field numbered 7, which the message");
    /* the empty message that an entry leaves out is where the entry is */
    REFUSED(&c, "\x1A\x00\x22\x03\x0A\x01\x61", "byte 4: a message without 'x'");

    s = named(CF_SCHEMA_PROTOBUF, g_legacy, sizeof g_legacy, "t.M");
    check(cf_schema_codec(&c, &s, &err), err.message);
    REFUSED(&c, "\x10\x50", "byte 0: a message without 'host', which it has to have");
    READS(&c, "\x0A\x01h", "host=h\n");
    cf_error_clear(&err);
}

/* ------------------------------------------------------------------ *
 * Extensions (D-282)
 * ------------------------------------------------------------------ */

static cf_codec_schema extending(const void* bytes, size_t n, const char* top) {
    cf_codec_schema s = named(CF_SCHEMA_PROTOBUF, bytes, n, top);

    s.extend = CF_SCHEMA_EXTEND_READ;
    return s;
}

/* One file, whose first document says what is wrong with its extensions. */
#define UNFIT(file, words) unfit(file, sizeof(file) - 1u, words)
static void unfit(const char* file, size_t n, const char* words) {
    cf_codec_schema s   = set_of(file, n);
    cf_error        err = CF_ERROR_INIT;
    cf_codec        c;

    check(cf_schema_codec(&c, &s, &err), err.message);
    check(read_by(&c, "", 0u, &err), "nobody asks for them: nothing is wrong");
    s.extend = CF_SCHEMA_EXTEND_READ;
    check(cf_schema_codec(&c, &s, &err), err.message);
    check(!read_by(&c, "", 0u, &err), words);
    has(err.message, words, words);
    has(err.message, "schema 'settings', byte ", "it is the schema's fault");
    check(err.code == CF_E_DEFINITION, "and the program's");
    cf_error_clear(&err);
}

/* message M with the numbers from 2 to 9 opened, and one extension of it. */
#define OPEN_M "\x22\x09\x0A\x01M\x2A\x04\x08\x02\x10\x0A"
#define EXT(length, body) "\x3A" length "\x12\x02.M" body

static void test_extensions(void) {
    cf_codec_schema s   = extending(pv_ext_schema, sizeof pv_ext_schema, "t.ext.Top");
    cf_error        err = CF_ERROR_INIT;
    cf_codec        c;
    size_t          k;

    check(cf_schema_codec(&c, &s, &err), err.message);
    check(read_by(&c, pv_ext, sizeof pv_ext, &err), err.message);
    for (k = 0; pv_ext_is[k] != NULL; ++k) {
        char want[512];

        sprintf(want, "%s\n", pv_ext_is[k]);
        has(g_h.lines, want, want);
    }
    check(g_h.values + g_h.empties == (long)k, "and no other value");
    /* storage that ends at any place is said, and nothing is left behind */
    for (g_lends = 0; !read_by(&c, pv_ext, sizeof pv_ext, &err); ++g_lends) {
        check(err.message[0] != '\0' && g_lends < BLOCKS, "no more storage");
        cf_error_clear(&err);
    }
    check(g_lends > 8, "each place was met");
    g_lends = -1;
    /* a number of the range that no extension has */
    REFUSED(&c, "\x0A\x06\x0A\x01h\x90\x09\x01",
            "a field numbered 146, which the message 'Old' does not have");

    /* not asked for, they are fields that the schema does not have */
    s.extend = CF_SCHEMA_EXTEND_REFUSE;
    check(cf_schema_codec(&c, &s, &err), err.message);
    check(!read_by(&c, pv_ext, sizeof pv_ext, &err), "an extension is refused");
    has(err.message, "which the message 'Old' does not have", "as before 2.8");
    /* a structure from before 2.8 ends before the member, whatever is there */
    s.size = offsetof(cf_codec_schema, extend);
    memset(&s.extend, 0xFF, sizeof s.extend);
    check(cf_schema_codec(&c, &s, &err), err.message);
    check(!read_by(&c, pv_ext, sizeof pv_ext, &err), "and it is not looked at");
    has(err.message, "which the message 'Old' does not have", "by the reader neither");

    /* two of them that differ from fit in one thing each; the first fits */
    s        = set_of(OPEN_M EXT("\x0B", "\x0A\x01x\x18\x09\x28\x05"), 24u);
    s.extend = CF_SCHEMA_EXTEND_READ;
    check(cf_schema_codec(&c, &s, &err), err.message);
    READS(&c, "\x48\x07", "[x]=7\n");
    s        = set_of(OPEN_M EXT("\x0B", "\x0A\x01x\x18\x02\x28\x05"), 24u);
    s.extend = CF_SCHEMA_EXTEND_READ;
    check(cf_schema_codec(&c, &s, &err), err.message);
    READS(&c, "\x10\x07", "[x]=7\n"); /* the first number of the range */
    UNFIT(OPEN_M EXT("\x0B", "\x0A\x01x\x18\x0A\x28\x05"),
          "an extension outside the ranges that its message opens");
    UNFIT(OPEN_M EXT("\x0B", "\x0A\x01x\x18\x01\x28\x05"), "outside the ranges");
    UNFIT("\x22\x03\x0A\x01M" EXT("\x0B", "\x0A\x01x\x18\x09\x28\x05"),
          "outside the ranges");
    UNFIT(OPEN_M EXT("\x0B", "\x0A\x01x\x18\x09\x28\x05")
              EXT("\x0B", "\x0A\x01y\x18\x09\x28\x05"),
          "a message with two fields of one number");
    UNFIT(OPEN_M EXT("\x0B", "\x0A\x01x\x18\x08\x28\x05")
              EXT("\x0B", "\x0A\x01x\x18\x09\x28\x05"),
          "a message with two fields of one name");
    UNFIT("\x22\x09\x0A\x01M\x2A\x04\x08\x0A\x10\x02" EXT("\x0B",
                                                          "\x0A\x01x\x18\x09\x28\x05"),
          "outside the ranges"); /* which ends before it starts */
    UNFIT("\x22\x12\x0A\x01M\x2A\x04\x08\x02\x10\x0A\x12\x07\x0A\x01"
          "f\x18\x09\x28\x05" EXT("\x0B", "\x0A\x01x\x18\x09\x28\x05"),
          "a message with two fields of one number"); /* the other its own */
    UNFIT(OPEN_M EXT("\x08", "\x18\x09\x28\x05"), "a field without a name");
    UNFIT(OPEN_M EXT("\x0B", "\x0A\x01\xFF\x18\x09\x28\x05"), "not UTF-8");
    UNFIT(OPEN_M "\x3A\x0A\x12\x01M\x0A\x01x\x18\x09\x28\x05",
          "an extension that does not give the full name of the message it extends");
    UNFIT(OPEN_M "\x3A\x07\x0A\x01x\x18\x09\x28\x05", "does not give the full name");
    UNFIT("\x22\x07\x0A\x01M\x2A\x02\x08\x80" EXT("\x04", ""), "ends inside a value");
    UNFIT("\x22\x0B\x0A\x01M\x2A\x06\x10\xFF\xFF\xFF\xFF\x0F" EXT("\x04", ""),
          "a range of extensions past the most there is");
    UNFIT("\x22\x0D\x0A\x01M\x2A\x04\x08\x02\x10\x0A\x3A\x02\x08\x01" EXT(
              "\x0B", "\x0A\x01x\x18\x09\x28\x05"),
          "a MessageSet, whose extensions have a form of their own");

    /* a name of 1024 bytes with its brackets, and one of a byte more */
    for (k = 1022u; k <= 1023u; ++k) {
        static const char open[] = OPEN_M "\x3A";
        static char       set[1100];
        size_t            n = sizeof open - 1u;

        memcpy(set, open, n);
        set[n++] = (char)(((k + 11u) & 0x7Fu) | 0x80u);
        set[n++] = 8;
        memcpy(&set[n], "\x12\x02.M\x0A", 5u);
        n += 5u;
        set[n++] = (char)((k & 0x7Fu) | 0x80u);
        set[n++] = 7;
        memset(&set[n], 'p', k);
        memcpy(&set[n + k], "\x18\x09\x28\x05", 4u);
        s        = set_of(set, n + k + 4u);
        s.extend = CF_SCHEMA_EXTEND_READ;
        check(cf_schema_codec(&c, &s, &err), err.message);
        check(read_by(&c, "\x48\x07", 2u, &err) == (k == 1022u), "1024 bytes at most");
    }
    has(err.message, "an extension's name past 1024 bytes", "and says so");

    /* of a message that is not in the set, no document has any */
    s = set_of("\x22\x03\x0A\x01M\x3A\x0B\x12\x02.N\x0A\x01x\x18\x09\x28\x05", 18u);
    s.extend = CF_SCHEMA_EXTEND_READ;
    check(cf_schema_codec(&c, &s, &err), err.message);
    READS(&c, "", "{}\n");
    cf_error_clear(&err);
}

/* 4096 extensions, each in a range of its own that falls, and one document with them
   all: linear, and none of them lost. */
static void test_many_extensions(void) {
    static unsigned char set[4096u * 40u];
    static unsigned char doc[4096u * 4u];
    cf_codec_schema      s;
    cf_error             err = CF_ERROR_INIT;
    cf_codec             c;
    size_t               n = 0;
    size_t               m;
    size_t               d = 0;
    unsigned             i;

    n += 4u; /* the file's tag and length */
    n += 4u; /* the message's */
    set[n++] = 0x0A;
    set[n++] = 1;
    set[n++] = 'M';
    for (i = 4096u; i != 0u; --i) {
        const unsigned low = 1023u + i; /* two bytes, and so the one after it */

        set[n++] = 0x2A;
        set[n++] = 6;
        set[n++] = 0x08;
        set[n++] = (unsigned char)(low | 0x80u);
        set[n++] = (unsigned char)(low >> 7);
        set[n++] = 0x10;
        set[n++] = (unsigned char)((low + 1u) | 0x80u);
        set[n++] = (unsigned char)((low + 1u) >> 7);
    }
    m      = n - 8u;
    set[4] = 0x22;
    set[5] = (unsigned char)(m | 0x80u);
    set[6] = (unsigned char)((m >> 7) | 0x80u);
    set[7] = (unsigned char)(m >> 14);
    for (i = 0; i < 4096u; ++i) {
        const unsigned number = 1024u + i;

        set[n++] = 0x3A;
        set[n++] = 16;
        memcpy(&set[n], "\x12\x02.M\x0A\x05x", 7u);
        n += 7u;
        sprintf((char*)&set[n], "%04u", i);
        n += 4u;
        set[n++] = 0x18;
        set[n++] = (unsigned char)(number | 0x80u);
        set[n++] = (unsigned char)(number >> 7);
        set[n++] = 0x28;
        set[n++] = 0x05;
        /* its value in the document: a tag of three bytes at most */
        doc[d++] = (unsigned char)((number << 3) | 0x80u);
        if ((number >> 11) != 0u) {
            doc[d++] = (unsigned char)((number >> 4) | 0x80u);
            doc[d++] = (unsigned char)(number >> 11);
        } else {
            doc[d++] = (unsigned char)(number >> 4);
        }
        doc[d++] = 1;
    }
    m      = n - 4u;
    set[0] = 0x0A;
    set[1] = (unsigned char)(m | 0x80u);
    set[2] = (unsigned char)((m >> 7) | 0x80u);
    set[3] = (unsigned char)(m >> 14);
    s      = extending(set, n, "M");
    check(cf_schema_codec(&c, &s, &err), err.message);
    check(read_by(&c, doc, d, &err), err.message);
    check(g_h.values == 4096, "every extension is read");
    check(g_h.lent < 4000000u, "in storage that grows with the schema");
    cf_error_clear(&err);
}

/* A configuration's name has no bracket: folded there, and refused without. */
static void test_extension_names(void) {
    static const char doc[] = "\x0A\x01h\xA2\x06\x01x";
    cf_codec_schema   s = extending(pv_ext_schema, sizeof pv_ext_schema, "t.base.Old");
    int               folds;

    for (folds = 0; folds < 2; ++folds) {
        cf_builder* b   = cf_build(NULL);
        cf_error    err = CF_ERROR_INIT;
        cf_codec    c;
        cf_config*  made;

        check(cf_schema_codec(&c, &s, &err), err.message);
        check(cf_builder_codec(b, &c), "the codec joins the builder");
        cf_builder_document(b, "doc", CF_RANK_USER_FILE, doc, sizeof doc - 1u,
                            "settings", (folds != 0) ? CF_FOLD_NAMES : 0);
        made = cf_builder_create(b, &err);
        if (folds != 0) {
            check(made != NULL, err.message);
            check_text(cf_get_text(made, "_t.ext.trace_", ""), "x", "folded");
        } else {
            check(made == NULL, "a name that no key can have");
            has(err.message, "[t.ext.trace]", "is said");
        }
        cf_config_free(made);
        cf_error_clear(&err);
    }
}

/* A sink that lends nothing is told so. */
static void test_no_storage(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_doc_sink sink;
    cf_blob     in;

    memset(&g_h, 0, sizeof g_h);
    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.ctx          = &g_h;
    sink.begin_table  = on_table;
    sink.begin_array  = on_array;
    sink.scalar       = on_scalar;
    sink.end          = on_end;
    sink.reserve_work = on_work;
    cf_blob_mem(&in, "\x28\x01", 2u, "doc");
    check(!cf_codec_decode(&g_all, &in, &sink, &err), "a sink that lends nothing");
    has(err.message, "needs work storage of its sink", "and says so");
    cf_error_clear(&err);
}

/* As a configuration's document, with the program's default for what is not there:
   proto3 does not write a value that is its type's own. */
static void test_config(void) {
    static const char doc[] =
        "\x4A\x04host\xC2\x02\x02\x08\x05\xF2\x01\x05\x0A\x01x\x10"
        "\x02";
    cf_builder* b   = cf_build(NULL);
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c;

    cf_builder_int(b, "i32", 42, 0, 100, 0u);
    check(cf_builder_codec(b, &g_all), "the codec joins the builder");
    cf_builder_document(b, "doc", CF_RANK_USER_FILE, doc, sizeof doc - 1u, "settings",
                        0);
    c = cf_builder_create(b, &err);
    check(c != NULL, err.message);
    check_text(cf_get_text(c, "s", ""), "host", "a string");
    check(cf_get_int(c, "one.n", 0) == 5, "a message in a message");
    check(cf_get_int(c, "counts.x", 0) == 2, "an entry of a map");
    check(cf_get_int(c, "i32", 0) == 42,
          "a field that is not there is the program's default");
    cf_config_free(c);
    cf_error_clear(&err);
}

#endif /* CF_WITH_PROTOBUF */

int main(void) {
    test_definitions();
#if CF_WITH_PROTOBUF
    codecs();
    test_vectors();
#if CF_WITH_DOM && CF_WITH_EMIT
    test_written();
#if CF_WITH_JSON
    test_from_json();
#endif
#endif
    test_freedoms();
    test_refusals();
    test_costs();
    test_schemas();
    test_orders();
    test_extensions();
    test_many_extensions();
    test_extension_names();
    test_no_storage();
    test_config();
#endif
    return cf_test_done();
}
