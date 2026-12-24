/*
 * test_stream_file.c - a file source read as a stream, CF_STREAM (M-9, D-174):
 * the values, the places and the refusals of the whole read, a peak that does
 * not grow with the file, and every file that is read whole all the same. C89.
 */

#include "configforge/configforge.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_serialize.h"

#include "cf_test.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ *
 * An allocator that counts
 * ------------------------------------------------------------------ */

typedef struct meter {
    size_t now;
    size_t peak;
} meter;

/* A block with its size in front, aligned as malloc's is. */
typedef union head {
    size_t n;
    double d;
    void*  p;
    char   pad[16];
} head;

static void* meter_alloc(void* ctx, size_t n) {
    meter* m = (meter*)ctx;
    head*  h = (head*)malloc(sizeof *h + n);

    if (h == NULL) {
        return NULL;
    }
    h->n = n;
    m->now += n;
    m->peak = (m->now > m->peak) ? m->now : m->peak;
    return h + 1;
}

static void meter_release(void* ctx, void* p) {
    if (p != NULL) {
        head* h = (head*)p - 1;

        ((meter*)ctx)->now -= h->n;
        free(h);
    }
}

/* ------------------------------------------------------------------ *
 * One file, read once
 * ------------------------------------------------------------------ */

static char g_seen[8192]; /* what cf_inspect said of the last one, or its error */

static cf_config* load(const char* path, const char* format, unsigned flags,
                       size_t* peak) {
    cf_error     err = CF_ERROR_INIT;
    meter        m   = {0, 0};
    cf_allocator a;
    cf_config*   c;
    cf_builder*  b;

    a.alloc   = meter_alloc;
    a.release = meter_release;
    a.ctx     = &m;
    b         = cf_build((peak != NULL) ? &a : NULL);
    (void)cf_builder_file(b, "f", CF_RANK_USER_FILE, path, format, flags);
    c = cf_builder_create(b, &err);
    if (c == NULL) {
        (void)cf_fmt(g_seen, sizeof g_seen, "%s", err.message);
    } else {
        (void)cf_inspect(c, g_seen, sizeof g_seen);
    }
    if (peak != NULL) {
        *peak = m.peak;
        cf_config_free(c); /* its allocator goes with this call */
        check(m.now == 0, "everything is given back");
        return NULL;
    }
    return c;
}

/* The same file whole and as a stream: the same report, or the same refusal but
   for the guess at the content and the encoding, which only the whole of it
   allows. */
static void same(const char* path, const char* format, unsigned flags,
                 const char* what) {
    static char whole[sizeof g_seen];
    cf_config*  c = load(path, format, flags, NULL);
    cf_config*  s;

    memcpy(whole, g_seen, sizeof whole);
    whole[sizeof whole - 1u] = '\0';
    s                        = load(path, format, flags | (unsigned)CF_STREAM, NULL);
    check((c == NULL) == (s == NULL), what);
    if (s == NULL && strncmp(whole, g_seen, strlen(g_seen)) == 0) {
        whole[strlen(g_seen)] = '\0';
    }
    check_text(g_seen, whole, what);
    cf_config_free(c);
    cf_config_free(s);
}

/* ------------------------------------------------------------------ *
 * The tests
 * ------------------------------------------------------------------ */

#define PADDING (3ul * 1024ul * 1024ul)

#if !(defined(CF_PLATFORM_NONE) && CF_PLATFORM_NONE)
/* {"a": 1, <3 MiB of white space> "b": {"c": "text"}} */
static int spill_padded(const char* path, unsigned long padding) {
    static char   blanks[4096];
    unsigned long i;
    FILE*         f = fopen(path, "wb");

    if (f == NULL) {
        return 0;
    }
    memset(blanks, ' ', sizeof blanks);
    blanks[80] = '\n';
    (void)fputs("{\"a\": 1,\n", f);
    for (i = 0; i < padding; i += (unsigned long)sizeof blanks) {
        (void)fwrite(blanks, 1, sizeof blanks, f);
    }
    (void)fputs("\"b\": {\"c\": \"text\"}}\n", f);
    return fclose(f) == 0;
}

static void test_peak(void) {
    size_t     small = 0, large = 0, whole = 0;
    cf_config* c;

    check(spill_padded("cf_stream_s.json", 0ul) &&
              spill_padded("cf_stream_l.json", PADDING),
          "the files are written");
    (void)load("cf_stream_s.json", NULL, CF_STREAM, &small);
    (void)load("cf_stream_l.json", NULL, CF_STREAM, &large);
    (void)load("cf_stream_l.json", NULL, 0u, &whole);
    if (cf_has_feature("stream")) {
        check(small > 0 && large <= small + 65536u,
              "the peak does not grow with the file");
    }
    check(whole > PADDING, "as it does when the file is read whole");
    c = load("cf_stream_l.json", NULL, CF_STREAM, NULL);
    check(c != NULL && cf_get_int(c, "a", 0) == 1, "the first value");
    check_text((c != NULL) ? cf_get_text(c, "b.c", "") : "", "text", "and the last");
    cf_config_free(c);
    same("cf_stream_l.json", NULL, 0u, "and all that is said of them");
    (void)remove("cf_stream_s.json");
    (void)remove("cf_stream_l.json");
}
#endif

typedef struct doc {
    const char* format;
    const char* path;
    const char* good;
    const char* bad; /* refused on its last line */
} doc;

static const doc docs[] = {
    {"json", "cf_stream.json", "{\"a\": [1, 2.5, true], \"b\": {\"c\": \"x\\u00e9\"}}",
     "{\"a\": 1,\n \"b\": 2,\n \"c\": tru}"},
    {"json5", "cf_stream.json5", "// c\n{a: +1, b: 'x', c: [0x1F,]}", "{a: 1,\n b: }"},
    {"toml", "cf_stream.toml",
     "a = 1\n[b]\nc = \"x\"\nd = [1, 2]\n[[e]]\nf = 1\n[[e]]\nf = 2\n",
     "a = 1\n[b]\nc = \n"},
    {"yaml", "cf_stream.yaml", "a: 1\nb:\n  c: x\n  d: [1, 2]\ne: |\n  f\n  g\n",
     "a: 1\nb: [1,\nc: 2\n"},
    {"ini", "cf_stream.ini", "a = 1\n[b]\nc = x ; not a comment\n", "a = 1\n[b\n"},
    {"properties", "cf_stream.properties", "a = 1\nb.c = x\\\n  y\n", "a = \\u00g0\n"},
    {"xml", "cf_stream.xml", "<r><a>1</a><b c=\"x\"/></r>", "<r><a>1</b></r>"}};

static void test_same(void) {
    size_t i;

    for (i = 0; i < sizeof docs / sizeof docs[0]; ++i) {
        const doc* d = &docs[i];

        if (!cf_has_feature(d->format)) {
            continue;
        }
        check(spill(d->path, d->good), "a document is written");
        same(d->path, NULL, 0u, d->format);
        same(d->path, d->format, 0u, "by its name");
        same(d->path, NULL, CF_ENCODING_WINDOWS_1252, "in another encoding");
        check(spill(d->path, d->bad), "one with a fault");
        same(d->path, d->format, 0u, "is refused in the same words");
        (void)remove(d->path);
    }
}

/* What a stream cannot serve is read whole, and nothing is refused for it. */
static void test_whole(void) {
    static const char utf16[] = "\xFF\xFE{\0\"\0a\0\"\0:\0"
                                "1\0}\0";

    same("cf_stream_absent.json", NULL, 0u, "a file that is not there");
    same("cf_stream_absent.json", NULL, CF_OPTIONAL, "and may be");
    same(".", "json", 0u, "a directory");
    if (cf_has_feature("json")) {
        check(spill("cf_stream", "{\"a\": 1}"), "a file with no extension");
        same("cf_stream", NULL, 0u, "is told by its content");
        check(spill("cf_stream.json", ""), "an empty one");
        same("cf_stream.json", NULL, 0u, "says what it said");
        check(spill_n("cf_stream.json", utf16, sizeof utf16 - 1u), "one in UTF-16");
        same("cf_stream.json", NULL, 0u, "is recoded");
        check(spill_n("cf_stream.json", "\x1F\x8B\x08\0\0\0\0\0", 8), "gzip's mark");
        same("cf_stream.json", NULL, 0u, "is no document's");
        same("cf_stream.json", NULL, CF_COMPRESSED_NONE, "nor when none is taken");
        (void)remove("cf_stream");
        (void)remove("cf_stream.json");
    }
}

#if !(defined(CF_PLATFORM_NONE) && CF_PLATFORM_NONE)
/* The document budget is a document's, read in however many pieces. */
static void test_budget(void) {
    static const unsigned flags[] = {0u, CF_STREAM};
    FILE*                 f       = fopen("cf_stream_big.json", "w");
    int                   i;

    check(f != NULL, "a file");
    if (f == NULL) {
        return;
    }
    (void)fputs("{\"k\": 1", f);
    for (i = 0; i < 20000; ++i) {
        (void)fprintf(f, ",\n\"key%d\": %d", i, i);
    }
    (void)fputs("}", f);
    (void)fclose(f);
    for (i = 0; i < 2; ++i) {
        cf_error    err = CF_ERROR_INIT;
        cf_builder* b   = cf_build(NULL);
        cf_config*  c;

        check(cf_builder_document_limits(b, 0u, 100000u), "a budget");
        (void)cf_builder_file(b, "f", CF_RANK_USER_FILE, "cf_stream_big.json", "json",
                              flags[i]);
        c = cf_builder_create(b, &err);
        check(c == NULL, (i == 0) ? "whole, it is over it" : "and as a stream");
        has(err.message, "exceed the document budget of 100000 bytes", "as it says");
        cf_config_free(c);
    }
    (void)remove("cf_stream_big.json");
}
#endif

/* An array of tables that is opened again needs the whole of a document. A target
   that cannot say a file's size reads every file whole. */
static void test_reopened(void) {
#if defined(CF_PLATFORM_NONE) && CF_PLATFORM_NONE
    const cf_bool streams = CF_FALSE;
#else
    const cf_bool streams = cf_has_feature("stream");
#endif

    if (cf_has_feature("toml")) {
        cf_config* c;

        check(spill("cf_stream.toml", "[[a]]\nx = 1\n[b]\ny = 1\n[[a]]\nx = 2\n"),
              "a file that opens an array again");
        c = load("cf_stream.toml", NULL, CF_STREAM, NULL);
        if (streams) {
            check(c == NULL, "is refused as a stream");
            has(g_seen, "keep its [[blocks]] together", "which says what to do");
        } else {
            check(c != NULL, "is read, whole");
        }
        cf_config_free(c);
        (void)remove("cf_stream.toml");
    }
}

/* ------------------------------------------------------------------ *
 * A file written to while it is read
 * ------------------------------------------------------------------ */

#if !(defined(CF_PLATFORM_NONE) && CF_PLATFORM_NONE)
static cf_bool meddle_whole(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    (void)in;
    (void)out;
    return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "read whole");
}

static cf_bool meddle_stream(const cf_codec* self, cf_feed* in, const cf_doc_sink* out,
                             cf_error* err) {
    char   buf[64];
    size_t got;

    (void)self;
    do {
        got = in->read(in->ctx, buf, sizeof buf, err);
    } while (got != 0 && got != (size_t)-1);
    return (cf_bool)(got == 0 && out->begin_table(out->ctx, NULL, 0) &&
                     out->end(out->ctx) &&
                     spill("cf_stream.own", "longer than it was"));
}

static void test_meddled(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_codec    own;
    cf_config*  c;
    cf_builder* b;

    memset(&own, 0, sizeof own);
    own.size          = sizeof own;
    own.name          = "own";
    own.extensions    = "own";
    own.caps          = CF_CODEC_READ;
    own.decode        = meddle_whole;
    own.decode_stream = meddle_stream;
    check(spill("cf_stream.own", "short"), "a file is written");
    b = cf_build(NULL);
    (void)cf_builder_file_codec(b, "f", CF_RANK_USER_FILE, "cf_stream.own", &own,
                                CF_STREAM);
    c = cf_builder_create(b, &err);
    check(c == NULL && err.code == CF_E_SOURCE, "a file that changes is refused");
    if (cf_has_feature("stream")) {
        has(err.message, "'cf_stream.own' changed while it was read", "in those words");
    }
    cf_config_free(c);
    (void)remove("cf_stream.own");
}
#endif

int main(void) {
#if !(defined(CF_PLATFORM_NONE) && CF_PLATFORM_NONE)
    if (cf_has_feature("json")) {
        test_peak();
        test_budget();
    }
    test_meddled();
#endif
    test_same();
    test_whole();
    test_reopened();
    return cf_test_done();
}
