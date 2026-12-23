/*
 * test_docedit.c - the document edit engine (wave 6, F-3a, D-129, D-130).
 *
 * A toy editor over the `kv` codec of cf_kv_codec.h, which is the shape of an
 * editor of any format: the engine gives it the place, it splices. Then the
 * same editor made wrong in every way the check exists for, the changes the
 * engine refuses before an editor is asked, and the formats written again.
 */

#include <configforge/cf_docedit_engine.h>

#include <stdio.h>
#include <string.h>

#include "cf_kv_codec.h"
#include "cf_oom.h"
#include "cf_test.h"

/* ------------------------------------------------------------------ *
 * The toy editor, and what it does wrong when asked
 * ------------------------------------------------------------------ */

typedef enum wrong {
    RIGHT,
    WRONG_LINE,    /* another value is changed */
    WRONG_PAST,    /* one byte past the value goes as well */
    WRONG_VALUE,   /* the value written is not the one asked for */
    WRONG_BYTES,   /* the reader refuses the result */
    WRONG_NOTHING, /* nothing is done, and success said */
    WRONG_TWICE,   /* a line more than was asked for */
    WRONG_ORDER,   /* the lines change places */
    WRONG_RANGE    /* a splice with its ends reversed */
} wrong;

static wrong  how     = RIGHT;
static int    reached = 0;
static size_t seen_at = 0; /* the first value's place */

static size_t line_end(const cf_doc_text* t, size_t at) {
    while (at < t->n && t->p[at] != '\n') {
        ++at;
    }
    return at;
}

static cf_bool kv_apply(cf_doc_text* t, const cf_doc_pos* pos, size_t npos,
                        const cf_doc_change* ch, cf_error* err) {
    char   text[256];
    size_t at = cfi_doc_find(pos, npos, ch->key);
    size_t from;
    size_t to;
    size_t n;

    (void)err;
    ++reached;
    seen_at = (npos > 1u) ? pos[1].byte : 0u;
    if (ch->value.type == CF_TYPE_TEXT) {
        n = ch->value.u.t.n;
        memcpy(text, ch->value.u.t.p, n);
    } else {
        n = cf_value_to_text(&ch->value, text, sizeof text);
    }
    if (how == WRONG_NOTHING) {
        return CF_TRUE;
    }
    if (how == WRONG_RANGE) {
        return cfi_doc_splice(t, 2u, 1u, "", 0u) ? CF_FALSE : CF_TRUE;
    }
    if (how == WRONG_BYTES) {
        return cfi_doc_splice(t, 0u, t->n, "no colon\n", 9u);
    }
    if (how == WRONG_ORDER) {
        return cfi_doc_splice(t, 0u, t->n, "host: a\nport: 1\n", 16u);
    }
    if (at == 0u) {
        cf_bool ok = cfi_doc_splice(t, t->n, t->n, ch->key, strlen(ch->key));

        ok = (cf_bool)(ok && cfi_doc_splice(t, t->n, t->n, ": ", 2u));
        ok = (cf_bool)(ok && cfi_doc_splice(t, t->n, t->n, text, n));
        if (how == WRONG_TWICE) {
            ok = (cf_bool)(ok && cfi_doc_splice(t, t->n, t->n, "\nmore: 1", 8u));
        }
        return (cf_bool)(ok && cfi_doc_splice(t, t->n, t->n, "\n", 1u));
    }
    if (how == WRONG_LINE) {
        at = (at == 1u) ? 2u : 1u;
    }
    from = pos[at].byte;
    to   = line_end(t, from);
    if (ch->op == CF_DOC_UNSET) {
        while (from > 0u && t->p[from - 1u] != '\n') {
            --from;
        }
        return cfi_doc_splice(t, from, (to < t->n) ? to + 1u : to, "", 0u);
    }
    if (how == WRONG_PAST) {
        ++to;
    }
    if (how == WRONG_VALUE) {
        text[0] = '9';
    }
    return cfi_doc_splice(t, from, to, text, n);
}

static const cf_doc_editor kv_editor = {"kv", kv_apply};

/* ------------------------------------------------------------------ *
 * One edit
 * ------------------------------------------------------------------ */

static cf_doc_change set_int(const char* key, cf_i64 i) {
    cf_doc_change ch;

    ch.key = key;
    ch.op  = CF_DOC_SET;
    cf_value_int(&ch.value, i);
    return ch;
}

static cf_doc_change set_text(const char* key, const char* s) {
    cf_doc_change ch;

    ch.key = key;
    ch.op  = CF_DOC_SET;
    cf_value_text(&ch.value, s, strlen(s));
    return ch;
}

static cf_doc_change unset(const char* key) {
    cf_doc_change ch;

    ch.key = key;
    ch.op  = CF_DOC_UNSET;
    cf_value_null(&ch.value);
    return ch;
}

/* The document after the changes is `want`. */
static void edits(const cf_codec* c, const cf_doc_editor* ed, const char* doc,
                  const cf_doc_change* ch, size_t count, const char* want,
                  const char* what) {
    const cf_allocator* a   = cf_default_allocator();
    cf_error            err = CF_ERROR_INIT;
    cf_blob             in;
    char*               out;
    size_t              n;

    cf_blob_mem(&in, doc, strlen(doc), "doc");
    if (!cfi_docedit(c, ed, &in, ch, count, NULL, &out, &n, &err)) {
        fprintf(stderr, "%s: %s\n", what, err.message);
        check(0, what);
        cf_error_clear(&err);
        return;
    }
    check(n == strlen(want) && memcmp(out, want, n + 1u) == 0, what);
    a->release(a->ctx, out);
}

/* The change is refused with that code and a message holding `says`. */
static void refused(const cf_codec* c, const cf_doc_editor* ed, const char* doc,
                    const cf_doc_change* ch, cf_code code, const char* says) {
    cf_error err = CF_ERROR_INIT;
    cf_blob  in;
    char     none = 0;
    char*    out  = &none;
    size_t   n    = 1u;
    cf_bool  ok;

    cf_blob_mem(&in, doc, strlen(doc), "doc");
    ok = cfi_docedit(c, ed, &in, ch, 1u, NULL, &out, &n, &err);
    check(!ok && out == NULL && n == 0u, says);
    check(err.code == (int)code, "with its code");
    has(err.message, says, "in those words");
    cf_error_clear(&err);
}

#if CF_WITH_DOM

#define KV "# c\nport: 8080\nhost: a\n"

static void test_right(void) {
    cf_doc_change ch[4];

    ch[0] = set_int("port", 9);
    edits(&kv_codec, &kv_editor, KV, ch, 1u, "# c\nport: 9\nhost: a\n",
          "a value is set and the rest stays");
    check(seen_at == 10u, "the place is the value's first byte");
    ch[0] = set_text("name", "x y");
    edits(&kv_codec, &kv_editor, KV, ch, 1u, KV "name: x y\n", "a value is added");
    ch[0] = unset("port");
    edits(&kv_codec, &kv_editor, KV, ch, 1u, "# c\nhost: a\n", "a value is removed");
    ch[0] = set_int("port", 1);
    ch[1] = unset("host");
    ch[2] = set_text("host", "b");
    ch[3] = set_text("a.b.c", "d");
    edits(&kv_codec, &kv_editor, KV, ch, 4u, "# c\nport: 1\nhost: b\na.b.c: d\n",
          "changes are made one after another");
    edits(&kv_codec, &kv_editor, KV, ch, 0u, KV, "no change is the document");
    edits(&kv_codec, &kv_editor, "", ch, 1u, "port: 1\n", "an empty document");
    /* The byte order mark is no part of the first line's columns. */
    ch[0] = set_text("port", "2");
    edits(&kv_codec, &kv_editor, "\xEF\xBB\xBFhost: a\nport: 1\n", ch, 1u,
          "\xEF\xBB\xBFhost: a\nport: 2\n", "after a byte order mark");
    /* Nothing to do: no editor is asked. */
    reached = 0;
    ch[0]   = unset("absent");
    ch[1]   = set_text("port", "8080");
    edits(&kv_codec, &kv_editor, KV, ch, 2u, KV, "what is so already");
    check(reached == 0, "asks no editor");
}

/* The check, which is what makes an editor's result worth having. */
static void test_wrong(void) {
    static const struct {
        wrong       how;
        cf_code     code;
        const char* says;
    } bad[] = {{WRONG_LINE, CF_E_SOURCE, "would change 'port'"},
               {WRONG_PAST, CF_E_SOURCE, "would change 'port'"},
               {WRONG_VALUE, CF_E_SOURCE, "it does not read as the new value"},
               {WRONG_BYTES, CF_E_SOURCE, "expected 'key: value'"},
               {WRONG_NOTHING, CF_E_SOURCE, "would change 'port'"},
               {WRONG_ORDER, CF_E_SOURCE, "would change 'port'"},
               {WRONG_RANGE, CF_E_MEMORY, "no room"}};
    cf_doc_change ch;
    size_t        i;

    for (i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        how = bad[i].how;
        ch  = set_int("port", 1);
        refused(&kv_codec, &kv_editor, KV, &ch, bad[i].code, bad[i].says);
    }
    how = WRONG_LINE;
    ch  = unset("port");
    refused(&kv_codec, &kv_editor, KV, &ch, CF_E_SOURCE, "would change 'host'");
    how = WRONG_NOTHING;
    refused(&kv_codec, &kv_editor, KV, &ch, CF_E_SOURCE, "would change");
    ch = set_int("new", 1);
    refused(&kv_codec, &kv_editor, KV, &ch, CF_E_SOURCE, "did not add it");
    how = WRONG_TWICE;
    refused(&kv_codec, &kv_editor, KV, &ch, CF_E_SOURCE, "would change 'more'");
    how = RIGHT;
}

/* An editor the engine must not get to. */
static cf_bool never(cf_doc_text* t, const cf_doc_pos* pos, size_t npos,
                     const cf_doc_change* ch, cf_error* err) {
    (void)t;
    (void)pos;
    (void)npos;
    (void)ch;
    check(0, "the engine asked an editor for a change that cannot be made");
    return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "never");
}

static void test_refused(void) {
    static const cf_doc_editor no = {"any", never};
    cf_doc_change              ch = set_int("", 1);

    refused(&kv_codec, &no, KV, &ch, CF_E_KEY, "needs a key");
    ch = set_int("port", 1);
    refused(&kv_codec, &no, "port: 1\nport: 2\n", &ch, CF_E_KEY, "more than once");
    refused(&kv_codec, &no, "port\n", &ch, CF_E_SOURCE, "expected 'key: value'");
    ch = set_int("port.x", 1);
    refused(&kv_codec, &no, KV, &ch, CF_E_KEY, "'port' is a value");
    ch = set_text("port", "\xff");
    refused(&kv_codec, &no, KV, &ch, CF_E_CAPABILITY, "not UTF-8");
#if CF_WITH_JSON
    {
        const cf_codec* c   = cf_codec_by_name("json");
        const char*     doc = "{\"a\": [1, {\"x\": 2}], \"t\": {\"v\": 3}}";

        ch = set_int("t", 1);
        refused(c, &no, doc, &ch, CF_E_KEY, "'t' is a table, set its members");
        ch = unset("a");
        refused(c, &no, doc, &ch, CF_E_KEY, "'a' is an array, set its members");
        ch = set_int("a.2", 1);
        refused(c, &no, doc, &ch, CF_E_CAPABILITY, "changed by writing the array");
        ch = unset("a.0");
        refused(c, &no, doc, &ch, CF_E_CAPABILITY, "'a.0' is in an array");
        ch = set_int("a.count", 3);
        refused(c, &no, doc, &ch, CF_E_CAPABILITY, "'a.count' is in an array");
        ch = set_int("a.1.y", 3);
        refused(c, &no, doc, &ch, CF_E_CAPABILITY, "'a.1.y' is in an array");
        refused(c, NULL, doc, &ch, CF_E_CAPABILITY, "'json' cannot be edited in place");
    }
#endif
#if CF_WITH_TOML
    ch    = unset("a");
    ch.op = CF_DOC_SET;
    refused(cf_codec_by_name("toml"), &no, "a = 1\n", &ch, CF_E_CAPABILITY,
            "cannot hold a null");
#endif
#if CF_WITH_XML
    ch = set_int("a", 1);
    refused(cf_codec_by_name("xml"), cfi_doc_editor("xml"), "<r><a>2</a></r>", &ch,
            CF_E_CAPABILITY, "'xml' cannot be edited in place: it has no editor");
#endif
}

#if CF_WITH_EMIT && CF_WITH_JSON && (CF_WITH_CBOR || CF_WITH_MSGPACK)

/* `json` as a document of the format `to`, or from it, in `ar`. */
static cf_blob turned(const char* from, const char* to, const cf_blob* in,
                      cf_arena* ar) {
    cf_error err = CF_ERROR_INIT;
    cf_dom*  dom = cf_dom_read(cf_codec_by_name(from), in, NULL, &err);
    cf_blob  got;
    cf_sink  out;
    char*    buf;

    cf_sink_init(&out, NULL, 0u);
    check(cf_dom_write(dom, cf_codec_by_name(to), &out, &err),
          "the document is measured");
    buf = (char*)cf_arena_alloc(ar, out.len + 1u);
    cf_sink_init(&out, buf, out.len + 1u);
    check(buf != NULL && cf_dom_write(dom, cf_codec_by_name(to), &out, &err),
          "and written");
    cf_blob_mem(&got, buf, out.len, "doc");
    cf_dom_free(dom);
    cf_error_clear(&err);
    return got;
}

static void test_rewritten(const char* format) {
    static const char   doc[]  = "{\"a\":{\"x\":1,\"y\":{}},\"l\":[1,{\"m\":2},[3]],"
                                 "\"s\":\"t\",\"n\":null}";
    static const char   want[] = "{\"a\":{\"y\":{},\"z\":{\"w\":true}},"
                                 "\"l\":[1,{\"m\":-5},[3]],\"s\":\"u\",\"n\":null,"
                                 "\"new\":{\"b\":\"c\"}}";
    const cf_allocator* a      = cf_default_allocator();
    cf_arena*           ar     = cf_arena_new(NULL, 0);
    cf_doc_change       ch[5];
    cf_error            err = CF_ERROR_INIT;
    cf_blob             in;
    cf_blob             got;
    cf_blob             text;
    cf_blob             wanted;
    char*               out;
    size_t              n;

    ch[0] = unset("a.x");
    ch[1] = set_int("a.z.w", 0);
    cf_value_bool(&ch[1].value, CF_TRUE);
    ch[2] = set_int("l.1.m", -5);
    ch[3] = set_text("s", "u");
    ch[4] = set_text("new.b", "c");
    cf_blob_mem(&text, doc, sizeof doc - 1u, "doc");
    in = turned("json", format, &text, ar);
    check(cfi_docedit(cf_codec_by_name(format), cfi_doc_editor(format), &in, ch, 5u,
                      NULL, &out, &n, &err),
          format);
    cf_blob_mem(&text, want, sizeof want - 1u, "doc");
    wanted = turned("json", format, &text, ar);
    check(out != NULL && n == wanted.n && memcmp(out, wanted.p, n) == 0,
          "is written again with the changes and no others");
    if (out != NULL) {
        cf_blob_mem(&got, out, n, "doc");
        (void)turned(format, "json", &got, ar);
        a->release(a->ctx, out);
    }
    cf_error_clear(&err);
    cf_arena_free(ar);
}
#endif

static void test_splice(void) {
    cf_doc_text t;

    memset(&t, 0, sizeof t);
    t.ar = cf_arena_new(NULL, 0);
    check(cfi_doc_splice(&t, 0u, 0u, "abcdef", 6u) && strcmp(t.p, "abcdef") == 0,
          "into nothing");
    check(cfi_doc_splice(&t, 1u, 3u, "XYZ", 3u) && strcmp(t.p, "aXYZdef") == 0,
          "longer");
    check(cfi_doc_splice(&t, 1u, 4u, "", 0u) && strcmp(t.p, "adef") == 0, "shorter");
    check(!t.failed, "and none of them failed");
    check(!cfi_doc_splice(&t, 3u, 2u, "", 0u) && t.failed, "reversed");
    t.failed = CF_FALSE;
    check(!cfi_doc_splice(&t, 0u, 5u, "", 0u) && t.failed, "past the end");
    t.failed = CF_FALSE;
    check(!cfi_doc_splice(&t, 0u, 0u, "", (size_t)-1) && t.failed, "past every size");
    check(strcmp(t.p, "adef") == 0 && t.n == 4u, "and the text is as it was");
    cf_arena_free(t.ar);
}

/* Every allocation refused in turn: refused, and nothing leaked. */
static int try_edit(void* ctx, const cf_allocator* a, cf_u64* digest, cf_error* err) {
    cf_doc_change ch[2];
    cf_blob       in;
    char*         out;
    size_t        n;

    (void)ctx;
    ch[0] = set_int("port", 1);
    ch[1] = set_text("name", "x");
    cf_blob_mem(&in, KV, sizeof KV - 1u, "doc");
    if (!cfi_docedit(&kv_codec, &kv_editor, &in, ch, 2u, a, &out, &n, err)) {
        return CF_OOM_FAILED;
    }
    *digest = (cf_u64)n;
    a->release(a->ctx, out);
    return CF_OOM_DONE;
}

#else

static void test_without(void) {
    cf_doc_change ch = unset("port");

    refused(&kv_codec, &kv_editor, "port: 2\n", &ch, CF_E_CAPABILITY, "CF_WITH_DOM");
    ch = set_int("port", 1);
    refused(&kv_codec, &kv_editor, "port: 2\n", &ch, CF_E_CAPABILITY, "CF_WITH_DOM");
    ch = set_text("port", "x");
    refused(&kv_codec, &kv_editor, "port: 2\n", &ch, CF_E_CAPABILITY, "CF_WITH_DOM");
    check(reached == 0 && seen_at == 0u, "and no editor is asked");
    (void)&edits;
    (void)&cf_oom_sweep;
}

#endif

int main(void) {
#if CF_WITH_DOM
    test_splice();
    test_right();
    test_wrong();
    test_refused();
#if CF_WITH_EMIT && CF_WITH_JSON && CF_WITH_CBOR
    test_rewritten("cbor");
#endif
#if CF_WITH_EMIT && CF_WITH_JSON && CF_WITH_MSGPACK
    test_rewritten("msgpack");
#endif
    (void)cf_oom_sweep("cfi_docedit", try_edit, NULL);
#else
    test_without();
#endif
    return cf_test_done();
}
