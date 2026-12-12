/*
 * cbordiff.c - the same bytes to ConfigForge's CBOR reader and to tinycbor,
 * in one process (K-4c).
 *
 * A document is wrapped first as the conformance suite wraps a CBOR vector
 * (tests/conformance/wrap.h: `A1 61 76` before it, the value of the member
 * "v"), and both sides read the wrapped bytes. tinycbor validates first,
 * strictly (valid UTF-8 in every text string, no byte after the item: as
 * bench/compare/adapters/tinycbor.cpp's strict mode), and is then walked.
 * Each side writes one line a value, in document order:
 * `<dotted key>\t<kind>\t<text>`, the key quoted, an array's element
 * `name.<i>`, a map's member `name.<key>`; kind one of text, int, real,
 * bool, null, table, array. An integer is `int` as decimal text (tinycbor
 * reads 64 bits of magnitude, so one past int64 is a line it writes and
 * ConfigForge refuses), a float `real` as `%.17g` of the double (a half
 * float widened); infinity and NaN are `text` "inf", "-inf" and "nan" on
 * both sides, as the model holds them (D-62). A byte string, a tag, a simple value
 * other than true, false and null, and a map key that is not text have no kind in the
 * model (D-91): ConfigForge refuses them as unsupported, tinycbor's walk stops at them,
 * and a document that reaches one on one side or both is not compared (that
 * ConfigForge alone refuses as unsupported is a difference and aborts). The lines are
 * compared; both refusing is agreement. A difference that no rule of cbordiff.known
 * covers aborts, so libFuzzer keeps the input. The rule file and the line buffer are
 * diff_known.c's. C99, as tinycbor's header needs (stdbool); public headers only.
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

#include "cbor.h"
#include "diff_known.h"
#include "wrap.h"

#ifndef CD_KNOWN
#error "CD_KNOWN names the file of documented differences"
#endif

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size);

enum { CD_INPUT_MAX = 8192, CD_PATH_MAX = 4096, CD_DEPTH = 1100 };

enum { CD_LIB_REFUSES, CD_CF_REFUSES, CD_VALUES, CD_SIDES };

static const char* const g_sides[CD_SIDES] = {"lib-refuses", "cf-refuses", "values"};

static dk_known g_known;

/* The dotted key of the value being written. */
typedef struct cd_path {
    char   p[CD_PATH_MAX];
    size_t n;
} cd_path;

/* Appends `.` (below the root) and `name` to `path`; the old length, or
   (size_t)-1 when it does not fit. */
static size_t cd_push(cd_path* path, cf_bool below_root, const char* name, size_t n) {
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
static void cd_line(dk_out* o, const cd_path* path, const char* kind, const char* text,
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

static void cd_real(dk_out* o, const cd_path* path, double r) {
    char text[64];

    sprintf(text, "%.17g", r);
    cd_line(o, path, "real", text, strlen(text), CF_FALSE);
}

/* ------------------------------------------------------------------ *
 * ConfigForge's side: the codec's events, as conform.c follows them
 * ------------------------------------------------------------------ */

typedef struct cd_frame {
    size_t        saved;
    unsigned long index;
    cf_bool       is_array;
} cd_frame;

typedef struct cd_cf {
    dk_out*  o;
    cd_path  path;
    cd_frame stack[CD_DEPTH];
    int      depth;
} cd_cf;

/* The key of the next member or element appended; false when it does not
   fit (the output is then marked too large to compare). */
static cf_bool cd_cf_name(cd_cf* c, const char* name, size_t n, size_t* saved) {
    char num[32];

    *saved = c->path.n;
    if (c->depth >= 0 && c->stack[c->depth].is_array) {
        n    = (size_t)sprintf(num, "%lu", c->stack[c->depth].index++);
        name = num;
    } else if (name == NULL) {
        return CF_TRUE; /* the root */
    }
    if (cd_push(&c->path, (cf_bool)(c->depth >= 1), name, n) == (size_t)-1) {
        c->o->over = CF_TRUE;
        return CF_FALSE;
    }
    return CF_TRUE;
}

static cf_bool cd_cf_open(cd_cf* c, const char* name, size_t n, cf_bool is_array) {
    size_t saved;

    if (c->depth + 1 >= CD_DEPTH) {
        c->o->over = CF_TRUE;
        return CF_FALSE;
    }
    if (!cd_cf_name(c, name, n, &saved)) {
        return CF_FALSE;
    }
    /* A line for the container itself: an empty one, or an array read
       as a table, is a difference too. */
    cd_line(c->o, &c->path, is_array ? "array" : "table", "", 0, CF_FALSE);
    ++c->depth;
    c->stack[c->depth].saved    = saved;
    c->stack[c->depth].index    = 0;
    c->stack[c->depth].is_array = is_array;
    return CF_TRUE;
}

static cf_bool cd_cf_table(void* ctx, const char* name, size_t n) {
    return cd_cf_open((cd_cf*)ctx, name, n, CF_FALSE);
}

static cf_bool cd_cf_array(void* ctx, const char* name, size_t n) {
    return cd_cf_open((cd_cf*)ctx, name, n, CF_TRUE);
}

static cf_bool cd_cf_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                            cf_bool textual, const cf_loc* at) {
    cd_cf* c = (cd_cf*)ctx;
    size_t saved;

    (void)textual;
    (void)at;
    if (!cd_cf_name(c, name, n, &saved)) {
        return CF_FALSE;
    }
    switch (v->type) {
    case CF_TYPE_NULL:
        cd_line(c->o, &c->path, "null", "null", 4, CF_FALSE);
        break;
    case CF_TYPE_BOOL:
        cd_line(c->o, &c->path, "bool", v->u.b ? "true" : "false", v->u.b ? 4u : 5u,
                CF_FALSE);
        break;
    case CF_TYPE_INT: {
        char text[CF_VALUE_TEXT_MAX + 1];

        text[cf_value_to_text(v, text, sizeof text)] = '\0';
        cd_line(c->o, &c->path, "int", text, strlen(text), CF_FALSE);
        break;
    }
    case CF_TYPE_REAL:
#if CF_WITH_REAL
        cd_real(c->o, &c->path, v->u.r);
#else
        cd_line(c->o, &c->path, "real", "?", 1, CF_FALSE);
#endif
        break;
    case CF_TYPE_TEXT:
        cd_line(c->o, &c->path, "text", v->u.t.p, v->u.t.n, CF_TRUE);
        break;
    }
    c->path.n = saved;
    return CF_TRUE;
}

static cf_bool cd_cf_end(void* ctx) {
    cd_cf* c = (cd_cf*)ctx;

    if (c->depth < 0) {
        return CF_FALSE;
    }
    c->path.n = c->stack[c->depth].saved;
    --c->depth;
    return CF_TRUE;
}

static char* cd_cf_text(void* ctx, size_t n) {
    return (char*)cf_arena_alloc(((cd_cf*)ctx)->o->ar, n);
}

static void* cd_cf_work(void* ctx, size_t n) {
    return cf_arena_alloc(((cd_cf*)ctx)->o->ar, n);
}

/* Reads `in` through ConfigForge's JSON codec into `o`: the result. */
static cf_bool cd_run_cf(const cf_blob* in, dk_out* o, cf_error* err) {
    static cd_cf    c;
    cf_doc_sink     sink;
    cf_bool         ok;
    const cf_codec* codec = cf_codec_by_name("cbor");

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
    sink.begin_table  = cd_cf_table;
    sink.begin_array  = cd_cf_array;
    sink.scalar       = cd_cf_scalar;
    sink.end          = cd_cf_end;
    sink.ctx          = &c;
    sink.reserve_text = cd_cf_text;
    sink.reserve_work = cd_cf_work;
    ok                = cf_codec_decode(codec, in, &sink, err);
    cf_arena_free(o->ar);
    o->ar = NULL;
    return ok;
}

/* A float as the model holds it: infinity and NaN are the text "inf", "-inf"
   and "nan" there (D-62; lib/serialize/src/cbor.c), whatever the NaN's sign
   and payload, so tinycbor's are written as that text; the rest is `real`. */
static void cd_lib_real(dk_out* o, const cd_path* path, double r) {
    if (r != r) {
        cd_line(o, path, "text", "nan", 3, CF_TRUE);
    } else if (r > 1.7976931348623157e308) {
        cd_line(o, path, "text", "inf", 3, CF_TRUE);
    } else if (r < -1.7976931348623157e308) {
        cd_line(o, path, "text", "-inf", 4, CF_TRUE);
    } else {
        cd_real(o, path, r);
    }
}

/* ------------------------------------------------------------------ *
 * tinycbor's side: validated strictly, then walked in order
 * ------------------------------------------------------------------ */

/* How tinycbor's read of a document ended. */
enum { CD_LIB_OK, CD_LIB_REFUSED, CD_LIB_UNSUPPORTED };

typedef struct cd_lib {
    dk_out* o;
    cd_path path;
    char    msg[CF_MESSAGE_MAX + 64];
} cd_lib;

static int cd_lib_fail(cd_lib* l, CborError e) {
    sprintf(l->msg, "%.*s (code %d)", (int)(sizeof l->msg - 32u), cbor_error_string(e),
            (int)e);
    return CD_LIB_REFUSED;
}

static int cd_lib_value(cd_lib* l, CborValue* it, int depth);

/* A text string at `it` (a member name or a value), copied; `it` moves past it. */
static int cd_lib_text(cd_lib* l, CborValue* it, char** s, size_t* n) {
    CborError e = cbor_value_dup_text_string(it, s, n, it);

    return (e == CborNoError) ? CD_LIB_OK : cd_lib_fail(l, e);
}

/* The members or elements of the container at `it`, below the path. */
static int cd_lib_children(cd_lib* l, CborValue* it, int depth) {
    cf_bool       map   = (cf_bool)cbor_value_is_map(it);
    cf_bool       below = (cf_bool)(depth >= 1);
    CborValue     rec;
    CborError     e;
    unsigned long i = 0;

    if (depth >= CD_DEPTH) {
        l->o->over = CF_TRUE;
        return CD_LIB_OK;
    }
    e = cbor_value_enter_container(it, &rec);
    if (e != CborNoError) {
        return cd_lib_fail(l, e);
    }
    while (!cbor_value_at_end(&rec)) {
        char   num[32];
        char*  key  = NULL;
        size_t klen = 0;
        size_t saved;
        int    r;

        if (map) {
            if (!cbor_value_is_text_string(&rec)) {
                return CD_LIB_UNSUPPORTED;
            }
            r = cd_lib_text(l, &rec, &key, &klen);
            if (r != CD_LIB_OK) {
                return r;
            }
            saved = cd_push(&l->path, below, key, klen);
            free(key);
        } else {
            saved = cd_push(&l->path, below, num, (size_t)sprintf(num, "%lu", i++));
        }
        if (saved == (size_t)-1) {
            l->o->over = CF_TRUE;
            return CD_LIB_OK;
        }
        r         = cd_lib_value(l, &rec, depth + 1);
        l->path.n = saved;
        if (r != CD_LIB_OK) {
            return r;
        }
        if (l->o->over) {
            return CD_LIB_OK;
        }
    }
    e = cbor_value_leave_container(it, &rec);
    return (e == CborNoError) ? CD_LIB_OK : cd_lib_fail(l, e);
}

/* The value at `it` and, below it, what it holds; `it` moves past it. */
static int cd_lib_value(cd_lib* l, CborValue* it, int depth) {
    dk_out*   o = l->o;
    CborError e;
    char      text[40];

    switch (cbor_value_get_type(it)) {
    case CborMapType:
    case CborArrayType: {
        int r;

        cd_line(o, &l->path, cbor_value_is_map(it) ? "table" : "array", "", 0,
                CF_FALSE);
        r = cd_lib_children(l, it, depth);
        return r;
    }
    case CborTextStringType: {
        char*  s = NULL;
        size_t n = 0;
        int    r = cd_lib_text(l, it, &s, &n);

        if (r == CD_LIB_OK) {
            cd_line(o, &l->path, "text", s, n, CF_TRUE);
            free(s);
        }
        return r;
    }
    case CborIntegerType: {
        uint64_t raw = 0;

        cbor_value_get_raw_integer(it, &raw);
        if (cbor_value_is_negative_integer(it)) {
            /* -1 - raw: a magnitude of raw + 1, which is 2^64 for the largest */
            if (raw == (uint64_t)-1) {
                sprintf(text, "-18446744073709551616");
            } else {
                sprintf(text, "-%llu", (unsigned long long)raw + 1ULL);
            }
        } else {
            sprintf(text, "%llu", (unsigned long long)raw);
        }
        cd_line(o, &l->path, "int", text, strlen(text), CF_FALSE);
        e = cbor_value_advance_fixed(it);
        break;
    }
    case CborDoubleType: {
        double d = 0;

        cbor_value_get_double(it, &d);
        cd_lib_real(o, &l->path, d);
        e = cbor_value_advance_fixed(it);
        break;
    }
    case CborFloatType: {
        float f = 0;

        cbor_value_get_float(it, &f);
        cd_lib_real(o, &l->path, (double)f);
        e = cbor_value_advance_fixed(it);
        break;
    }
    case CborHalfFloatType: {
        float f = 0;

        cbor_value_get_half_float_as_float(it, &f);
        cd_lib_real(o, &l->path, (double)f);
        e = cbor_value_advance_fixed(it);
        break;
    }
    case CborBooleanType: {
        bool b = false;

        cbor_value_get_boolean(it, &b);
        cd_line(o, &l->path, "bool", b ? "true" : "false", b ? 4u : 5u, CF_FALSE);
        e = cbor_value_advance_fixed(it);
        break;
    }
    case CborNullType:
        cd_line(o, &l->path, "null", "null", 4, CF_FALSE);
        e = cbor_value_advance_fixed(it);
        break;
    default:
        return CD_LIB_UNSUPPORTED;
    }
    return (e == CborNoError) ? CD_LIB_OK : cd_lib_fail(l, e);
}

/* Reads `in` through tinycbor into `o`; on a refusal, its message in `msg`. */
static int cd_run_lib(const cf_blob* in, dk_out* o, char* msg, size_t room) {
    static cd_lib l;
    CborParser    parser;
    CborValue     it;
    CborError     e;
    int           r;

    o->n     = 0;
    o->over  = CF_FALSE;
    o->ar    = NULL;
    l.o      = o;
    l.path.n = 0;
    msg[0]   = '\0';
    e        = cbor_parser_init((const uint8_t*)in->p, in->n, 0, &parser, &it);
    if (e == CborNoError) {
        e = cbor_value_validate(&it, (uint32_t)CborValidateUtf8 |
                                         (uint32_t)CborValidateCompleteData);
    }
    if (e != CborNoError) {
        r = cd_lib_fail(&l, e);
    } else {
        r = cd_lib_value(&l, &it, 0);
    }
    if (r == CD_LIB_REFUSED) {
        sprintf(msg, "%.*s", (int)(room - 1u), l.msg);
    }
    return r;
}

/* ------------------------------------------------------------------ *
 * The comparison
 * ------------------------------------------------------------------ */

static void cd_tail(const char* who, const dk_out* o, size_t from) {
    size_t left = o->n - from;

    fprintf(stderr, "  %s values from the first difference:\n%.*s", who,
            (int)((left < 400u) ? left : 400u), o->b + from);
}

static void cd_report(const char* side, const unsigned char* d, size_t n, cf_bool a_ok,
                      const dk_out* a, const char* am, cf_bool b_ok, const dk_out* b,
                      const char* bm) {
    size_t i = 0;

    fprintf(stderr, "cbordiff: undocumented difference, side %s\n", side);
    fprintf(stderr, "  configforge: %s%s\n",
            a_ok ? "accepts" : "refuses: ", a_ok ? "" : am);
    fprintf(stderr, "  tinycbor:    %s%s\n",
            b_ok ? "accepts" : "refuses: ", b_ok ? "" : bm);
    if (a_ok && b_ok) {
        while (i < a->n && i < b->n && a->b[i] == b->b[i]) {
            ++i;
        }
        while (i > 0 && a->b[i - 1] != '\n') {
            --i;
        }
        cd_tail("configforge", a, i);
        cd_tail("tinycbor", b, i);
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
    static unsigned char in[CD_INPUT_MAX];
    static char          bm[CF_MESSAGE_MAX + 64];
    cf_error             ae = CF_ERROR_INIT;
    cf_blob              blob;
    cf_bool              a_ok;
    cf_bool              b_ok;
    int                  lib;
    int                  side = -1;

    if (!g_known.loaded) {
        dk_load(&g_known, "cbordiff", CD_KNOWN, g_sides, CD_SIDES, CD_VALUES, NULL);
    }
    if (size > sizeof in) {
        size = sizeof in;
    }
    if (size > 0) {
        memcpy(in, data, size);
    }
    blob.p    = (const char*)in;
    blob.n    = size;
    blob.name = "fuzz.cbor";
    if (!conform_wrap("cbor", "fuzz.cbor", &blob)) {
        return 0;
    }
    a_ok = cd_run_cf(&blob, &a, &ae);
    lib  = cd_run_lib(&blob, &b, bm, sizeof bm);
    b_ok = (cf_bool)(lib == CD_LIB_OK);
    if (a.over || b.over || lib == CD_LIB_UNSUPPORTED) {
        return 0;
    }
    if (!a_ok && ae.reason == CF_REASON_UNSUPPORTED && b_ok) {
        /* Unreachable: a kind the model has not stops tinycbor's walk
           (CD_LIB_UNSUPPORTED, above), so tinycbor read the whole document
           and ConfigForge refuses it as unsupported: a difference, which
           the rules must name, not one to skip. */
        cd_report(g_sides[CD_CF_REFUSES], in, size, a_ok, &a, ae.message, b_ok, &b, bm);
        abort();
    }
    if (a_ok && !b_ok) {
        side = CD_LIB_REFUSES;
    } else if (!a_ok && b_ok) {
        side = CD_CF_REFUSES;
    } else if (a_ok && (a.n != b.n || memcmp(a.b, b.b, a.n) != 0)) {
        side = CD_VALUES;
    }
    if (side >= 0 && !dk_covered(&g_known, side, in, size,
                                 (side == CD_LIB_REFUSES) ? bm : ae.message)) {
        cd_report(g_sides[side], in, size, a_ok, &a, ae.message, b_ok, &b, bm);
        abort();
    }
    return 0;
}
