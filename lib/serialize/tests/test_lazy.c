/*
 * test_lazy.c - cf_lazy, a few values of a large document (M-15, D-180).
 *
 * Each document and thousands of damaged copies of it, in JSON, JSON5 and
 * CBOR, are read lazily and whole and held to each other (lazy_same.h): the
 * same tree, or the same refusal at the same place. Then what is lazy about
 * it: three values are read out of a document in which every other value is
 * malformed, and a large one costs the index and nothing for its texts.
 */

#include <configforge/cf_alloc.h>
#include <configforge/cf_error.h>
#include <configforge/cf_lazy.h>
#include <configforge/cf_serialize.h>
#include <configforge/cf_value.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_LAZY && CF_WITH_DOM && (CF_WITH_JSON || CF_WITH_CBOR)

#include "lazy_same.h"
#if CF_WITH_JSON
#include "cf_oom.h"
#endif

typedef struct doc {
    const char* p;
    size_t      n;
} doc;
#define DOC(s) {s, sizeof(s) - 1u}

static unsigned long seed = 88172645UL;

static size_t pick(size_t n) {
    seed ^= (seed << 13) & 0xFFFFFFFFUL;
    seed ^= seed >> 17;
    seed ^= (seed << 5) & 0xFFFFFFFFUL;
    return (size_t)(seed % (unsigned long)n);
}

/* `d` as it is, cut short at every byte, and damaged `rounds` times. */
static void hold(const cf_codec* c, const doc* d, int rounds) {
    static const char bytes[] =
        "{}[]\",:'\\/*\n\r\t 0-+.eEnu\x7f\xff\x5f\x9f\xbf\x61\xa1";
    static char buf[1024];
    size_t      i;
    int         wrong = 0;

    for (i = 0; i <= d->n && wrong == 0; ++i) {
        wrong = lazy_same(c, d->p, i);
    }
    for (; rounds > 0 && wrong == 0; --rounds) {
        size_t n     = d->n;
        size_t times = pick(3) + 1u;

        memcpy(buf, d->p, n);
        for (; times != 0 && n != 0; --times) {
            const size_t at = pick(n);

            switch (pick(4)) {
            case 0:
                buf[at] = bytes[pick(sizeof bytes - 1u)];
                break;
            case 1:
                buf[at] = (char)(buf[at] ^ (1 << pick(8)));
                break;
            case 2:
                memmove(buf + at, buf + at + 1u, n - at - 1u);
                --n;
                break;
            default:
                if (n < sizeof buf) {
                    memmove(buf + at + 1u, buf + at, n - at);
                    buf[at] = bytes[pick(sizeof bytes - 1u)];
                    ++n;
                }
                break;
            }
        }
        wrong = lazy_same(c, buf, n);
        if (wrong != 0) {
            for (i = 0; i < n; ++i) {
                fprintf(stderr, "%02x", (unsigned)(unsigned char)buf[i]);
            }
            fputc('\n', stderr);
        }
    }
    check(wrong == 0, "read lazily and whole, it is the same");
}

#define ROUNDS 4000

#if CF_WITH_JSON

static cf_lazy* open_text(const cf_codec* c, const char* text, cf_error* err) {
    cf_blob in;

    cf_blob_mem(&in, text, strlen(text), "a.json");
    return cf_lazy_open(c, &in, NULL, err);
}

static void test_json(void) {
    static const doc docs[] = {
        DOC("{}"),
        DOC("{\"a\": 1, \"b\": {\"c\": [1, [], {}, \"x\", true, null, [2, {\"d\": 3}]],"
            " \"e\": \"\"}, \"a\": 2, \"\": -0}"),
        DOC("\n{ \"k\\u0065y\" : \"a\\n\\\"\\\\\\u00e9\\ud83d\\ude00\" ,\n\"key\" : "
            "[ 9223372036854775807 , -1 ] ,\n \"\\\\\" : \"}\" , \"\\\"\" : false }\n"),
        DOC("{\"caf\xc3\xa9\": \"\xc3\xa9\", \"x\": [[[[\"deep\"]]]]}")};
    static const doc docs5[] = {
        DOC("// c\n{a: 1, 'b': +2, \"c\": .5, $d_\\u0065: 'it\\'s \"\\\r\n\\x41\\v',"
            " e: [Infinity, -NaN, 0x1F, 5.,], /* , } */ f: {},}"),
        DOC("{\xc3\xa9t: 'a\x01\x7f\\\n b', '\\\"': \"'\", g:-Infinity\xc2\xa0,}")};
    size_t i;

    for (i = 0; i < sizeof docs / sizeof docs[0]; ++i) {
        hold(cf_codec_by_name("json"), &docs[i], ROUNDS);
        hold(cf_codec_by_name("json5"), &docs[i], ROUNDS);
    }
    for (i = 0; i < sizeof docs5 / sizeof docs5[0]; ++i) {
        hold(cf_codec_by_name("json5"), &docs5[i], ROUNDS);
    }
}

/* Nested as deep as a reader goes, and one more. */
static void test_depth(void) {
    char text[4u * CF_MAX_DEPTH + 64u];
    int  more;

    for (more = 0; more < 2; ++more) {
        size_t n     = 0;
        size_t depth = (size_t)CF_MAX_DEPTH - 1u + (size_t)more;
        doc    d;

        memcpy(text, "{\"a\": ", 6);
        n = 6;
        memset(text + n, '[', depth);
        n += depth;
        memset(text + n, ']', depth);
        n += depth;
        text[n++] = '}';
        d.p       = text;
        d.n       = n;
        hold(cf_codec_by_name("json"), &d, 0);
    }
}

static void test_only_what_is_asked(void) {
    static const char text[] =
        "{\"bad\": nope, \"list\": [01, 2x, \"\\q\", 7],\n"
        " \"in\": {\"no\": 1e, \"name\": \"wanted\", \"nor\": \"\\ud800\"},\n"
        " \"port\": 80, \"far\":\n   1e9999, \"esc\": \"a\\tb\"}";
    cf_error    err = CF_ERROR_INIT;
    cf_lazy*    z   = open_text(cf_codec_by_name("json"), text, &err);
    cf_lazy_ref root, at, in;
    cf_value    v;

    check(z != NULL, "malformed values are no reason to refuse the structure");
    root = cf_lazy_root(z);
    check(cf_lazy_count(root) == 6 && cf_lazy_kind(root) == CF_DOM_TABLE,
          "six members");
    check(cf_lazy_member(root, "port", 4, &at) && cf_lazy_value(at, &v, &err) &&
              v.type == CF_TYPE_INT && v.u.i == 80,
          "a number");
    check(cf_lazy_member(root, "in", 2, &in) && cf_lazy_member(in, "name", 4, &at) &&
              cf_lazy_value(at, &v, &err) && v.type == CF_TYPE_TEXT && v.u.t.n == 6 &&
              v.u.t.p == strstr(text, "wanted"),
          "a text is where it stands in the document");
    check(cf_lazy_member(root, "list", 4, &in) && cf_lazy_count(in) == 4 &&
              cf_lazy_element(in, 3, &at) && cf_lazy_value(at, &v, &err) &&
              v.u.i == 7 && !cf_lazy_next(at, &at) && !cf_lazy_element(in, 4, &at),
          "an element after three that are malformed");
    check(cf_lazy_member(root, "esc", 3, &at) && cf_lazy_value(at, &v, &err) &&
              v.u.t.n == 3 && memcmp(v.u.t.p, "a\tb", 4) == 0,
          "a text with an escape is decoded, and ends in a NUL");

    v.type = CF_TYPE_NULL;
    check(cf_lazy_member(root, "bad", 3, &at) && !cf_lazy_value(at, &v, &err) &&
              v.type == CF_TYPE_NULL && err.where.line == 1 && err.where.col == 9,
          "a malformed one is refused when it is asked for");
    check(cf_lazy_element(in, 1, &at) && !cf_lazy_value(at, &v, &err), "2x");
    has(err.message, "expected ',' or ']'", "in the reader's words");
#if CF_WITH_REAL
    check(cf_lazy_member(root, "far", 3, &at) && !cf_lazy_value(at, &v, &err) &&
              err.where.line == 4 && err.where.col == 4,
          "with its line");
#endif
    check(!cf_lazy_member(root, "nowhere", 7, &at) && !cf_lazy_member(at, "x", 1, &at),
          "what is not there");
    check(!cf_lazy_value(root, &v, &err) && err.code == CF_E_CONVERT,
          "a table is no value");
    cf_lazy_free(z);
}

static void test_names(void) {
    /* Names that a comparison of raw bytes would find in the wrong place. */
    static const char text[] =
        "{\"a\":\"b\",\"\\u0061\":1,\"b\\\\\":2,\"q\\\"\":3,\"\":4}";
    cf_error    err = CF_ERROR_INIT;
    cf_lazy*    z   = open_text(cf_codec_by_name("json"), text, &err);
    cf_lazy_ref r   = cf_lazy_root(z);
    cf_lazy_ref at;
    cf_value    v;
    char        buf[3] = "zz";

    check(!cf_lazy_member(r, "a\":\"b", 5, &at), "a name is not its neighbours");
    check(!cf_lazy_member(r, "b", 1, &at) && !cf_lazy_member(r, "b\\\\", 3, &at) &&
              !cf_lazy_member(r, "q", 1, &at) && !cf_lazy_member(r, "aa", 2, &at),
          "nor a part of itself, nor how it is written");
    check(cf_lazy_member(r, "b\\", 2, &at) && cf_lazy_value(at, &v, &err) && v.u.i == 2,
          "a backslash");
    check(cf_lazy_member(r, "q\"", 2, &at) && cf_lazy_value(at, &v, &err) && v.u.i == 3,
          "a quote");
    check(cf_lazy_member(r, "", 0, &at) && cf_lazy_value(at, &v, &err) && v.u.i == 4,
          "an empty name");
    check(cf_lazy_member(r, "a", 1, &at) && cf_lazy_value(at, &v, &err) &&
              v.type == CF_TYPE_TEXT,
          "the first of a name is found");
    check(cf_lazy_next(at, &at) && cf_lazy_name(at, buf, 1) == 1 && buf[0] == 'z' &&
              cf_lazy_name(at, buf, 2) == 1 && strcmp(buf, "a") == 0,
          "a name is decoded where it fits with its NUL");
    check(cf_lazy_name(r, buf, sizeof buf) == 0, "the document has no name");
    cf_lazy_free(z);
}

/* The room for the index is taken from how dense the document has been: one
   that starts with nothing, and one that is sparse and then dense. */
static void test_density(void) {
    const size_t n = 60000u;
    char*        p = (char*)malloc(n + 64u);
    size_t       k;
    int          sparse;

    if (p == NULL) {
        return;
    }
    for (sparse = 0; sparse < 2; ++sparse) {
        cf_blob     in;
        cf_error    err = CF_ERROR_INIT;
        cf_lazy*    z;
        cf_lazy_ref list;
        cf_lazy_ref at;
        size_t      count = 1;

        (void)memset(p, ' ', n);
        (void)memcpy(p + ((sparse != 0) ? 0u : 19000u), "{\"a\":[", 6);
        p[20001u] = '1';
        for (k = 20002u; k + 2u < n; k += 2u) {
            p[k]      = ',';
            p[k + 1u] = '1';
            ++count;
        }
        (void)memcpy(p + k, "]}", 2);
        cf_blob_mem(&in, p, k + 2u, "dense.json");
        z = cf_lazy_open(cf_codec_by_name("json"), &in, NULL, &err);
        check(cf_lazy_member(cf_lazy_root(z), "a", 1, &list) &&
                  cf_lazy_count(list) == count,
              "every element is there");
        check(cf_lazy_element(list, count - 1u, &at) &&
                  !cf_lazy_element(list, count, &at),
              "and the last is the last");
        cf_lazy_free(z);
    }
    free(p);
}

/* Past the index's first room. */
static void test_large(void) {
    const size_t n = 200000u;
    char*        p = (char*)malloc(n * 16u + 64u);
    size_t       k = 0;
    size_t       i;
    cf_blob      in;
    cf_error     err = CF_ERROR_INIT;
    cf_lazy*     z;
    cf_lazy_ref  r, at;
    cf_value     v;

    if (p == NULL) {
        return;
    }
    k += (size_t)sprintf(p, "{\"list\": [0");
    for (i = 1; i < n; ++i) {
        k += (size_t)sprintf(p + k, ",{\"n\": %lu}", (unsigned long)i);
    }
    k += (size_t)sprintf(p + k, "], \"last\": \"here\"}");
    cf_blob_mem(&in, p, k, "large.json");
    z = cf_lazy_open(cf_codec_by_name("json"), &in, NULL, &err);
    r = cf_lazy_root(z);
    check(cf_lazy_member(r, "last", 4, &at) && cf_lazy_value(at, &v, &err) &&
              v.u.t.p == p + k - 6u,
          "the last of a large document");
    check(cf_lazy_member(r, "list", 4, &r) && cf_lazy_count(r) == n &&
              cf_lazy_element(r, n - 1u, &at) && cf_lazy_member(at, "n", 1, &at) &&
              cf_lazy_value(at, &v, &err) && v.u.i == (cf_i64)n - 1,
          "and the last of its list");
    cf_lazy_free(z);
    free(p);
}

static int try_open(void* ctx, const cf_allocator* a, cf_u64* digest, cf_error* err) {
    cf_blob     in;
    cf_lazy*    z;
    cf_lazy_ref at;
    cf_value    v;
    int         how = CF_OOM_FAILED;

    cf_blob_mem(&in, (const char*)ctx, strlen((const char*)ctx), "sweep.json");
    z = cf_lazy_open(cf_codec_by_name("json"), &in, a, err);
    if (z == NULL) {
        return CF_OOM_FAILED;
    }
    if (!cf_lazy_member(cf_lazy_root(z), "t", 1, &at)) {
        how = CF_OOM_BAD;
    } else if (cf_lazy_value(at, &v, err)) {
        *digest = (cf_u64)v.u.t.n;
        how     = CF_OOM_DONE;
    } else {
        /* no room for the text */
    }
    cf_lazy_free(z);
    return how;
}

static int try_pick(void* ctx, const cf_allocator* a, cf_u64* digest, cf_error* err) {
    cf_blob   in;
    cf_pick   want;
    cf_arena* ar  = cf_arena_new(a, 0);
    int       how = CF_OOM_FAILED;

    if (ar == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no arena");
        return how;
    }
    memset(&want, 0, sizeof want);
    want.path = "t";
    cf_blob_mem(&in, (const char*)ctx, strlen((const char*)ctx), "sweep.json");
    if (cf_lazy_pick(cf_codec_by_name("json"), &in, &want, 1, ar, err)) {
        *digest = (cf_u64)want.value.u.t.n;
        how     = want.found ? CF_OOM_DONE : CF_OOM_BAD;
    }
    cf_arena_free(ar);
    return how;
}

/* cf_lazy_pick: the values asked for, and nothing else is looked at. */
static void test_pick(void) {
    static const char text[] =
        "{\"skip\": {\"a\": [tru, \"]}\\\\\\\"\", 01]}, \"server\": {\"port\": 8080, "
        "\"n\\u0061me\": \"w\\te\"}, \"hosts\": [{\"a.b\": 1}, {\"a.b\": 2, \"z\": "
        "{}}], "
        "\"last\": no, and what follows is no JSON \xff";
    static const char* const paths[] = {"hosts[1][\"a.b\"]", "server.port",
                                        "server.name",       "hosts[1]",
                                        "hosts[7]",          "server.port.x"};
    static const char* const none[]  = {".a",   "a.",  "a..b",  "a[",
                                        "a[x]", "a[1", "a[\"b]"};
    const cf_codec* const    json    = cf_codec_by_name("json");
    static cf_pick           got[6];
    static cf_pick           many[CF_PICK_MAX + 1u];
    cf_error                 err = CF_ERROR_INIT;
    cf_arena*                ar  = cf_arena_new(NULL, 0);
    cf_blob                  in;
    size_t                   i;

    memset(got, 0, sizeof got);
    memset(many, 0, sizeof many);
    for (i = 0; i < 6u; ++i) {
        got[i].path = paths[i];
    }
    cf_blob_mem(&in, text, sizeof text - 1u, "a.json");
    check(cf_lazy_pick(json, &in, got, 6, ar, &err), "five values are picked");
    check(got[0].found && got[0].value.u.i == 2 && got[1].found &&
              got[1].value.u.i == 8080,
          "an element's member and a member's");
    check(got[2].found && got[2].value.u.t.n == 3u &&
              memcmp(got[2].value.u.t.p, "w\te", 3) == 0,
          "a text with an escape, by a name with one");
    check(got[3].found && got[3].kind == CF_DOM_TABLE && got[3].raw_n == 19u &&
              memcmp(got[3].raw, "{\"a.b\": 2, \"z\": {}}", 19) == 0,
          "a table is its bytes");
    check(!got[4].found && !got[5].found, "and what is not there is not found");

    got[0].path = "last";
    check(!cf_lazy_pick(json, &in, got, 1, ar, &err) && err.where.line == 1u,
          "a value that is none is refused when it is asked for");
    got[0].path = "gone";
    check(!cf_lazy_pick(json, &in, got, 1, ar, &err) && err.reason == CF_REASON_SYNTAX,
          "and what is on the way to it");
    for (i = 0; i < sizeof none / sizeof none[0]; ++i) {
        got[0].path = none[i];
        check(!cf_lazy_pick(json, &in, got, 1, ar, &err) && err.code == CF_E_CONVERT,
              "a path that is none");
    }
    check(!cf_lazy_pick(json, &in, many, CF_PICK_MAX + 1u, ar, &err) &&
              err.code == CF_E_CONVERT,
          "too many paths");
    check(!cf_lazy_pick(cf_codec_by_name("json5"), &in, got, 1, ar, &err) &&
              err.code == CF_E_CAPABILITY,
          "another format");
    check(cf_lazy_pick(json, &in, got, 0, ar, &err), "no path is no work");
    cf_arena_free(ar);
}

static void test_sweep(void) {
    static char text[8000];
    size_t      i;
    size_t      n;

    strcpy(text, "{\"l\": [0");
    n = strlen(text);
    for (i = 0; i < 300; ++i) {
        memcpy(text + n, ",1", 2);
        n += 2;
    }
    memcpy(text + n, "], \"t\": \"\\n", 11);
    n += 11;
    memset(text + n, 'x', 5000);
    memcpy(text + n + 5000, "\"}", 3);
    (void)cf_oom_sweep("cf_lazy_open", try_open, text);
    (void)cf_oom_sweep("cf_lazy_pick", try_pick, text);
}

#endif /* CF_WITH_JSON */

#if CF_WITH_CBOR
static void test_cbor(void) {
    static const doc docs[] = {
        DOC("\xa0"),
        DOC("\xa3\x61"
            "a\x01\x61"
            "b\xa1\x61"
            "c\x86\x01\x80\xa0\x61"
            "x\xf5\xf6\x61"
            "a\x20"),
        DOC("\xd9\xd9\xf7\xbf\x7f\x61k\x62"
            "ey\xff\x7f\x61"
            "a\x60\x61z\xff\x62\xc3\xa9\x9f\xfb\x3f\xf8\x00\x00\x00\x00\x00\x00"
            "\xf9\x7c\x00\xc0\x61t\xc1\x1a\x00\x01\x00\x00\xff\xff"),
        /* bytes, a tag no reader reads, undefined: only when asked for */
        DOC("\xa4\x61p\x18\x50\x61q\x42\x00\xff\x61r\xc2\x5f\x41\x00\xff\x61s\xf7")};
    cf_blob     in;
    cf_error    err = CF_ERROR_INIT;
    cf_lazy*    z;
    cf_lazy_ref at;
    cf_value    v;
    size_t      i;

    for (i = 0; i < sizeof docs / sizeof docs[0]; ++i) {
        hold(cf_codec_by_name("cbor"), &docs[i], ROUNDS);
    }
    cf_blob_mem(&in, docs[3].p, docs[3].n, "a.cbor");
    z = cf_lazy_open(cf_codec_by_name("cbor"), &in, NULL, &err);
    check(z != NULL && cf_lazy_member(cf_lazy_root(z), "p", 1, &at) &&
              cf_lazy_value(at, &v, &err) && v.u.i == 80,
          "CBOR: a number beside what no configuration holds");
    check(cf_lazy_member(cf_lazy_root(z), "q", 1, &at) && !cf_lazy_value(at, &v, &err),
          "which is refused when it is asked for");
    has(err.message, "a byte string", "in the reader's words");
    cf_lazy_free(z);
}
#endif

static void test_refused(void) {
    static const char text[] = "a = 1\n";
    cf_blob           in;
    cf_error          err = CF_ERROR_INIT;
    cf_lazy_ref       r   = cf_lazy_root(NULL);
    cf_value          v;

    cf_blob_mem(&in, text, strlen(text), "a.x");
    check(cf_lazy_open(cf_codec_by_name("toml"), &in, NULL, &err) == NULL &&
              err.code == CF_E_CAPABILITY,
          "the other formats refuse");
    has(err.message, "lazy reading is for JSON and CBOR", "and say for what it is");
    check(cf_lazy_open(NULL, &in, NULL, &err) == NULL, "no codec");
    check(cf_lazy_count(r) == 0 && cf_lazy_kind(r) == CF_DOM_SCALAR &&
              cf_lazy_name(r, NULL, 0) == 0 && !cf_lazy_next(r, &r) &&
              !cf_lazy_element(r, 0, &r) && !cf_lazy_member(r, "a", 1, &r) &&
              !cf_lazy_value(r, &v, &err),
          "no place has nothing in it");
    cf_lazy_free(NULL);
}

int main(void) {
#if CF_WITH_JSON
    test_json();
    test_depth();
    test_only_what_is_asked();
    test_names();
    test_density();
    test_large();
    test_pick();
    test_sweep();
#endif
#if CF_WITH_CBOR
    test_cbor();
#endif
    test_refused();
    return cf_test_done();
}

#elif CF_WITH_LAZY

int main(void) { /* no tree to hold it to, or nothing to read */
    check(cf_lazy_count(cf_lazy_root(NULL)) == 0, "no place has nothing in it");
    (void)has;
    return cf_test_done();
}

#else

int main(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_blob     in;
    cf_lazy_ref r = cf_lazy_root(NULL);
    cf_value    v;

    cf_blob_mem(&in, "{}", 2, "a.json");
    check(cf_lazy_open(cf_codec_by_name("json"), &in, NULL, &err) == NULL &&
              err.code == CF_E_CAPABILITY,
          "a lazy read is refused in this build");
    has(err.message, "CF_WITH_LAZY", "naming the option");
    check(cf_lazy_count(r) == 0 && cf_lazy_kind(r) == CF_DOM_SCALAR &&
              cf_lazy_name(r, NULL, 0) == 0 && !cf_lazy_next(r, &r) &&
              !cf_lazy_element(r, 0, &r) && !cf_lazy_member(r, "a", 1, &r) &&
              !cf_lazy_value(r, &v, &err),
          "and no place has nothing in it");
    cf_lazy_free(NULL);
    return cf_test_done();
}

#endif
