/*
 * test_insitu.c - cf_codec_decode_insitu, reading in the caller's own
 * buffer (M-16, D-181).
 *
 * For every JSON document of tests/support/data/edges.json, the
 * conformance module and the UTF-8 codec fixture, an in-situ read gives
 * the events a whole read gives, or refuses with the same message. Every
 * string the sink is handed lies inside the buffer, and the sink lends no
 * storage: no reserve_text, no reserve_work. CBOR the same, with a text
 * string of chunks (indefinite length) gathered in place. Other formats
 * refuse, and a build without CF_WITH_INSITU refuses and names the option.
 * The working directory is the source root.
 */

#include <configforge/cf_serialize.h>
#include <configforge/cf_value.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_INSITU && CF_WITH_JSON

/* What a read gave, as text: one line an event. */
typedef struct rec {
    char        text[16384];
    size_t      n;
    const char* lo; /* the buffer of an in-situ read, NULL for a whole read */
    const char* hi;
    unsigned    outside; /* strings the sink was handed outside the buffer */
    unsigned    strings;
} rec;

static void rec_put(rec* r, const char* p, size_t n) {
    if (n > sizeof r->text - 1u - r->n) {
        n = sizeof r->text - 1u - r->n;
    }
    memcpy(r->text + r->n, p, n);
    r->n += n;
    r->text[r->n] = '\0';
}

static void rec_name(rec* r, char kind, const char* name, size_t n) {
    rec_put(r, &kind, 1);
    rec_put(r, " ", 1);
    if (name != NULL) {
        rec_put(r, name, n);
    }
}

static cf_bool rec_table(void* ctx, const char* name, size_t n) {
    rec_name((rec*)ctx, 'T', name, n);
    rec_put((rec*)ctx, "\n", 1);
    return CF_TRUE;
}

static cf_bool rec_array(void* ctx, const char* name, size_t n) {
    rec_name((rec*)ctx, 'A', name, n);
    rec_put((rec*)ctx, "\n", 1);
    return CF_TRUE;
}

static cf_bool rec_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                          cf_bool textual, const cf_loc* at) {
    rec* r = (rec*)ctx;
    char line[64];

    rec_name(r, 'S', name, n);
    (void)sprintf(line, " @%lu:%lu %d%s ", (unsigned long)at->line,
                  (unsigned long)at->col, (int)v->type, textual ? " textual" : "");
    rec_put(r, line, strlen(line));
    if (v->type == CF_TYPE_TEXT) {
        ++r->strings;
        if (r->lo != NULL && (v->u.t.p < r->lo || r->hi - v->u.t.p < (long)v->u.t.n)) {
            ++r->outside;
        }
        rec_put(r, v->u.t.p, v->u.t.n);
    } else {
        char text[CF_VALUE_TEXT_MAX + 1];

        text[cf_value_to_text(v, text, sizeof text)] = '\0';
        rec_put(r, text, strlen(text));
    }
    rec_put(r, "\n", 1);
    return CF_TRUE;
}

static cf_bool rec_end(void* ctx) {
    rec_put((rec*)ctx, "E\n", 2);
    return CF_TRUE;
}

/* The whole read's storage: one static block, enough for the fixtures. */
static char   g_store[1 << 16];
static size_t g_used;

static char* store_text(void* ctx, size_t n) {
    (void)ctx;
    if (n > sizeof g_store - g_used) {
        return NULL;
    }
    g_used += n;
    return g_store + g_used - n;
}

static void* store_work(void* ctx, size_t n) {
    size_t pad = (8u - g_used % 8u) % 8u;

    (void)ctx;
    if (pad + n > sizeof g_store - g_used) {
        return NULL;
    }
    g_used += pad + n;
    return g_store + g_used - n;
}

/* A sink over `r`; `lend` gives it text and work storage. */
static void rec_sink(cf_doc_sink* s, rec* r, cf_bool lend) {
    memset(s, 0, sizeof *s);
    s->size         = sizeof *s;
    s->begin_table  = rec_table;
    s->begin_array  = rec_array;
    s->scalar       = rec_scalar;
    s->end          = rec_end;
    s->ctx          = r;
    s->reserve_text = lend ? store_text : NULL;
    s->reserve_work = lend ? store_work : NULL;
}

static rec g_whole, g_insitu;

/* One document read both ways, the in-situ read on a copy. */
static void both(const cf_codec* c, const char* doc, size_t n, const char* what) {
    static cf_error e1, e2;
    cf_doc_sink     s;
    cf_blob         b;
    char*           copy = (char*)malloc(n + 1u);
    cf_bool         ok1;
    cf_bool         ok2;

    if (copy == NULL) {
        check(0, "a copy for the in-situ read");
        return;
    }
    memcpy(copy, doc, n);
    copy[n] = '\0';
    memset(&g_whole, 0, sizeof g_whole);
    memset(&g_insitu, 0, sizeof g_insitu);
    g_insitu.lo = copy;
    g_insitu.hi = copy + n;
    e1.size     = sizeof e1;
    e2.size     = sizeof e2;
    cf_error_clear(&e1);
    cf_error_clear(&e2);
    g_used = 0;
    rec_sink(&s, &g_whole, CF_TRUE);
    cf_blob_mem(&b, doc, n, what);
    ok1 = cf_codec_decode(c, &b, &s, &e1);
    rec_sink(&s, &g_insitu, CF_FALSE);
    ok2 = cf_codec_decode_insitu(c, copy, n, what, &s, &e2);
    check(ok1 == ok2, what);
    if (ok1 && ok2) {
        check_text(g_insitu.text, g_whole.text, what);
        check(g_insitu.outside == 0u, "every string lies inside the buffer");
    } else if (!ok1 && !ok2) {
        check_text(e2.message, e1.message, what);
    } else {
        printf("  whole: %s\n  in situ: %s\n", ok1 ? "read" : e1.message,
               ok2 ? "read" : e2.message);
    }
    free(copy);
}

static char* slurp(const char* path, size_t* n) {
    FILE*  f = fopen(path, "rb");
    char*  p;
    long   len;
    size_t got;

    if (f == NULL) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        (void)fclose(f);
        return NULL;
    }
    len = ftell(f);
    if (len < 0 || fseek(f, 0, SEEK_SET) != 0) {
        (void)fclose(f);
        return NULL;
    }
    p = (char*)malloc((size_t)len + 1u);
    if (p == NULL) {
        (void)fclose(f);
        return NULL;
    }
    got = fread(p, 1, (size_t)len, f);
    (void)fclose(f);
    p[got] = '\0';
    *n     = got;
    return p;
}

static unsigned g_documents;

/* Each document of a file, split at a line of five dashes when `split`. */
static void each(const cf_codec* c, const char* path, cf_bool split) {
    size_t n    = 0;
    char*  text = slurp(path, &n);
    char*  p;

    check(text != NULL, path);
    if (text == NULL) {
        return;
    }
    p = text;
    for (;;) {
        char*  cut = split ? strstr(p, "\n-----\n") : NULL;
        size_t len = (cut != NULL) ? (size_t)(cut - p) + 1u : (size_t)(text + n - p);

        both(c, p, len, path);
        ++g_documents;
        if (cut == NULL) {
            break;
        }
        p = cut + 7;
    }
    free(text);
}

static void test_json(void) {
    const cf_codec* c = cf_codec_by_name("json");

    each(c, "tests/support/data/edges.json", CF_TRUE);
    each(c, "tests/conformance/data/module.json", CF_FALSE);
    each(c, "tests/codec/data/u16le.utf8.json", CF_FALSE);
    check(g_documents >= 10u, "at least ten JSON documents read both ways");
}

/* Escapes shrink over their own bytes, and a string longer than any local
   buffer needs no sink storage. */
static void test_escapes(void) {
    static const char head[] =
        "{\"a\": \"x\\u00e9\\n\\\"y\\ud83d\\ude00\", \"long\": \"";
    static char     doc[1200];
    static cf_error err;
    const cf_codec* c = cf_codec_by_name("json");
    cf_doc_sink     s;
    size_t          i;
    size_t          n;

    memcpy(doc, head, sizeof head);
    n = sizeof head - 1u;
    for (i = 0; i < 1000u; ++i) {
        doc[n + i] = (char)('a' + (int)(i % 26u));
    }
    memcpy(doc + n + 1000u, "\"}", 3);
    n        = strlen(doc);
    err.size = sizeof err;
    cf_error_clear(&err);
    memset(&g_insitu, 0, sizeof g_insitu);
    g_insitu.lo = doc;
    g_insitu.hi = doc + n;
    rec_sink(&s, &g_insitu, CF_FALSE);
    check(cf_codec_decode_insitu(c, doc, n, "esc.json", &s, &err),
          "escapes read in situ");
    has(g_insitu.text,
        "S a @1:7 4 x\xc3\xa9\n\"y\xf0\x9f\x98\x80\n"
        "S long",
        "the escapes decoded over their own bytes");
    check(g_insitu.outside == 0u && g_insitu.strings == 2u,
          "both strings lie inside the buffer");
    check(doc[7] == 'x' && memcmp(doc + 8, "\xc3\xa9\n\"y\xf0\x9f\x98\x80", 9) == 0 &&
              doc[17] == '\0',
          "the buffer now holds the decoded text, ended where it was");
}

/* CBOR: a definite text string is a slice of the buffer; one of chunks is
   gathered over its own bytes. */
static void test_cbor(void) {
    static const unsigned char doc[] = {
        0xA3,                                                    /* a map of three */
        0x61, 'a', 0x63, 'x',  0xC3, 0xA9,                       /* "a": "xé" */
        0x61, 'b', 0x7F, 0x62, 'a',  'b',  0x62, 'c', 'd', 0xFF, /* "b": "ab" "cd" */
        0x61, 'c', 0x01};                                        /* "c": 1 */
    const cf_codec* c = cf_codec_by_name("cbor");
    static char     buf[sizeof doc];

    if (c == NULL) {
        printf("  skipped: CBOR is not in this build\n");
        return;
    }
    memcpy(buf, doc, sizeof doc);
    both(c, buf, sizeof buf, "doc.cbor");
    has(g_insitu.text, "S b @", "the string of chunks is read");
    has(g_insitu.text, " abcd\n", "and gathered in place");
    check(g_insitu.strings == 2u && g_insitu.outside == 0u,
          "CBOR's strings lie inside the buffer");
}

/* Every other codec refuses, before it reads. */
static void test_refused(void) {
    static cf_error err;
    static char     toml[]  = "a = 1\n";
    static char     json5[] = "{a: 1}";
    const cf_codec* c       = cf_codec_by_name("toml");
    cf_doc_sink     s;

    rec_sink(&s, &g_insitu, CF_FALSE);
    err.size = sizeof err;
    if (c != NULL) {
        cf_error_clear(&err);
        check(!cf_codec_decode_insitu(c, toml, strlen(toml), "a.toml", &s, &err) &&
                  err.code == CF_E_CAPABILITY,
              "a TOML buffer is refused");
        has(err.message, "in-situ reading is for JSON and CBOR", "and says which read");
    }
    c = cf_codec_by_name("json5");
    if (c != NULL) {
        cf_error_clear(&err);
        check(!cf_codec_decode_insitu(c, json5, strlen(json5), "a.json5", &s, &err) &&
                  err.code == CF_E_CAPABILITY,
              "JSON5 is refused too");
    }
    cf_error_clear(&err);
    check(!cf_codec_decode_insitu(NULL, toml, strlen(toml), "x", &s, &err),
          "no codec is refused");
}

int main(void) {
    test_json();
    test_escapes();
    test_cbor();
    test_refused();
    return cf_test_done();
}

#else

int main(void) {
    static cf_error err;
    static char     doc[] = "{\"a\": 1}";
    cf_doc_sink     s;

    memset(&s, 0, sizeof s);
    s.size   = sizeof s;
    err.size = sizeof err;
    cf_error_clear(&err);
    check(!cf_codec_decode_insitu(cf_codec_by_name("json"), doc, strlen(doc), "a.json",
                                  &s, &err),
          "an in-situ read is refused in this build");
#if !CF_WITH_INSITU
    check(err.code == CF_E_CAPABILITY, "as a capability");
    has(err.message, "CF_WITH_INSITU", "naming the option");
#endif
    return cf_test_done();
}

#endif
