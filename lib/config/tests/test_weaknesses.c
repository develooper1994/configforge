/*
 * test_weaknesses.c - the weaknesses other parsers had, tried on this one.
 *
 * One function for each row of docs/compliance/known-weaknesses.md that is
 * held, kw_<row>_<slug>, named in the row; gate.weaknesses checks both
 * directions (D-135). A document is read from a block of exactly its own
 * size, with no NUL after it, so that a sanitizer sees one byte too many.
 */

#include <configforge/cf_alloc.h>
#include <configforge/cf_serialize.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_test.h"

/* What one read left behind. */
typedef struct kw_result {
    cf_bool  ok;
    int      reason;
    int      scalars;
    int      depth;     /* now */
    int      max_depth; /* the deepest */
    cf_value last;      /* the last scalar; its text is in `text` */
    char     text[64];
    size_t   text_n;
    size_t   used; /* bytes of the arena */
    cf_error err;
} kw_result;

typedef struct kw_state {
    kw_result* r;
    cf_arena*  ar;
} kw_state;

static cf_bool kw_begin(void* ctx, const char* name, size_t n) {
    kw_result* r = ((kw_state*)ctx)->r;

    (void)name;
    (void)n;
    if (++r->depth > r->max_depth) {
        r->max_depth = r->depth;
    }
    return CF_TRUE;
}

static cf_bool kw_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* at) {
    kw_result* r = ((kw_state*)ctx)->r;

    (void)name;
    (void)n;
    (void)textual;
    (void)at;
    r->scalars++;
    r->last   = *v;
    r->text_n = 0;
    if (v->type == CF_TYPE_TEXT) {
        r->text_n = v->u.t.n;
        memcpy(r->text, v->u.t.p,
               v->u.t.n < sizeof r->text ? v->u.t.n : sizeof r->text);
    }
    return CF_TRUE;
}

static cf_bool kw_end(void* ctx) {
    ((kw_state*)ctx)->r->depth--;
    return CF_TRUE;
}

static char* kw_text(void* ctx, size_t n) {
    return (char*)cf_arena_alloc(((kw_state*)ctx)->ar, n);
}

static void* kw_work(void* ctx, size_t n) {
    return cf_arena_alloc(((kw_state*)ctx)->ar, n);
}

/* Reads the n bytes at `doc` as `format`. CF_FALSE when the build has no
   such reader, and then there is nothing to check. */
static cf_bool kw_read(kw_result* r, const char* format, const char* doc, size_t n) {
    const cf_codec* codec = cf_codec_by_name(format);
    char*           exact;
    cf_blob         b;
    cf_doc_sink     sink;
    kw_state        st;

    memset(r, 0, sizeof *r);
    r->err.size = sizeof r->err;
    cf_error_clear(&r->err);
    if (codec == NULL) {
        return CF_FALSE;
    }
    exact = (char*)malloc(n != 0 ? n : 1u);
    st.r  = r;
    st.ar = cf_arena_new(NULL, 0);
    if (exact == NULL || st.ar == NULL) {
        check(0, "memory for the document");
        free(exact);
        cf_arena_free(st.ar);
        return CF_FALSE;
    }
    if (n != 0) {
        memcpy(exact, doc, n);
    }
    cf_blob_mem(&b, exact, n, "kw");
    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof(cf_doc_sink);
    sink.begin_table  = kw_begin;
    sink.begin_array  = kw_begin;
    sink.scalar       = kw_scalar;
    sink.end          = kw_end;
    sink.ctx          = &st;
    sink.reserve_text = kw_text;
    sink.reserve_work = kw_work;
    r->ok             = cf_codec_decode(codec, &b, &sink, &r->err);
    r->reason         = r->err.reason;
    r->used           = cf_arena_used(st.ar);
    cf_arena_free(st.ar);
    free(exact);
    return CF_TRUE;
}

static void kw_say(const kw_result* r, const char* what) {
    printf("  %s: ok=%d reason=%d \"%s\"\n", what, (int)r->ok, r->reason,
           r->err.message);
}

#define KW_ANY (-1)

static cf_bool kw_foreign_yaml(void) {
#if (defined(CF_YAML_LIBYAML) && CF_YAML_LIBYAML) ||                                   \
    (defined(CF_YAML_LIBFYAML) && CF_YAML_LIBFYAML)
    return CF_TRUE;
#else
    return CF_FALSE;
#endif
}

/* The document is refused, for this reason (KW_ANY: for one of them). A
   YAML parser that is not the built-in one words its refusals itself. */
static void kw_refused(const char* format, const char* doc, size_t n, int reason,
                       const char* what) {
    static kw_result r;

    if (kw_read(&r, format, doc, n)) {
        cf_bool fits = !r.ok && r.reason != CF_REASON_NONE &&
                       (reason == KW_ANY || r.reason == reason ||
                        (kw_foreign_yaml() && strcmp(format, "yaml") == 0));

        check(fits, what);
        if (!fits) {
            kw_say(&r, what);
        }
        cf_error_clear(&r.err);
    }
}

/* A document built a piece at a time; no case needs more than this. */
enum { KW_DOC_MAX = 2 * 1024 * 1024 };
static char   g_doc[KW_DOC_MAX];
static size_t g_n;

static void doc_new(void) {
    g_n = 0;
}

static void doc_bytes(const char* p, size_t n) {
    if (n > sizeof g_doc - g_n) {
        check(0, "the document fits the test's buffer");
        return;
    }
    memcpy(g_doc + g_n, p, n);
    g_n += n;
}

static void doc_put(const char* text) {
    doc_bytes(text, strlen(text));
}

static void doc_rep(const char* text, size_t times) {
    size_t i;

    for (i = 0; i < times; ++i) {
        doc_put(text);
    }
}

static void doc_refused(const char* format, int reason, const char* what) {
    kw_refused(format, g_doc, g_n, reason, what);
}

/* The document is read. The result is good until the next read; with no
   such reader, `last` is null and `ok` is false. */
static const kw_result* kw_accepted(const char* format, const char* doc, size_t n,
                                    const char* what) {
    static kw_result r;

    if (kw_read(&r, format, doc, n)) {
        check(r.ok && r.depth == 0, what);
        if (!r.ok) {
            kw_say(&r, what);
        }
        cf_error_clear(&r.err);
    }
    return &r;
}

static const kw_result* doc_accepted(const char* format, const char* what) {
    return kw_accepted(format, g_doc, g_n, what);
}

#define KW_REFUSED(format, literal, reason, what)                                      \
    kw_refused(format, literal, sizeof(literal) - 1u, reason, what)
#define KW_ACCEPTED(format, literal, what)                                             \
    kw_accepted(format, literal, sizeof(literal) - 1u, what)

/* Every beginning of a document is refused but the whole: each is a block
   of its own size, so one byte too many is a sanitizer's report. */
static void kw_cuts(const char* format, const char* doc, size_t n, const char* what) {
    static kw_result r;
    size_t           i;
    int              read = 0;

    (void)kw_accepted(format, doc, n, what);
    for (i = 0; i < n; ++i) {
        if (!kw_read(&r, format, doc, i)) {
            return;
        }
        read += r.ok ? 1 : 0;
        cf_error_clear(&r.err);
    }
    check(read == 0, what);
}

/* Two spellings of the same size, one of them another reader's worst case:
   it takes less than ten times the memory. (Time is not measured: a
   quadratic reader makes this program run for minutes.) */
static void kw_cost(const char* format, size_t worst, size_t plain, const char* what) {
    check(worst < 10u * (plain + 4096u), what);
    if (worst >= 10u * (plain + 4096u)) {
        printf("  %s: %lu bytes against %lu\n", format, (unsigned long)worst,
               (unsigned long)plain);
    }
}

/* 4096 names of 24 letters: all of one value under h * times + c when
   `collide`, and told apart by the same letters otherwise. */
static void kw_names(int times, cf_bool collide, const char* before, const char* after,
                     const char* between) {
    int i, k;

    for (i = 0; i < 4096; ++i) {
        char name[25];

        for (k = 0; k < 12; ++k) {
            int bit = (i >> k) & 1;

            name[2 * k]     = (char)('a' + 2 * bit);
            name[2 * k + 1] = (char)('0' + (collide ? 2 * times * (1 - bit) : bit));
        }
        name[24] = '\0';
        doc_put(i == 0 ? "" : between);
        doc_put(before);
        doc_put(name);
        doc_put(after);
    }
}

static void kw_collisions(const char* format, int times, const char* open,
                          const char* before, const char* after, const char* between,
                          const char* close, const char* what) {
    size_t used[2];
    int    k;

    for (k = 0; k < 2; ++k) {
        const kw_result* r;

        doc_new();
        doc_put(open);
        kw_names(times, k == 0, before, after, between);
        doc_put(close);
        r       = doc_accepted(format, what);
        used[k] = r->used;
        if (r->ok) {
            check(r->scalars == 4096, what);
        }
    }
    kw_cost(format, used[0], used[1], what);
}

/* And in the key space, where every reader's names end. */
static void kw_key_space(int times, const char* what) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b;
    cf_config*  c;

    if (cf_codec_by_name("json") == NULL) {
        return;
    }
    doc_new();
    doc_put("{");
    kw_names(times, CF_TRUE, "\"", "\":1", ",");
    doc_put("}");
    b = cf_build(NULL);
    cf_builder_document(b, "kw", CF_RANK_USER_FILE, g_doc, g_n, "json", 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, what);
    if (c == NULL) {
        printf("  %s\n", err.message);
    }
    cf_config_free(c);
    cf_error_clear(&err);
}

/* `open` a hundred thousand times: refused for its depth, on a stack that
   stays small. */
static void kw_deep(const char* format, const char* before, const char* open,
                    const char* what) {
    doc_new();
    doc_put(before);
    doc_rep(open, 100000u);
    doc_refused(format, CF_REASON_DEPTH, what);
}

/* ---- libyaml ---- */

static void kw_01_libyaml_tag(void) {
    doc_new();
    doc_put("a: !<");
    doc_rep("%41", 100000u);
    doc_put("> b\n");
    doc_refused("yaml", KW_ANY, "KW-01: a tag of 100000 escapes");
    doc_new();
    doc_put("a: !!");
    doc_rep("%41", 100000u);
    doc_put(" b\n");
    doc_refused("yaml", KW_ANY, "KW-01: a short tag of 100000 escapes");
    KW_REFUSED("yaml", "a: !<%4", KW_ANY, "KW-01: an escape cut short");
}

static void kw_02_libyaml_wrap(void) {
    KW_REFUSED("yaml", "a: 1\n\"x\n y\"\n", CF_REASON_SYNTAX,
               "KW-02: a wrapped quoted scalar where a key is due");
    KW_REFUSED("yaml", "a: 1\nx\n y\n", CF_REASON_SYNTAX,
               "KW-02: a wrapped plain scalar where a key is due");
}

static void kw_03_libyaml_indentless(void) {
    char pad[200];
    int  i;

    memset(pad, ' ', sizeof pad);
    doc_new();
    doc_put("a:\n");
    for (i = 0; i < 90; ++i) {
        doc_bytes(pad, (size_t)i * 2u);
        doc_put("- k:\n");
    }
    doc_bytes(pad, 180);
    doc_put("v: 1\n");
    doc_refused("yaml", CF_REASON_DEPTH, "KW-03: sequences with no indent count");
}

static void kw_04_libyaml_linear(void) {
    char   line[64];
    size_t used[2];
    int    i, k;

    for (k = 0; k < 2; ++k) {
        doc_new();
        doc_put("l:\n");
        for (i = 0; i < 20000 * (k + 1); ++i) {
            sprintf(line, "- &a%05d v\n", i);
            doc_put(line);
        }
        used[k] = doc_accepted("yaml", "KW-04: anchors by the thousand")->used;
    }
    check(used[1] < 4u * used[0] + 1u, "KW-04: twice the anchors, twice the memory");
    doc_new();
    for (i = 0; i < 20000; ++i) {
        sprintf(line, "%%TAG !h%d! x%d:\n", i, i);
        doc_put(line);
    }
    doc_put("---\na: 1\n");
    if (kw_foreign_yaml()) {
        /* libyaml and libfyaml keep them all; that must not take long. */
        (void)doc_accepted("yaml", "KW-04: 20000 %TAG lines, kept");
    } else {
        doc_refused("yaml", KW_ANY, "KW-04: 20000 %TAG lines");
    }
}

/* ---- PyYAML ---- */

static void kw_05_pyyaml_objects(void) {
    KW_REFUSED("yaml", "a: !!python/object/apply:os.system [\"true\"]\n",
               CF_REASON_UNSUPPORTED, "KW-05: a python/object tag on a sequence");
    KW_REFUSED("yaml",
               "a: !!python/object/new:tuple\n- !!python/name:eval\n- [ \"RCE\" ]\n",
               CF_REASON_UNSUPPORTED, "KW-05: a tuple of a function");
    KW_REFUSED("yaml", "a: !!python/name:eval x\n", CF_REASON_UNSUPPORTED,
               "KW-05: a python/name tag on a scalar");
}

static void kw_06_pyyaml_nesting(void) {
    size_t i;

    kw_deep("yaml", "a: ", "[", "KW-06: 100000 flow sequences");
    doc_new();
    for (i = 0; i < 700; ++i) {
        doc_rep("-  ", i);
        doc_put("\n");
    }
    doc_refused("yaml", KW_ANY, "KW-06: 700 lines of ever more dashes");
}

static void kw_07_pyyaml_scalars(void) {
    const kw_result* r;

    r = KW_ACCEPTED("yaml", "a: 0x_\n", "KW-07: 0x_ is read");
    check(!r->ok || r->last.type == CF_TYPE_TEXT, "KW-07: 0x_ is text");
    r = KW_ACCEPTED("yaml", "a: ._\n", "KW-07: ._ is read");
    check(!r->ok || r->last.type == CF_TYPE_TEXT, "KW-07: ._ is text");
    KW_ACCEPTED("yaml", "d: 0000-00-00\n", "KW-07: a date that is none is text");
    KW_ACCEPTED("yaml", "a:\n- =\n", "KW-07: the value key is text");
    KW_REFUSED("yaml", "a: !!float\n", KW_ANY, "KW-07: a float with no text");
    KW_REFUSED("yaml", "a: !!int 'x'\n", KW_ANY, "KW-07: an int that is none");
    KW_REFUSED("yaml", "a: !!timestamp 'invalid'\n", KW_ANY, "KW-07: a timestamp tag");
}

static void kw_08_pyyaml_base60(void) {
    const kw_result* r;

    doc_new();
    doc_put("a: 1");
    doc_rep(":1", 100000u);
    doc_put("\n");
    r = doc_accepted("yaml", "KW-08: 100001 sexagesimal digits are read");
    check(!r->ok || (r->last.type == CF_TYPE_TEXT && r->text_n == 200001u),
          "KW-08: as text, YAML 1.2 having no base 60");
}

/* ---- SnakeYAML ---- */

static void kw_laughs(const char* what) {
    int i, k;

    doc_new();
    doc_put("a: &a [x,x,x,x,x,x,x,x,x]\n");
    for (i = 1; i < 26; ++i) {
        char line[96];
        char one[4] = "*a,";

        one[1] = (char)('a' + i - 1);
        sprintf(line, "%c: &%c [", 'a' + i, 'a' + i);
        doc_put(line);
        for (k = 0; k < 8; ++k) {
            doc_put(one);
        }
        one[2] = ']';
        doc_put(one);
        doc_put("\n");
    }
    doc_refused("yaml", CF_REASON_BUDGET, what);
}

static void kw_09_snakeyaml_laughs(void) {
    kw_laughs("KW-09: a billion laughs");
}

static void kw_10_snakeyaml_nesting(void) {
    kw_deep("yaml", "a: ", "[", "KW-10: 100000 sequences");
    kw_deep("yaml", "a: ", "{a: ", "KW-10: 100000 mappings");
    kw_deep("yaml", "a:\n", "- ", "KW-10: 100000 dashes on a line");
}

static void kw_11_snakeyaml_types(void) {
    KW_REFUSED("yaml", "payload: !!javax.script.ScriptEngineManager []\n",
               CF_REASON_UNSUPPORTED, "KW-11: a Java type on a sequence");
    KW_REFUSED("yaml", "payload: !!javax.script.ScriptEngineManager {}\n",
               CF_REASON_UNSUPPORTED, "KW-11: a Java type on a mapping");
}

/* ---- yaml-cpp ---- */

static void kw_12_yamlcpp_nesting(void) {
    kw_deep("yaml", "a: ", "[a: ", "KW-12: sequences of one pair");
    doc_new();
    doc_put("a: ");
    doc_rep("{", 100000u);
    doc_refused("yaml", KW_ANY, "KW-12: 100000 braces");
    doc_new();
    doc_rep("? ", 100000u);
    doc_refused("yaml", KW_ANY, "KW-12: 100000 explicit keys");
}

static void kw_13_yamlcpp_assert(void) {
    KW_REFUSED("yaml", "!2", KW_ANY, "KW-13: a tag and no more");
    KW_REFUSED("yaml", "!", KW_ANY, "KW-13: a mark and no more");
    KW_REFUSED("yaml", "a: [&b", KW_ANY, "KW-13: an anchor and no more");
}

static void kw_14_yamlcpp_hang(void) {
    KW_REFUSED("yaml", "a: [:", KW_ANY, "KW-14: [:");
    KW_REFUSED("yaml", "a: {:", KW_ANY, "KW-14: {:");
    KW_REFUSED("yaml", "a: {:]", KW_ANY, "KW-14: {:]");
    KW_REFUSED("yaml", "a: {# ke\ny{:", KW_ANY, "KW-14: a comment in a brace");
}

static void kw_15_yamlcpp_regex(void) {
    doc_new();
    doc_put("a: ");
    doc_rep("{:", 50000u);
    doc_refused("yaml", KW_ANY, "KW-15: 50000 times {:");
    doc_new();
    doc_put("a: \"");
    doc_rep("\\x", 50000u);
    doc_refused("yaml", KW_ANY, "KW-15: 50000 broken escapes");
}

static void kw_16_yamlcpp_indent(void) {
    KW_REFUSED("yaml", "!\n: |\nb\n>\n|\n !\n>", KW_ANY,
               "KW-16: block scalars that undo each other's indent");
}

/* ---- rapidyaml ---- */

static void kw_17_rapidyaml_annotations(void) {
    KW_REFUSED("yaml", "a: [&a &b &c x]\n", KW_ANY, "KW-17: three anchors on a node");
    KW_REFUSED("yaml", "a: [!a !b !c x]\n", KW_ANY, "KW-17: three tags on a node");
    KW_REFUSED("yaml", "a:\n  !a\n  !b\n  !c\n", KW_ANY, "KW-17: a tag a line");
}

static void kw_18_rapidyaml_aliases(void) {
    char line[64];
    int  i;

    doc_new();
    doc_put("l0: &l0 [x,x]\n");
    for (i = 1; i <= 30; ++i) {
        sprintf(line, "l%d: &l%d [*l%d,*l%d]\n", i, i, i - 1, i - 1);
        doc_put(line);
    }
    doc_refused("yaml", KW_ANY, "KW-18: aliases that double thirty times");
}

static void kw_19_rapidyaml_cycles(void) {
    KW_REFUSED("yaml", "a: &x\n- *x\n", KW_ANY, "KW-19: a sequence that holds itself");
    KW_REFUSED("yaml", "a: &x {b: *x}\n", KW_ANY, "KW-19: a mapping that holds itself");
}

static void kw_20_rapidyaml_flow(void) {
    const kw_result* r;

    doc_new();
    doc_put("a: [");
    doc_rep("15,", 100000u);
    doc_put("15]\n");
    r = doc_accepted("yaml", "KW-20: 100001 numbers on one line");
    check(!r->ok || r->scalars == 100001, "KW-20: and every one arrives");
}

static void kw_21_rapidyaml_odd(void) {
    KW_ACCEPTED("yaml", "l:\n- 'a': 1\n  b: 2\n", "KW-21: a mapping in a sequence");
    KW_REFUSED("yaml", "a: *", KW_ANY, "KW-21: an alias with no name");
    KW_REFUSED("yaml", "a: *b\n", KW_ANY, "KW-21: an alias with no anchor");
    KW_ACCEPTED("yaml", "A:\n  - 1\n  - 4\nB:\n  - 2\n  - 3\n  ",
                "KW-21: blanks after the last line");
    KW_ACCEPTED("yaml", "? a\n? b\n", "KW-21: explicit keys with no value");
}

/* ---- RapidJSON ---- */

static void kw_22_rapidjson_exponent(void) {
#if CF_WITH_REAL
    const kw_result* r;

    KW_REFUSED("json", "{\"a\":[1e-00011111111111]}", CF_REASON_NUMBER_RANGE,
               "KW-22: an exponent far below zero");
    KW_REFUSED("json", "{\"a\":12222222228222222221e-3022222222223}",
               CF_REASON_NUMBER_RANGE, "KW-22: an exponent past 32 bits");
    KW_REFUSED("json", "{\"a\":1e99999999999999999999}", CF_REASON_NUMBER_RANGE,
               "KW-22: an exponent past 64 bits");
    KW_REFUSED("json", "{\"a\":01e1}", CF_REASON_NUMBER, "KW-22: a leading zero");
    r = KW_ACCEPTED("json", "{\"a\":0e99999999999999999999}", "KW-22: a zero");
    check(!r->ok || r->last.u.r == 0.0, "KW-22: is zero at any scale");
    doc_new();
    doc_put("{\"a\":0.");
    doc_rep("0", 1000000u);
    doc_put("1e1000001}");
    r = doc_accepted("json", "KW-22: a million zeros and an exponent to match");
    check(!r->ok || r->last.u.r == 1.0, "KW-22: are one (#323)");
    doc_new();
    doc_put("{\"a\":0.");
    doc_rep("0", 99999u);
    doc_put("1e1000000}");
    doc_refused("json", CF_REASON_NUMBER_RANGE, "KW-22: 1e900000 is not one (#323)");
    doc_new();
    doc_put("{\"a\":1");
    doc_rep("0", 100000u);
    doc_put("e-1000000}");
    doc_refused("json", CF_REASON_NUMBER_RANGE, "KW-22: nor is 1e-900000 (#323)");
#endif
}

#if CF_WITH_REAL
static void kw_real(const char* format, const char* before, const char* number,
                    const char* after, double want, const char* what) {
    const kw_result* r;

    doc_new();
    doc_put(before);
    doc_put(number);
    doc_put(after);
    r = doc_accepted(format, what);
    check(!r->ok || (r->last.type == CF_TYPE_REAL && r->last.u.r == want), what);
}
#endif

static void kw_23_rapidjson_strtod(void) {
#if CF_WITH_REAL
    char long_one[220];

    memset(long_one, '0', sizeof long_one);
    memcpy(long_one, "1.1", 3);
    long_one[195] = '\0';
    kw_real("json", "{\"a\":", long_one, "}", 1.1, "KW-23: 1.1 and 192 zeros");
    KW_ACCEPTED("json", "{\"a\":128.74836467836484838364836483643636483648e-336}",
                "KW-23: a number below the normal range");
#endif
    KW_ACCEPTED("json", "{\"a\":0}", "KW-23: a zero");
}

static void kw_24_rapidjson_nesting(void) {
    kw_deep("json", "{\"a\":", "[", "KW-24: 100000 arrays");
    kw_deep("json", "", "{\"a\":", "KW-24: 100000 objects");
}

static void kw_25_rapidjson_cut(void) {
    static const char doc[] = "{\"CEInnings.notes\":[9,\"b\\n\",{\"a\":true}]}";

    kw_cuts("json", doc, sizeof doc - 1u, "KW-25: every cut is refused");
    KW_REFUSED("json", "\n", CF_REASON_EMPTY, "KW-25: a line end and no more");
}

static void kw_26_rapidjson_utf8(void) {
    KW_REFUSED("json", "{\"k\":\"\xF0\"}", CF_REASON_UTF8,
               "KW-26: a lead byte before the quote");
    KW_REFUSED("json", "{\"k\":\"a\xE2\x82", KW_ANY, "KW-26: a character cut short");
}

static void kw_27_rapidjson_assert(void) {
#if CF_WITH_REAL
    KW_REFUSED("json", "{\"a\":1e-429496728999}", CF_REASON_NUMBER_RANGE,
               "KW-27: ten to the minus 4e11");
#endif
    KW_ACCEPTED("json", "{\"key\":\"due to \\u1234\"}", "KW-27: a \\u past ASCII");
}

/* ---- cJSON ---- */

static void kw_28_cjson_cut(void) {
#if CF_WITH_REAL
    static const char doc[] = "{\"1\":1,\"k\":[-12.5e3,null,\"\\\\\"]}";
#else
    static const char doc[] = "{\"1\":1,\"k\":[-12,null,\"\\\\\"]}";
#endif
    static const char doc5[]  = "{/* bla */a:'x',// y\nb:[1,],}";
    static const char quote[] = "\"000000000000000000\\";

    kw_cuts("json", doc, sizeof doc - 1u, "KW-28: every cut is refused");
    kw_cuts("json5", doc5, sizeof doc5 - 1u, "KW-28: with comments too");
    kw_refused("json", quote, sizeof quote - 1u, KW_ANY, "KW-28: a backslash last");
    KW_REFUSED("json5", "/* bla", KW_ANY, "KW-28: a comment with no end");
    KW_REFUSED("json", "\n\n\n\n", CF_REASON_EMPTY, "KW-28: line ends and no more");
}

static void kw_29_cjson_not_json(void) {
    KW_REFUSED("json", "x", KW_ANY, "KW-29: a letter");
    KW_REFUSED("json", "<html></html>", KW_ANY, "KW-29: another format");
    KW_REFUSED("json", "{\"a\":\"abc\x01xyz\"}", CF_REASON_CONTROL,
               "KW-29: a control character");
}

static void kw_30_cjson_escape(void) {
    KW_REFUSED("json", "{\"a\":\"\\uZZZZ\"}", CF_REASON_ESCAPE, "KW-30: \\uZZZZ");
    KW_REFUSED("json", "{\"a\":\"\\u12\"}", CF_REASON_ESCAPE, "KW-30: two digits");
    KW_REFUSED("json", "{\"a\":\"\\uD800\\uZZZZ\"}", CF_REASON_ESCAPE,
               "KW-30: half a pair and no digits");
}

/* A NUL in a string literal. */
static void kw_31_cjson_nul(void) {
    KW_REFUSED("json", "{\"a\":\"b\0c\"}", CF_REASON_CONTROL,
               "KW-31: a NUL in a JSON string");
    KW_REFUSED("json", "{\"a\0\":1}", CF_REASON_CONTROL, "KW-31: a NUL in a JSON name");
    KW_REFUSED("json", "{\"a\":\"\\\0\"}", CF_REASON_ESCAPE,
               "KW-31: a NUL after a backslash");
    KW_REFUSED("json", "\t\t\t\t\"\\nn", KW_ANY, "KW-31: a string with no end");
}

static void kw_32_cjson_digits(void) {
#if CF_WITH_REAL
    kw_real("json", "{\"a\": true, \"b\": [ null,",
            "9999999999999999999999999999999999999999999999912345678901234567.5", "]}",
            1e64, "KW-32: 64 digits and a fraction");
    KW_ACCEPTED("json",
                "{\"b\": "
                "[9999999999999999999999999999999999999999999999912345678901234567]}",
                "KW-32: an integer of 64 digits is a real");
#endif
}

static void kw_33_cjson_nesting(void) {
    doc_new();
    doc_put("{\"a\":");
    doc_rep("[", CF_MAX_DEPTH);
    doc_rep("]", CF_MAX_DEPTH);
    doc_put("}");
    doc_refused("json", CF_REASON_DEPTH, "KW-33: one level past the limit");
    doc_new();
    doc_put("{\"a\":");
    doc_rep("[", CF_MAX_DEPTH - 1u);
    doc_rep("]", CF_MAX_DEPTH - 1u);
    doc_put("}");
    doc_accepted("json", "KW-33: the limit itself");
}

/* ---- json-c ---- */

static void kw_34_jsonc_growth(void) {
    const kw_result* r;

    doc_new();
    doc_put("{\"a\":\"\\n");
    doc_rep("0123456789abcdef", 65536u);
    doc_put("\"}");
    r = doc_accepted("json", "KW-34: a string of a megabyte");
    check(!r->ok || (r->text_n == 1048577u && r->used < 4u * g_n),
          "KW-34: whole, in a buffer measured before it is asked for");
}

static void kw_35_jsonc_collisions(void) {
    kw_collisions("json", 31, "{", "\"", "\":1", ",", "}",
                  "KW-35: 4096 names of one hash");
    kw_key_space(31, "KW-35: 4096 keys of one hash");
}

static void kw_36_jsonc_cut(void) {
    KW_REFUSED("json", "{\"a\":[9,'\\uDAD", KW_ANY, "KW-36: another quote");
    KW_REFUSED("json", "{\"a\":[9,\"\\uDAD", KW_ANY, "KW-36: a \\u cut short");
    KW_REFUSED("json5", "{a:[9,'\\uDAD", KW_ANY, "KW-36: and in JSON5");
}

static void kw_37_jsonc_malformed(void) {
    KW_ACCEPTED("json", "\xEF\xBB\xBF{\"a\":1}", "KW-37: a byte order mark");
    KW_REFUSED("json", "\"{\"loop_number\":1}\"", KW_ANY, "KW-37: quotes in quotes");
    KW_REFUSED("json", "\"", KW_ANY, "KW-37: a quote");
}

/* ---- Jansson ---- */

static void kw_38_jansson_collisions(void) {
    kw_collisions("json", 33, "{", "\"", "\":1", ",", "}",
                  "KW-38: 4096 names of one hash");
    kw_key_space(33, "KW-38: 4096 keys of one hash");
}

static void kw_39_jansson_nesting(void) {
    kw_deep("json", "", "{\"a\":[", "KW-39: objects and arrays in turn");
}

/* ---- simdjson ---- */

static void kw_40_simdjson_padding(void) {
    KW_REFUSED("json", "{\"a\":{}", KW_ANY, "KW-40: a brace short");
    KW_REFUSED("json", "{\"a\":{ }", KW_ANY, "KW-40: a brace short, a blank in");
    KW_REFUSED("json", "{\"a\":[[]", KW_ANY, "KW-40: brackets short");
    KW_REFUSED("json", "\x03\0\x39\x20\x22\x20", KW_ANY, "KW-40: bytes");
    KW_REFUSED("json", "m\xC7m[A\0", KW_ANY, "KW-40: more bytes");
    KW_REFUSED("json", "{\"a\":12345678", KW_ANY, "KW-40: eight digits at the end");
}

static void kw_41_simdjson_numbers(void) {
#if CF_WITH_REAL
    char tail[900];

    kw_real("json", "{\"a\":", "1000000000000000000e0", "}", 1e18,
            "KW-41: 19 digits and e0");
    kw_real("json", "{\"a\":", "0.95000000000000000000", "}", 0.95,
            "KW-41: 0.95 and zeros");
    memset(tail, '0', sizeof tail);
    memcpy(tail, "0.03", 4);
    memcpy(tail + 804, "122978293824", 13);
    kw_real("json", "{\"a\":", tail, "}", 0.03, "KW-41: digits 800 places down");
    KW_ACCEPTED("json", "{\"a\":-18446744073709551615}",
                "KW-41: an integer below 64 bits is a real");
#endif
}

static void kw_42_simdjson_depth(void) {
    doc_new();
    doc_put("{\"a\":");
    doc_rep("[", 224);
    doc_rep("]", 224);
    doc_put("}");
    doc_refused("json", CF_REASON_DEPTH, "KW-42: 224 arrays that close");
}

static void kw_43_simdjson_odd(void) {
    KW_REFUSED("json", "\"[", KW_ANY, "KW-43: a string that opens an array");
    KW_REFUSED("json", "{\"1\": 1, \":2}", KW_ANY, "KW-43: a name with no end");
    KW_REFUSED("json", "{\"a\":+0}", KW_ANY, "KW-43: +0");
}

/* One document a call: what follows the first is refused, so a stream of
   documents is never entered. */
static void kw_44_simdjson_stream(void) {
    KW_REFUSED("json", "{\"a\":1}  {\"key\":\"value}  ", CF_REASON_TRAILING,
               "KW-44: a second document with no end");
    KW_REFUSED("json", "{\"a\":1}[1,23]", CF_REASON_TRAILING,
               "KW-44: a second document");
}

/* ---- Expat, libxml2 ---- */

static void kw_doctype(const char* doc, const char* what) {
    kw_refused("xml", doc, strlen(doc), CF_REASON_UNSUPPORTED, what);
}

static void kw_45_expat_laughs(void) {
    kw_doctype("<!DOCTYPE d [<!ENTITY a \"aaaaaaaaaa\"><!ENTITY b "
               "\"&a;&a;&a;&a;&a;&a;&a;&a;\">]><d>&b;</d>",
               "KW-45: entities of entities");
}

static void kw_46_expat_dtd_depth(void) {
    doc_new();
    doc_put("<!DOCTYPE d [<!ELEMENT d ");
    doc_rep("(", 100000u);
    doc_put("a");
    doc_rep(")", 100000u);
    doc_put(">]><d/>");
    doc_refused("xml", CF_REASON_UNSUPPORTED, "KW-46: 100000 groups in a DTD");
    kw_doctype("<!DOCTYPE doc [<!ENTITY e0 ''><!ENTITY e1 '&e0;'>]><doc>&e1;</doc>",
               "KW-46: a chain of entities");
}

/* A length no int holds, over four bytes of memory: refused before one of
   them is read. */
static void kw_xml_too_large(size_t n, const char* what) {
    const cf_codec* codec = cf_codec_by_name("xml");
    kw_result       r;
    cf_blob         b;
    cf_doc_sink     sink;

    if (codec == NULL) {
        return;
    }
    memset(&r, 0, sizeof r);
    memset(&sink, 0, sizeof sink);
    sink.size  = sizeof sink;
    r.err.size = sizeof r.err;
    sink.ctx   = &r;
    cf_blob_mem(&b, "<a/>", 4, "kw");
    b.n = n;
    check(!cf_codec_decode(codec, &b, &sink, &r.err) &&
              r.err.reason == CF_REASON_BUDGET,
          what);
    cf_error_clear(&r.err);
}

static void kw_47_expat_sizes(void) {
    kw_xml_too_large((size_t)2147483647u + 1u, "KW-47: 2^31 bytes");
    kw_xml_too_large((size_t)-1, "KW-47: every byte there is");
}

static void kw_attribute_collisions(int times, const char* what) {
    static kw_result r;
    int              k;
    size_t           used[2] = {0, 0};

    for (k = 0; k < 2; ++k) {
        doc_new();
        doc_put("<r");
        kw_names(times, k == 0, " ", "='1'", "");
        doc_put("/>");
        if (kw_read(&r, "xml", g_doc, g_n)) {
            check(r.ok && r.scalars == 4096, what);
            used[k] = r.used;
            cf_error_clear(&r.err);
        }
    }
    kw_cost("xml", used[0], used[1], what);
}

static void kw_48_expat_collisions(void) {
    kw_attribute_collisions(31, "KW-48: 4096 attributes of one hash");
}

static void kw_49_expat_colons(void) {
    doc_new();
    doc_put("<");
    doc_rep("a:", 44000u);
    doc_put("a/>");
    doc_refused("xml", KW_ANY, "KW-49: a name of 44000 colons");
}

static void kw_attributes(int count, const char* what) {
    char             one[32];
    const kw_result* r;
    int              i;

    doc_new();
    doc_put("<r");
    for (i = 0; i < count; ++i) {
        sprintf(one, " a%d=\" v \"", i);
        doc_put(one);
    }
    doc_put("/>");
    r = doc_accepted("xml", what);
    check(!r->ok || r->scalars == count, what);
}

static void kw_50_expat_attributes(void) {
    kw_doctype("<!DOCTYPE e [<!ATTLIST e a NMTOKEN \"x\">]><e a=\" v \"/>",
               "KW-50: an attribute type");
    kw_attributes(10000, "KW-50: 10000 attributes with blanks");
}

static void kw_51_expat_encoding(void) {
    KW_REFUSED("xml", "<\xBA/>", KW_ANY, "KW-51: a stray byte in a name");
    KW_REFUSED("xml", "<\xDB\x25/>", KW_ANY, "KW-51: half a character in a name");
    KW_REFUSED("xml", "\xFE\xFF\0<\0a\0>\xD8\0\xD7\xFF\0<\0/\0a\0>", KW_ANY,
               "KW-51: half a pair in UTF-16");
}

static void kw_52_expat_namespace(void) {
    KW_ACCEPTED("xml", "<p:doc xmlns:p='one&#x0A;two'/>",
                "KW-52: a prefix, whose namespace is never joined to a name");
}

static void kw_53_expat_memory(void) {
    kw_result r;

    kw_deep("xml", "", "<a>", "KW-53: 100000 open elements");
    if (kw_read(&r, "xml", g_doc, g_n)) {
        check(r.used < 4u * g_n, "KW-53: no more memory than the document weighs");
        cf_error_clear(&r.err);
    }
}

static void kw_54_expat_malformed(void) {
    kw_doctype("<!DOCTYPE d [\n<!ENTITY % e \"]><d\">\n%e;",
               "KW-54: a parameter entity");
    KW_REFUSED("xml", "<d>\xC3", KW_ANY, "KW-54: a character cut short");
    KW_REFUSED("xml", "<d", KW_ANY, "KW-54: a tag cut short");
}

static void kw_55_expat_leaks(void) {
    KW_REFUSED("xml", "<D L='' L=''/>", CF_REASON_DUPLICATE_KEY,
               "KW-55: an attribute twice");
    KW_REFUSED("xml", "<D xmlns:L=\"D\" l:a='' L:a=''/>", KW_ANY,
               "KW-55: an attribute twice by its namespace");
}

static void kw_56_libxml2_entities(void) {
    kw_doctype("<!DOCTYPE d [<!ENTITY a \"&a;\">]><d x=\"&a;\">&a;</d>",
               "KW-56: an entity of itself");
}

static void kw_57_libxml2_external(void) {
    kw_doctype("<!DOCTYPE d [<!ENTITY % p SYSTEM \"file:///x\"> %p;]><d/>",
               "KW-57: an external parameter entity");
    kw_doctype("<!DOCTYPE d [<!ENTITY e SYSTEM \"file:///x\">]><d>&e;</d>",
               "KW-57: an external entity");
    KW_ACCEPTED("xml", "<!DOCTYPE d SYSTEM \"file:///x\"><d/>",
                "KW-57: an external DTD, which is never opened");
}

static void kw_58_libxml2_recursion(void) {
    kw_doctype("<!DOCTYPE doc [<!ENTITY % z '&#37;z; &#37;z;'>%z;]><doc/>",
               "KW-58: a parameter entity of itself");
    kw_deep("xml", "", "<a>", "KW-58: 100000 elements");
}

static void kw_59_libxml2_sizes(void) {
    kw_xml_too_large((size_t)2147483647u + 2u, "KW-59: past 2^31 bytes");
}

static void kw_60_libxml2_collisions(void) {
    kw_attribute_collisions(33, "KW-60: 4096 attributes of one hash");
}

static void kw_61_libxml2_overread(void) {
    static const char doc[] = "<d a='1'><e>x&amp;&#65;</e><!-- c --></d>";

    kw_cuts("xml", doc, sizeof doc - 1u, "KW-61: every cut is refused");
    KW_REFUSED("xml", "<d><![CDATA[0000000000000\xEE]]>", KW_ANY,
               "KW-61: half a character in CDATA");
    kw_doctype("<!DOCTYPE A [\n<!ENTITY % SYSTEM \"A<lb_\">\n%SYSTEM;\n<![\n",
               "KW-61: a conditional section cut short");
    KW_REFUSED("xml", "&:\xEA\n", KW_ANY, "KW-61: a reference cut short");
}

static void kw_62_libxml2_overflow(void) {
    kw_doctype("<!DOCTYPE doc [\n<!ENTITY % elem \"<!ELEMENT e0000000000\">\n%elem;\n",
               "KW-62: a declaration out of an entity");
    KW_REFUSED("xml", "<!--", KW_ANY, "KW-62: a comment with no end");
    KW_REFUSED("xml", "<?xml version=\"1.0\" encoding=\"", KW_ANY,
               "KW-62: a declaration with no end");
    doc_new();
    doc_put("<a");
    doc_rep("0", 1000000u);
    doc_put("/>");
    doc_accepted("xml", "KW-62: a name of a megabyte");
}

static void kw_63_libxml2_freed(void) {
    kw_doctype("<!DOCTYPE d [<!ENTITY a \"&b;\"><!ENTITY b \"&a;\">]><d>&a;</d>",
               "KW-63: entities of each other");
}

static void kw_64_libxml2_null(void) {
    kw_doctype("<!DOCTYPE a [<!ELEMENT a (#PCDATA|(b",
               "KW-64: mixed content cut short");
    KW_REFUSED("xml", "<a><b></a>", KW_ANY, "KW-64: tags that cross");
}

static void kw_65_libxml2_endless(void) {
    KW_REFUSED("xml", "<d>\xC0\x80</d>", KW_ANY, "KW-65: an overlong NUL");
    KW_REFUSED("xml", "<d>\xFF</d>", KW_ANY, "KW-65: a byte of no encoding");
    KW_REFUSED("xml", "<d y=\"&a;", KW_ANY, "KW-65: a reference at the end");
}

static void kw_66_libxml2_leak(void) {
    KW_ACCEPTED("xml", "<a xmlns:p=\"u\"/>",
                "KW-66: a namespace, and nothing left behind");
}

static void kw_67_libxml2_format(void) {
    static kw_result r;

    KW_REFUSED("xml", "<%s%n%s></a>", KW_ANY, "KW-67: a tag of conversions");
    if (kw_read(&r, "xml", "<d>&%s%n;</d>", 13)) {
        check(!r.ok, "KW-67: a reference of conversions");
        cf_error_clear(&r.err);
    }
    if (kw_read(&r, "toml", "\"%s%n%s\" = 1\n\"%s%n%s\" = 2\n", 26)) {
        check(!r.ok, "KW-67: a name of conversions twice");
        has(r.err.message, "%s%n%s", "KW-67: is quoted as it stands");
        cf_error_clear(&r.err);
    }
}

/* ---- tinyxml2 ---- */

static void kw_69_tinyxml2_reference(void) {
    KW_REFUSED("xml", "<t v='&#x110000;'/>", KW_ANY, "KW-69: past Unicode");
    KW_REFUSED("xml", "<t>&#99999999999;</t>", KW_ANY, "KW-69: past 32 bits");
    doc_new();
    doc_put("<t v='&#x");
    doc_rep("F", 300);
    doc_put(";'/>");
    doc_refused("xml", KW_ANY, "KW-69: 300 digits");
}

static void kw_70_tinyxml2_nesting(void) {
    doc_new();
    doc_rep("<a>", 200000u);
    doc_rep("</a>", 200000u);
    doc_refused("xml", CF_REASON_DEPTH, "KW-70: 200000 elements that close");
}

static void kw_71_tinyxml2_attributes(void) {
    kw_attributes(20000, "KW-71: 20000 attributes");
}

static void kw_72_tinyxml2_malformed(void) {
    KW_REFUSED("xml", "&#0</a>", KW_ANY, "KW-72: a reference first");
    KW_REFUSED("xml", "<ipxml ws='1'><info bla=' /></ipxml>", KW_ANY,
               "KW-72: a quote with no end");
    KW_REFUSED("xml", "<r>&#x0C-ung</r>", KW_ANY, "KW-72: a reference with no end");
}

/* ---- inih ---- */

/* A NUL after an overlong line. */
static void kw_73_inih_nul(void) {
    doc_new();
    doc_put("a = ");
    doc_rep("x", 1000);
    doc_bytes("\n\0\n", 3);
    doc_refused("ini", CF_REASON_SYNTAX, "KW-73: a NUL after an overlong line");
    KW_REFUSED("ini", "\0", KW_ANY, "KW-73: a NUL and no more");
}

/* ---- toml++ ---- */

static void kw_74_tomlpp_nesting(void) {
    kw_deep("toml", "a = ", "[", "KW-74: 100000 arrays");
    kw_deep("toml", "a = ", "{a=", "KW-74: 100000 inline tables");
}

static void kw_75_tomlpp_pathological(void) {
    KW_REFUSED("toml", "a = 2026-10-13 1\n", KW_ANY, "KW-75: a date and a number");
    KW_REFUSED("toml", "[&", KW_ANY, "KW-75: [&");
    KW_REFUSED("toml", "fl =[ [[[[[[[[[[[[[[[\x36\x80\x86\0\0\0\x2D\x36\x9F\x20\0",
               KW_ANY, "KW-75: arrays and bytes");
    doc_new();
    doc_put("fl =[ ");
    doc_rep("[", 2042);
    doc_refused("toml", CF_REASON_DEPTH, "KW-75: 2042 arrays");
}

/* ---- tinycbor, libcbor ---- */

static void kw_77_tinycbor_nesting(void) {
    kw_deep("cbor",
            "\xA1\x61"
            "a",
            "\x81", "KW-77: 100000 arrays");
    kw_deep("cbor",
            "\xA1\x61"
            "a",
            "\x9F", "KW-77: 100000 arrays of no length");
    doc_new();
    doc_put("\xA1\x61"
            "a");
    doc_rep("\xC1", 100000u);
    doc_refused("cbor", KW_ANY, "KW-77: 100000 tags");
}

static void kw_79_tinycbor_range(void) {
    KW_REFUSED("cbor",
               "\xA1\x61"
               "a\x3B\x80\0\0\0\0\0\0\0",
               CF_REASON_NUMBER_RANGE, "KW-79: one below 64 bits");
    KW_ACCEPTED("cbor",
                "\xA1\x61"
                "a\x3A\x80\0\0\0",
                "KW-79: one below 32 bits");
}

static void kw_80_tinycbor_invalid(void) {
    KW_REFUSED("cbor", "\xBF\x64\x0A\xE0\xB5\xBF\x04\0\xFF\x1E", KW_ANY,
               "KW-80: a map of bytes");
    KW_REFUSED("cbor",
               "\xA1\x61"
               "a\x1E",
               KW_ANY, "KW-80: a reserved length");
}

static void kw_81_libcbor_sizes(void) {
    KW_REFUSED("cbor", "\xBB\x80\0\0\0\0\0\0\x01", KW_ANY, "KW-81: 2^63 + 1 pairs");
    KW_REFUSED("cbor",
               "\xA1\x7B\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xF7"
               "a",
               KW_ANY, "KW-81: a name of nearly 2^64");
    KW_REFUSED("cbor",
               "\xA1\x61"
               "a\x7B\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF",
               KW_ANY, "KW-81: a string of nearly 2^64");
}

static void kw_82_libcbor_declared(void) {
    static const char doc[] = "\xA1\x61"
                              "a\x9A\xFF\xFF\xFF\xFF";
    static kw_result  r;

    if (kw_read(&r, "cbor", doc, sizeof doc - 1u)) {
        check(!r.ok, "KW-82: four thousand million items in eight bytes");
        check(r.used < 4096u, "KW-82: and no memory for them");
        cf_error_clear(&r.err);
    }
    KW_REFUSED("msgpack",
               "\x81\xA1"
               "a\xDD\xFF\xFF\xFF\xFF",
               KW_ANY, "KW-82: and in MessagePack");
    KW_REFUSED("bson",
               "\x0D\0\0\0\x02"
               "a\0\xFF\xFF\xFF\x7F\0",
               KW_ANY, "KW-82: and a BSON string of 2 GiB");
    KW_REFUSED("ubjson",
               "{i\1"
               "a[$i#l\x7F\xFF\xFF\xFF",
               KW_ANY, "KW-82: and in UBJSON");
    KW_REFUSED("smile", ":)\n\1\xfa\x33\xff\xc2\xfb", KW_ANY,
               "KW-82: and a name's number past those that Smile has seen");
    KW_REFUSED("ion", "\xe0\1\0\xea\xde\x86\x84\x8e\x7f\x7f\x7f\xff", KW_ANY,
               "KW-82: and an Ion string longer than its struct");
    KW_REFUSED("bencode", "d1:a9999999999:x", KW_ANY, "KW-82: and a torrent's");
    KW_REFUSED("bplist",
               "bplist00\xd1\1\2Qa_\x12\xff\xff\xff\xffx\x08\x0b\x0d\0\0\0\0\0\0\1\1"
               "\0\0\0\0\0\0\0\3\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\x14",
               KW_ANY, "KW-82: and one of a property list");
}

static void kw_83_libcbor_nesting(void) {
    doc_new();
    doc_put("\xA1\x61"
            "a");
    doc_rep("\x81", 2048);
    doc_bytes("\0", 1);
    doc_refused("cbor", CF_REASON_DEPTH, "KW-83: 2048 arrays");
    doc_new();
    doc_put("\x81\xA1"
            "a");
    doc_rep("\x91", 100000u);
    doc_refused("msgpack", CF_REASON_DEPTH, "KW-83: and in MessagePack");
}

static void kw_84_libcbor_fuzzed(void) {
    KW_REFUSED("cbor", "\xA2\x9B\x80\0\0\0\0\0\0\0\0\0\0\0\0\0", KW_ANY,
               "KW-84: an array for a name");
    KW_REFUSED("cbor", "600:4\x01", KW_ANY, "KW-84: text");
}

int main(void) {
    kw_01_libyaml_tag();
    kw_02_libyaml_wrap();
    kw_03_libyaml_indentless();
    kw_04_libyaml_linear();
    kw_05_pyyaml_objects();
    kw_06_pyyaml_nesting();
    kw_07_pyyaml_scalars();
    kw_08_pyyaml_base60();
    kw_09_snakeyaml_laughs();
    kw_10_snakeyaml_nesting();
    kw_11_snakeyaml_types();
    kw_12_yamlcpp_nesting();
    kw_13_yamlcpp_assert();
    kw_14_yamlcpp_hang();
    kw_15_yamlcpp_regex();
    kw_16_yamlcpp_indent();
    kw_17_rapidyaml_annotations();
    kw_18_rapidyaml_aliases();
    kw_19_rapidyaml_cycles();
    kw_20_rapidyaml_flow();
    kw_21_rapidyaml_odd();
    kw_22_rapidjson_exponent();
    kw_23_rapidjson_strtod();
    kw_24_rapidjson_nesting();
    kw_25_rapidjson_cut();
    kw_26_rapidjson_utf8();
    kw_27_rapidjson_assert();
    kw_28_cjson_cut();
    kw_29_cjson_not_json();
    kw_30_cjson_escape();
    kw_31_cjson_nul();
    kw_32_cjson_digits();
    kw_33_cjson_nesting();
    kw_34_jsonc_growth();
    kw_35_jsonc_collisions();
    kw_36_jsonc_cut();
    kw_37_jsonc_malformed();
    kw_38_jansson_collisions();
    kw_39_jansson_nesting();
    kw_40_simdjson_padding();
    kw_41_simdjson_numbers();
    kw_42_simdjson_depth();
    kw_43_simdjson_odd();
    kw_44_simdjson_stream();
    kw_45_expat_laughs();
    kw_46_expat_dtd_depth();
    kw_47_expat_sizes();
    kw_48_expat_collisions();
    kw_49_expat_colons();
    kw_50_expat_attributes();
    kw_51_expat_encoding();
    kw_52_expat_namespace();
    kw_53_expat_memory();
    kw_54_expat_malformed();
    kw_55_expat_leaks();
    kw_56_libxml2_entities();
    kw_57_libxml2_external();
    kw_58_libxml2_recursion();
    kw_59_libxml2_sizes();
    kw_60_libxml2_collisions();
    kw_61_libxml2_overread();
    kw_62_libxml2_overflow();
    kw_63_libxml2_freed();
    kw_64_libxml2_null();
    kw_65_libxml2_endless();
    kw_66_libxml2_leak();
    kw_67_libxml2_format();
    kw_69_tinyxml2_reference();
    kw_70_tinyxml2_nesting();
    kw_71_tinyxml2_attributes();
    kw_72_tinyxml2_malformed();
    kw_73_inih_nul();
    kw_74_tomlpp_nesting();
    kw_75_tomlpp_pathological();
    kw_77_tinycbor_nesting();
    kw_79_tinycbor_range();
    kw_80_tinycbor_invalid();
    kw_81_libcbor_sizes();
    kw_82_libcbor_declared();
    kw_83_libcbor_nesting();
    kw_84_libcbor_fuzzed();
    return cf_test_done();
}
