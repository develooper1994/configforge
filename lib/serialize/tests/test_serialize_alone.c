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

static cf_bool write_document(const cf_codec* json, unsigned flags, char* buf,
                              size_t cap) {
    cf_doc_sink enc;
    cf_sink     out;
    cf_value    v;
    union {
        cf_i64          align;
        cf_encoder_head head;
        char            b[CF_ENCODER_STATE_MAX];
    } state;
    cf_bool ok;

    memset(&enc, 0, sizeof enc);
    cf_sink_init(&out, buf, cap);
    if (!json->encoder(&out, &state, &enc)) {
        return CF_FALSE;
    }
    state.head.flags |= flags;
    ok = put_table(&enc, NULL);
    cf_value_text(&v, "a\"b\\c\n\t", 7);
    ok = ok && put_value(&enc, "s", &v);
    cf_value_int(&v, -12);
    ok = ok && put_value(&enc, "n", &v);
    cf_value_real(&v, 1.5);
    ok = ok && put_value(&enc, "r", &v);
    cf_value_bool(&v, CF_TRUE);
    ok = ok && put_value(&enc, "b", &v);
    ok = ok && put_array(&enc, "arr");
    cf_value_int(&v, 1);
    ok = ok && put_value(&enc, NULL, &v);
    cf_value_int(&v, 2);
    ok = ok && put_value(&enc, NULL, &v);
    ok = ok && enc.end(enc.ctx);
    ok = ok && put_table(&enc, "t");
    cf_value_text(&v, "y", 1);
    ok = ok && put_value(&enc, "x", &v);
    ok = ok && put_table(&enc, "u");
    cf_value_int(&v, 0);
    ok = ok && put_value(&enc, "v", &v);
    ok = ok && enc.end(enc.ctx);
    ok = ok && enc.end(enc.ctx);
    ok = ok && put_array(&enc, "items");
    ok = ok && put_table(&enc, NULL);
    cf_value_int(&v, 7);
    ok = ok && put_value(&enc, "k", &v);
    ok = ok && enc.end(enc.ctx);
    ok = ok && enc.end(enc.ctx);
    ok = ok && enc.end(enc.ctx);
    cf_sink_terminate(&out);
    return (cf_bool)(ok && !cf_sink_overflowed(&out));
}

/* A trace of what a reader sees, to compare two spellings of one document. */
typedef struct trace {
    char   text[512];
    size_t n;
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

static cf_bool tr_end(void* ctx) {
    trace_add((trace*)ctx, "E", NULL, 0, NULL);
    return CF_TRUE;
}

static cf_bool read_trace(const cf_codec* json, const char* text, trace* t) {
    cf_blob     in;
    cf_doc_sink sink;
    cf_error    err = CF_ERROR_INIT;

    memset(t, 0, sizeof *t);
    memset(&sink, 0, sizeof sink);
    sink.size        = sizeof sink;
    sink.begin_table = tr_table;
    sink.begin_array = tr_array;
    sink.scalar      = tr_scalar;
    sink.end         = tr_end;
    sink.ctx         = t;
    cf_blob_mem(&in, text, strlen(text), "compact.json");
    return cf_codec_decode(json, &in, &sink, &err);
}

static char  g_plain[512];
static char  g_compact[512];
static trace g_a;
static trace g_b;

static void test_compact(void) {
    static const char want[] =
        "{\"s\":\"a\\\"b\\\\c\\n\\t\",\"n\":-12,\"r\":1.5,\"b\":true,"
        "\"arr\":[1,2],\"t\":{\"x\":\"y\",\"u\":{\"v\":0}},"
        "\"items\":[{\"k\":7}]}\n";
    const cf_codec* json = cf_codec_by_name("json");

    check(json != NULL && json->encoder != NULL, "the json codec writes");
    if (json == NULL || json->encoder == NULL) {
        return;
    }
    check((json->caps & CF_CODEC_COMPACT) != 0, "json says it writes compact text");
    check(write_document(json, 0, g_plain, sizeof g_plain), "the indented document");
    check(strstr(g_plain, "\n  \"s\": ") != NULL,
          "without the flag: indented, as before");
    check(write_document(json, CF_ENCODE_COMPACT, g_compact, sizeof g_compact),
          "the compact document");
    check(strcmp(g_compact, want) == 0, "with the flag: the fixed compact text");
    check(read_trace(json, g_plain, &g_a) && read_trace(json, g_compact, &g_b),
          "both spellings are read");
    check(strcmp(g_a.text, g_b.text) == 0, "both spellings give the same events");
}

#endif /* CF_WITH_JSON */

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
    test_writes();
    test_compact();
#endif
    test_version();
    if (g_failed) {
        return 1;
    }
    printf("serialize_alone: ok\n");
    return 0;
}
