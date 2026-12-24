/*
 * test_docedit.c - the document edit engine (wave 6, F-3a, D-129, D-130).
 *
 * A toy editor over the `kv` codec of cf_kv_codec.h, which is the shape of an
 * editor of any format: the engine gives it the place, it splices. Then the
 * same editor made wrong in every way the check exists for, the changes the
 * engine refuses before an editor is asked, and the formats written again.
 */

#include <configforge/cf_docedit_engine.h>
#include <configforge/cf_yamlparse.h>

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

#if CF_WITH_DOCEDIT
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
#else
static cf_bool kv_apply(cf_doc_text* t, const cf_doc_pos* pos, size_t npos,
                        const cf_doc_change* ch, cf_error* err) {
    (void)t;
    (void)ch;
    (void)err;
    (void)how;
    ++reached;
    seen_at = (npos > 1u) ? pos[1].byte : 0u;
    return CF_FALSE;
}
#endif

static const cf_doc_editor kv_editor = {"kv", kv_apply, CF_FALSE};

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
        printf("%s: %s\n", what, err.message);
        check(0, what);
        cf_error_clear(&err);
        return;
    }
    check_text(out, want, what);
    check(n == strlen(want), "and its length");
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

#if CF_WITH_DOCEDIT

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
    static const cf_doc_editor no = {"any", never, CF_FALSE};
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
        ch = set_int("t.v", 1);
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

#if CF_WITH_JSON && (CF_WITH_CBOR || CF_WITH_MSGPACK || CF_WITH_BSON ||                \
                     CF_WITH_UBJSON || CF_WITH_SMILE)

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

#if CF_WITH_EMIT

/* ------------------------------------------------------------------ *
 * A format's editor over every value of a document
 * ------------------------------------------------------------------ */

/* Whether `s` is `of` with some bytes left out. */
static cf_bool is_part(const char* s, const char* of) {
    for (; *of != '\0'; ++of) {
        if (*s == *of) {
            ++s;
        }
    }
    return (*s == '\0') ? CF_TRUE : CF_FALSE;
}

typedef struct sweep {
    const cf_codec*      codec;
    const cf_doc_editor* ed;
    const char*          doc;
    size_t               count;
    const char*          spelt[3]; /* the three values, as the format has them */
} sweep;

static char* edited(const sweep* w, const cf_doc_change* ch, size_t* n) {
    cf_error err = CF_ERROR_INIT;
    cf_blob  in;
    char*    out;

    cf_blob_mem(&in, w->doc, strlen(w->doc), "doc");
    if (!cfi_docedit(w->codec, w->ed, &in, ch, 1u, NULL, &out, n, &err)) {
        printf("%s of '%s' in:\n%s\n%s\n", (ch->op == CF_DOC_SET) ? "set" : "unset",
               ch->key, w->doc, err.message);
        check(0, "an edit is taken");
        cf_error_clear(&err);
    }
    return out;
}

/* One value set to each of three, and the bytes on both sides of it as they
   were; then removed, and nothing written in its place. */
static void sweep_value(sweep* w, const char* key, cf_bool in_array) {
    const cf_allocator* a    = cf_default_allocator();
    const size_t        size = strlen(w->doc);
    cf_doc_change       ch;
    char*               out;
    size_t              n;
    size_t              i;

    ++w->count;
    for (i = 0; i < 3u; ++i) {
        const size_t len = strlen(w->spelt[i]);
        size_t       at  = 0u;
        size_t       end = 0u;

        ch = (i == 0u) ? set_text(key, "n\"\\,}") : set_int(key, -7);
        if (i == 2u) {
            if (strcmp(w->spelt[2], "null") == 0) {
                cf_value_null(&ch.value);
            } else {
                cf_value_bool(&ch.value, CF_TRUE);
            }
        }
        out = edited(w, &ch, &n);
        if (out == NULL) {
            continue;
        }
        while (at < n && at < size && out[at] == w->doc[at]) {
            ++at;
        }
        while (end < (n - at) && end < (size - at) &&
               out[n - 1u - end] == w->doc[size - 1u - end]) {
            ++end;
        }
        if (n == size && memcmp(out, w->doc, n) == 0) {
            a->release(a->ctx, out); /* it is that value already */
            continue;
        }
        /* What differs is within the new token, and within the old one. */
        /* " = " as well, after a key alone on its line. */
        check((n - at - end) <= (len + 3u) || (strstr(w->doc, "|+ # kept") != NULL),
              "no more than the value is written");
        check(memchr(w->doc + at, '\n', size - at - end) == NULL ||
                  strstr(w->doc + at, "\\\n") != NULL || w->doc[at - 1u] == '"' ||
                  strstr(w->doc, "'''") != NULL || strcmp(w->codec->name, "yaml") == 0,
              "and no line is lost");
        check(strstr(out, w->spelt[i]) != NULL ||
                  (i == 0u && strstr(out, "'n\"\\,}'") != NULL),
              "as the format spells it");
        a->release(a->ctx, out);
    }
    if (!in_array) {
        ch  = unset(key);
        out = edited(w, &ch, &n);
        if (out != NULL) {
            check(is_part(out, w->doc) && n < size,
                  "nothing is written for a value removed");
            a->release(a->ctx, out);
        }
    }
}

/* Every value under `n`, by its path. */
static void sweep_node(sweep* w, const cf_dom_node* n, const char* path,
                       cf_bool in_array) {
    const cf_dom_node* m;
    char               key[128];
    size_t             i = 0u;

    if (cf_dom_kind(n) == CF_DOM_SCALAR) {
        sweep_value(w, path, in_array);
        return;
    }
    for (m = cf_dom_first(n); m != NULL; m = cf_dom_next(m), ++i) {
        size_t      len;
        const char* name = cf_dom_name(m, &len);
        cf_bool     arr  = (cf_dom_kind(n) == CF_DOM_ARRAY) ? CF_TRUE : in_array;

        if (cf_dom_kind(n) == CF_DOM_ARRAY) {
            (void)sprintf(key, "%s.%lu", path, (unsigned long)i);
        } else {
            (void)sprintf(key, "%s%s%.*s", path, (path[0] != '\0') ? "." : "", (int)len,
                          name);
        }
        sweep_node(w, m, key, arr);
    }
}

static void sweep_doc(const char* format, const char* doc, const char* text) {
    static const char* const absent[] = {"new", "b.new", "new.x.y", "b.new.y"};
    const cf_allocator*      a        = cf_default_allocator();
    cf_error                 err      = CF_ERROR_INIT;
    cf_blob                  in;
    cf_dom*                  dom;
    sweep                    w;
    size_t                   i;

    w.codec    = cf_codec_by_name(format);
    w.ed       = cfi_doc_editor(format);
    w.doc      = doc;
    w.count    = 0u;
    w.spelt[0] = text;
    w.spelt[1] = "-7";
    w.spelt[2] = (strcmp(format, "toml") == 0) ? "true" : "null"; /* it has none */
    check(w.ed != NULL, "the format has an editor");
    cf_blob_mem(&in, doc, strlen(doc), "doc");
    dom = cf_dom_read(w.codec, &in, NULL, &err);
    if (dom == NULL) {
        printf("%s\n", err.message);
    }
    check(dom != NULL, "the document reads");
    sweep_node(&w, cf_dom_root(dom), "", CF_FALSE);
    check(w.count >= 2u, "and has values");
    for (i = 0; i < sizeof absent / sizeof absent[0]; ++i) {
        const cf_dom_node* b  = cf_dom_find(cf_dom_root(dom), "b", 1u);
        cf_doc_change      ch = set_int(absent[i], 5);
        size_t             n;
        char*              out;

        if (absent[i][0] == 'b' && (b == NULL || cf_dom_kind(b) != CF_DOM_TABLE)) {
            continue;
        }
        out = edited(&w, &ch, &n);
        if (out != NULL) {
            check(is_part(doc, out), "a member added takes nothing away");
            a->release(a->ctx, out);
        }
    }
    cf_dom_free(dom);
    cf_error_clear(&err);
}

#if CF_WITH_JSON

/* ------------------------------------------------------------------ *
 * JSON and JSON5
 * ------------------------------------------------------------------ */

/* A document a string, on several lines of the source.
   NOLINTBEGIN(bugprone-suspicious-missing-comma) */
static const char* const js_docs[] = {
    "{\"a\":1,\"b\":{\"x\":true,\"y\":\"t\"},\"c\":[1,2]}",
    ("{\n  \"a\": 1,\n  \"b\": {\n    \"x\": -2.5e3,\n    \"y\": null\n  },\n"
     "  \"c\": [\n    1,\n    {\"z\": false}\n  ]\n}\n"),
    "{\n    \"a\" : 1 ,\n    \"b\" : { \"x\" : 2 , \"y\" : 3 }\n}",
    "{\n\t\"a\": \"}\",\n\t\"b\": {\n\t\t\"x\": \"a\\\"b,\\\\\"\n\t}\n}\n",
    "{\r\n  \"a\": 1,\r\n  \"b\": {\r\n    \"x\": 2\r\n  }\r\n}\r\n",
    "{\"a\": 1, \"b\": {\"x\": 2}, \"c\": 3,\n \"d\": 4, \"e\": 5}\n",
    "{\"a\": [[1, 2], [], {\"q\": [3]}], \"b\": {}, \"s\": \"\\ud83d\\ude00\\n\"}",
    "\xEF\xBB\xBF{\"a\": 0, \"b\": 1e-7, \"c\": 9223372036854775807}"};

static const char* const js5_docs[] = {"// top\n{\n  // before a\n  a: 1, // of a\n  "
                                       "/* b's */ 'b': {x: +2, y: .5,}, // of b\n"
                                       "  c: [0x10, 'it\\'s', \"l\\\n2\",], /* of\n c "
                                       "*/\n  $d: Infinity,\n  // last\n}\n// end\n",
                                       "{a:1/*,*/,b/*:*/:2//}\n,c:NaN}",
                                       "{\r  a: 1,\r  b: {\r    x: 2, // }\r  },\r}\r",
                                       "\xC2\xA0{\xC2\xA0"
                                       "a\xC2\xA0:\xC2\xA0"
                                       "1\xC2\xA0,\xC3\xB6:\xC2\xA0"
                                       "2\v,\fc:3\xE2\x80\xA8}"};

/* NOLINTEND(bugprone-suspicious-missing-comma) */

#define JS_TEXT "\"n\\\"\\\\,}\""

/* One change of a JSON5 document, exactly. */
static void js_is(const char* doc, cf_doc_change ch, const char* want) {
    edits(cf_codec_by_name("json5"), cfi_doc_editor("json5"), doc, &ch, 1u, want, want);
}

static void test_json(void) {
    cf_doc_change ch;
    size_t        i;

    for (i = 0; i < sizeof js_docs / sizeof js_docs[0]; ++i) {
        sweep_doc("json", js_docs[i], JS_TEXT);
        sweep_doc("json5", js_docs[i], JS_TEXT);
    }
    for (i = 0; i < sizeof js5_docs / sizeof js5_docs[0]; ++i) {
        sweep_doc("json5", js5_docs[i], JS_TEXT);
    }
    /* Added: into an empty object, on one line, on lines of their own. */
    js_is("{}", set_int("a.b", 1), "{\n  \"a\": {\"b\": 1}\n}");
    js_is("{ }\n", set_int("a", 1), "{\n  \"a\": 1\n}\n");
    js_is("{\"o\":{}}", set_int("o.a", 1), "{\"o\":{\"a\":1}}");
    js_is("{\"o\": { /* c */ }}", set_int("o.a", 1), "{\"o\": { /* c */ \"a\": 1 }}");
    js_is("{o: { // c\n}}", set_int("o.a", 1), "{o: { // c\n  \"a\": 1\n}}");
    js_is("{\n\t\"o\": {}\n}", set_int("o.a", 1),
          "{\n\t\"o\": {\n\t\t\"a\": 1\n\t}\n}");
    js_is("{\n  \"o\": {\n    // none\n  }\n}", set_int("o.a", 1),
          "{\n  \"o\": {\n    // none\n    \"a\": 1\n  }\n}");
    js_is("{\"x\":1}", set_int("c", 2), "{\"x\":1,\"c\":2}");
    js_is("{\"x\": 1 }", set_int("c", 2), "{\"x\": 1, \"c\": 2 }");
    js_is("{x: 1,}", set_int("c", 2), "{x: 1, \"c\": 2,}");
    js_is("{\n  a: 1 // of a\n  // end\n}", set_int("c.d", 2),
          "{\n  a: 1, // of a\n  \"c\": {\"d\": 2}\n  // end\n}");
    js_is("{\r\n  a: 1, /* of a */\r\n}", set_int("c", 2),
          "{\r\n  a: 1, /* of a */\r\n  \"c\": 2,\r\n}");
    js_is("{\n  a: {\n    x: 1\n  }\n}", set_int("c", 2),
          "{\n  a: {\n    x: 1\n  },\n  \"c\": 2\n}");
    js_is("{\n  a: 1 }", set_int("c", 2), "{\n  a: 1,\n  \"c\": 2 }");
    js_is("{\n  a: 1 /* of\n a */\n}", set_int("c", 2),
          "{\n  a: 1,\n  \"c\": 2 /* of\n a */\n}");
    /* Removed: with its comma, its line and that line's comment. */
    js_is("{\"a\":1}", unset("a"), "{}");
    js_is("{\n  \"a\": 1\n}\n", unset("a"), "{}\n");
    js_is("{ a: 1, }", unset("a"), "{}");
    js_is("{\n  // kept\n  a: 1\n}", unset("a"), "{\n  // kept\n}");
    js_is("{\"a\": 1, \"b\": 2}", unset("a"), "{\"b\": 2}");
    js_is("{\"a\": 1, \"b\": 2}", unset("b"), "{\"a\": 1}");
    js_is("{\"a\": 1, /* b's */ \"b\": 2}", unset("b"), "{\"a\": 1 /* b's */ }");
    js_is("{\n  a: 1, // of a\n  // before b\n  b: 2 // of b\n}\n", unset("b"),
          "{\n  a: 1 // of a\n  // before b\n}\n");
    js_is("{\n  a: 1, // of a\n  b: 2, // of b\n}\n", unset("a"),
          "{\n  b: 2, // of b\n}\n");
    js_is("{\n  a: 1, b: 2,\n  c: 3\n}", unset("b"), "{\n  a: 1, \n  c: 3\n}");
    js_is("{o: {a: 1}, b: 2}", unset("o.a"), "{o: {}, b: 2}");
    /* Changed. */
    js_is("{a: [1, 'x' /* x */]}", set_text("a.1", "y"), "{a: [1, \"y\" /* x */]}");
    js_is("{'a': +0x1F,}", set_int("a", 3), "{'a': 3,}");
    /* Of two members of one name the engine edits neither. */
    ch = set_int("a", 1);
    refused(cf_codec_by_name("json5"), cfi_doc_editor("json5"), "{a: 1, a: 2}", &ch,
            CF_E_KEY, "more than once");
#if CF_WITH_REAL
    ch = set_int("a", 1);
    cf_value_real(&ch.value, 1e308 * 10.0);
    refused(cf_codec_by_name("json5"), cfi_doc_editor("json5"), "{a: 1}", &ch,
            CF_E_CAPABILITY, "not finite");
#endif
}
#endif /* CF_WITH_JSON */

#if CF_WITH_INI

/* NOLINTBEGIN(bugprone-suspicious-missing-comma) */
static const char* const ini_docs[] = {
    "a = 1\nb = 2\n",
    "; top\n\n# of a\na=1\n\n; of b\n[b]\nx = 2\ny=\n\n# of c\n[c.d]\nz = \"q \"\n",
    "a = 1\r\n\r\n[b]\r\n  x = 2  \r\n  y = a = b ; not a comment\r\n",
    ("\xEF\xBB\xBF"
     "a = 1\n[ b ]\nx\t=\t2\n[c]\n[b]\ny = 3"),
    "p[] = 1\np[] = 2\nq[1] = x\nq[0] = y\na.b = 5\n[b]\nr[] = 1\nr[] = \n",
    "[b.x]\nk = 1\n[b]\nm = 'z'\n[e]\n"};
/* NOLINTEND(bugprone-suspicious-missing-comma) */

static void ini_is(const char* doc, cf_doc_change ch, const char* want) {
    edits(cf_codec_by_name("ini"), cfi_doc_editor("ini"), doc, &ch, 1u, want, want);
}

static void test_ini(void) {
    static const char* const unspelt[] = {"a=b", "#a",  "s[].a", "x].a",
                                          " a",  "a[]", ""};
    cf_doc_change            ch;
    size_t                   i;

    for (i = 0; i < sizeof ini_docs / sizeof ini_docs[0]; ++i) {
        sweep_doc("ini", ini_docs[i], "\"n\"\\,}\"");
    }
    ini_is("", set_int("a", 1), "a = 1\n");
    ini_is("", set_int("s.t.a", 1), "[s.t]\na = 1\n");
    ini_is("a=1", set_int("b", 2), "a=1\nb=2\n");
    ini_is("a=1\n", set_int("s.b", 2), "a=1\n\n[s]\nb=2\n");
    ini_is("# c\n\n; of s\n[s]\n", set_int("a", 1), "# c\n\na = 1\n\n; of s\n[s]\n");
    ini_is("# c\n[s]\n", set_int("a", 1), "# c\na = 1\n\n[s]\n");
    ini_is("[s]\n\n# of t\n[t]\n", set_int("s.a", 1), "[s]\na = 1\n\n# of t\n[t]\n");
    ini_is("[s]\n  a = 1 \n\n# of t\n[t]\nb=2\n", set_int("s.c", 3),
           "[s]\n  a = 1 \n  c = 3\n\n# of t\n[t]\nb=2\n");
    /* A section that is only the parent of one: it has no header yet. */
    ini_is("[s.t]\na = 1\n", set_int("s.b", 2), "[s.t]\na = 1\n\n[s]\nb = 2\n");
    ini_is("a =\nb=\nc = \r\n", set_int("a", 1), "a = 1\nb=\nc = \r\n");
    ini_is("a =\nb=\nc = \r\n", set_int("b", 1), "a =\nb=1\nc = \r\n");
    ini_is("a =\nb=\nc = \r\n", set_int("c", 1), "a =\nb=\nc = 1\r\n");
    ini_is("[s]\na = 1", unset("s.a"), "[s]\n");
    ini_is("a\r= 1\n", set_int("b", 2), "a\r= 1\nb\r= 2\n");
    ini_is("[s]\na = 1\n", set_text("s.a", ""), "[s]\na = \"\"\n");
    ini_is("q[1] = x\nq[0] = y\n", unset("q.1"), "q[0] = y\n");
    for (i = 0; i < sizeof unspelt / sizeof unspelt[0]; ++i) {
        ch = set_int(unspelt[i], 1);
        refused(cf_codec_by_name("ini"), cfi_doc_editor("ini"), "z = 1\n", &ch,
                (unspelt[i][0] == '\0') ? CF_E_KEY : CF_E_CAPABILITY,
                (unspelt[i][0] == '\0') ? "needs a key" : "has no spelling");
    }
    ch = set_text("z", "a\nb");
    refused(cf_codec_by_name("ini"), cfi_doc_editor("ini"), "z = 1\n", &ch,
            CF_E_CAPABILITY, "a line break");
}
#endif /* CF_WITH_INI */

#if CF_WITH_TOML

/* NOLINTBEGIN(bugprone-suspicious-missing-comma) */
static const char* const toml_docs[] = {
    "a = 1\nb = \"x\" # of b\n\n# of t\n[t]\nc = 'lit'\n  d.e = 2\n  d.f = 3.5\n",
    ("# only\r\na = true\r\n\r\n[ \"q k\" . b ] # h\r\n\"x y\" = 1\r\n'z' = [1,\r\n "
     "2]\r\n"),
    "p = {x = 1, y = 2, z = {w = 3}}\nq = { }\nr = [ { a = 1 }, {a = 2, b = '}'} ]\n",
    "s = \"\"\"a # not\n\"quoted\"\\\n  b\"\"\"\"\nu = '''\n[no]\n'' '''''\nv = 1",
    "[[x]]\nn = 1\n[x.in]\nk = 1\n[y]\n[[x]]\nn = 2\n",
    "d = 1979-05-27\ne = 1979-05-27 07:32:00Z # t\nf = [07:32:00, 1e3, 0xFF, 1_000]\n",
    "[a.b]\nk = 1\n[a]\nk = 2\n[a.c]\n",
    "m = {\n  a = 1, # one\n  # two\n  b = 2,\n  c = 3 # three\n}\n",
    "\xEF\xBB\xBF[t]\n\"\\u0061.b\" = 1\nc=0b1",
    "a.b.c = 1\na.b.d = 2\n[a.e]\nz = -0.0\n"};
/* NOLINTEND(bugprone-suspicious-missing-comma) */

static void toml_is(const char* doc, cf_doc_change ch, const char* want) {
    edits(cf_codec_by_name("toml"), cfi_doc_editor("toml"), doc, &ch, 1u, want, want);
}

static void toml_not(const char* doc, cf_doc_change ch, const char* why) {
    refused(cf_codec_by_name("toml"), cfi_doc_editor("toml"), doc, &ch, CF_E_CAPABILITY,
            why);
}

static void test_toml(void) {
    cf_doc_change ch;
    size_t        i;

    for (i = 0; i < sizeof toml_docs / sizeof toml_docs[0]; ++i) {
        sweep_doc("toml", toml_docs[i], "\"n\\\"\\\\,}\"");
    }
    toml_is("a = 'x' # c\n", set_text("a", "y\\"), "a = 'y\\' # c\n");
    toml_is("a = 'x'\n", set_text("a", "it's"), "a = \"it's\"\n");
    toml_is("a = '''x\ny'''\n", set_text("a", "l\n"), "a = \"l\\n\"\n");
    toml_is("a = 1979-05-27 07:32:00\n", set_int("a", 1), "a = 1\n");
    toml_is("a = [1, 2 , 3]\n", set_int("a.1", 9), "a = [1, 9 , 3]\n");
    ch = set_int("a", 1);
    cf_value_null(&ch.value);
    toml_not("a = 1\n", ch, "null");
    toml_is("p = {x = 1, y = 2}\n", unset("p.x"), "p = {y = 2}\n");
    toml_is("p = {x = 1, y = 2}\n", unset("p.y"), "p = {x = 1}\n");
    toml_is("p = { x = 1 }\n", unset("p.x"), "p = {}\n");
    toml_is("m = {\n  a = 1, # one\n  b = 2,\n}\n", unset("m.a"),
            "m = {\n  b = 2,\n}\n");
    toml_is("a = 1\ns = \"\"\"x\n]\"\"\" # c\nb = 2\n", unset("s"), "a = 1\nb = 2\n");
    toml_is("a.b = 1\na.c = 2\n", unset("a.b"), "a.c = 2\n");
    toml_is("[a]\nb = 1\n", unset("a.b"), "[a]\n");
}

/* Where a key that is not there goes. */
static void test_toml_add(void) {
    toml_not("['']\n", set_int(".e", 1), "a table with an empty name");
    toml_is("", set_int("a", 1), "a = 1\n");
    toml_is("a = 1 # c\n\n[t]\n", set_int("b", 2), "a = 1 # c\nb = 2\n\n[t]\n");
    toml_is("a=1", set_int("b c", 2), "a=1\n\"b c\"=2\n");
    toml_is("# c\n\n# of t\n[t]\n", set_int("a", 1), "# c\n\na = 1\n\n# of t\n[t]\n");
    /* The table has a header, */
    toml_is("[t]\n  a = [1,\n 2]\n\n# u\n[u]\n", set_int("t.b", 2),
            "[t]\n  a = [1,\n 2]\n  b = 2\n\n# u\n[u]\n");
    toml_is("[t.\"\\u0061\"] # c\n[u]\n", set_int("t.a.b", 1),
            "[t.\"\\u0061\"] # c\nb = 1\n[u]\n");
    /* or dotted keys, */
    toml_is("a.b = 1\nc = 2\n", set_int("a.d", 3), "a.b = 1\na.d = 3\nc = 2\n");
    toml_is("[t]\na.b.c = 1\n", set_int("t.a.d", 3), "[t]\na.b.c = 1\na.d = 3\n");
    /* or neither. */
    toml_is("a = 1", set_int("n.m o.x", 1), "a = 1\n\n[n.\"m o\"]\nx = 1\n");
    toml_is("[a.b]\nx = 1\n", set_int("a.y", 1), "[a.b]\nx = 1\n\n[a]\ny = 1\n");
    toml_is("[a.b]\nx = 1\n", set_int("a.c.y", 1), "[a.b]\nx = 1\n\n[a.c]\ny = 1\n");
    toml_not("p = {q.x = 1}\n", set_int("p.q.z", 1), "is in an inline table");
    toml_not("p = {}\n", set_int("p.z", 1), "is in an inline table");
    toml_not("p = {}\n", set_int("p.z.y", 1), "is in an inline table");
    toml_not("[[x]]\na = 1\n", set_int("x.0.z", 1), "is in an array");
}
#endif /* CF_WITH_TOML */

#if CF_WITH_YAML && !CF_YAML_LIBYAML && !CF_YAML_LIBFYAML

/* NOLINTBEGIN(bugprone-suspicious-missing-comma) */
static const char* const yaml_docs[] = {
    "a: 1\nb:\n  x: true\n  y: t\nc:\n  - 1\n  - two\n",
    "# top\n---\na: 1 # of a\n\n# before b\nb: # of b\n  # in b\n  x: 'it''s' # of x\n"
    "  y: \"q\\n\"\n  # last in b\n# before c\nc:\n- 1 # one\n- z: 1\n  w: 2\n...\n",
    "a: {p: 1, q: [1, 2], r: {s: 3}}\nb: {x: 1}\nc: []\nd: {}\n",
    "a: |\n  one\n  two\n\nb:\n  x: >-\n    f\n    g\n\n  y: |+ # kept\n    k\n\n"
    "c: |2\n    i\nd: 1\n",
    "a: plain\n  goes on\n\n  here\nb:\n    x: \"q\n      r\"\n    y: 's\n\n      t'\n",
    "a: &x 1\nb: &t\n  x: 1\n  y: 2\nc: !!str 5\nd: !!int 6\ne: ! 7\n",
    "a: 1\r\nb:\r\n  x: |\r\n    l\r\n\r\n  y: 2\r\nc:\r\n  - 1\r\n",
    "? a\n: 1\n? b\n: ? x\n  : 1\n  ? y\n  : - 1\n    - 2\n\"c d\": 3\n'e': 4\n",
    "a:\nb:\n  x: # none\n  y: ~\nc:\n  -\n  - 1\n  -\nd: [ 1 , 2 ,]\n",
    "{\"a\":1, b: {x: 2, y, z: }, # c\n  c: [a: 1, {d: 4}],\n}",
    "\xEF\xBB\xBF"
    "a: 1\nb:\n- x: 1\n  y: 2\n-   p:\n      q: 1\n- - 1\n  - 2",
    "b:\n   x:\n    - 1\n   # odd\n   y: 2\n\n\na: 3"};
/* NOLINTEND(bugprone-suspicious-missing-comma) */

static void yaml_is(const char* doc, cf_doc_change ch, const char* want) {
    edits(cf_codec_by_name("yaml"), cfi_doc_editor("yaml"), doc, &ch, 1u, want, want);
}

static void yaml_not(const char* doc, cf_doc_change ch, const char* why) {
    refused(cf_codec_by_name("yaml"), cfi_doc_editor("yaml"), doc, &ch, CF_E_CAPABILITY,
            why);
}

static void test_yaml(void) {
    cf_doc_change ch;
    size_t        i;

    for (i = 0; i < sizeof yaml_docs / sizeof yaml_docs[0]; ++i) {
        sweep_doc("yaml", yaml_docs[i], "\"n\\\"\\\\,}\"");
    }
    yaml_is("a: 1   # c\n", set_int("a", 2), "a: 2   # c\n");
    yaml_is("a: x\n", set_text("a", "l\n"), "a: \"l\\n\"\n");
    yaml_is("a:\nb: 1\n", set_int("a", 2), "a: 2\nb: 1\n");
    yaml_is("a: # c\nb: 1\n", set_int("a", 2), "a: 2 # c\nb: 1\n");
    yaml_is("a: &n  # c\nb: 1\n", set_int("a", 2), "a: &n 2  # c\nb: 1\n");
    yaml_is("a: | # c\n  x\n  y\n\nb: 1\n", set_text("a", "z"),
            "a: \"z\" # c\n\nb: 1\n");
    yaml_is("a: x\n  y # c\nb: 1\n", set_int("a", 2), "a: 2 # c\nb: 1\n");
    yaml_is("a: &n x\n", set_int("a", 2), "a: &n 2\n");
    yaml_is("a: !!str x\n", set_int("a", 2), "a: 2\n");
    yaml_is("a: !!str x\n", set_text("a", "y"), "a: !!str \"y\"\n");
    yaml_is("a: &n !!int 1\n", set_text("a", "y"), "a: &n \"y\"\n");
    yaml_is("a: {b, c: 1}\n", set_int("a.b", 2), "a: {b: 2, c: 1}\n");
    yaml_is("? a\nb: 1\n", set_int("a", 2), "? a\n: 2\nb: 1\n");
    yaml_is("a:\n  -\n  - 1\n", set_int("a.0", 2), "a:\n  - 2\n  - 1\n");
    yaml_not("a: &x 1\nb: *x\n", set_int("b", 2), "is an alias of an anchor");
    /* The alias reads the new value as well: another key would change. */
    ch = set_int("a", 2);
    refused(cf_codec_by_name("yaml"), cfi_doc_editor("yaml"), "a: &x 1\nb: *x\n", &ch,
            CF_E_SOURCE, "would change 'b'");
    yaml_not("a: &x\n  p: 1\nb: *x\n", set_int("b.p", 2), "is in an alias");
    yaml_not("a: &x\n  p: 1\nb: *x\n", set_int("b.q", 2), "is in an alias");
    /* Removed, with what is inside it by its indent. */
    yaml_is("a: 1\nb: 2 # c\n# d\nc: 3\n", unset("b"), "a: 1\n# d\nc: 3\n");
    yaml_is("t:\n  a: 1\n  # of a\n\n  b: 2\n", unset("t.a"),
            "t:\n  # of a\n\n  b: 2\n");
    yaml_is("a: 1\n  # in a\nb: 2\n", unset("a"), "b: 2\n");
    yaml_is("a: |\n  x\n\nb: 2\n", unset("a"), "\nb: 2\n");
    /* The empty line after b would be a's. */
    yaml_is("a: |+\n  x\nb: 2\n\nc: 3\n", unset("b"), "a: |+\n  x\nc: 3\n");
    yaml_is("t: {a: 1, # c\n  b: 2}\n", unset("t.a"), "t: { # c\n  b: 2}\n");
    yaml_is("b: &x 1\nc: *x\nd: 1\n", unset("c"), "b: &x 1\nd: 1\n");
    yaml_is("t:\n  a: 1 # c\nb: 2\n", unset("t.a"), "t: {} # c\nb: 2\n");
    yaml_is("t: &n # c\n  a: 1\n", unset("t.a"), "t: &n # c\n  {}\n");
    yaml_is("t: &n\n  a: 1\n", unset("t.a"), "t: &n {}\n");
    yaml_is("a: 1\n", unset("a"), "");
    yaml_is("t: {? a : 1, b: 2}\n", unset("t.a"), "t: {b: 2}\n");
    yaml_not("l:\n  - a: 1\n    b: 2\n", unset("l.0.a"), "is in an array");
    yaml_is("t: {a: 1, b: 2}\n", unset("t.a"), "t: {b: 2}\n");
    yaml_is("t: {a: 1, b: 2}\n", unset("t.b"), "t: {a: 1}\n");
    yaml_is("t: { a: 1 }\n", unset("t.a"), "t: {}\n");
}

static void test_yaml_add(void) {
    cf_doc_change ch;
    size_t        i;
    static char   doc[2000];
    static char   want[2000];

    yaml_is("\xEF\xBB\xBF"
            "a: 1\nb: 2\n",
            unset("a"),
            "\xEF\xBB\xBF"
            "b: 2\n");
    yaml_is("s:\n  f:\n    d: |+\n      x\n\n  g: 1\n", set_int("s.f.a", 2),
            "s:\n  f:\n    d: |+\n      x\n\n    a: 2\n  g: 1\n");
    /* Aliases have their anchor's line, before the lines of the names after it. */
    (void)strcpy(doc, "b: &b x\n");
    for (i = 0; i < 50u; ++i) {
        (void)sprintf(doc + strlen(doc), "k%u: v\nj%u: *b\n", (unsigned)i, (unsigned)i);
    }
    (void)sprintf(want, "%.*sk49: \"w\"\nj49: *b\n",
                  (int)(strlen(doc) - strlen("k49: v\nj49: *b\n")), doc);
    yaml_is(doc, set_text("k49", "w"), want);

    yaml_is("", set_int("a", 1), "a: 1\n");
    yaml_is("# c", set_int("a.b", 1), "# c\na:\n  b: 1\n");
    yaml_is("a: 1", set_int("b", 2), "a: 1\nb: 2");
    yaml_is("a: 1 # c\n\n# end\n", set_int("b c", 2),
            "a: 1 # c\n\"b c\": 2\n\n# end\n");
    yaml_is("a: 1\n...\n", set_text("true", "x"), "a: 1\n\"true\": \"x\"\n...\n");
    yaml_is("t:\n    a:\n      - 1\nb: 1\n", set_int("t.c", 2),
            "t:\n    a:\n      - 1\n    c: 2\nb: 1\n");
    yaml_is("t:\n- 1\n", set_int("k.m.o", 2), "t:\n- 1\nk:\n  m:\n    o: 2\n");
    yaml_is("t:\n  a: |\n    x\n\nb: 1\n", set_int("t.c", 2),
            "t:\n  a: |\n    x\n  c: 2\n\nb: 1\n");
    yaml_is("t:\n  a: |+\n    x\n\nb: 1\n", set_int("t.c", 2),
            "t:\n  a: |+\n    x\n\n  c: 2\nb: 1\n");
    yaml_is("a: 1\nt: |\n  x", set_int("b", 2), "a: 1\nb: 2\nt: |\n  x");
    yaml_is("a: 1\nt: |-\n  x", set_int("b", 2), "a: 1\nt: |-\n  x\nb: 2");
    yaml_is("---\n...\n", set_int("b", 2), "---\nb: 2\n...\n");
    ch = set_int("b..c", 1);
    refused(cf_codec_by_name("yaml"), cfi_doc_editor("yaml"), "a: 1\n", &ch, CF_E_KEY,
            "an empty name");
    yaml_is("a: 1\r\n", set_int("t.c", 2), "a: 1\r\nt:\r\n  c: 2\r\n");
    yaml_is("t: {a: 1}\n", set_int("t.b.c", 2), "t: {a: 1, b: {c: 2}}\n");
    yaml_is("t: {}\n", set_int("t.b", 2), "t: {b: 2}\n");
    yaml_is("t: {a: 1,}\n", set_int("t.b", 2), "t: {a: 1, b: 2,}\n");
    yaml_not("l:\n  - a: 1\n", set_int("l.0.b", 1), "is in an array");
}
#endif /* CF_WITH_YAML, the built-in parser */

#if CF_WITH_PROPERTIES

/* NOLINTBEGIN(bugprone-suspicious-missing-comma) */
static const char* const prop_docs[] = {
    "a = 1\nb: 2\nc 3\nd=4\n",
    "# top\n! too\n\n  a\\ b = 1\r\n\r\nserver.port \t:\t 8080 \r\n",
    "a = first \\\n    second\nb = c\\\\\nc = d\\\\\\\n   # not a comment\n",
    "a = \\u00e9 \\t\nb = \xC3\xA9\nc\\=d = \\ e\n",
    "a=1\r\rb=2\rc",
    "k\\\n  ey = 1\nb\nc =\n"};
/* NOLINTEND(bugprone-suspicious-missing-comma) */

static void prop_is(const char* doc, cf_doc_change ch, const char* want) {
    edits(cf_codec_by_name("properties"), cfi_doc_editor("properties"), doc, &ch, 1u,
          want, want);
}

static void test_properties(void) {
    size_t i;

    for (i = 0; i < sizeof prop_docs / sizeof prop_docs[0]; ++i) {
        sweep_doc("properties", prop_docs[i], "n\"\\\\,}");
    }
    prop_is("", set_int("a.b", 1), "a.b = 1\n");
    prop_is("a=1", set_int("b", 2), "a=1\nb=2\n");
    prop_is("a: 1\r\n", set_int("b", 2), "a: 1\r\nb: 2\r\n");
    prop_is("a\nb=\n", set_int("a", 1), "a = 1\nb=\n");
    prop_is("a\nb=\n", set_int("b", 1), "a\nb=1\n");
    prop_is("a\\", set_int("a", 1), "a = 1");
    prop_is("a = x \\\n  y\nb = 1\n", set_text("a", "z"), "a = z\nb = 1\n");
    prop_is("a = x \\\n  y\nb = 1\n", unset("a"), "b = 1\n");
    /* The file ends in a continuation: a line added must not be its next. */
    prop_is("a = x\\", set_int("b", 1), "a = x\\\n\nb = 1\n");
    prop_is("a = x\\\n", set_int("b", 1), "a = x\\\n\nb = 1\n");
    prop_is("a\\\n", set_int("b", 1), "a\\\n\nb = 1\n");
    prop_is("c=1\na\\\r", set_int("b", 1), "c=1\na\\\r\rb=1\n");
    prop_is("a = 1\n", set_text("a", "  \\x\n\r\t\f y"),
            "a = \\  \\\\x\\n\\r\\t\\f y\n");
    /* After a blank, a value's '=' would be what parts it from its key. */
    prop_is("a b\n", set_text("a", "=x"), "a \\=x\n");
    prop_is("a b\n", set_text("c", ":x"), "a b\nc \\:x\n");
    prop_is("a=b\n", set_text("a", "x=:"), "a=x=:\n");
    prop_is("", set_int("#a b:c=\\", 1), "\\#a\\ b\\:c\\=\\\\ = 1\n");
}
#endif /* CF_WITH_PROPERTIES */
#if CF_WITH_TLV

/* ------------------------------------------------------------------ *
 * TLV: the bytes are written in hexadecimal, blanks between them
 * ------------------------------------------------------------------ */

static const cf_tlv_tag tlv_inner[] = {
    {0x01, "addr", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {0x02, "port", CF_TLV_UINT, 2, 0, 0, NULL, 0, NULL}};

/* One-byte tags and lengths. */
static const cf_tlv_tag tlv_net[] = {
    {0x01, "host", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {0x02, "servers", CF_TLV_NEST, 0, 0, CF_TLV_LIST, tlv_inner, 2, NULL},
    {0x03, "amount", CF_TLV_BCD, 0, 0, 0, NULL, 0, NULL},
    {0x04, "mac", CF_TLV_HEX, 2, 0, 0, NULL, 0, NULL},
    {0x05, "up", CF_TLV_NEST, 0, 0, 0, tlv_inner, 2, NULL},
    {0x06, "id", CF_TLV_TEXT, 4, 0, 0, NULL, 0, NULL},
    {0x07, NULL, CF_TLV_RECORD, 0, 0, CF_TLV_SKIP, NULL, 0, NULL}};

/* Two-byte ones, little-endian, an end tag. */
static const cf_tlv_tag tlv_dev[] = {
    {0x0001, "name", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {0x0002, "net.port", CF_TLV_UINT, 2, 0, 0, NULL, 0, NULL},
    {0x0003, "net.dhcp", CF_TLV_BOOL, 1, 0, 0, NULL, 0, NULL},
    {0x0004, "offset", CF_TLV_INT, 4, CF_TLV_BIG, 0, NULL, 0, NULL},
#if CF_WITH_REAL
    {0x0005, "gain", CF_TLV_REAL, 4, 0, 0, NULL, 0, NULL},
#endif
    {0x0010, NULL, CF_TLV_RECORD, 0, 0, CF_TLV_SKIP, NULL, 0, NULL}};

/* BER, as a card's record is. */
static const cf_tlv_tag tlv_app[] = {
    {0x50, "label", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
    {0x9F02, "amount", CF_TLV_BCD, 6, 0, 0, NULL, 0, NULL},
    {0x9F36, "atc", CF_TLV_UINT, 0, 0, 0, NULL, 0, NULL}};

static const cf_tlv_tag tlv_card[] = {
    {0x5A, "pan", CF_TLV_HEX, 0, 0, 0, NULL, 0, NULL},
    {0x70, "record", CF_TLV_NEST, 0, 0, 0, tlv_app, 3, NULL},
    {0x82, "ok", CF_TLV_BOOL, 1, 0, 0, NULL, 0, NULL}};

static cf_tlv_layout tlv_l;
static cf_codec      tlv_c;

static void tlv_use(int kind, unsigned width, const cf_tlv_tag* tags, size_t n) {
    static const cf_tlv_layout fresh = CF_TLV_LAYOUT_INIT;
    cf_error                   err   = CF_ERROR_INIT;

    tlv_l      = fresh;
    tlv_l.name = "tl";
    tlv_l.kind = kind;
    if (kind == CF_TLV_FIXED) {
        tlv_l.tag_width    = width;
        tlv_l.length_width = width;
        tlv_l.order        = (width == 1u) ? CF_TLV_BIG : CF_TLV_LITTLE;
    }
    if (width == 2u) {
        tlv_l.flags   = CF_TLV_END;
        tlv_l.end_tag = 0xFFFFu;
    }
    tlv_l.unknown = CF_TLV_UNKNOWN_KEEP;
    tlv_l.tags    = tags;
    tlv_l.ntags   = n;
    check(cf_tlv_codec(&tlv_c, &tlv_l, &err), "the layout is one");
}

static size_t tlv_bytes(const char* hex, char* out) {
    static const char digits[] = "0123456789ABCDEF";
    size_t            n        = 0u;
    size_t            i;

    for (i = 0u; hex[i] != '\0'; ++i) {
        if (hex[i] != ' ') {
            const size_t d = (size_t)(strchr(digits, hex[i]) - digits);

            out[n / 2u] = (char)(unsigned char)(((n % 2u) == 0u)
                                                    ? (d << 4)
                                                    : ((unsigned char)out[n / 2u] | d));
            ++n;
        }
    }
    return n / 2u;
}

/* The change makes `want`, or is refused with a message that holds `why`. */
static void tlv_try(const char* doc, cf_doc_change ch, const char* want,
                    const char* why) {
    const cf_allocator* a        = cf_default_allocator();
    cf_error            err      = CF_ERROR_INIT;
    char                was[400] = {0};
    char                now[400];
    cf_blob             in;
    char*               out = NULL;
    size_t              n   = 0u;
    cf_bool             ok;

    cf_blob_mem(&in, was, tlv_bytes(doc, was), "doc");
    ok = cfi_docedit(&tlv_c, cfi_doc_editor_for(&tlv_c), &in, &ch, 1u, NULL, &out, &n,
                     &err);
    if (want == NULL) {
        check(!ok && out == NULL, why);
        has(err.message, why, "in those words");
    } else if (!ok) {
        printf("%s: %s\n", ch.key, err.message);
        check(0, want);
    } else {
        const size_t size = tlv_bytes(want, now);

        check(n == size && memcmp(out, now, size) == 0, want);
    }
    if (out != NULL) {
        a->release(a->ctx, out);
    }
    cf_error_clear(&err);
}

static void tlv_is(const char* doc, cf_doc_change ch, const char* want) {
    tlv_try(doc, ch, want, NULL);
}

static void tlv_not(const char* doc, cf_doc_change ch, const char* why) {
    tlv_try(doc, ch, NULL, why);
}

/* A KLV document is read, and not changed in its bytes. */
static void test_tlv_klv(void) {
    static const unsigned char   k[16] = {0x06, 0x0E, 0x2B, 0x34, 1, 1, 1, 1, 7, 2};
    static const cf_tlv_tag_more key   = CF_TLV_TAG_MORE_INIT(k);
    static const cf_tlv_tag tags[] = {{0, "a", CF_TLV_UINT, 0, 0, 0, NULL, 0, &key}};

    tlv_use(CF_TLV_KLV, 0u, tags, 1u);
    check(cfi_doc_editor_for(&tlv_c) == NULL, "KLV has no editor");
}

static void test_tlv_fixed(void) {
    /* host "web"; servers {addr "a", port 80}, {addr "b"}; amount 1234; a
       skipped record; an unknown tag; up {port 1} */
    static const char net[] = "01 03 776562  02 07 010161 02020050  02 03 010162  "
                              "03 02 1234  07 03 FFFFFF  44 01 AB  05 04 02020001";

    tlv_use(CF_TLV_FIXED, 1u, tlv_net, sizeof tlv_net / sizeof tlv_net[0]);
    tlv_is(net, set_text("host", "longer"),
           "01 06 6C6F6E676572  02 07 010161 02020050  02 03 010162  "
           "03 02 1234  07 03 FFFFFF  44 01 AB  05 04 02020001");
    tlv_is(net, set_text("servers.1.addr", "xyz"),
           "01 03 776562  02 07 010161 02020050  02 05 010378797A  "
           "03 02 1234  07 03 FFFFFF  44 01 AB  05 04 02020001");
    tlv_is(net, set_int("servers.0.port", 258),
           "01 03 776562  02 07 010161 02020102  02 03 010162  "
           "03 02 1234  07 03 FFFFFF  44 01 AB  05 04 02020001");
    tlv_is(net, set_int("amount", 7),
           "01 03 776562  02 07 010161 02020050  02 03 010162  "
           "03 02 0007  07 03 FFFFFF  44 01 AB  05 04 02020001");
    tlv_is(net, set_int("amount", 12345),
           "01 03 776562  02 07 010161 02020050  02 03 010162  "
           "03 03 012345  07 03 FFFFFF  44 01 AB  05 04 02020001");
    tlv_is(net, set_text("tag-44", "0102"),
           "01 03 776562  02 07 010161 02020050  02 03 010162  "
           "03 02 1234  07 03 FFFFFF  44 02 0102  05 04 02020001");
    tlv_is(net, set_text("up.addr", "c"),
           "01 03 776562  02 07 010161 02020050  02 03 010162  "
           "03 02 1234  07 03 FFFFFF  44 01 AB  05 07 02020001 010163");
    tlv_is(net, unset("amount"),
           "01 03 776562  02 07 010161 02020050  02 03 010162  "
           "07 03 FFFFFF  44 01 AB  05 04 02020001");
    tlv_is(net, unset("up.port"),
           "01 03 776562  02 07 010161 02020050  02 03 010162  "
           "03 02 1234  07 03 FFFFFF  44 01 AB  05 00");
    tlv_is("01 01 61", set_int("up.port", 1), "01 01 61  05 04 02020001");
    tlv_is("01 01 61", set_text("mac", "0aff"), "01 01 61  04 02 0AFF");
    tlv_is("06 04 61620000", set_text("id", "xyz"), "06 04 78797A00");
    tlv_is("01 04 61620000", set_text("host", "xyz"), "01 04 78797A00");
    tlv_is("01 02 6100", set_text("host", "xyz"), "01 04 78797A00");
    tlv_not("01 01 61", set_int("servers.0.port", 1), "is in an array");
    tlv_not(net, unset("servers.0.port"), "is in an array");
    tlv_not("01 01 61", set_int("nope", 1), "is not in the layout 'tl'");
    tlv_not("01 01 61", set_int("host", 1), "'host' is a text in this layout");
    tlv_not("01 01 61", set_int("up", 1), "'up' is a nest in this layout");
    tlv_not("01 01 61", set_text("mac", "0AFF"), "in lowercase, two a byte");
    tlv_not("01 01 61", set_text("mac", "0a"), "does not fit in the 2 bytes");
    tlv_not("01 01 61", set_text("id", "abcde"), "does not fit in the 4 bytes");
    tlv_not("01 01 61", set_int("amount", -1), "does not fit in the 1 bytes");
    tlv_not("01 01 61", set_int("up.port", 65536), "does not fit in the 2 bytes");
    tlv_not("01 01 61", set_text("host", "\xC3("), "text that is not UTF-8");
    {
        static char big[300];

        (void)memset(big, 'x', 256u);
        tlv_not("01 01 61", set_text("host", big), "is too long for a length field");
        /* Its own field holds 253 bytes, its nest's does not hold the entry. */
        big[254] = '\0';
        tlv_not("05 03 010161", set_text("up.addr", big), "is too long for a length");
    }
}

static void test_tlv_end(void) {
    cf_doc_change ch;

    tlv_use(CF_TLV_FIXED, 2u, tlv_dev, sizeof tlv_dev / sizeof tlv_dev[0]);
    tlv_is("0100 0100 61 FFFF", set_int("net.port", 400),
           "0100 0100 61 0200 0200 9001 FFFF");
    tlv_is("0100 0100 61 0400 0400 00000001 FFFF", set_int("offset", -2),
           "0100 0100 61 0400 0400 FFFFFFFE FFFF");
    ch = set_int("net.dhcp", 0);
    cf_value_bool(&ch.value, CF_TRUE);
    tlv_is("0100 0100 61 FFFF", ch, "0100 0100 61 0300 0100 01 FFFF");
#if CF_WITH_REAL
    ch = set_int("gain", 0);
    cf_value_real(&ch.value, 1.5);
    tlv_is("0100 0100 61 FFFF", ch, "0100 0100 61 0500 0400 0000C03F FFFF");
    cf_value_real(&ch.value, 0.1);
    tlv_not("0100 0100 61 FFFF", ch, "does not fit in the 4 bytes");
    cf_value_real(&ch.value, 1e300);
    tlv_not("0100 0100 61 FFFF", ch, "does not fit in the 4 bytes");
#endif
}

static void test_tlv_ber(void) {
    cf_doc_change ch;
    char          big[140];

    tlv_use(CF_TLV_BER, 0u, tlv_card, sizeof tlv_card / sizeof tlv_card[0]);
    tlv_l.flags = CF_TLV_PADDING;
    tlv_is("5A 02 1234 00 70 05 9F36 02 0001 00", set_int("record.atc", 300),
           "5A 02 1234 00 70 05 9F36 02 012C 00");
    tlv_is("5A 02 1234 00 70 05 9F36 02 0001 00", set_int("record.atc", 65536),
           "5A 02 1234 00 70 06 9F36 03 010000 00");
    tlv_is("5A 02 1234 00 70 00 00", set_int("record.amount", 1234),
           "5A 02 1234 00 70 09 9F02 06 000000001234 00");
    /* What came as a longer form than it needs stays one. */
    tlv_is("70 8105 9F36 02 0001", unset("record.atc"), "70 8100");
    tlv_is("70 03 500161  9F10 02 AABB", set_text("tag-9f10", "cc"),
           "70 03 500161  9F10 01 CC");
    tlv_is("6F 03 850101", set_text("tag-6f.tag-85", "0203"), "6F 04 85020203");
    /* A nest's length that grows by a byte: 70 7F becomes 70 81 80. */
    (void)memset(big, 'x', 126u);
    big[125] = '\0';
    ch       = set_text("record.label", big);
    {
        const cf_allocator* a   = cf_default_allocator();
        cf_error            err = CF_ERROR_INIT;
        cf_blob             in;
        char*               out;
        size_t              n;

        cf_blob_mem(&in,
                    "\x70\x03\x50\x01"
                    "a\x5A\x01\x12",
                    8u, "doc");
        check(cfi_docedit(&tlv_c, cfi_doc_editor_for(&tlv_c), &in, &ch, 1u, NULL, &out,
                          &n, &err) &&
                  n == 132u && memcmp(out, "\x70\x7F\x50\x7D", 4u) == 0,
              "127 bytes in the short form");
        a->release(a->ctx, out);
        big[125] = 'x';
        big[126] = '\0';
        ch       = set_text("record.label", big);
        check(cfi_docedit(&tlv_c, cfi_doc_editor_for(&tlv_c), &in, &ch, 1u, NULL, &out,
                          &n, &err) &&
                  n == 134u && memcmp(out, "\x70\x81\x80\x50\x7E", 5u) == 0 &&
                  memcmp(out + n - 3u, "\x5A\x01\x12", 3u) == 0,
              "128 in the next one");
        a->release(a->ctx, out);
        cf_error_clear(&err);
    }
    tlv_l.flags = CF_TLV_DER;
    ch          = set_int("ok", 0);
    cf_value_bool(&ch.value, CF_TRUE);
    tlv_is("5A 01 12", ch, "5A 01 12 82 01 FF");
    tlv_is("70 05 9F36 02 0200", set_int("record.atc", 1), "70 04 9F36 01 01");
}

static void test_tlv_simple(void) {
    char          big[300];
    cf_doc_change ch;

    tlv_use(CF_TLV_SIMPLE, 0u, tlv_net, sizeof tlv_net / sizeof tlv_net[0]);
    tlv_is("01 FF0001 61", set_text("host", "ab"), "01 FF0002 6162");
    tlv_is("05 07 010161 02020050", unset("up.addr"), "05 04 02020050");
    (void)memset(big, 'x', 255u);
    big[255] = '\0';
    ch       = set_text("host", big);
    {
        const cf_allocator* a   = cf_default_allocator();
        cf_error            err = CF_ERROR_INIT;
        cf_blob             in;
        char*               out;
        size_t              n;

        cf_blob_mem(&in,
                    "\x01\x01"
                    "a",
                    3u, "doc");
        check(cfi_docedit(&tlv_c, cfi_doc_editor_for(&tlv_c), &in, &ch, 1u, NULL, &out,
                          &n, &err) &&
                  n == 259u && memcmp(out, "\x01\xFF\x00\xFF", 4u) == 0,
              "255 bytes in the three of the long form");
        a->release(a->ctx, out);
        cf_error_clear(&err);
    }
}

static void test_tlv(void) {
    cf_codec own;

    test_tlv_fixed();
    test_tlv_klv();
    test_tlv_end();
    test_tlv_ber();
    test_tlv_simple();
    own = tlv_c;
    check(cfi_doc_editor_for(&own) == cfi_doc_editor_for(&tlv_c),
          "a copy of the codec has the layout as well");
    own.decode_self = NULL;
    check(cfi_doc_editor_for(&own) == NULL, "another codec of a program's has none");
}
#endif /* CF_WITH_TLV */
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

    refused(&kv_codec, &kv_editor, "port: 2\n", &ch, CF_E_CAPABILITY,
            "CF_WITH_DOCEDIT");
    ch = set_int("port", 1);
    refused(&kv_codec, &kv_editor, "port: 2\n", &ch, CF_E_CAPABILITY,
            "CF_WITH_DOCEDIT");
    ch = set_text("port", "x");
    refused(&kv_codec, &kv_editor, "port: 2\n", &ch, CF_E_CAPABILITY,
            "CF_WITH_DOCEDIT");
    check(reached == 0 && seen_at == 0u, "and no editor is asked");
    (void)&edits;
    (void)&cf_oom_sweep;
}

#endif

int main(void) {
#if CF_WITH_DOCEDIT
    test_splice();
    test_right();
    test_wrong();
    test_refused();
#if CF_WITH_JSON && CF_WITH_CBOR
    test_rewritten("cbor");
#endif
#if CF_WITH_JSON && CF_WITH_MSGPACK
    test_rewritten("msgpack");
#endif
#if CF_WITH_JSON && CF_WITH_BSON
    test_rewritten("bson");
#endif
#if CF_WITH_JSON && CF_WITH_UBJSON
    test_rewritten("ubjson");
#endif
#if CF_WITH_JSON && CF_WITH_SMILE
    test_rewritten("smile");
#endif
#if CF_WITH_JSON
    test_json();
#endif
#if CF_WITH_INI
    test_ini();
#endif
#if CF_WITH_TOML
    test_toml();
    test_toml_add();
#endif
#if CF_WITH_YAML && !CF_YAML_LIBYAML && !CF_YAML_LIBFYAML
    test_yaml();
    test_yaml_add();
#endif
#if CF_WITH_TLV
    test_tlv();
#endif
#if CF_WITH_PROPERTIES
    test_properties();
#endif
    (void)cf_oom_sweep("cfi_docedit", try_edit, NULL);
#else
    test_without();
#endif
    return cf_test_done();
}
