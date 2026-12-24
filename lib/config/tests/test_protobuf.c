/*
 * test_protobuf.c - Protocol Buffers by a descriptor set (D-262): what Google's own
 * library writes and reads (protobuf_vectors.h); the freedoms of the wire format, in
 * messages made here; the refusals, each at its byte; schemas that are none; and what
 * a hostile message may cost.
 */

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

/* ------------------------------------------------------------------ *
 * A sink that says "path=value"
 * ------------------------------------------------------------------ */

#define BLOCKS 64
#define DEEP 64

typedef struct heard {
    char   path[2048];
    size_t was[DEEP]; /* the path's length around the container */
    long   items[DEEP];
    int    array[DEEP];
    int    depth;
    char   lines[8192];
    size_t used;
    long   values;
    void*  blocks[BLOCKS];
    int    nblocks;
    size_t lent;
    int    lends;
} heard;

static void say_name(heard* h, const char* name, size_t n) {
    char num[32];

    if (h->depth == 0) {
        return;
    }
    if (h->array[h->depth]) {
        sprintf(num, "%ld", h->items[h->depth]);
        name = num;
        n    = strlen(num);
    }
    ++h->items[h->depth];
    if (strlen(h->path) + n + 2u < sizeof h->path) {
        strncat(h->path, name, n);
    }
}

static void say_line(heard* h, const char* p, size_t n) {
    const size_t len = strlen(h->path);

    ++h->values;
    if (h->used + len + n + 2u < sizeof h->lines) {
        memcpy(h->lines + h->used, h->path, len);
        memcpy(h->lines + h->used + len, p, n);
        h->used += len + n;
        h->lines[h->used++] = '\n';
        h->lines[h->used]   = '\0';
    }
}

static cf_bool open_one(void* ctx, const char* name, size_t n, int array) {
    heard* h = (heard*)ctx;

    if (h->depth + 1 >= DEEP) {
        return CF_FALSE;
    }
    h->was[h->depth + 1] = strlen(h->path);
    say_name(h, name, n);
    ++h->depth;
    h->items[h->depth] = 0;
    h->array[h->depth] = array;
    if (h->depth > 1 && strlen(h->path) + 2u < sizeof h->path) {
        strcat(h->path, "/");
    }
    return CF_TRUE;
}

static cf_bool on_table(void* ctx, const char* name, size_t n) {
    return open_one(ctx, name, n, 0);
}

static cf_bool on_array(void* ctx, const char* name, size_t n) {
    return open_one(ctx, name, n, 1);
}

static cf_bool on_end(void* ctx) {
    heard* h = (heard*)ctx;

    if (h->items[h->depth] == 0) {
        say_line(h, "{}", 2u);
    }
    h->path[h->was[h->depth]] = '\0';
    --h->depth;
    return CF_TRUE;
}

static cf_bool on_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* where) {
    heard*       h   = (heard*)ctx;
    const size_t was = strlen(h->path);
    char         num[64];
    size_t       len;

    (void)textual;
    (void)where;
    say_name(h, name, n);
    strcat(h->path, "=");
    if (v->type == CF_TYPE_TEXT) {
        say_line(h, v->u.t.p, v->u.t.n);
    } else {
        len = cf_value_to_text(v, num, sizeof num);
        say_line(h, num, len);
    }
    h->path[was] = '\0';
    return CF_TRUE;
}

static void* on_work(void* ctx, size_t n) {
    heard* h = (heard*)ctx;
    void*  p = NULL;

    if (h->lends && h->nblocks < BLOCKS) {
        p = malloc(n);
        h->lent += n;
        h->blocks[h->nblocks++] = p;
    }
    return p;
}

static heard g_h;

static cf_bool read_by(const cf_codec* c, const void* p, size_t n, cf_error* err) {
    cf_doc_sink sink;
    cf_blob     in;
    cf_bool     ok;

    memset(&g_h, 0, sizeof g_h);
    g_h.lends = 1;
    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.ctx          = &g_h;
    sink.begin_table  = on_table;
    sink.begin_array  = on_array;
    sink.scalar       = on_scalar;
    sink.end          = on_end;
    sink.reserve_work = on_work;
    cf_blob_mem(&in, p, n, "doc");
    ok = cf_codec_decode(c, &in, &sink, err);
    while (g_h.nblocks > 0) {
        free(g_h.blocks[--g_h.nblocks]);
    }
    return ok;
}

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
    check((g_all.caps & (CF_CODEC_READ | CF_CODEC_SCHEMA | CF_CODEC_NAMED_ONLY |
                         CF_CODEC_BINARY | CF_CODEC_WRITE)) ==
              (CF_CODEC_READ | CF_CODEC_SCHEMA | CF_CODEC_NAMED_ONLY | CF_CODEC_BINARY),
          "it reads only, by its name only");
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
        check(g_h.values == lines, "no value that the reference does not read");
        cf_error_clear(&err);
    }
}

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
    check(g_h.values == 20000 && g_h.lent < 40u * sizeof doc,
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
    test_freedoms();
    test_refusals();
    test_costs();
    test_schemas();
    test_orders();
    test_no_storage();
    test_config();
#endif
    return cf_test_done();
}
