/*
 * test_serialize_alone.c - the serialization library on its own (D-90).
 *
 * Linked to configforge_serialize and nothing else, and including one
 * header: a program that wants documents and not a configuration. It
 * reads a JSON document into a sink of its own, checks the version the
 * library reports, and writes the same events back. A function the
 * library lacks is an unresolved symbol at link time, named by the
 * linker, so building this file is most of the test.
 */

/* The tests' directory defines CF_INTERNAL_API as 1; a program does not. */
#undef CF_INTERNAL_API
#define CF_INTERNAL_API 0

#include <configforge/cf_serialize.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

static int g_failed;

static void check(int ok, const char* what) {
    if (!ok) {
        printf("FAIL: %s\n", what);
        g_failed = 1;
    }
}

#if CF_WITH_JSON

typedef struct counts {
    int    tables;
    int    arrays;
    int    scalars;
    int    ends;
    cf_i64 port;
    int    got_port;
} counts;

static cf_bool on_table(void* ctx, const char* name, size_t n) {
    (void)name;
    (void)n;
    ++((counts*)ctx)->tables;
    return CF_TRUE;
}

static cf_bool on_array(void* ctx, const char* name, size_t n) {
    (void)name;
    (void)n;
    ++((counts*)ctx)->arrays;
    return CF_TRUE;
}

static cf_bool on_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* at) {
    counts* c = (counts*)ctx;

    (void)textual;
    (void)at;
    ++c->scalars;
    if (name != NULL && n == 4 && memcmp(name, "port", 4) == 0 &&
        v->type == CF_TYPE_INT) {
        c->port     = v->u.i;
        c->got_port = 1;
    }
    return CF_TRUE;
}

static cf_bool on_end(void* ctx) {
    ++((counts*)ctx)->ends;
    return CF_TRUE;
}

static void test_reads(void) {
    static const char doc[] =
        "{\"server\": {\"port\": 8080}, \"tags\": [\"a\", \"b\"]}";
    const cf_codec* json = cf_codec_by_name("json");
    cf_blob         in;
    cf_doc_sink     sink;
    counts          c;
    cf_error        err = CF_ERROR_INIT;

    check(json != NULL, "the json codec is registered");
    if (json == NULL) {
        return;
    }
    memset(&c, 0, sizeof c);
    memset(&sink, 0, sizeof sink);
    sink.size        = sizeof sink;
    sink.begin_table = on_table;
    sink.begin_array = on_array;
    sink.scalar      = on_scalar;
    sink.end         = on_end;
    sink.ctx         = &c;
    cf_blob_mem(&in, doc, sizeof doc - 1, "alone.json");
    check(cf_codec_decode(json, &in, &sink, &err), "the document is read");
    check(c.tables == 2, "two tables");
    check(c.arrays == 1, "one array");
    check(c.scalars == 3, "three scalars");
    check(c.ends == 3, "three ends");
    check(c.got_port && c.port == 8080, "port is 8080");
}

typedef struct string_probe {
    counts events;
    char   text[320];
    int    reservations;
    int    strings;
    size_t payload;
} string_probe;

static char* string_storage(void* ctx, size_t n) {
    string_probe* t = (string_probe*)ctx;
    ++t->reservations;
    return n <= sizeof t->text ? t->text : NULL;
}

static cf_bool string_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                             cf_bool textual, const cf_loc* at) {
    string_probe* t = (string_probe*)ctx;
    unsigned int  i;
    (void)textual;
    ++t->strings;
    if (v->type != CF_TYPE_TEXT) {
        check(0, "JSON string keeps its type");
        return CF_FALSE;
    }
    check(v->u.t.p[v->u.t.n] == '\0', "JSON string is terminated");
    switch (t->strings) {
    case 1:
        check(n == 1u && name[0] == 'a' && v->u.t.n == 0 && at->line == 1u,
              "empty JSON string");
        break;
    case 2:
        check(n == 1u && name[0] == 'b' && v->u.t.n == 3u &&
                  memcmp(v->u.t.p, "x\0y", 3u) == 0 && at->line == 2u,
              "JSON Unicode escape still decodes an embedded NUL");
        break;
    case 3:
        check(n == 1u && name[0] == 'c' && v->u.t.n == t->payload + 2u &&
                  ((v->u.t.p == t->text) == (t->payload >= 254u)) && at->line == 3u,
              "plain JSON string uses the expected storage");
        if (v->u.t.n == t->payload + 2u) {
            for (i = 0; i < t->payload; ++i) {
                check(v->u.t.p[i] == 'z', "long JSON string data");
            }
            check(memcmp(v->u.t.p + t->payload, "\303\251", 2u) == 0,
                  "plain UTF-8 remains byte-exact");
        }
        break;
    default:
        check(0, "unexpected JSON string");
    }
    return CF_TRUE;
}

static void string_delivery(size_t payload) {
    static const char prefix[] = "{\"a\":\"\",\n\"b\":\"x\\u0000y\",\n\"c\":\"";
    static const char suffix[] = "\303\251\"}";
    const cf_codec*   json     = cf_codec_by_name("json");
    cf_blob           in;
    cf_doc_sink       sink;
    string_probe      t;
    cf_error          err = CF_ERROR_INIT;
    char              doc[sizeof prefix - 1u + 300u + sizeof suffix];

    memset(&t, 0, sizeof t);
    t.payload = payload;
    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = on_table;
    sink.begin_array  = on_array;
    sink.scalar       = string_scalar;
    sink.end          = on_end;
    sink.reserve_text = string_storage;
    sink.ctx          = &t;
    memcpy(doc, prefix, sizeof prefix - 1u);
    memset(doc + sizeof prefix - 1u, 'z', payload);
    memcpy(doc + sizeof prefix - 1u + payload, suffix, sizeof suffix);
    cf_blob_mem(&in, doc, sizeof prefix - 1u + payload + sizeof suffix - 1u,
                "strings.json");
    check(cf_codec_decode(json, &in, &sink, &err), "JSON strings decode");
    check(t.strings == 3 && t.reservations == (payload >= 254u ? 1 : 0),
          "only plain strings beyond the inline capacity reserve text");
    cf_error_clear(&err);
}

static void test_string_delivery(void) {
    string_delivery(253u);
    string_delivery(254u);
    string_delivery(300u);
}

static void test_writes(void) {
    const cf_codec* json = cf_codec_by_name("json");
    cf_doc_sink     enc;
    cf_sink         out;
    cf_value        v;
    char            state[CF_ENCODER_STATE_MAX];
    char            buf[256];

    if (json == NULL || json->encoder == NULL) {
        return;
    }
    check(json->encoder_state_size <= sizeof state, "the encoder's state fits");
    memset(&enc, 0, sizeof enc);
    cf_sink_init(&out, buf, sizeof buf);
    check(json->encoder(&out, &state, &enc), "the encoder starts");
    cf_value_int(&v, 8080);
    check(enc.begin_table(enc.ctx, NULL, 0), "the document");
    check(enc.begin_table(enc.ctx, "server", 6), "a table");
    check(enc.scalar(enc.ctx, "port", 4, &v, CF_FALSE, NULL), "a scalar");
    check(enc.end(enc.ctx), "the table ends");
    check(enc.end(enc.ctx), "the document ends");
    cf_sink_terminate(&out);
    check(!cf_sink_overflowed(&out), "the output fits");
    check(strstr(buf, "\"port\"") != NULL, "\"port\" is written");
    check(strstr(buf, "8080") != NULL, "8080 is written");
}

/* D-242: the same events written with and without CF_ENCODE_COMPACT. */
static cf_bool put_table(cf_doc_sink* d, const char* name) {
    return d->begin_table(d->ctx, name, name == NULL ? 0 : strlen(name));
}

static cf_bool put_array(cf_doc_sink* d, const char* name) {
    return d->begin_array(d->ctx, name, name == NULL ? 0 : strlen(name));
}

static cf_bool put_value(cf_doc_sink* d, const char* name, const cf_value* v) {
    return d->scalar(d->ctx, name, name == NULL ? 0 : strlen(name), v, CF_FALSE, NULL);
}

/* The documents: what each codec can hold (D-243). */
enum { DOC_JSON, DOC_YAML, DOC_TOML, DOC_INI };

static cf_bool put_members(cf_doc_sink* enc, int doc) {
    cf_value v;
    cf_bool  ok;

    if (doc == DOC_JSON) {
        cf_value_text(&v, "a\"b\\c\n\t", 7);
    } else {
        cf_value_text(&v, "a b", 3);
    }
    ok = put_value(enc, "s", &v);
    cf_value_int(&v, -12);
    ok = ok && put_value(enc, "n", &v);
    if (doc == DOC_INI) {
        return ok;
    }
    cf_value_int(&v, 15);
    ok = ok && put_value(enc, "r", &v);
    cf_value_bool(&v, CF_TRUE);
    ok = ok && put_value(enc, "b", &v);
    if (doc == DOC_YAML) {
        cf_value_null(&v);
        ok = ok && put_value(enc, "e", &v);
    }
    return ok;
}

static cf_bool put_arr(cf_doc_sink* enc) {
    cf_value v;
    cf_bool  ok = put_array(enc, "arr");

    cf_value_int(&v, 1);
    ok = ok && put_value(enc, NULL, &v);
    cf_value_int(&v, 2);
    ok = ok && put_value(enc, NULL, &v);
    return ok && enc->end(enc->ctx);
}

static cf_bool put_t(cf_doc_sink* enc, int doc) {
    cf_value v;
    cf_bool  ok = put_table(enc, "t");

    cf_value_text(&v, "y", 1);
    ok = ok && put_value(enc, "x", &v);
    if (doc != DOC_INI) {
        ok = ok && put_table(enc, "u");
        cf_value_int(&v, 0);
        ok = ok && put_value(enc, "v", &v);
        ok = ok && enc->end(enc->ctx);
    }
    return ok && enc->end(enc->ctx);
}

static cf_bool put_items(cf_doc_sink* enc) {
    cf_value v;
    cf_bool  ok = put_array(enc, "items");

    ok = ok && put_table(enc, NULL);
    cf_value_int(&v, 7);
    ok = ok && put_value(enc, "k", &v);
    ok = ok && enc->end(enc->ctx);
    return ok && enc->end(enc->ctx);
}

static cf_bool write_document(const cf_codec* codec, int doc, unsigned flags, char* buf,
                              size_t cap) {
    cf_doc_sink enc;
    cf_sink     out;
    union {
        cf_i64          align;
        cf_encoder_head head;
        char            b[CF_ENCODER_STATE_MAX];
    } state;
    cf_bool ok;

    memset(&enc, 0, sizeof enc);
    cf_sink_init(&out, buf, cap);
    if (!codec->encoder(&out, &state, &enc)) {
        return CF_FALSE;
    }
    state.head.flags |= flags;
    ok = put_table(&enc, NULL);
    ok = ok && put_members(&enc, doc);
    ok = ok && put_arr(&enc);
    if (doc == DOC_INI) {
        ok = ok && put_t(&enc, doc);
    } else if (doc == DOC_TOML) {
        /* A table, once closed, takes what follows it: items go first. */
        ok = ok && put_items(&enc) && put_t(&enc, doc);
    } else {
        if (doc == DOC_YAML) {
            ok = ok && put_array(&enc, "em") && enc.end(enc.ctx);
        }
        ok = ok && put_t(&enc, doc) && put_items(&enc);
    }
    ok = ok && enc.end(enc.ctx);
    cf_sink_terminate(&out);
    return (cf_bool)(ok && !cf_sink_overflowed(&out));
}

/* A trace of what a reader sees, to compare two spellings of one document. */
typedef struct trace {
    char   text[512];
    size_t n;
    char   work[16384]; /* what a reader may ask for: reserve_work */
    size_t used;
    char   value[301];
    size_t value_requests;
} trace;

static void trace_add(trace* t, const char* kind, const char* name, size_t nn,
                      const cf_value* v) {
    char   tmp[CF_VALUE_TEXT_MAX];
    size_t len;

    if (t->n + nn + 64 >= sizeof t->text) {
        return;
    }
    t->n += (size_t)sprintf(t->text + t->n, "%s[", kind);
    if (name != NULL) {
        memcpy(t->text + t->n, name, nn);
        t->n += nn;
    }
    t->text[t->n++] = ']';
    if (v != NULL) {
        t->text[t->n++] = (char)('0' + (int)v->type);
        if (v->type == CF_TYPE_TEXT) {
            memcpy(t->text + t->n, v->u.t.p, v->u.t.n);
            t->n += v->u.t.n;
        } else if (v->type != CF_TYPE_NULL) {
            len = cf_value_to_text(v, tmp, sizeof tmp);
            memcpy(t->text + t->n, tmp, len);
            t->n += len;
        }
    }
    t->text[t->n++] = ';';
    t->text[t->n]   = '\0';
}

static cf_bool tr_table(void* ctx, const char* name, size_t n) {
    trace_add((trace*)ctx, "T", name, n, NULL);
    return CF_TRUE;
}

static cf_bool tr_array(void* ctx, const char* name, size_t n) {
    trace_add((trace*)ctx, "A", name, n, NULL);
    return CF_TRUE;
}

static cf_bool tr_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* at) {
    (void)textual;
    (void)at;
    trace_add((trace*)ctx, "S", name, n, v);
    return CF_TRUE;
}

static void* tr_work(void* ctx, size_t n) {
    trace* t = (trace*)ctx;
    void*  p;

    n = (n + 15u) & ~(size_t)15u;
    if (n > sizeof t->work - t->used) {
        return NULL;
    }
    p = t->work + t->used;
    t->used += n;
    return p;
}

static cf_bool tr_end(void* ctx) {
    trace_add((trace*)ctx, "E", NULL, 0, NULL);
    return CF_TRUE;
}

static cf_bool read_trace(const cf_codec* codec, const char* text, trace* t) {
    cf_blob     in;
    cf_doc_sink sink;
    cf_error    err = CF_ERROR_INIT;

    memset(t, 0, sizeof *t);
    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = tr_table;
    sink.begin_array  = tr_array;
    sink.scalar       = tr_scalar;
    sink.end          = tr_end;
    sink.reserve_work = tr_work;
    sink.ctx          = t;
    cf_blob_mem(&in, text, strlen(text), "compact.txt");
    return cf_codec_decode(codec, &in, &sink, &err);
}

static char  g_plain[512];
static char  g_compact[512];
static trace g_a;
static trace g_b;

static void test_compact(void) {
    static const char want[] =
        "{\"s\":\"a\\\"b\\\\c\\n\\t\",\"n\":-12,\"r\":15,\"b\":true,"
        "\"arr\":[1,2],\"t\":{\"x\":\"y\",\"u\":{\"v\":0}},"
        "\"items\":[{\"k\":7}]}";
    const cf_codec* json = cf_codec_by_name("json");

    if (json == NULL || json->encoder == NULL) { /* a build without emit */
        return;
    }
    check((json->caps & CF_CODEC_COMPACT) != 0, "json says it writes compact text");
    check(write_document(json, DOC_JSON, 0, g_plain, sizeof g_plain),
          "the indented document");
    check(strstr(g_plain, "\n  \"s\": ") != NULL,
          "without the flag: indented, as before");
    check(
        write_document(json, DOC_JSON, CF_ENCODE_COMPACT, g_compact, sizeof g_compact),
        "the compact document");
    check(strcmp(g_compact, want) == 0, "with the flag: the fixed compact text");
    check(read_trace(json, g_plain, &g_a) && read_trace(json, g_compact, &g_b),
          "both spellings are read");
    check(strcmp(g_a.text, g_b.text) == 0, "both spellings give the same events");
}

/* A list of numbers without blanks, into `cap` bytes, and how long all of it is. */
static size_t put_numbers(const cf_codec* json, char* buf, size_t cap) {
    static const cf_i64 whole[] = {0, 9, 10, -1, -10, 123456789};
    cf_doc_sink         enc;
    cf_sink             out;
    cf_value            v;
    size_t              i;
    cf_bool             ok;
    union {
        cf_i64          align;
        cf_encoder_head head;
        char            b[CF_ENCODER_STATE_MAX];
    } state;

    memset(&enc, 0, sizeof enc);
    memset(&v, 0, sizeof v);
    cf_sink_init(&out, buf, cap);
    if (!json->encoder(&out, &state, &enc)) {
        return 0;
    }
    state.head.flags |= CF_ENCODE_COMPACT;
    ok = put_table(&enc, NULL) && put_array(&enc, "a");
    for (i = 0; ok && (i < sizeof whole / sizeof whole[0]); ++i) {
        v.type = CF_TYPE_INT;
        v.u.i  = whole[i];
        ok     = enc.scalar(enc.ctx, NULL, 0, &v, CF_FALSE, NULL);
    }
#if CF_WITH_REAL
    v.type = CF_TYPE_REAL;
    v.u.r  = -2.5;
    ok     = ok && enc.scalar(enc.ctx, NULL, 0, &v, CF_FALSE, NULL);
    /* refused, and no mark of it is left */
    v.u.r = HUGE_VAL;
    check(!enc.scalar(enc.ctx, NULL, 0, &v, CF_FALSE, NULL), "no spelling for it");
#endif
    ok = ok && enc.end(enc.ctx) && enc.end(enc.ctx);
    cf_sink_terminate(&out);
    return ok ? out.len : 0u;
}

/* Numbers are written in place where the sink has room to spare, and mark by mark where
   it has not: the same text, and the same length where it is cut. */
static void test_compact_numbers(void) {
#if CF_WITH_REAL
    static const char want[] = "{\"a\":[0,9,10,-1,-10,123456789,-2.5]}";
#else
    static const char want[] = "{\"a\":[0,9,10,-1,-10,123456789]}";
#endif
    const size_t    all  = sizeof want - 1u;
    const cf_codec* json = cf_codec_by_name("json");
    size_t          cap;

    if (json == NULL || json->encoder == NULL) {
        return;
    }
    for (cap = 1; cap <= sizeof g_compact; ++cap) {
        const size_t n = put_numbers(json, g_compact, cap);

        if ((n != all) || ((cap > all) && (strcmp(g_compact, want) != 0))) {
            break;
        }
    }
    check(cap > sizeof g_compact, "numbers in a list, in a buffer of any length");
}

/* D-243: JSON5, TOML, YAML and INI write compact text too. */
static void compact_one(const char* name, int doc, const char* want) {
    char            what[96];
    const cf_codec* c = cf_codec_by_name(name);

    if (c == NULL || c->encoder == NULL) {
        return;
    }
    sprintf(what, "%s says it writes compact text", name);
    check((c->caps & CF_CODEC_COMPACT) != 0, what);
    sprintf(what, "%s: the default document", name);
    check(write_document(c, doc, 0, g_plain, sizeof g_plain), what);
    sprintf(what, "%s: the compact document", name);
    check(write_document(c, doc, CF_ENCODE_COMPACT, g_compact, sizeof g_compact), what);
    sprintf(what, "%s: the fixed compact text", name);
    check(strcmp(g_compact, want) == 0, what);
    if (strcmp(g_compact, want) != 0) {
        printf("  got: %s\n", g_compact);
    }
    sprintf(what, "%s: both spellings are read", name);
    check(read_trace(c, g_plain, &g_a) && read_trace(c, g_compact, &g_b), what);
    sprintf(what, "%s: both spellings give the same events", name);
    check(strcmp(g_a.text, g_b.text) == 0, what);
}

static void test_compact_all(void) {
    compact_one("json5", DOC_JSON,
                "{\"s\":\"a\\\"b\\\\c\\n\\t\",\"n\":-12,\"r\":15,\"b\":true,"
                "\"arr\":[1,2],\"t\":{\"x\":\"y\",\"u\":{\"v\":0}},"
                "\"items\":[{\"k\":7}]}");
#if CF_WITH_TOML
    compact_one("toml", DOC_TOML,
                "s=\"a b\"\nn=-12\nr=15\nb=true\narr=[1,2]\nitems=[{k=7}]\n[t]\n"
                "x=\"y\"\nu.v=0\n");
#endif
#if CF_WITH_YAML
    compact_one("yaml", DOC_YAML,
                "{s: \"a b\",\"n\": -12,r: 15,b: true,e: null,arr: [1,2],em: [],"
                "t: {x: \"y\",u: {v: 0}},items: [{k: 7}]}");
#endif
#if CF_WITH_INI
    compact_one("ini", DOC_INI, "s=\"a b\"\nn=-12\narr[]=1\narr[]=2\n[t]\nx=y\n");
#endif
}

#if CF_WITH_TOML
static char* tr_one_text(void* ctx, size_t n) {
    trace* t = (trace*)ctx;

    ++t->value_requests;
    return (t->value_requests == 1u && n <= sizeof t->value) ? t->value : NULL;
}

static void test_toml_planning_keeps_text_storage(void) {
    static const char prefix[] = "[[a]]\nlabel = \"";
    static const char suffix[] = "\"\n[b]\n[[a]]\nx = 1\n";
    char              doc[sizeof prefix - 1u + 300u + sizeof suffix];
    cf_doc_sink       sink;
    cf_blob           in;
    cf_error          err = CF_ERROR_INIT;
    const cf_codec*   c   = cf_codec_by_name("toml");

    if (c == NULL) {
        return;
    }
    memcpy(doc, prefix, sizeof prefix - 1u);
    memset(doc + sizeof prefix - 1u, 'a', 300u);
    memcpy(doc + sizeof prefix - 1u + 300u, suffix, sizeof suffix);
    memset(&g_a, 0, sizeof g_a);
    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = tr_table;
    sink.begin_array  = tr_array;
    sink.scalar       = tr_scalar;
    sink.end          = tr_end;
    sink.reserve_work = tr_work;
    sink.reserve_text = tr_one_text;
    sink.ctx          = &g_a;
    cf_blob_mem(&in, doc, sizeof doc - 1u, "long-label.toml");
    check(cf_codec_decode(c, &in, &sink, &err),
          "toml: a planned document fits its single output text buffer");
    check(g_a.value_requests == 1u && strlen(g_a.value) == 300u,
          "toml: the emitted string uses exactly one reservation");
}

/* An array of tables reopened after another table (K-4e): with
   workspace the reader keeps the array's elements together in the
   events, as one begin_array ... end; without it, it refuses. */
static void test_toml_reopened(void) {
    static const char doc[] = "[[a]]\nx = 1\n[b]\ny = 2\n[[a]]\nx = 2\n";
    static const char want[] =
        "T[];A[a];T[];S[x]21;E[];T[];S[x]22;E[];E[];T[b];S[y]22;E[];E[];";
    const cf_codec* c = cf_codec_by_name("toml");
    cf_blob         in;
    cf_doc_sink     sink;
    cf_error        err = CF_ERROR_INIT;

    if (c == NULL) {
        return;
    }
    check(read_trace(c, doc, &g_a), "toml: [[a]] [b] [[a]] is read");
    check(strcmp(g_a.text, want) == 0,
          "toml: the array's two elements are one array, before b");
    if (strcmp(g_a.text, want) != 0) {
        printf("  got: %s\n", g_a.text);
    }

    memset(&g_b, 0, sizeof g_b);
    memset(&sink, 0, sizeof sink);
    sink.size        = sizeof sink;
    sink.begin_table = tr_table;
    sink.begin_array = tr_array;
    sink.scalar      = tr_scalar;
    sink.end         = tr_end;
    sink.ctx         = &g_b;
    cf_blob_mem(&in, doc, strlen(doc), "reopen.toml");
    check(!cf_codec_decode(c, &in, &sink, &err) &&
              strstr(err.message, "reopened") != NULL,
          "toml: without workspace, the reopened array is refused, as before");
    {
        static const char* const reopened[] = {
            "[[a]]\nx = 1\n[[c]]\n[b]\n[[a]]\nx = 2\n",
            "[[a]]\n[b]\n[a.s]\nx = 1\n",
            "[[a]]\n[[a.b]]\n[a.c]\n[a.b.s]\nx = 1\n",
        };
        static const char* const distinct[] = {
            "[[a]]\n[[x.a]]\n",
            "[[a]]\n[[a.b]]\n[[a]]\n[[a.b]]\n",
            "[['a.b']]\n[a.b]\nx = 1\n",
        };
        size_t i;

        for (i = 0; i < sizeof reopened / sizeof reopened[0]; ++i) {
            memset(&g_b, 0, sizeof g_b);
            cf_error_clear(&err);
            cf_blob_mem(&in, reopened[i], strlen(reopened[i]), "reopen.toml");
            check(!cf_codec_decode(c, &in, &sink, &err) &&
                      strstr(err.message, "reopened") != NULL,
                  "toml: a closed array or its child is refused without workspace");
        }
        for (i = 0; i < sizeof distinct / sizeof distinct[0]; ++i) {
            memset(&g_b, 0, sizeof g_b);
            cf_error_clear(&err);
            cf_blob_mem(&in, distinct[i], strlen(distinct[i]), "distinct.toml");
            check(cf_codec_decode(c, &in, &sink, &err),
                  "toml: distinct arrays are accepted without workspace");
        }
        cf_error_clear(&err);
    }
}
#endif

#endif /* CF_WITH_JSON */

#if CF_WITH_INI && CF_WITH_EMIT
static void test_ini_key_output_overlap(void) {
    const cf_codec* ini         = cf_codec_by_name("ini");
    const size_t    positions[] = {6, 8, 10, 40};
    union {
        cf_value align;
        char     bytes[CF_ENCODER_STATE_MAX];
    } state;
    char   actual[64], expected[64];
    size_t pos, cap;
    int    compact;

    check(ini != NULL && ini->encoder != NULL, "INI encoder is available");
    if (ini == NULL || ini->encoder == NULL) {
        return;
    }
    check(ini->encoder_state_size <= sizeof state.bytes, "INI encoder state fits");
    if (ini->encoder_state_size > sizeof state.bytes) {
        return;
    }
    for (compact = 0; compact <= 1; ++compact) {
        for (pos = 0; pos < sizeof positions / sizeof positions[0]; ++pos) {
            for (cap = 0; cap <= 14; ++cap) {
                cf_doc_sink enc;
                cf_sink     out, old;
                cf_value    value;
                size_t      i;

                for (i = 0; i < sizeof actual; ++i) {
                    actual[i] = (char)('a' + (int)(i % 26));
                }
                memcpy(expected, actual, sizeof expected);
                cf_sink_init(&old, expected + 8, cap);
                cf_sink_write(&old, expected + positions[pos], 7);
                cf_sink_puts(&old, compact ? "=" : " = ");
                cf_sink_putc(&old, 'z');
                cf_sink_putc(&old, '\n');
                cf_sink_terminate(&old);

                memset(&enc, 0, sizeof enc);
                cf_sink_init(&out, actual + 8, cap);
                check(ini->encoder(&out, state.bytes, &enc), "INI encoder starts");
                if (compact) {
                    ((cf_encoder_head*)(void*)state.bytes)->flags = CF_ENCODE_COMPACT;
                }
                cf_value_text(&value, "z", 1);
                check(enc.begin_table(enc.ctx, NULL, 0) &&
                          enc.scalar(enc.ctx, actual + positions[pos], 7, &value,
                                     CF_FALSE, NULL) &&
                          enc.end(enc.ctx),
                      "INI emits the key/value into a bounded buffer");
                cf_sink_terminate(&out);
                check(out.len == old.len &&
                          cf_sink_overflowed(&out) == cf_sink_overflowed(&old) &&
                          memcmp(actual, expected, sizeof actual) == 0,
                      "INI key write preserves forward copy, output bytes and bounds");
            }
        }
    }
}

static void test_ini_quote_suffix(void) {
    const cf_codec* ini       = cf_codec_by_name("ini");
    const size_t    lengths[] = {63, 64, 65, 66, 128};
    static union {
        cf_value align;
        char     bytes[CF_ENCODER_STATE_MAX];
    } state;
    char   text[128], output[144], expected[144];
    size_t i;
    int    kind;

    check(ini != NULL && ini->encoder != NULL, "INI encoder is available");
    if (ini == NULL || ini->encoder == NULL ||
        ini->encoder_state_size > sizeof state.bytes) {
        return;
    }
    for (i = 0; i < sizeof lengths / sizeof lengths[0]; ++i) {
        const size_t n = lengths[i];
        for (kind = 0; kind < 5; ++kind) {
            const cf_bool quoted  = kind == 1 || kind == 2 ? CF_TRUE : CF_FALSE;
            const cf_bool refused = kind >= 3 ? CF_TRUE : CF_FALSE;
            cf_doc_sink   enc;
            cf_value      value;
            cf_sink       out, gold;
            cf_bool       okay;

            memset(text, 'x', n);
            if (kind == 1 || kind == 3) {
                text[0] = ';';
            }
            if (kind == 2) {
                text[n - 1] = ';';
            }
            if (refused) {
                text[n - 1] = '\n';
            }
            cf_value_text(&value, text, n);
            memset(&enc, 0, sizeof enc);
            cf_sink_init(&out, output, sizeof output);
            cf_sink_init(&gold, expected, sizeof expected);
            check(ini->encoder(&out, state.bytes, &enc),
                  "INI quote test encoder starts");
            check(enc.begin_table(enc.ctx, NULL, 0), "INI quote test table starts");
            okay = enc.scalar(enc.ctx, "key", 3, &value, CF_TRUE, NULL);
            if (refused) {
                check(!okay && out.len == 0, "INI refuses LF before any output");
            } else {
                check(okay && enc.end(enc.ctx), "INI accepts valid bounded text");
                cf_sink_puts(&gold, "key = ");
                if (quoted) {
                    cf_sink_putc(&gold, '"');
                }
                cf_sink_write(&gold, text, n);
                if (quoted) {
                    cf_sink_putc(&gold, '"');
                }
                cf_sink_putc(&gold, '\n');
                check(out.len == gold.len && memcmp(output, expected, gold.len) == 0,
                      "INI preserves valid plain or quoted text");
            }
        }
    }
}
#endif /* CF_WITH_INI && CF_WITH_EMIT */

#if CF_WITH_INI
static cf_bool ini_lf_test_table(void* ctx, const char* name, size_t n) {
    (void)ctx;
    (void)name;
    (void)n;
    return CF_TRUE;
}

static cf_bool ini_lf_test_end(void* ctx) {
    (void)ctx;
    return CF_TRUE;
}

static cf_bool ini_lf_test_scalar(void* ctx, const char* name, size_t n,
                                  const cf_value* v, cf_bool textual,
                                  const cf_loc* at) {
    unsigned int* seen  = (unsigned int*)ctx;
    const char*   value = *seen == 0 ? "a\rb" : "end";

    (void)name;
    (void)n;
    (void)textual;
    check(*seen < 2 && at->line == *seen + 3u && v->type == CF_TYPE_TEXT &&
              v->u.t.n == 3 && memcmp(v->u.t.p, value, 3) == 0,
          "INI retains embedded CR and the scalar lines");
    ++*seen;
    return CF_TRUE;
}

static void test_ini_lf_lines(void) {
    static const char okay[] =
        "# comment\r\n[svc] # section tail\r\nkey = a\rb\r\nlast = end";
    static const char bad[] = "\r\n[q] unexpected\r\n";
    const cf_codec*   ini   = cf_codec_by_name("ini");
    cf_doc_sink       sink;
    cf_blob           in;
    cf_error          err  = CF_ERROR_INIT;
    unsigned int      seen = 0;

    memset(&sink, 0, sizeof sink);
    sink.size        = sizeof sink;
    sink.begin_table = ini_lf_test_table;
    sink.scalar      = ini_lf_test_scalar;
    sink.end         = ini_lf_test_end;
    sink.ctx         = &seen;
    cf_blob_mem(&in, okay, sizeof okay - 1, "line.ini");
    check(cf_codec_decode(ini, &in, &sink, &err) && seen == 2,
          "INI accepts CRLF and a final line at EOF");
    cf_blob_mem(&in, bad, sizeof bad - 1, "bad-line.ini");
    check(!cf_codec_decode(ini, &in, &sink, &err) && err.reason == CF_REASON_SYNTAX &&
              err.where.line == 2 && err.offset == 6,
          "INI points to trailing section text after CRLF");
}
#endif /* CF_WITH_INI */

static void test_version(void) {
    char want[32];

    check(cf_serialize_version_number() == CF_SERIALIZE_VERSION_NUMBER,
          "the version number is the header's");
    sprintf(want, "%d.%d.%d", CF_SERIALIZE_VERSION_MAJOR, CF_SERIALIZE_VERSION_MINOR,
            CF_SERIALIZE_VERSION_PATCH);
    check(strcmp(cf_serialize_version(), want) == 0,
          "the version string is built from the macros");
}

int main(void) {
    check(cf_key_valid("a.b", 3) && !cf_key_valid("A", 1),
          "the serialization library validates canonical keys");
#if CF_WITH_JSON
    test_reads();
    test_string_delivery();
    test_writes();
    test_compact();
    test_compact_numbers();
    test_compact_all();
#if CF_WITH_TOML
    test_toml_reopened();
    test_toml_planning_keeps_text_storage();
#endif
#endif
#if CF_WITH_INI && CF_WITH_EMIT
    test_ini_key_output_overlap();
    test_ini_quote_suffix();
#endif
#if CF_WITH_INI
    test_ini_lf_lines();
#endif
    test_version();
    if (g_failed) {
        return 1;
    }
    printf("serialize_alone: ok\n");
    return 0;
}
