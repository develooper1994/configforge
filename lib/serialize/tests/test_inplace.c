/* X-17, D-149: a string that the document holds as it is goes to the sink where it
   lies, and one with an escape does not; both are the same value as ever. A sink that
   does not say that it takes them so is handed copies that end with a NUL. */
#include "configforge/cf_serialize.h"
#include "cf_test.h"

#include <string.h>
#include <stdlib.h>

typedef struct seen {
    const char* from; /* the document */
    const char* to;
    const char* want; /* the string that every scalar has to be */
    size_t      n;
    unsigned    texts;
    unsigned    inside;
    unsigned    names; /* names that lie in the document */
    unsigned    wrong;
    cf_bool     ended; /* a NUL is to be after each */
    char        room[2048];
    double      work[2048];
    size_t      used;
} seen;

static cf_bool lies(const seen* s, const char* p, size_t n) {
    return (p != NULL && p >= s->from && p + n <= s->to) ? CF_TRUE : CF_FALSE;
}

static cf_bool in_open(void* ctx, const char* name, size_t n) {
    (void)ctx;
    (void)name;
    (void)n;
    return CF_TRUE;
}

static cf_bool in_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* at) {
    seen* s = (seen*)ctx;

    (void)textual;
    (void)at;
    if (v->type != CF_TYPE_TEXT) {
        ++s->wrong;
        return CF_TRUE;
    }
    ++s->texts;
    s->inside += lies(s, v->u.t.p, v->u.t.n) ? 1u : 0u;
    s->names += (n != 0u && lies(s, name, n)) ? 1u : 0u;
    s->wrong +=
        (v->u.t.n != s->n || (s->n != 0u && memcmp(v->u.t.p, s->want, s->n) != 0)) ? 1u
                                                                                   : 0u;
    s->wrong += (s->ended && v->u.t.p[v->u.t.n] != '\0') ? 1u : 0u;
    return CF_TRUE;
}

static cf_bool in_end(void* ctx) {
    (void)ctx;
    return CF_TRUE;
}

static char* in_text(void* ctx, size_t n) {
    seen* s = (seen*)ctx;
    return (n <= sizeof s->room) ? s->room : NULL;
}

static void* in_work(void* ctx, size_t n) {
    seen*  s    = (seen*)ctx;
    size_t need = (n + sizeof s->work[0] - 1u) / sizeof s->work[0];
    void*  p    = &s->work[s->used];

    if (need > sizeof s->work / sizeof s->work[0] - s->used) {
        return NULL;
    }
    s->used += need;
    return p;
}

/* `head`, `body`, `tail` as a document of `format`, whose one string is `want`. */
static void one_as(const char* format, const char* head, const char* body, size_t nbody,
                   const char* tail, const char* want, size_t nwant, cf_bool inside,
                   cf_bool lent) {
    static seen     s;
    const cf_codec* c     = cf_codec_by_name(format);
    size_t          nhead = strlen(head);
    size_t          ntail = strlen(tail);
    size_t          n     = nhead + nbody + ntail;
    char*           doc;
    cf_blob         blob;
    cf_doc_sink     sink;
    cf_error        err = CF_ERROR_INIT;
    cf_bool         ok;

    if (c == NULL || !cf_codec_can_read(c)) {
        return; /* not in this build */
    }
    /* its own block, so that a read past the end is seen */
    doc = (char*)malloc(n);
    if (doc == NULL) {
        check(0, "memory");
        return;
    }
    memcpy(doc, head, nhead);
    memcpy(doc + nhead, body, nbody);
    memcpy(doc + nhead + nbody, tail, ntail);
    memset(&s, 0, sizeof s);
    s.from  = doc;
    s.to    = doc + n;
    s.want  = want;
    s.n     = nwant;
    s.ended = lent ? CF_FALSE : CF_TRUE;
    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = in_open;
    sink.begin_array  = in_open;
    sink.scalar       = in_scalar;
    sink.end          = in_end;
    sink.ctx          = &s;
    sink.reserve_text = in_text;
    sink.reserve_work = in_work;
    sink.numbers      = lent ? CF_SINK_TEXT_LENT : 0u;
    cf_blob_mem(&blob, doc, n, format);
    ok = cf_codec_decode(c, &blob, &sink, &err);
    check(ok, ok ? format : err.message);
    check(s.texts == 1u && s.wrong == 0u, format);
    /* YAML's reader gathers every scalar: handing one over saved it one instruction
       in a hundred. */
    check(strcmp(format, "yaml") == 0 || (s.inside == 1u) == (inside != CF_FALSE),
          format);
    if (strcmp(format, "json") == 0 || strcmp(format, "json5") == 0) {
        check(s.names == (lent ? 1u : 0u), "and so does a name");
    }
    free(doc);
}

/* For a sink that takes a text where it lies and, of the readers that end one with a
   NUL for any other, for one that does not say so. */
static void one(const char* format, const char* head, const char* body, size_t nbody,
                const char* tail, const char* want, size_t nwant, cf_bool inside) {
    one_as(format, head, body, nbody, tail, want, nwant, inside, CF_TRUE);
    if (strcmp(format, "json") == 0 || strcmp(format, "json5") == 0 ||
        strcmp(format, "toml") == 0) {
        one_as(format, head, body, nbody, tail, want, nwant, CF_FALSE, CF_FALSE);
    }
}

/* Strings of every length to 300, as they are and with an escape at the end. */
static void test_lengths(void) {
    static const struct {
        const char* format;
        const char* head;
        const char* tail;
        const char* escape; /* NULL when it has none */
    } way[] = {{"json", "{\"k\": \"", "\"}", "\\n"},
               {"json5", "{\"k\": '", "'}", "\\n"},
               {"toml", "k = \"", "\"\n", "\\n"},
               {"toml", "k = '", "'", NULL},
               {"toml", "k = \"\"\"", "\"\"\"", "\\n"},
               {"toml", "k = \"\"\"\n", "\"\"\"\n", "\\n"},
               {"toml", "k = '''\r\n", "'''\n", NULL},
               {"yaml", "k: \"", "\"\n", "\\n"},
               {"yaml", "k: '", "'\n", NULL},
               {"hcl", "k = \"", "\"\n", "\\n"},
               {"hocon", "k = \"", "\"\n", "\\n"},
               {"kdl", "k \"", "\"\n", "\\n"}};
    /* a letter of two bytes among them */
    static const char abc[] = "abcdefg hij\xc3\xa9klmnop qrstuvwxyz";
    static char       text[320];
    static char       with[320];
    size_t            n, w;

    for (n = 0; n <= 300u; ++n) {
        size_t k = 0;
        while (k < n) {
            const char c = abc[k % (sizeof abc - 1u)];
            if ((unsigned char)c == 0xc3u && k + 1u == n) {
                text[k++] = 'x';
            } else {
                text[k++] = c;
            }
        }
        if (n > 0u && text[n - 1u] == ' ') {
            text[n - 1u] = 'y';
        }
        memcpy(with, text, n);
        for (w = 0; w < sizeof way / sizeof way[0]; ++w) {
            one(way[w].format, way[w].head, text, n, way[w].tail, text, n, CF_TRUE);
            if (way[w].escape != NULL) {
                memcpy(with + n, way[w].escape, 2u);
                text[n] = '\n';
                one(way[w].format, way[w].head, with, n + 2u, way[w].tail, text, n + 1u,
                    CF_FALSE);
            }
        }
    }
}

/* What is longer in the document than it is, without a backslash or with one. */
static void test_shrinks(void) {
    one("toml", "k = \"\"\"", "a\r\nb", 4u, "\"\"\"\n", "a\nb", 3u, CF_FALSE);
    one("toml", "k = \"\"\"", "a\nb", 3u, "\"\"\"\n", "a\nb", 3u, CF_TRUE);
    one("toml", "k = \"\"\"", "a\\\n   b", 7u, "\"\"\"\n", "ab", 2u, CF_FALSE);
    one("toml", "k = \"\"\"", "a\"\"", 3u, "\"\"\"\n", "a\"\"", 3u, CF_TRUE);
    one("toml", "k = '", "a\\nb", 4u, "'\n", "a\\nb", 4u, CF_TRUE);
    one("yaml", "k: '", "a''b", 4u, "'\n", "a'b", 3u, CF_FALSE);
    one("yaml", "k: '", "''", 2u, "'\n", "'", 1u, CF_FALSE);
    one("yaml", "k: '", "a\n  b", 5u, "'\n", "a b", 3u, CF_FALSE);
    one("yaml", "k: \"", "a'b", 3u, "\"\n", "a'b", 3u, CF_TRUE);
    one("json5", "{\"k\": \"", "a\\\nb", 4u, "\"}", "ab", 2u, CF_FALSE);
    one("json5", "{\"k\": \"", "it's", 4u, "\"}", "it's", 4u, CF_TRUE);
    one("json", "{\"k\": \"",
        "a\x7F"
        "b",
        3u, "\"}",
        "a\x7F"
        "b",
        3u, CF_TRUE);
}

/* A run of letters is checked at once: a mistake in it is still found, and named where
   it is, whatever comes before it. */
static void test_mistakes(void) {
    static const char* const bad[] = {
        "\xff", "\xc3", "\xc3(", "\xed\xa0\x80", "\xf0\x9f\x98", "\xc0\xaf", "\x80"};
    static const char* const lead[] = {"", "ab", "\xc3\xa9",
                                       "\xc3\xa9 ab \xe2\x9c\x93 abcdef "};
    static char              doc[128];
    static seen              s;
    const cf_codec*          c = cf_codec_by_name("toml");
    size_t                   i, k;

    for (i = 0; c != NULL && i < sizeof bad / sizeof bad[0]; ++i) {
        for (k = 0; k < sizeof lead / sizeof lead[0]; ++k) {
            cf_blob     blob;
            cf_doc_sink sink;
            cf_error    err = CF_ERROR_INIT;

            strcpy(doc, "k = \"");
            strcat(doc, lead[k]);
            strcat(doc, bad[i]);
            strcat(doc, " and more\"\n");
            memset(&s, 0, sizeof s);
            memset(&sink, 0, sizeof sink);
            sink.size        = sizeof sink;
            sink.begin_table = in_open;
            sink.begin_array = in_open;
            sink.scalar      = in_scalar;
            sink.end         = in_end;
            sink.ctx         = &s;
            cf_blob_mem(&blob, doc, strlen(doc), "toml");
            check(!cf_codec_decode(c, &blob, &sink, &err), "not UTF-8");
            check(err.offset == 5u + strlen(lead[k]), "and where");
        }
    }
}

int main(void) {
    test_mistakes();
    test_lengths();
    test_shrinks();
    return cf_test_done();
}
