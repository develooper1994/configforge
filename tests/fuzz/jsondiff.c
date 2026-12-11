/*
 * jsondiff.c - the same bytes to ConfigForge's JSON reader and to yyjson,
 * in one process (K-4a).
 *
 * A root that is not an object is wrapped first, `{"v": ...}`, by the rule
 * tests/conformance/wrap.h has (a configuration is a table), and both sides
 * read the wrapped bytes. Each side writes one line a value, in document
 * order: `<dotted key>\t<kind>\t<text>`, the key quoted, an array's element
 * `name.<i>`, an object's member `name.<key>`; kind one of text, int, real,
 * bool, null. A number is `int` where the side read an integer that fits
 * int64, otherwise `real`, as `%.17g` of the double. Text is the bytes
 * after escapes, quoted. The lines are compared; both refusing is
 * agreement. A difference that no rule of jsondiff.known covers aborts, so
 * libFuzzer keeps the input. yyjson reads strictly (YYJSON_READ_NOFLAG).
 * The rule file and the line buffer are diff_known.c's. C89, public
 * headers only.
 */

#undef CF_INTERNAL_API
#define CF_INTERNAL_API 0

#include "configforge/cf_alloc.h"
#include "configforge/cf_error.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diff_known.h"
#include "wrap.h"
#include "yyjson.h"

#ifndef JD_KNOWN
#error "JD_KNOWN names the file of documented differences"
#endif

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size);

enum { JD_INPUT_MAX = 8192, JD_PATH_MAX = 4096, JD_DEPTH = 1100 };

enum { JD_LIB_REFUSES, JD_CF_REFUSES, JD_VALUES, JD_SIDES };

static const char* const g_sides[JD_SIDES] = {"lib-refuses", "cf-refuses", "values"};

static dk_known g_known;

/* The dotted key of the value being written. */
typedef struct jd_path {
    char   p[JD_PATH_MAX];
    size_t n;
} jd_path;

/* Appends `.` (below the root) and `name` to `path`; the old length, or
   (size_t)-1 when it does not fit. */
static size_t jd_push(jd_path* path, cf_bool below_root, const char* name, size_t n) {
    size_t saved = path->n;
    size_t need  = path->n + (below_root ? 1u : 0u) + n;

    if (need >= sizeof path->p) {
        return (size_t)-1;
    }
    if (below_root) {
        path->p[path->n++] = '.';
    }
    if (n > 0) {
        memcpy(path->p + path->n, name, n);
    }
    path->n = need;
    return saved;
}

/* One line: the key, the kind, the text. */
static void jd_line(dk_out* o, const jd_path* path, const char* kind, const char* text,
                    size_t n, cf_bool quote) {
    dk_quoted(o, path->p, path->n);
    dk_puts(o, "\t");
    dk_puts(o, kind);
    dk_puts(o, "\t");
    if (quote) {
        dk_quoted(o, text, n);
    } else {
        dk_put(o, text, n);
    }
    dk_puts(o, "\n");
}

static void jd_real(dk_out* o, const jd_path* path, double r) {
    char text[64];

    sprintf(text, "%.17g", r);
    jd_line(o, path, "real", text, strlen(text), CF_FALSE);
}

/* ------------------------------------------------------------------ *
 * ConfigForge's side: the codec's events, as conform.c follows them
 * ------------------------------------------------------------------ */

typedef struct jd_frame {
    size_t        saved;
    unsigned long index;
    cf_bool       is_array;
} jd_frame;

typedef struct jd_cf {
    dk_out*  o;
    jd_path  path;
    jd_frame stack[JD_DEPTH];
    int      depth;
} jd_cf;

/* The key of the next member or element appended; false when it does not
   fit (the output is then marked too large to compare). */
static cf_bool jd_cf_name(jd_cf* c, const char* name, size_t n, size_t* saved) {
    char num[32];

    *saved = c->path.n;
    if (c->depth >= 0 && c->stack[c->depth].is_array) {
        n    = (size_t)sprintf(num, "%lu", c->stack[c->depth].index++);
        name = num;
    } else if (name == NULL) {
        return CF_TRUE; /* the root */
    }
    if (jd_push(&c->path, (cf_bool)(c->depth >= 1), name, n) == (size_t)-1) {
        c->o->over = CF_TRUE;
        return CF_FALSE;
    }
    return CF_TRUE;
}

static cf_bool jd_cf_open(jd_cf* c, const char* name, size_t n, cf_bool is_array) {
    size_t saved;

    if (c->depth + 1 >= JD_DEPTH) {
        c->o->over = CF_TRUE;
        return CF_FALSE;
    }
    if (!jd_cf_name(c, name, n, &saved)) {
        return CF_FALSE;
    }
    /* A line for the container itself: an empty one, or an array read
       as a table, is a difference too. */
    jd_line(c->o, &c->path, is_array ? "array" : "table", "", 0, CF_FALSE);
    ++c->depth;
    c->stack[c->depth].saved    = saved;
    c->stack[c->depth].index    = 0;
    c->stack[c->depth].is_array = is_array;
    return CF_TRUE;
}

static cf_bool jd_cf_table(void* ctx, const char* name, size_t n) {
    return jd_cf_open((jd_cf*)ctx, name, n, CF_FALSE);
}

static cf_bool jd_cf_array(void* ctx, const char* name, size_t n) {
    return jd_cf_open((jd_cf*)ctx, name, n, CF_TRUE);
}

static cf_bool jd_cf_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                            cf_bool textual, const cf_loc* at) {
    jd_cf* c = (jd_cf*)ctx;
    size_t saved;

    (void)textual;
    (void)at;
    if (!jd_cf_name(c, name, n, &saved)) {
        return CF_FALSE;
    }
    switch (v->type) {
    case CF_TYPE_NULL:
        jd_line(c->o, &c->path, "null", "null", 4, CF_FALSE);
        break;
    case CF_TYPE_BOOL:
        jd_line(c->o, &c->path, "bool", v->u.b ? "true" : "false", v->u.b ? 4u : 5u,
                CF_FALSE);
        break;
    case CF_TYPE_INT: {
        char text[CF_VALUE_TEXT_MAX + 1];

        text[cf_value_to_text(v, text, sizeof text)] = '\0';
        jd_line(c->o, &c->path, "int", text, strlen(text), CF_FALSE);
        break;
    }
    case CF_TYPE_REAL:
#if CF_WITH_REAL
        jd_real(c->o, &c->path, v->u.r);
#else
        jd_line(c->o, &c->path, "real", "?", 1, CF_FALSE);
#endif
        break;
    case CF_TYPE_TEXT:
        jd_line(c->o, &c->path, "text", v->u.t.p, v->u.t.n, CF_TRUE);
        break;
    }
    c->path.n = saved;
    return CF_TRUE;
}

static cf_bool jd_cf_end(void* ctx) {
    jd_cf* c = (jd_cf*)ctx;

    if (c->depth < 0) {
        return CF_FALSE;
    }
    c->path.n = c->stack[c->depth].saved;
    --c->depth;
    return CF_TRUE;
}

static char* jd_cf_text(void* ctx, size_t n) {
    return (char*)cf_arena_alloc(((jd_cf*)ctx)->o->ar, n);
}

static void* jd_cf_work(void* ctx, size_t n) {
    return cf_arena_alloc(((jd_cf*)ctx)->o->ar, n);
}

/* Reads `in` through ConfigForge's JSON codec into `o`: the result. */
static cf_bool jd_run_cf(const cf_blob* in, dk_out* o, cf_error* err) {
    static jd_cf    c;
    cf_doc_sink     sink;
    cf_bool         ok;
    const cf_codec* codec = cf_codec_by_name("json");

    o->n    = 0;
    o->over = CF_FALSE;
    o->ar   = cf_arena_new(NULL, 0);
    if (o->ar == NULL || codec == NULL) {
        cf_arena_free(o->ar);
        o->ar   = NULL;
        o->over = CF_TRUE;
        return CF_FALSE;
    }
    c.o      = o;
    c.path.n = 0;
    c.depth  = -1;
    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = jd_cf_table;
    sink.begin_array  = jd_cf_array;
    sink.scalar       = jd_cf_scalar;
    sink.end          = jd_cf_end;
    sink.ctx          = &c;
    sink.reserve_text = jd_cf_text;
    sink.reserve_work = jd_cf_work;
    ok                = cf_codec_decode(codec, in, &sink, err);
    cf_arena_free(o->ar);
    o->ar = NULL;
    return ok;
}

/* ------------------------------------------------------------------ *
 * yyjson's side: its document walked in order
 * ------------------------------------------------------------------ */

static void jd_lib_value(dk_out* o, jd_path* path, yyjson_val* v, int depth);

/* The members or elements of `v`, below `path` (empty: the root). */
static void jd_lib_children(dk_out* o, jd_path* path, yyjson_val* v, int depth) {
    cf_bool below = (cf_bool)(depth >= 1);

    if (depth >= JD_DEPTH) {
        o->over = CF_TRUE;
        return;
    }
    if (yyjson_is_obj(v)) {
        yyjson_obj_iter it;
        yyjson_val*     key;

        yyjson_obj_iter_init(v, &it);
        while ((key = yyjson_obj_iter_next(&it)) != NULL) {
            size_t saved =
                jd_push(path, below, yyjson_get_str(key), yyjson_get_len(key));

            if (saved == (size_t)-1) {
                o->over = CF_TRUE;
                return;
            }
            jd_lib_value(o, path, yyjson_obj_iter_get_val(key), depth + 1);
            path->n = saved;
        }
    } else {
        yyjson_arr_iter it;
        yyjson_val*     e;
        unsigned long   i = 0;

        yyjson_arr_iter_init(v, &it);
        while ((e = yyjson_arr_iter_next(&it)) != NULL) {
            char   num[32];
            size_t saved;

            saved = jd_push(path, below, num, (size_t)sprintf(num, "%lu", i++));
            if (saved == (size_t)-1) {
                o->over = CF_TRUE;
                return;
            }
            jd_lib_value(o, path, e, depth + 1);
            path->n = saved;
        }
    }
}

static void jd_lib_value(dk_out* o, jd_path* path, yyjson_val* v, int depth) {
    if (yyjson_is_obj(v) || yyjson_is_arr(v)) {
        jd_line(o, path, yyjson_is_arr(v) ? "array" : "table", "", 0, CF_FALSE);
        jd_lib_children(o, path, v, depth);
    } else if (yyjson_is_null(v)) {
        jd_line(o, path, "null", "null", 4, CF_FALSE);
    } else if (yyjson_is_bool(v)) {
        cf_bool b = (cf_bool)yyjson_get_bool(v);

        jd_line(o, path, "bool", b ? "true" : "false", b ? 4u : 5u, CF_FALSE);
    } else if (yyjson_is_sint(v)) {
        char text[32];

        sprintf(text, "%lld", (long long)yyjson_get_sint(v));
        jd_line(o, path, "int", text, strlen(text), CF_FALSE);
    } else if (yyjson_is_uint(v)) {
        unsigned long long u = (unsigned long long)yyjson_get_uint(v);

        if (u <= 9223372036854775807ULL) {
            char text[32];

            sprintf(text, "%llu", u);
            jd_line(o, path, "int", text, strlen(text), CF_FALSE);
        } else {
            jd_real(o, path, (double)u); /* fits no int64 */
        }
    } else if (yyjson_is_real(v)) {
        jd_real(o, path, yyjson_get_real(v));
    } else if (yyjson_is_str(v)) {
        jd_line(o, path, "text", yyjson_get_str(v), yyjson_get_len(v), CF_TRUE);
    } else {
        jd_line(o, path, "?", "?", 1, CF_FALSE);
    }
}

/* Reads `in` through yyjson into `o`; on a refusal, its message in `msg`. */
static cf_bool jd_run_lib(const cf_blob* in, dk_out* o, char* msg, size_t room) {
    static jd_path  path;
    yyjson_read_err err;
    yyjson_doc*     doc;

    o->n    = 0;
    o->over = CF_FALSE;
    o->ar   = NULL;
    msg[0]  = '\0';
    doc = yyjson_read_opts((char*)(size_t)in->p, in->n, YYJSON_READ_NOFLAG, NULL, &err);
    if (doc == NULL) {
        sprintf(msg, "%.*s (code %u, at %lu)", (int)(room - 48u),
                err.msg != NULL ? err.msg : "?", (unsigned)err.code,
                (unsigned long)err.pos);
        return CF_FALSE;
    }
    path.n = 0;
    jd_lib_value(o, &path, yyjson_doc_get_root(doc), 0);
    yyjson_doc_free(doc);
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * The comparison
 * ------------------------------------------------------------------ */

static void jd_tail(const char* who, const dk_out* o, size_t from) {
    size_t left = o->n - from;

    fprintf(stderr, "  %s values from the first difference:\n%.*s", who,
            (int)((left < 400u) ? left : 400u), o->b + from);
}

static void jd_report(const char* side, const unsigned char* d, size_t n, cf_bool a_ok,
                      const dk_out* a, const char* am, cf_bool b_ok, const dk_out* b,
                      const char* bm) {
    size_t i = 0;

    fprintf(stderr, "jsondiff: undocumented difference, side %s\n", side);
    fprintf(stderr, "  configforge: %s%s\n",
            a_ok ? "accepts" : "refuses: ", a_ok ? "" : am);
    fprintf(stderr, "  yyjson:      %s%s\n",
            b_ok ? "accepts" : "refuses: ", b_ok ? "" : bm);
    if (a_ok && b_ok) {
        while (i < a->n && i < b->n && a->b[i] == b->b[i]) {
            ++i;
        }
        while (i > 0 && a->b[i - 1] != '\n') {
            --i;
        }
        jd_tail("configforge", a, i);
        jd_tail("yyjson", b, i);
    }
    fprintf(stderr, "  input (%lu bytes, hex):", (unsigned long)n);
    for (i = 0; i < n; ++i) {
        fprintf(stderr, "%s%02x", (i % 32u == 0) ? "\n   " : " ", (unsigned)d[i]);
    }
    fprintf(stderr, "\n");
}

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size) {
    static dk_out        a;
    static dk_out        b;
    static unsigned char in[JD_INPUT_MAX];
    static char          bm[CF_MESSAGE_MAX + 64];
    cf_error             ae = CF_ERROR_INIT;
    cf_blob              blob;
    cf_bool              a_ok;
    cf_bool              b_ok;
    int                  side = -1;

    if (!g_known.loaded) {
        dk_load(&g_known, "jsondiff", JD_KNOWN, g_sides, JD_SIDES, JD_VALUES, NULL);
    }
    if (size > sizeof in) {
        size = sizeof in;
    }
    if (size > 0) {
        memcpy(in, data, size);
    }
    blob.p    = (const char*)in;
    blob.n    = size;
    blob.name = "fuzz.json";
    if (!conform_wrap("json", "fuzz.json", &blob)) {
        return 0;
    }
    a_ok = jd_run_cf(&blob, &a, &ae);
    b_ok = jd_run_lib(&blob, &b, bm, sizeof bm);
    if (a.over || b.over) {
        return 0;
    }
    if (a_ok && !b_ok) {
        side = JD_LIB_REFUSES;
    } else if (!a_ok && b_ok) {
        side = JD_CF_REFUSES;
    } else if (a_ok && (a.n != b.n || memcmp(a.b, b.b, a.n) != 0)) {
        side = JD_VALUES;
    }
    if (side >= 0 && !dk_covered(&g_known, side, in, size,
                                 (side == JD_LIB_REFUSES) ? bm : ae.message)) {
        jd_report(g_sides[side], in, size, a_ok, &a, ae.message, b_ok, &b, bm);
        abort();
    }
    return 0;
}
