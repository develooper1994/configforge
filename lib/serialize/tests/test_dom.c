/*
 * test_dom.c - the document tree (M-14, D-179).
 *
 * cf_dom_read keeps a codec's events as a tree, and cf_dom_write gives the
 * tree back to an encoder as the same events. So the bytes an encoder
 * writes from a tree are the bytes it writes when the decoder's events go
 * to it directly, and a document the event read refuses the tree refuses
 * with the same words. Both are held here over every document of
 * tests/codec/pairs.manifest and tests/codec/data, read from the source
 * root (the test's working directory). Then: a table keeps two members of
 * one name in order; each value's place is the event's; the accessors; an
 * allocation sweep of cf_dom_read; and, in a build without CF_WITH_DOM,
 * the refusal that names the option.
 */

/* The tests' directory defines CF_INTERNAL_API as 1; a program does not. */
#undef CF_INTERNAL_API
#define CF_INTERNAL_API 0

#include <configforge/cf_alloc.h>
#include <configforge/cf_dom.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_DOM

#include "cf_oom.h"

/* ------------------------------------------------------------------ *
 * The decoder's events straight into the encoder
 * ------------------------------------------------------------------ */

/* Forwards the four document events to an encoder's sink and lends the
   reader workspace from an arena, as cf_dom_read's own sink does, so that
   the two reads are held to the same reader limits. */
typedef struct relay {
    cf_doc_sink* down;
    cf_arena*    arena;
} relay;

static cf_bool relay_table(void* ctx, const char* name, size_t n) {
    const relay* r = (const relay*)ctx;

    return r->down->begin_table(r->down->ctx, name, n);
}

static cf_bool relay_array(void* ctx, const char* name, size_t n) {
    const relay* r = (const relay*)ctx;

    return r->down->begin_array(r->down->ctx, name, n);
}

static cf_bool relay_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                            cf_bool textual, const cf_loc* at) {
    const relay* r = (const relay*)ctx;

    return r->down->scalar(r->down->ctx, name, n, v, textual, at);
}

static cf_bool relay_end(void* ctx) {
    const relay* r = (const relay*)ctx;

    return r->down->end(r->down->ctx);
}

static char* relay_text(void* ctx, size_t n) {
    return (char*)cf_arena_alloc(((const relay*)ctx)->arena, n);
}

static void* relay_work(void* ctx, size_t n) {
    return cf_arena_alloc(((const relay*)ctx)->arena, n);
}

static void relay_sink(cf_doc_sink* sink, relay* r) {
    memset(sink, 0, sizeof *sink);
    sink->size         = sizeof *sink;
    sink->begin_table  = relay_table;
    sink->begin_array  = relay_array;
    sink->scalar       = relay_scalar;
    sink->end          = relay_end;
    sink->ctx          = r;
    sink->reserve_text = relay_text;
    sink->reserve_work = relay_work;
}

/* What happened to one read: refused (and how), or the bytes written. */
typedef struct outcome {
    int    read; /* 1 read, 0 refused by the reader */
    int    written;
    int    code; /* cf_error.code: an int, compared as one */
    char   message[512];
    char*  bytes;
    size_t n;
} outcome;

static void refused(outcome* o, const cf_error* err) {
    o->code = err->code;
    cf_fmt(o->message, sizeof o->message, "%s", err->message);
}

/* The encoder's state, aligned as cf_emit's is. */
typedef union enc_state {
    cf_i64 align;
    char   b[CF_ENCODER_STATE_MAX];
} enc_state;

/* One pass of the decoder straight into the encoder, into `out`. */
static cf_bool direct_pass(const cf_codec* c, const cf_blob* in, cf_sink* out,
                           int* read, cf_error* err) {
    cf_doc_sink enc;
    cf_doc_sink sink;
    relay       r;
    enc_state   state;
    cf_bool     ok;

    memset(&enc, 0, sizeof enc);
    if (!c->encoder(out, state.b, &enc)) {
        return CF_FALSE;
    }
    r.down  = &enc;
    r.arena = cf_arena_new(NULL, 0);
    if (r.arena == NULL) {
        return CF_FALSE;
    }
    relay_sink(&sink, &r);
    ok    = cf_codec_decode(c, in, &sink, err);
    *read = ok ? 1 : 0;
    cf_arena_free(r.arena);
    return ok;
}

static void direct(const cf_codec* c, const cf_blob* in, outcome* o) {
    cf_error err = CF_ERROR_INIT;
    cf_sink  s;

    memset(o, 0, sizeof *o);
    cf_sink_init(&s, NULL, 0);
    if (!direct_pass(c, in, &s, &o->read, &err)) {
        refused(o, &err);
        cf_error_clear(&err);
        return;
    }
    o->n     = s.len;
    o->bytes = (char*)malloc(s.len + 1u);
    if (o->bytes == NULL) {
        return;
    }
    cf_sink_init(&s, o->bytes, s.len + 1u);
    o->written = (direct_pass(c, in, &s, &o->read, &err) && s.len == o->n) ? 1 : 0;
    cf_error_clear(&err);
}

static int can_write(const cf_codec* c) {
    return (c->caps & CF_CODEC_WRITE) != 0u && c->encoder != NULL;
}

static void through_dom(const cf_codec* c, const cf_blob* in, outcome* o) {
    cf_error err = CF_ERROR_INIT;
    cf_dom*  dom;
    cf_sink  s;

    memset(o, 0, sizeof *o);
    dom = cf_dom_read(c, in, NULL, &err);
    if (dom == NULL) {
        refused(o, &err);
        cf_error_clear(&err);
        return;
    }
    o->read = 1;
    if (!can_write(c)) {
        cf_dom_free(dom);
        return;
    }
    cf_sink_init(&s, NULL, 0);
    if (!cf_dom_write(dom, c, &s, &err)) {
        refused(o, &err);
        cf_error_clear(&err);
        cf_dom_free(dom);
        return;
    }
    o->n     = s.len;
    o->bytes = (char*)malloc(s.len + 1u);
    if (o->bytes != NULL) {
        cf_sink_init(&s, o->bytes, s.len + 1u);
        o->written = (cf_dom_write(dom, c, &s, &err) && s.len == o->n) ? 1 : 0;
    }
    cf_error_clear(&err);
    cf_dom_free(dom);
}

/* The event read: the reader's events to a sink that takes them all and
   lends workspace, as the tree's sink does. 1 read, 0 refused. */
static cf_bool take_table(void* ctx, const char* name, size_t n) {
    (void)ctx;
    (void)name;
    (void)n;
    return CF_TRUE;
}

static cf_bool take_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                           cf_bool textual, const cf_loc* at) {
    (void)ctx;
    (void)name;
    (void)n;
    (void)v;
    (void)textual;
    (void)at;
    return CF_TRUE;
}

static cf_bool take_end(void* ctx) {
    (void)ctx;
    return CF_TRUE;
}

static void event_read(const cf_codec* c, const cf_blob* in, outcome* o) {
    cf_error    err = CF_ERROR_INIT;
    cf_doc_sink sink;
    relay       r;

    memset(o, 0, sizeof *o);
    r.down  = NULL;
    r.arena = cf_arena_new(NULL, 0);
    if (r.arena == NULL) {
        return;
    }
    relay_sink(&sink, &r);
    sink.begin_table = take_table;
    sink.begin_array = take_table;
    sink.scalar      = take_scalar;
    sink.end         = take_end;
    o->read          = cf_codec_decode(c, in, &sink, &err) ? 1 : 0;
    if (!o->read) {
        refused(o, &err);
    }
    cf_error_clear(&err);
    cf_arena_free(r.arena);
}

static size_t g_compared, g_refusals;

/* Whether `c` is a format whose headers cover what follows them, so that
   the tree may write what the events in their own order cannot (#334). */
static int has_headers(const cf_codec* c) {
    return strcmp(c->name, "toml") == 0 || strcmp(c->name, "ini") == 0;
}

/* One document of `c`: the tree reads what the event read reads, or
   refuses it in the same words; and what the encoder writes from the
   tree is what it writes from the decoder's events, including whether
   it refuses them. */
static void same(const cf_codec* c, const char* text, size_t n, const char* name) {
    static outcome plain, a, b;
    static char    what[256];
    cf_blob        in;

    cf_blob_mem(&in, text, n, name);
    event_read(c, &in, &plain);
    through_dom(c, &in, &b);
    cf_fmt(what, sizeof what, "%s (%s): the tree reads what the event read reads", name,
           c->name);
    check(plain.read == b.read, what);
    if (!plain.read) {
        cf_fmt(what, sizeof what, "%s (%s): the same refusal", name, c->name);
        check(b.code == plain.code, what);
        check_text(b.message, plain.message, what);
        ++g_refusals;
    } else if (b.read && can_write(c)) {
        direct(c, &in, &a);
        cf_fmt(what, sizeof what, "%s (%s): written from the tree as from the events",
               name, c->name);
        if (!a.written && b.written && has_headers(c)) {
            /* The events' order would put a value under a header: the
               tree's order is another, and what it writes reads. */
            cf_fmt(what, sizeof what, "%s (%s): written in another order, read back",
                   name, c->name);
            cf_blob_mem(&in, b.bytes, b.n, name);
            event_read(c, &in, &plain);
            check(plain.read, what);
        } else {
            check(a.written == b.written, what);
        }
        if (a.written && b.written) {
            check(a.n == b.n && memcmp(a.bytes, b.bytes, a.n) == 0, what);
            ++g_compared;
        }
        free(a.bytes);
    }
    free(b.bytes);
}

/* The whole file, or NULL. */
static char* slurp(const char* path, size_t* n) {
    FILE* f = fopen(path, "rb");
    char* p = NULL;
    long  len;

    if (f == NULL) {
        return NULL;
    }
    len = (fseek(f, 0, SEEK_END) == 0) ? ftell(f) : -1L;
    if (len >= 0 && fseek(f, 0, SEEK_SET) == 0) {
        p = (char*)malloc((size_t)len + 1u);
        if (p != NULL && fread(p, 1u, (size_t)len, f) == (size_t)len) {
            p[len] = '\0';
            *n     = (size_t)len;
        } else {
            free(p);
            p = NULL;
        }
    }
    (void)fclose(f);
    return p;
}

/* A file of documents separated by a line of five dashes, as
   tests/codec/pairs.c splits them. */
static void each_document(const cf_codec* c, const char* text, size_t n,
                          const char* path, int split) {
    const char* p   = text;
    const char* end = text + n;

    if (!split) {
        same(c, text, n, path);
        return;
    }
    while (p < end) {
        const char* cut = strstr(p, "\n-----\n");
        size_t      len = (cut == NULL) ? (size_t)(end - p) : (size_t)(cut - p) + 1u;

        same(c, p, len, path);
        if (cut == NULL) {
            break;
        }
        p = cut + 7;
    }
}

/* One word of a manifest line into out, always ended: 0 when the line
   has no word left or the word does not fit. A hand split, not sscanf
   with %15s: MSVC /analyze cannot see that sscanf ends the buffer
   (C6054), and here every write and its end are in plain view. */
static int next_word(const char** p, char* out, size_t cap) {
    const char* s = *p;
    size_t      n = 0;

    while (*s == ' ' || *s == '\t') {
        ++s;
    }
    while (*s != '\0' && *s != ' ' && *s != '\t') {
        if (cap - 1u - n == 0u) {
            out[0] = '\0';
            return 0;
        }
        out[n] = *s;
        ++n;
        ++s;
    }
    out[n] = '\0';
    *p     = s;
    return n != 0u;
}

static void test_fixtures(void) {
    static const char* const data[] = {
        "tests/codec/data/bad1254.ini",     "tests/codec/data/u16le.json",
        "tests/codec/data/u16le.utf8.json", "tests/codec/data/utf8.toml",
        "tests/codec/data/w1254.ini",       "tests/codec/data/w1254.utf8.ini"};
    size_t manifest_n = 0, i;
    char*  manifest   = slurp("tests/codec/pairs.manifest", &manifest_n);
    char*  line;

    check(manifest != NULL, "tests/codec/pairs.manifest is read from the source root");
    if (manifest == NULL) {
        return;
    }
    for (line = strtok(manifest, "\n"); line != NULL; line = strtok(NULL, "\n")) {
        char            format[32], path[256], mode[16];
        const cf_codec* c;
        const char*     at = line;
        char*           text;
        size_t          n = 0;

        if (line[0] == '#' || !next_word(&at, format, sizeof format) ||
            !next_word(&at, path, sizeof path) || !next_word(&at, mode, sizeof mode)) {
            continue;
        }
        c = cf_codec_by_name(format);
        if (c == NULL || !cf_codec_can_read(c)) {
            continue; /* this build left the format out */
        }
        text = slurp(path, &n);
        check(text != NULL, path);
        if (text != NULL) {
            each_document(c, text, n, path, strcmp(mode, "split") == 0);
            free(text);
        }
    }
    free(manifest);
    {
        const cf_codec* c = cf_codec_by_name("cbor");
        /* The embedded CBOR profile has no readers for the text fixtures. */
        if (c != NULL && cf_codec_can_read(c)) {
            same(c, "\xa1\x61\x61\x01", 4u, "one-member.cbor");
            same(c, "", 0u, "empty.cbor");
        }
    }
    for (i = 0; i < sizeof data / sizeof data[0]; ++i) {
        const cf_codec* c = cf_codec_by_path(data[i]);
        char*           text;
        size_t          n = 0;

        if (c == NULL) {
            continue;
        }
        text = slurp(data[i], &n);
        check(text != NULL, data[i]);
        if (text != NULL) {
            same(c, text, n, data[i]);
            free(text);
        }
    }
#if CF_WITH_EMIT && CF_WITH_JSON
    check(g_compared >= 10u, "at least ten documents written both ways");
#elif !CF_WITH_EMIT
    check(g_compared == 0u, "no encoders in a read-only build");
#endif
#if CF_WITH_JSON
    check(g_refusals >= 1u, "at least one refusal compared");
#endif
}

/* ------------------------------------------------------------------ *
 * The tree itself
 * ------------------------------------------------------------------ */

static cf_dom* read_text(const char* format, const char* text, const char* name) {
    cf_error err = CF_ERROR_INIT;
    cf_blob  in;
    cf_dom*  dom;

    cf_blob_mem(&in, text, strlen(text), name);
    dom = cf_dom_read(cf_codec_by_name(format), &in, NULL, &err);
    if (dom == NULL) {
        printf("  %s\n", err.message);
    }
    cf_error_clear(&err);
    return dom;
}

static int named(const cf_dom_node* n, const char* want) {
    size_t      len  = 0;
    const char* name = cf_dom_name(n, &len);

    return name != NULL && len == strlen(want) && memcmp(name, want, len) == 0;
}

static cf_i64 int_of(const cf_dom_node* n) {
    cf_value v;

    return cf_dom_value(n, &v) && v.type == CF_TYPE_INT ? v.u.i : -1;
}

static void test_repeated_names(void) {
    cf_dom*            dom;
    const cf_dom_node *root, *a, *b;

    if (cf_codec_by_name("ini") == NULL) {
        return;
    }
    dom = read_text("ini", "[a]\nx = 1\n[a]\ny = 2\n", "twice.ini");
    check(dom != NULL, "INI with a section given twice reads");
    if (dom == NULL) {
        return;
    }
    root = cf_dom_root(dom);
    a    = cf_dom_first(root);
    b    = cf_dom_next(a);
    check(a != NULL && b != NULL && cf_dom_next(b) == NULL, "two members");
    check(named(a, "a") && named(b, "a"), "both called a");
    check(named(cf_dom_first(a), "x") && named(cf_dom_first(b), "y"), "in order");
    check(cf_dom_find(root, "a", 1) == a, "cf_dom_find gives the first");
    check(cf_dom_find(root, "b", 1) == NULL, "and NULL for a name not there");
    cf_dom_free(dom);
}

/* TOML has a name once (#340): the tables of one name are written as one,
   wherever they are, and a value whose name came before is refused by name. */
static void test_names_once(void) {
    static const char* const text[][2] = {
        {"{\"a\": 1, \"b\": 0, \"a\": 2}", NULL},
        {"{\"a\": {\"x\": 1}, \"a\": {\"x\": 2}}", NULL},
        {"{\"a\": {\"x\": 1}, \"a\": 2}", NULL},
        {"{\"a\": [1], \"a\": {\"x\": 2}}", NULL},
        {"{\"s\": [{\"a\": 1, \"a\": 2}]}", NULL},
        {"{\"b0\":0,\"b1\":0,\"b2\":0,\"b3\":0,\"b4\":0,\"b5\":0,\"b6\":0,"
         "\"b7\":0,\"a\":0,\"b9\":0,\"a\":1}",
         NULL},
        {"{\"s\": [{\"k\": {\"a\": 1}, \"j\": 0, \"k\": {\"b\": 2}}]}",
         "s = [{ k = { a = 1, b = 2 }, j = 0 }]\n"},
        {"{\"s\": [{\"k\": {}, \"k\": {}, \"k\": {\"b\": 2}, \"z\": 3}]}",
         "s = [{ k = { b = 2 }, z = 3 }]\n"},
        {"{\"s\": [{\"k\": {\"m\": {\"p\": 1}}, \"k\": {\"m\": {\"q\": 2}, \"r\": "
         "3}}]}",
         "s = [{ k = { m = { p = 1, q = 2 }, r = 3 } }]\n"},
        {"{\"t\": {\"m\": {\"p\": 1}}, \"v\": 0, \"t\": {\"m\": {\"q\": 2}}}",
         "v = 0\n\n[t]\nm.p = 1\nm.q = 2\n"},
    };
    size_t i;

    if (cf_codec_by_name("json") == NULL || cf_codec_by_name("toml") == NULL ||
        !can_write(cf_codec_by_name("toml"))) {
        return;
    }
    for (i = 0; i < sizeof text / sizeof text[0]; ++i) {
        cf_error err = CF_ERROR_INIT;
        cf_dom*  dom = read_text("json", text[i][0], "once.json");
        char     buf[256];
        cf_sink  out;
        cf_bool  ok;

        cf_sink_init(&out, buf, sizeof buf);
        ok = cf_dom_write(dom, cf_codec_by_name("toml"), &out, &err);
        if (text[i][1] == NULL) {
            check(!ok && strstr(err.message, "is given twice") != NULL &&
                      err.message[1] == ((i == 1) ? 'x' : 'a'),
                  text[i][0]);
        } else {
            check(ok && out.len == strlen(text[i][1]) &&
                      memcmp(buf, text[i][1], out.len) == 0,
                  text[i][0]);
        }
        cf_error_clear(&err);
        cf_dom_free(dom);
    }
}

/* XML's reader makes a list of an element that is there again, and refuses an attribute
   that is: of two members of one name the writer takes neither. */
static void test_xml_once(void) {
    static const char* const text[] = {
        "{\"c\": {\"a\": \"1\", \"a\": \"2\"}}",
        "{\"c\": {\"a\": \"1\", \"b\": \"2\", \"a\": \"3\"}}",
        "{\"c\": {\"#text\": \"x\", \"a\": \"1\", \"a\": \"2\"}}",
        "{\"a\": {\"x\": \"1\"}, \"a\": {\"y\": \"2\"}}",
        "{\"a\": [\"1\", \"2\"], \"a\": {\"y\": \"2\"}}"};
    size_t i;

    if (cf_codec_by_name("json") == NULL || cf_codec_by_name("xml") == NULL ||
        !can_write(cf_codec_by_name("xml"))) {
        return;
    }
    for (i = 0; i < sizeof text / sizeof text[0]; ++i) {
        cf_error err = CF_ERROR_INIT;
        cf_dom*  dom = read_text("json", text[i], "once.json");
        char     buf[256];
        cf_sink  out;

        cf_sink_init(&out, buf, sizeof buf);
        check(!cf_dom_write(dom, cf_codec_by_name("xml"), &out, &err) &&
                  strstr(err.message, "'a' is given twice") != NULL,
              text[i]);
        cf_error_clear(&err);
        cf_dom_free(dom);
    }
}

/* The places of the scalar events, in order. */
typedef struct places {
    cf_loc at[64];
    size_t n;
} places;

static cf_bool on_open(void* ctx, const char* name, size_t n) {
    (void)ctx;
    (void)name;
    (void)n;
    return CF_TRUE;
}

static cf_bool on_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* at) {
    places* p = (places*)ctx;

    (void)name;
    (void)n;
    (void)v;
    (void)textual;
    if (p->n < sizeof p->at / sizeof p->at[0]) {
        p->at[p->n++] = *at;
    }
    return CF_TRUE;
}

static cf_bool on_end(void* ctx) {
    (void)ctx;
    return CF_TRUE;
}

/* The scalars of the tree, in document order: depth first. */
static void scalars(const cf_dom_node* n, places* p) {
    const cf_dom_node* c;

    if (cf_dom_kind(n) == CF_DOM_SCALAR) {
        if (p->n < sizeof p->at / sizeof p->at[0]) {
            p->at[p->n++] = cf_dom_at(n);
        }
        return;
    }
    for (c = cf_dom_first(n); c != NULL; c = cf_dom_next(c)) {
        scalars(c, p);
    }
}

static void test_locations(void) {
    static const char text[] =
        "{\n  \"a\": 1,\n  \"b\": {\"c\": \"x\", \"d\": [true, 2]},\n"
        "  \"e\": null\n}\n";
    static places events, tree;
    cf_error      err = CF_ERROR_INIT;
    cf_doc_sink   sink;
    cf_blob       in;
    cf_dom*       dom;
    size_t        i;
    int           equal;

    if (cf_codec_by_name("json") == NULL) {
        return;
    }
    memset(&events, 0, sizeof events);
    memset(&tree, 0, sizeof tree);
    memset(&sink, 0, sizeof sink);
    sink.size        = sizeof sink;
    sink.begin_table = on_open;
    sink.begin_array = on_open;
    sink.scalar      = on_scalar;
    sink.end         = on_end;
    sink.ctx         = &events;
    cf_blob_mem(&in, text, sizeof text - 1u, "places.json");
    check(cf_codec_decode(cf_codec_by_name("json"), &in, &sink, &err),
          "the events read");
    dom = cf_dom_read(cf_codec_by_name("json"), &in, NULL, &err);
    check(dom != NULL, "the tree reads");
    if (dom == NULL) {
        cf_error_clear(&err);
        return;
    }
    scalars(cf_dom_root(dom), &tree);
    check(events.n == 5u && tree.n == events.n, "five values both ways");
    equal = 1;
    for (i = 0; i < tree.n && i < events.n; ++i) {
        if (tree.at[i].line != events.at[i].line ||
            tree.at[i].col != events.at[i].col || tree.at[i].file == NULL ||
            events.at[i].file == NULL ||
            strcmp(tree.at[i].file, events.at[i].file) != 0) {
            equal = 0;
        }
    }
    check(equal, "each value's place is its event's");
    check(cf_dom_at(cf_dom_root(dom)).line == 0u, "a table has no place of its own");
    cf_dom_free(dom);
    cf_error_clear(&err);
}

static void test_accessors(void) {
    cf_dom*            dom;
    const cf_dom_node *root, *port, *tags, *first, *name;
    cf_value           v;
    size_t             len = 99;

    if (cf_codec_by_name("json") == NULL) {
        return;
    }
    dom =
        read_text("json", "{\"port\": 8080, \"tags\": [\"a\", \"b\"], \"name\": \"x\"}",
                  "a.json");
    check(dom != NULL, "a JSON document reads");
    if (dom == NULL) {
        return;
    }
    root = cf_dom_root(dom);
    check(cf_dom_kind(root) == CF_DOM_TABLE, "the root is a table");
    check(cf_dom_name(root, &len) == NULL && len == 0u, "with no name");
    port = cf_dom_find(root, "port", 4);
    tags = cf_dom_find(root, "tags", 4);
    name = cf_dom_find(root, "name", 4);
    check(port != NULL && int_of(port) == 8080, "port is 8080");
    check(cf_dom_kind(tags) == CF_DOM_ARRAY, "tags is an array");
    first = cf_dom_first(tags);
    check(first != NULL && cf_dom_name(first, &len) == NULL, "an element has no name");
    check(cf_dom_value(first, &v) && v.type == CF_TYPE_TEXT && v.u.t.n == 1u &&
              v.u.t.p[0] == 'a' && v.u.t.p[1] == '\0',
          "the first element is the text a, terminated");
    check(cf_dom_next(cf_dom_next(first)) == NULL, "two elements");
    check(!cf_dom_value(tags, &v), "an array has no value");
    check(cf_dom_first(port) == NULL, "a value has no members");
    check(cf_dom_find(tags, "a", 1) == NULL, "an array is not searched by name");
    check(cf_dom_value(name, &v) && v.type == CF_TYPE_TEXT, "name is text");
    check(cf_dom_root(NULL) == NULL && cf_dom_first(NULL) == NULL &&
              cf_dom_next(NULL) == NULL && cf_dom_find(NULL, "a", 1) == NULL,
          "NULL in, NULL out");
    cf_dom_free(dom);
    cf_dom_free(NULL);
}

static void test_refusals(void) {
    const cf_codec* json = cf_codec_by_name("json");
    const cf_codec* prop = cf_codec_by_name("properties");
    cf_error        err  = CF_ERROR_INIT;
    cf_blob         in;
    cf_dom*         dom;
    cf_sink         s;
    char            buf[16];

    cf_blob_mem(&in, "{}", 2u, "x.json");
    dom = cf_dom_read(NULL, &in, NULL, &err);
    check(dom == NULL && err.code == CF_E_CAPABILITY, "no codec: refused");
    cf_error_clear(&err);
    if (json == NULL) {
        return;
    }
    dom = cf_dom_read(json, &in, NULL, &err);
    check(dom != NULL, "{} reads");
    if (dom == NULL) {
        cf_error_clear(&err);
        return;
    }
    cf_sink_init(&s, buf, sizeof buf);
    if (prop != NULL && !can_write(prop)) {
        check(!cf_dom_write(dom, prop, &s, &err) && err.code == CF_E_CAPABILITY,
              "a codec that does not write is refused");
        has(err.message, "can be read but not written", "and says so");
        cf_error_clear(&err);
    }
    if (can_write(json)) {
        check(cf_dom_write(dom, json, &s, &err), "JSON writes {}");
    } else {
        check(!cf_dom_write(dom, json, &s, &err) && err.code == CF_E_CAPABILITY,
              "JSON writing is refused without its encoder");
        has(err.message, "can be read but not written", "and says so");
    }
    cf_dom_free(dom);
    cf_error_clear(&err);
}

/* The allocation sweep: cf_dom_read through an allocator that refuses
   the nth allocation (K-9b). Check the tree directly, with or without emit. */
typedef struct sweep_case {
    const char* text;
    const char* payload;
} sweep_case;

static int try_read(void* ctx, const cf_allocator* a, cf_u64* digest, cf_error* err) {
    const sweep_case*  sc = (const sweep_case*)ctx;
    cf_blob            in;
    cf_dom*            dom;
    const cf_dom_node *root, *table, *array, *first, *second, *flag;
    cf_value           value;
    size_t             payload_len = strlen(sc->payload);
    size_t             i;

    cf_blob_mem(&in, sc->text, strlen(sc->text), "sweep.json");
    dom = cf_dom_read(cf_codec_by_name("json"), &in, a, err);
    if (dom == NULL) {
        return CF_OOM_FAILED;
    }
    root   = cf_dom_root(dom);
    table  = cf_dom_first(root);
    flag   = cf_dom_next(table);
    array  = cf_dom_first(table);
    first  = cf_dom_first(array);
    second = cf_dom_next(first);
    if (cf_dom_kind(root) != CF_DOM_TABLE || cf_dom_kind(table) != CF_DOM_TABLE ||
        !named(table, "a") || cf_dom_kind(array) != CF_DOM_ARRAY ||
        !named(array, "b") || cf_dom_next(array) != NULL || int_of(first) != 1 ||
        cf_dom_next(second) != NULL || !named(flag, "c") ||
        !cf_dom_value(flag, &value) || value.type != CF_TYPE_BOOL || !value.u.b ||
        !named(cf_dom_next(flag), "a") || !cf_dom_value(second, &value) ||
        value.type != CF_TYPE_TEXT || value.u.t.n != payload_len ||
        memcmp(value.u.t.p, sc->payload, payload_len) != 0) {
        cf_dom_free(dom);
        return CF_OOM_BAD;
    }
    *digest = (cf_u64)payload_len;
    for (i = 0; i < payload_len; ++i) {
        *digest = (*digest * 131u + (unsigned char)value.u.t.p[i]) & 0xFFFFFFFFu;
    }
    cf_dom_free(dom);
    return CF_OOM_DONE;
}

#define DOM_SWEEP_LEVELS 60u

#if CF_DEPTH_CEILING > CF_MAX_DEPTH || CF_DEPTH_CEILING > DOM_SWEEP_LEVELS + 1u
/* YAML through libyaml or libfyaml keeps the build's levels (docs/Limits.md). */
static cf_bool reads_deeper(const cf_codec* c) {
#if (defined(CF_YAML_LIBYAML) && CF_YAML_LIBYAML) ||                                   \
    (defined(CF_YAML_LIBFYAML) && CF_YAML_LIBFYAML)
    return (strcmp(c->name, "yaml") != 0) ? CF_TRUE : CF_FALSE;
#else
    (void)c;
    return CF_TRUE;
#endif
}
#endif

#if CF_DEPTH_CEILING > DOM_SWEEP_LEVELS + 1u
static size_t deep_json(char* to, size_t levels, cf_bool arrays);

/* A tree read and written past the build's levels (D-331), in every format that
   writes: the readers' room and the encoder's come from the tree's allocator. */
static int try_deep(void* ctx, const cf_allocator* a, cf_u64* digest, cf_error* err) {
    static const char* const formats[] = {"json", "yaml",  "toml",   "xml",    "cbor",
                                          "bson", "smile", "ubjson", "msgpack"};
    static char              text[2048];
    static char              out[65536];
    static char              bytes[65536];
    const size_t             levels = DOM_SWEEP_LEVELS;
    const size_t             n      = deep_json(text, levels, CF_FALSE);
    cf_blob                  in;
    cf_dom*                  d;
    size_t                   i;
    int                      rc = CF_OOM_DONE;

    (void)ctx;
    *digest = 0;
    cf_blob_mem(&in, text, n, "deep");
    d = cf_dom_read_within(cf_codec_by_name("json"), &in, levels + 1u, a, err);
    if (d == NULL) {
        return CF_OOM_FAILED;
    }
    for (i = 0; (rc == CF_OOM_DONE) && (i < sizeof formats / sizeof formats[0]); ++i) {
        const cf_codec* c = cf_codec_by_name(formats[i]);
        cf_sink         to;
        cf_dom*         back;

        if ((c == NULL) || !can_write(c) || !reads_deeper(c)) {
            continue;
        }
        cf_sink_init(&to, bytes, sizeof bytes);
        if (!cf_dom_write_within(d, c, levels + 1u, &to, err)) {
            rc = CF_OOM_FAILED;
            break;
        }
        cf_blob_mem(&in, bytes, to.len, "deep");
        back = cf_dom_read_within(c, &in, levels + 1u, a, err);
        if (back == NULL) {
            rc = CF_OOM_FAILED;
            break;
        }
        cf_sink_init(&to, out, sizeof out);
        if (!cf_dom_write(back, c, &to, err)) {
            rc = CF_OOM_FAILED;
        }
        *digest = ((*digest & 0xFFFFFFFFu) * 131u) + (cf_u64)to.len;
        cf_dom_free(back);
    }
    cf_dom_free(d);
    return rc;
}
#endif

static void test_sweep(void) {
    static char long_text[3000];
    static char text[3200];
    sweep_case  sc;

    if (cf_codec_by_name("json") == NULL) {
        return;
    }
    memset(long_text, 'x', sizeof long_text - 1u);
    long_text[sizeof long_text - 1u] = '\0';
    cf_fmt(text, sizeof text, "{\"a\": {\"b\": [1, \"%s\"]}, \"c\": true, \"a\": {}}",
           long_text);
    sc.text    = text;
    sc.payload = long_text;
    (void)cf_oom_sweep("cf_dom_read", try_read, &sc);
#if CF_DEPTH_CEILING > DOM_SWEEP_LEVELS + 1u
    (void)cf_oom_sweep("cf_dom_write_within", try_deep, NULL);
#endif
}

/* What a tree of `from`'s reading of `text` is when written through `to`
   (#334): a header of TOML and of INI covers what follows it, so the
   values of a table are written before its tables, and TOML writes a
   table at the top once, however often the document opens it. */
typedef struct order_case {
    const char* from;
    const char* to;
    const char* text;
    const char* expect;
} order_case;

static const order_case order_cases[] = {
    {"toml", "toml", "a.b = 1\nc = 2\n", "c = 2\n\n[a]\nb = 1\n"},
    {"toml", "ini", "a.b = 1\nc = 2\n", "c = 2\n\n[a]\nb = 1\n"},
    {"toml", "toml", "a.b = 1\nc = 2\na.d = 3\n", "c = 2\n\n[a]\nb = 1\nd = 3\n"},
    {"toml", "toml", "a.b = 1\nx.y = 2\na.c.d = 3\nx.z = 4\na.c.e = 5\n",
     "\n[a]\nb = 1\nc.d = 3\nc.e = 5\n\n[x]\ny = 2\nz = 4\n"},
    {"json", "toml", "{\"a\": {\"b\": {\"x\": 1}, \"c\": 2}, \"d\": [3]}",
     "d = [3]\n\n[a]\nb.x = 1\nc = 2\n"},
    {"json", "ini", "{\"a\": {\"b\": {\"x\": 1}, \"c\": 2, \"l\": [4]}, \"d\": 3}",
     "d = 3\n\n[a]\nc = 2\nl[] = 4\n\n[a.b]\nx = 1\n"},
    {"json", "ini", "{\"a\": {\"b\": {}, \"z\": 1}}", "\n[a]\nz = 1\n"},
    {"json", "toml",
     "{\"a\": {}, \"b\": 1, \"a\": {\"x\": 2}, \"c\": {\"z\": 4}, \"a\": {\"y\": 3},"
     " \"a\": {}}",
     "b = 1\n\n[a]\nx = 2\ny = 3\n\n[c]\nz = 4\n"}};

static void test_header_order(void) {
    size_t i;

    for (i = 0; i < sizeof order_cases / sizeof order_cases[0]; ++i) {
        const order_case* c    = &order_cases[i];
        const cf_codec*   from = cf_codec_by_name(c->from);
        const cf_codec*   to   = cf_codec_by_name(c->to);
        cf_error          err  = CF_ERROR_INIT;
        cf_blob           in;
        cf_sink           s;
        cf_dom*           dom;
        char              out[256];
        char              what[128];

        if (from == NULL || to == NULL || !can_write(to)) {
            continue;
        }
        cf_fmt(what, sizeof what, "order case %u, %s to %s", (unsigned)i, c->from,
               c->to);
        cf_blob_mem(&in, c->text, strlen(c->text), "order");
        dom = cf_dom_read(from, &in, NULL, &err);
        check(dom != NULL, what);
        if (dom == NULL) {
            cf_error_clear(&err);
            continue;
        }
        cf_sink_init(&s, out, sizeof out);
        check(cf_dom_write(dom, to, &s, &err), what);
        cf_sink_terminate(&s);
        check_text(out, c->expect, what);
        cf_dom_free(dom);
        cf_error_clear(&err);
    }
}

/* The encoders take events in the order their headers need; a value that a
   header already written would take into its table is refused. */
static void test_after_a_header(void) {
    static const char  text[] = "a.b = 1\nc = 2\n";
    static const char* to[]   = {"toml", "ini"};
    const cf_codec*    toml   = cf_codec_by_name("toml");
    size_t             i;

    for (i = 0; i < sizeof to / sizeof to[0]; ++i) {
        const cf_codec* c   = cf_codec_by_name(to[i]);
        cf_error        err = CF_ERROR_INIT;
        cf_doc_sink     enc, sink;
        relay           r;
        enc_state       state;
        cf_blob         in;
        cf_sink         s;
        char            out[64];

        if (toml == NULL || c == NULL || !can_write(c)) {
            continue;
        }
        cf_sink_init(&s, out, sizeof out);
        memset(&enc, 0, sizeof enc);
        check(c->encoder(&s, state.b, &enc), "the encoder starts");
        r.down  = &enc;
        r.arena = cf_arena_new(NULL, 0);
        if (r.arena == NULL) {
            return;
        }
        relay_sink(&sink, &r);
        cf_blob_mem(&in, text, sizeof text - 1u, "order");
        check(!cf_codec_decode(toml, &in, &sink, &err),
              "a value after the header of another table is refused");
        cf_arena_free(r.arena);
        cf_error_clear(&err);
    }
}

/* INI adds a header given again to its section, so the encoder repeats a
   table's header for a value that follows a subsection. */
static void test_header_again(void) {
    static const char text[] = "{\"a\": {\"b\": {\"y\": 1}, \"z\": [2], \"w\": 3}}";
    const cf_codec*   json   = cf_codec_by_name("json");
    const cf_codec*   ini    = cf_codec_by_name("ini");
    cf_error          err    = CF_ERROR_INIT;
    cf_doc_sink       enc, sink;
    relay             r;
    enc_state         state;
    cf_blob           in;
    cf_sink           s;
    char              out[128];

    if (json == NULL || ini == NULL || !can_write(ini)) {
        return;
    }
    cf_sink_init(&s, out, sizeof out);
    memset(&enc, 0, sizeof enc);
    check(ini->encoder(&s, state.b, &enc), "the encoder starts");
    r.down  = &enc;
    r.arena = cf_arena_new(NULL, 0);
    if (r.arena == NULL) {
        return;
    }
    relay_sink(&sink, &r);
    cf_blob_mem(&in, text, sizeof text - 1u, "again");
    check(cf_codec_decode(json, &in, &sink, &err), "written");
    cf_sink_terminate(&s);
    check_text(out, "\n[a.b]\ny = 1\n\n[a]\nz[] = 2\nw = 3\n", "the header again");
    cf_arena_free(r.arena);
    cf_error_clear(&err);
}

/* A TOML key of an inline table is read with the header's name before it,
   to CF_KEY_MAX - 2 bytes: a longer one is refused (#336). */
static void test_inline_key_length(void) {
    static const struct {
        size_t table, key;
        int    written;
    } cases[] = {{0u, (size_t)CF_KEY_MAX - 2u, 1},
                 {0u, (size_t)CF_KEY_MAX - 1u, 0},
                 {(size_t)CF_KEY_MAX - 5u, 2u, 1},
                 {(size_t)CF_KEY_MAX - 4u, 2u, 0}};
    static char     text[2 * CF_KEY_MAX + 64], out[2 * CF_KEY_MAX + 64];
    static char     name[CF_KEY_MAX + 1];
    const cf_codec* json = cf_codec_by_name("json");
    const cf_codec* toml = cf_codec_by_name("toml");
    size_t          i;

    if (json == NULL || toml == NULL || !can_write(toml)) {
        return;
    }
    memset(name, 'n', sizeof name - 1u);
    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        cf_error err = CF_ERROR_INIT;
        cf_blob  in;
        cf_sink  s;
        cf_dom*  dom;
        cf_dom*  back;
        cf_bool  ok;

        if (cases[i].table != 0u) {
            cf_fmt(text, sizeof text, "{\"%S\": {\"a\": [{\"%S\": 1}]}}", name,
                   cases[i].table, name, cases[i].key);
        } else {
            cf_fmt(text, sizeof text, "{\"a\": [{\"%S\": 1}]}", name, cases[i].key);
        }
        cf_blob_mem(&in, text, strlen(text), "long.json");
        dom = cf_dom_read(json, &in, NULL, &err);
        check(dom != NULL, "the long document reads");
        if (dom == NULL) {
            cf_error_clear(&err);
            continue;
        }
        cf_sink_init(&s, out, sizeof out);
        ok = cf_dom_write(dom, toml, &s, &err);
        check((ok != CF_FALSE) == (cases[i].written != 0), "an inline key's length");
        cf_error_clear(&err);
        if (ok) {
            cf_sink_terminate(&s);
            cf_blob_mem(&in, out, strlen(out), "long.toml");
            back = cf_dom_read(toml, &in, NULL, &err);
            check(back != NULL, "what was written reads");
            cf_dom_free(back);
        }
        cf_dom_free(dom);
        cf_error_clear(&err);
    }
}

/* A name goes out as one the reader gives back, or not at all: TOML quotes
   one that is not a bare key; INI, which has no quoting for names, refuses
   one its lines would read as something else. */
typedef struct name_case {
    const char* to;
    const char* json;
    const char* expect; /* NULL: refused */
} name_case;

static const name_case name_cases[] = {
    {"toml",
     "{\"a b\": 1, \"x.y\": 2, \"t u\": {\"v.w\": {\"x y\": 3}}, \"l\": [{\"a b\": "
     "4}]}",
     "\"a b\" = 1\n\"x.y\" = 2\nl = [{ \"a b\" = 4 }]\n\n[\"t u\"]\n\"v.w\".\"x y\" = "
     "3\n"},
    {"toml", "{\"\": {\"\": {\"a\": 1}}}", "\n[\"\"]\n\"\".a = 1\n"},
    {"ini", "{\"a b\": 1, \"x.y\": 2, \"s t\": {\"x.y\": 3, \"a b\": [4]}}",
     "a b = 1\nx.y = 2\n\n[s t]\nx.y = 3\na b[] = 4\n"},
    {"ini", "{\"x.y\": {\"k\": 1}}", NULL},
    {"ini", "{\" a\": 1}", NULL},
    {"ini", "{\"a \": 1}", NULL},
    {"ini", "{\"x[1]\": 1}", NULL},
    {"ini", "{\"\": 1}", NULL},
    {"ini", "{\"\": {\"a\": 1}}", NULL},
    {"ini", "{\" s\": {\"a\": 1}}", NULL},
    {"ini", "{\"s \": {\"a\": 1}}", NULL}};

static void test_names(void) {
    const cf_codec* json = cf_codec_by_name("json");
    size_t          i;

    for (i = 0; i < sizeof name_cases / sizeof name_cases[0]; ++i) {
        const name_case* c   = &name_cases[i];
        const cf_codec*  to  = cf_codec_by_name(c->to);
        cf_error         err = CF_ERROR_INIT;
        cf_blob          in;
        cf_sink          s;
        cf_dom*          dom;
        cf_dom*          back;
        char             out[256];
        char             what[128];
        cf_bool          ok;

        if (json == NULL || to == NULL || !can_write(to)) {
            continue;
        }
        cf_fmt(what, sizeof what, "name case %u, to %s", (unsigned)i, c->to);
        cf_blob_mem(&in, c->json, strlen(c->json), "names.json");
        dom = cf_dom_read(json, &in, NULL, &err);
        check(dom != NULL, what);
        if (dom == NULL) {
            cf_error_clear(&err);
            continue;
        }
        cf_sink_init(&s, out, sizeof out);
        ok = cf_dom_write(dom, to, &s, &err);
        cf_sink_terminate(&s);
        cf_error_clear(&err);
        check((ok != CF_FALSE) == (c->expect != NULL), what);
        if (ok && c->expect != NULL) {
            check_text(out, c->expect, what);
            cf_blob_mem(&in, out, strlen(out), "names.out");
            back = cf_dom_read(to, &in, NULL, &err);
            check(back != NULL, what);
            cf_dom_free(back);
        }
        cf_dom_free(dom);
        cf_error_clear(&err);
    }
}

/* A TOML name is a string, and a string is UTF-8. */
static void test_name_not_utf8(void) {
    const cf_codec* toml = cf_codec_by_name("toml");
    cf_doc_sink     enc;
    enc_state       state;
    cf_value        v;
    cf_loc          none = {NULL, 0u, 0u};
    cf_sink         s;
    char            out[64];

    if (toml == NULL || !can_write(toml)) {
        return;
    }
    memset(&enc, 0, sizeof enc);
    cf_sink_init(&s, out, sizeof out);
    cf_value_text(&v, "v", 1u);
    check(toml->encoder(&s, state.b, &enc) && enc.begin_table(enc.ctx, NULL, 0u),
          "the encoder starts");
    check(!enc.scalar(enc.ctx, "a\xff", 2u, &v, CF_FALSE, &none), "a value's name");
    check(!enc.begin_array(enc.ctx, "a\xff", 2u), "an array's");
    check(!enc.begin_table(enc.ctx, "a\xff", 2u), "a table's");
}

/* A binary writer keeps to its room, whatever that is: what fits is what it writes with
   more, the length is the whole one, and no byte past the room is touched. */
static void test_binary_room(void) {
    static const char* const format[] = {"cbor", "msgpack", "bson", "ubjson", "smile"};
    static const char        text[] =
        "{\"a\":[0,23,24,127,128,255,256,32767,32768,65535,65536,2147483647,2147483648,"
        "4294967295,4294967296,9223372036854775807,-1,-24,-25,-32,-33,-128,-129,-256,"
        "-257,-32768,-32769,-65536,-65537,-2147483648,-2147483649,-4294967296,"
        "-4294967297,-9223372036854775808,"
#if CF_WITH_REAL
        "0.5,0.1,1e300,"
#endif
        "true,false,null],"
        "\"text\":{\"b\":\"\",\"c\":\"0123456789012345678901234567890123456789\"}}";
    static char whole[1024];
    static char part[1024];
    cf_error    err = CF_ERROR_INIT;
    cf_blob     in;
    cf_dom*     d;
    size_t      f;

    if (cf_codec_by_name("json") == NULL) {
        return;
    }
    cf_blob_mem(&in, text, sizeof text - 1u, "t");
    d = cf_dom_read(cf_codec_by_name("json"), &in, NULL, &err);
    check(d != NULL, "every size of a number");
    for (f = 0; d != NULL && f < sizeof format / sizeof format[0]; ++f) {
        const cf_codec* c = cf_codec_by_name(format[f]);
        cf_sink         all;
        cf_dom*         back;
        size_t          cap;
        size_t          bad = 0;

        if (c == NULL || !can_write(c)) {
            continue;
        }
        cf_sink_init(&all, whole, sizeof whole);
        check(cf_dom_write(d, c, &all, &err) && !cf_sink_overflowed(&all), format[f]);
        cf_blob_mem(&in, whole, all.len, format[f]);
        back = cf_dom_read(c, &in, NULL, &err);
        check(back != NULL, "it is read back");
        for (cap = 0; cap < 2u && back != NULL; ++cap) {
            cf_sink out;

            cf_sink_init(&out, part + cap * 512u, 512u);
            check(cf_dom_write((cap == 0u) ? d : back, cf_codec_by_name("json5"), &out,
                               &err),
                  "as a text");
            cf_sink_terminate(&out);
        }
        check(back == NULL || strcmp(part, part + 512) == 0, "and is the same");
        cf_dom_free(back);
        for (cap = 0; cap <= all.len + 12u; ++cap) {
            const size_t kept = (cap == 0u) ? 0u : (all.len < cap) ? all.len : cap - 1u;
            cf_sink      out;
            size_t       i;

            (void)memset(part, '#', sizeof part);
            cf_sink_init(&out, part, cap);
            (void)cf_dom_write(d, c, &out, &err);
            for (i = cap; i < sizeof part; ++i) {
                bad += (part[i] != '#') ? 1u : 0u;
            }
            bad += (out.len != all.len) ? 1u : 0u;
            if (strcmp(format[f], "msgpack") != 0 && strcmp(format[f], "bson") != 0) {
                bad += (memcmp(part, whole, kept) != 0) ? 1u : 0u;
            }
        }
        check(bad == 0u, "within every room");
    }
    cf_dom_free(d);
}

/* A value of a binary document has its own byte, not the first one's. */
static void test_binary_places(void) {
#if CF_WITH_MSGPACK
    static const char  text[] = "\x83\xa1"
                                "a\x01\xa1"
                                "b\x02\xa1"
                                "c\x03";
    cf_error           err    = CF_ERROR_INIT;
    cf_blob            in;
    cf_dom*            d;
    const cf_dom_node* n;

    cf_blob_mem(&in, text, sizeof text - 1u, "x");
    d = cf_dom_read(cf_codec_by_name("msgpack"), &in, NULL, &err);
    check(d != NULL, "three members");
    n = (d != NULL) ? cf_dom_first(cf_dom_root(d)) : NULL;
    if (n != NULL && cf_dom_next(n) != NULL) {
        check(strcmp(cf_dom_at(n).file, cf_dom_at(cf_dom_next(n)).file) != 0,
              "the second is at another byte than the first");
    }
    cf_dom_free(d);
#endif
}

/* A document's levels held to fewer than the build's, itself the first (D-330). */
static void test_within(void) {
    static const struct {
        const char* format;
        const char* text; /* four levels, the document's own counted */
    } docs[] = {{"json", "{\"a\":{\"b\":[{\"c\":1}]}}"},
                {"json5", "{a:{b:[{c:1}]}}"},
                {"toml", "[[a.b]]\nc = 1\n"},
                {"yaml", "a:\n  b:\n    - c: 1\n"},
                {"xml", "<r><a><b><c><d>1</d></c></b></a></r>"},
                {"ini", "[a.b.c]\nd = 1\n"},
                {"cbor", "\xA1\x61\x61\xA1\x61\x62\x81\xA1\x61\x63\x01"},
                {"msgpack", "\x81\xA1\x61\x81\xA1\x62\x91\x81\xA1\x63\x01"}};
    size_t i;

    for (i = 0; i < (sizeof docs / sizeof docs[0]); ++i) {
        const cf_codec* const c   = cf_codec_by_name(docs[i].format);
        cf_error              err = CF_ERROR_INIT;
        cf_blob               in;
        cf_dom*               d;

        if (c == NULL) {
            continue;
        }
        cf_blob_mem(&in, docs[i].text, strlen(docs[i].text), "deep");
        d = cf_dom_read_within(c, &in, 4u, NULL, &err);
        check(d != NULL, docs[i].format);
        if (d == NULL) {
            printf("  %s\n", err.message);
        }
        cf_dom_free(d);
        d = cf_dom_read_within(c, &in, 3u, NULL, &err);
        check(d == NULL && err.reason == CF_REASON_DEPTH, docs[i].format);
        has(err.message, "deeper than 3 levels", docs[i].format);
        cf_dom_free(d);
        d = cf_dom_read_within(c, &in, (size_t)CF_MAX_DEPTH + 1u, NULL, &err);
#if CF_DEPTH_CEILING > CF_MAX_DEPTH
        check(d != NULL, "a number past the build's raises it");
#else
        check(d == NULL && err.reason == CF_REASON_DEPTH, "fixed limit cannot rise");
        cf_dom_free(d);
        cf_error_clear(&err);
        d = cf_dom_read_within(c, &in, 4u, NULL, &err);
#endif
        if ((d != NULL) && ((c->caps & CF_CODEC_WRITE) != 0u)) {
            static char out[512];
            cf_sink     to;

            cf_sink_init(&to, out, sizeof out);
            check(cf_dom_write_within(d, c, 4u, &to, &err), "written as deep as it is");
            cf_sink_init(&to, out, sizeof out);
            check(!cf_dom_write_within(d, c, 3u, &to, &err) &&
                      err.reason == CF_REASON_DEPTH,
                  "and no deeper than is said");
            has(err.message, "deeper than 3 levels", "in the reader's words");
        }
        cf_dom_free(d);
        cf_error_clear(&err);
    }
}

/* A document's levels raised past the build's (D-331). */
#if CF_DEPTH_CEILING > CF_MAX_DEPTH
static void* deep_work(void* ctx, size_t n) {
    return cf_arena_alloc((cf_arena*)ctx, n);
}
#endif

/* {"a":{"a":...1}} of `levels` tables, or {"a":[[...1]]} of arrays, as JSON. */
#if CF_DEPTH_CEILING > CF_MAX_DEPTH || CF_DEPTH_CEILING > DOM_SWEEP_LEVELS + 1u
static size_t deep_json(char* to, size_t levels, cf_bool arrays) {
    size_t n = 0;
    size_t i;

    to[n++] = '{';
    for (i = 1; i < levels; ++i) {
        n += (size_t)sprintf(to + n, "%s",
                             (arrays == CF_FALSE) ? "\"a\":{"
                                                  : ((i == 1u) ? "\"a\":[" : "["));
    }
    n += (size_t)sprintf(to + n, "%s",
                         (arrays == CF_FALSE) ? "\"b\":\"x\""
                                              : ((levels == 1u) ? "" : "\"x\""));
    for (i = 1; i < levels; ++i) {
        to[n++] = (arrays == CF_FALSE) ? '}' : ']';
    }
    to[n++] = '}';
    to[n]   = '\0';
    return n;
}
#endif

#if CF_DEPTH_CEILING > CF_MAX_DEPTH
/* The tree as compact enough text to compare: JSON at any depth. */
static const char* as_json(const cf_dom* d, char* to, size_t room) {
    cf_sink s;

    cf_sink_init(&s, to, room);
    if (!cf_dom_write_within(d, cf_codec_by_name("json"), (size_t)CF_DEPTH_CEILING, &s,
                             NULL) ||
        (s.len >= s.cap)) {
        return "";
    }
    to[s.len] = '\0';
    return to;
}

#define DEEP_ROOM ((size_t)1 << 23)

static void deep_one(const cf_codec* c, size_t asked, cf_bool arrays, char* text,
                     char* out, char* a, char* b) {
    /* XML's leaf is an element too. The build's number counts it, and so does the
       ceiling, where there is no level more to give; between them only the tables are.
     */
    const size_t levels =
        asked -
        (((strcmp(c->name, "xml") == 0) &&
          ((asked <= (size_t)CF_MAX_DEPTH) || (asked >= (size_t)CF_DEPTH_CEILING)))
             ? 1u
             : 0u);
    static char note[96];
    cf_error    err = CF_ERROR_INIT;
    cf_blob     in;
    cf_sink     to;
    cf_dom*     d;
    cf_dom*     back = NULL;
    size_t      n    = deep_json(text, levels, arrays);

    (void)sprintf(note, "%s, %lu levels%s", c->name, (unsigned long)levels,
                  (arrays != CF_FALSE) ? " of arrays" : "");
    cf_blob_mem(&in, text, n, "deep");
    d = cf_dom_read_within(cf_codec_by_name("json"), &in, asked, NULL, &err);
    check(d != NULL, note);
    if (d == NULL) {
        printf("  %s: %s\n", note, err.message);
        return;
    }
    cf_sink_init(&to, out, DEEP_ROOM);
    if (!cf_dom_write_within(d, c, asked, &to, &err) || (to.len >= to.cap)) {
        check(CF_FALSE, note);
        printf("  %s: written: %s\n", note, err.message);
    } else {
        cf_blob_mem(&in, out, to.len, "deep");
        back = cf_dom_read_within(c, &in, asked, NULL, &err);
        check(back != NULL, note);
        if (back == NULL) {
            printf("  %s: read back: %s\n", note, err.message);
        } else {
            check(strcmp(as_json(d, a, DEEP_ROOM), as_json(back, b, DEEP_ROOM)) == 0,
                  note);
            cf_sink_init(&to, b, DEEP_ROOM);
            check(cf_dom_write(back, c, &to, &err) && (to.len < to.cap), note);
        }
        cf_dom_free(back);
        back = cf_dom_read_within(c, &in, levels - 1u, NULL, &err);
        if (!((back == NULL) && (err.reason == CF_REASON_DEPTH))) {
            printf("  %s: one less: %d %s\n", note, back == NULL, err.message);
        }
        check((back == NULL) && (err.reason == CF_REASON_DEPTH), note);
        cf_dom_free(back);
    }
    cf_error_clear(&err);
    cf_sink_init(&to, out, DEEP_ROOM);
    check(!cf_dom_write_within(d, c, levels - 1u, &to, &err) &&
              (err.reason == CF_REASON_DEPTH),
          note);
    cf_dom_free(d);
    cf_error_clear(&err);
}

static void test_depth(void) {
    static const struct {
        const char* format;
        cf_bool     arrays; /* it has arrays in arrays */
    } writers[] = {{"json", CF_TRUE},    {"json5", CF_TRUE}, {"yaml", CF_TRUE},
                   {"toml", CF_TRUE},    {"xml", CF_FALSE},  {"cbor", CF_TRUE},
                   {"msgpack", CF_TRUE}, {"bson", CF_TRUE},  {"ubjson", CF_TRUE},
                   {"smile", CF_TRUE}};
    static const size_t levels[] = {(size_t)CF_MAX_DEPTH + 1u, 200u,
                                    (size_t)CF_DEPTH_CEILING};
    char* const         text     = (char*)malloc(DEEP_ROOM);
    char* const         out      = (char*)malloc(DEEP_ROOM);
    char* const         a        = (char*)malloc(DEEP_ROOM);
    char* const         b        = (char*)malloc(DEEP_ROOM);
    cf_arena* const     ar       = cf_arena_new(NULL, 0);
    size_t              i;
    size_t              k;

    if ((text == NULL) || (out == NULL) || (a == NULL) || (b == NULL) || (ar == NULL)) {
        check(CF_FALSE, "room for the deep documents");
    } else if (cf_codec_by_name("json") == NULL) {
        printf("skipped: the deep documents are made of json\n");
    } else {
        for (i = 0; i < (sizeof writers / sizeof writers[0]); ++i) {
            const cf_codec* const c = cf_codec_by_name(writers[i].format);

            if ((c == NULL) || ((c->caps & CF_CODEC_WRITE) == 0u) || !reads_deeper(c)) {
                continue;
            }
            for (k = 0; k < (sizeof levels / sizeof levels[0]); ++k) {
                if (levels[k] > (size_t)CF_DEPTH_CEILING) {
                    continue;
                }
                deep_one(c, levels[k], CF_FALSE, text, out, a, b);
                if (writers[i].arrays != CF_FALSE) {
                    deep_one(c, levels[k], CF_TRUE, text, out, a, b);
                }
            }
        }
        /* JSON Lines: the list "rows" of objects, the first of them in two. */
        if ((cf_codec_by_name("jsonl") != NULL) &&
            ((cf_codec_by_name("jsonl")->caps & CF_CODEC_WRITE) != 0u)) {
            const cf_codec* const c   = cf_codec_by_name("jsonl");
            cf_error              err = CF_ERROR_INIT;
            cf_blob               in;
            cf_sink               to;
            cf_dom*               d;
            size_t                n;

            (void)strcpy(text, "{\"rows\":[");
            n = strlen(text);
            n += deep_json(text + n, 198u, CF_FALSE);
            (void)strcpy(text + n, "]}");
            cf_blob_mem(&in, text, n + 2u, "deep");
            d = cf_dom_read_within(cf_codec_by_name("json"), &in, 200u, NULL, &err);
            check(d != NULL, "rows, 200 levels");
            cf_sink_init(&to, out, DEEP_ROOM);
            check((d != NULL) && cf_dom_write_within(d, c, 200u, &to, &err),
                  "jsonl writes 200 levels");
            cf_dom_free(d);
            cf_blob_mem(&in, out, to.len, "deep");
            d = cf_dom_read_within(c, &in, 200u, NULL, &err);
            check(d != NULL, "jsonl reads 200 levels");
            cf_dom_free(d);
            d = cf_dom_read_within(c, &in, 199u, NULL, &err);
            check((d == NULL) && (err.reason == CF_REASON_DEPTH), "jsonl and not 199");
            cf_dom_free(d);
        }
        /* A sink that asks for more needs reserve_work, and has a ceiling. */
        {
            static const char* const names[] = {"json", "yaml", "toml", "cbor"};

            for (i = 0; i < (sizeof names / sizeof names[0]); ++i) {
                const cf_codec* const c   = cf_codec_by_name(names[i]);
                cf_error              err = CF_ERROR_INIT;
                cf_doc_sink           sink;
                relay                 r;
                cf_blob               in;

                if (c == NULL) {
                    continue;
                }
                cf_blob_mem(&in, "{}", 2u, "x");
                (void)memset(&r, 0, sizeof r);
                relay_sink(&sink, &r);
                sink.reserve_work = NULL;
                sink.max_depth    = (size_t)CF_MAX_DEPTH + 1u;
                check(!cf_codec_decode(c, &in, &sink, &err) &&
                          (err.reason == CF_REASON_DEPTH),
                      "raised without reserve_work");
                has(err.message, "reserve_work", names[i]);
                sink.reserve_work = deep_work;
                sink.ctx          = ar;
                sink.max_depth    = (size_t)CF_DEPTH_CEILING + 1u;
                cf_error_clear(&err);
                check(!cf_codec_decode(c, &in, &sink, &err) &&
                          (err.reason == CF_REASON_DEPTH),
                      "past the ceiling");
                has(err.message, "the most is", names[i]);
                cf_error_clear(&err);
            }
        }
    }
    cf_arena_free(ar);
    free(text);
    free(out);
    free(a);
    free(b);
}

/* The readers of formats with no writer: lists in lists. */
static void test_depth_read_only(void) {
    static const struct {
        const char* format;
        const char* head; /* before the lists */
        const char* open;
        const char* leaf;
        const char* close;
        const char* tail;
    } docs[]         = {{"bencode", "d1:a", "l", "i1e", "e", "e"},
                        {"plist", "<plist><dict><key>a</key>", "<array>",
                         "<integer>1</integer>", "</array>", "</dict></plist>"}};
    char* const text = (char*)malloc(DEEP_ROOM);
    size_t      i;

    for (i = 0; (text != NULL) && (i < (sizeof docs / sizeof docs[0])); ++i) {
        const cf_codec* const c = cf_codec_by_name(docs[i].format);
        size_t                levels;

        if (c == NULL) {
            continue;
        }
        for (levels = 200u; levels <= (size_t)CF_DEPTH_CEILING; levels += 824u) {
            cf_error err = CF_ERROR_INIT;
            cf_blob  in;
            cf_dom*  d;
            size_t   n = 0;
            size_t   k;

            n += (size_t)sprintf(text + n, "%s", docs[i].head);
            for (k = 1; k < levels; ++k) {
                n += (size_t)sprintf(text + n, "%s", docs[i].open);
            }
            n += (size_t)sprintf(text + n, "%s", docs[i].leaf);
            for (k = 1; k < levels; ++k) {
                n += (size_t)sprintf(text + n, "%s", docs[i].close);
            }
            n += (size_t)sprintf(text + n, "%s", docs[i].tail);
            cf_blob_mem(&in, text, n, "deep");
            d = cf_dom_read_within(c, &in, levels, NULL, &err);
            check(d != NULL, docs[i].format);
            if (d == NULL) {
                printf("  %s\n", err.message);
            }
            cf_dom_free(d);
            d = cf_dom_read_within(c, &in, levels - 1u, NULL, &err);
            check((d == NULL) && (err.reason == CF_REASON_DEPTH), docs[i].format);
            cf_dom_free(d);
            cf_error_clear(&err);
        }
    }
    free(text);
}
#endif

/* ------------------------------------------------------------------ *
 * What a program that drives an encoder itself has (D-345)
 * ------------------------------------------------------------------ */

typedef union encoder_state {
    cf_i64          align;
    cf_encoder_head head;
    char            b[CF_ENCODER_STATE_MAX];
} encoder_state;

static void test_textual(void) {
    static const char text[] = "a: 8080\nb: \"8080\"\nc: [1]\n";
    cf_error          err    = CF_ERROR_INIT;
    const cf_codec*   c      = cf_codec_by_name("yaml");
    cf_dom*           dom;
    cf_blob           in;

    check(!cf_dom_textual(NULL), "nothing is no text");
    if (c == NULL) {
        return;
    }
    cf_blob_mem(&in, text, sizeof text - 1u, "x.yaml");
    dom = cf_dom_read(c, &in, NULL, &err);
    if (dom == NULL) {
        check(0, err.message);
        return;
    }
    check(cf_dom_textual(cf_dom_find(cf_dom_root(dom), "a", 1u)),
          "a plain scalar may be a number");
    check(!cf_dom_textual(cf_dom_find(cf_dom_root(dom), "b", 1u)),
          "a quoted one is a text");
    check(!cf_dom_textual(cf_dom_find(cf_dom_root(dom), "c", 1u)) &&
              !cf_dom_textual(cf_dom_root(dom)),
          "a list and a table are neither");
    cf_dom_free(dom);
}

/* `deep` tables one in another, as far as the encoder goes. */
static cf_bool nested(cf_doc_sink* s, size_t deep) {
    size_t i;

    for (i = 0u; i < deep; ++i) {
        if (!s->begin_table(s->ctx, (i == 0u) ? NULL : "a", (i == 0u) ? 0u : 1u)) {
            return CF_FALSE;
        }
    }
    for (i = 0u; i < deep; ++i) {
        if (!s->end(s->ctx)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

static void test_deepen(void) {
    const size_t    deep = (size_t)CF_MAX_DEPTH + 8u;
    const cf_codec* c    = cf_codec_by_name("json");
    encoder_state   state;
    cf_doc_sink     s;
    cf_sink         out;
    size_t          n    = 1u;
    void*           room = NULL;

    check(!cf_encoder_room(NULL, deep, &n) && n == 0u, "no codec has no room");
    if (c == NULL || c->encoder == NULL) {
        return;
    }
    check(!cf_encoder_room(c, deep, NULL), "nor is there one with nowhere to say it");
    check(!cf_encoder_room(c, (size_t)CF_DEPTH_CEILING + 1u, &n),
          "nor one past the ceiling");
    memset(&s, 0, sizeof s);
    cf_sink_init(&out, NULL, 0);
    check(c->encoder(&out, state.b, &s) && !nested(&s, deep),
          "an encoder writes the levels of the build");

    check(cf_encoder_room(c, deep, &n), "and says what more of them need");
    room = malloc((n != 0u) ? n : 1u);
    memset(&s, 0, sizeof s);
    cf_sink_init(&out, NULL, 0);
    check(room != NULL && c->encoder(&out, state.b, &s), "a new state");
    check(n == 0u || !cf_encoder_deepen(c, state.b, room, n - 1u, deep),
          "too little room is refused");
    check(cf_encoder_deepen(c, state.b, room, n, deep) && nested(&s, deep),
          "and with enough of it they are written");
    free(room);
}

static void test_bare_text(void) {
    static const char date[] = "2027-01-01";
    const cf_loc      none   = {0, 0, 0};
    const cf_codec*   c      = cf_codec_by_name("toml");
    encoder_state     state;
    cf_doc_sink       s;
    cf_sink           out;
    cf_value          v;
    char              buf[64];

    if (c == NULL || c->encoder == NULL) {
        return;
    }
    memset(&s, 0, sizeof s);
    cf_sink_init(&out, buf, sizeof buf);
    cf_value_text(&v, date, sizeof date - 1u);
    check(c->encoder(&out, state.b, &s) && s.begin_table(s.ctx, NULL, 0u), "a table");
    state.head.flags |= (unsigned)CF_ENCODE_BARE_TEXT;
    check(s.scalar(s.ctx, "a", 1u, &v, CF_TRUE, &none), "a date of its own");
    state.head.flags &= ~(unsigned)CF_ENCODE_BARE_TEXT;
    check(s.scalar(s.ctx, "b", 1u, &v, CF_TRUE, &none) && s.end(s.ctx), "and a text");
    cf_sink_terminate(&out);
    check(strcmp(buf, "a = 2027-01-01\nb = \"2027-01-01\"\n") == 0,
          "the one is bare and the other quoted");
}

int main(void) {
    test_textual();
    test_deepen();
    test_bare_text();
    test_fixtures();
    test_binary_room();
    test_binary_places();
    test_names();
    test_name_not_utf8();
    test_inline_key_length();
    test_header_order();
    test_after_a_header();
    test_header_again();
    test_repeated_names();
    test_names_once();
    test_xml_once();
    test_locations();
    test_accessors();
    test_refusals();
    test_sweep();
    test_within();
#if CF_DEPTH_CEILING > CF_MAX_DEPTH
    test_depth();
    test_depth_read_only();
#endif
    return cf_test_done();
}

#else /* !CF_WITH_DOM */

int main(void) {
    cf_error err = CF_ERROR_INIT;
    cf_blob  in;
    cf_sink  s;

    cf_blob_mem(&in, "{}", 2u, "x.json");
    check(cf_dom_read(cf_codec_by_name("json"), &in, NULL, &err) == NULL &&
              err.code == CF_E_CAPABILITY,
          "no tree without CF_WITH_DOM");
    has(err.message, "CF_WITH_DOM", "and the error names the option");
    cf_error_clear(&err);
    cf_sink_init(&s, NULL, 0);
    check(!cf_dom_write(NULL, cf_codec_by_name("json"), &s, &err) &&
              err.code == CF_E_CAPABILITY,
          "nor a write");
    has(err.message, "CF_WITH_DOM", "and that error names it too");
    cf_error_clear(&err);
    return cf_test_done();
}

#endif /* CF_WITH_DOM */
