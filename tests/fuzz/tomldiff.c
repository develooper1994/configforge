/*
 * tomldiff.c - the same bytes to ConfigForge's TOML reader and to tomlc17,
 * in one process (K-4b).
 *
 * Each side writes one line a value, sorted before they are compared (a table
 * has no order):
 * `<dotted key>\t<kind>\t<text>`, the key quoted, an array's element
 * `name.<i>`, a table's member `name.<key>`; kind one of text, int, real,
 * bool, table, array. A string is `text`, its bytes after escapes quoted. A
 * date, a time or a date-time is `text` too, with the ISO form td_date
 * writes, not quoted (a string never looks the same). ConfigForge reads such
 * a value as the text it was written in (lib/serialize/src/toml.c), tomlc17
 * as fields: each is brought to the fields first and printed by the one
 * function (a fraction to six digits, an offset in minutes, `Z` and `+00:00`
 * the same). An integer is `int` (int64), a float `real`, as `%.17g` of the
 * double. A string's CRs before an LF are one LF on both sides (td_string). Every table
 * and array opened gets a line of its own, empty text. The lines are compared; both
 * refusing is agreement. A difference that no rule of tomldiff.known covers aborts, so
 * libFuzzer keeps the input. The rule file and the line buffer are diff_known.c's. C99,
 * as tomlc17.h needs (inline, stdbool); public headers only.
 */

#undef CF_INTERNAL_API
#define CF_INTERNAL_API 0

#include "configforge/cf_alloc.h"
#include "configforge/cf_error.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"

#include <errno.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diff_known.h"
#include "tomlc17.h"

#ifndef TD_KNOWN
#error "TD_KNOWN names the file of documented differences"
#endif

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size);

enum { TD_INPUT_MAX = 8192, TD_PATH_MAX = 4096, TD_DEPTH = 1100 };

enum { TD_LIB_REFUSES, TD_CF_REFUSES, TD_VALUES, TD_SIDES };

static const char* const g_sides[TD_SIDES] = {"lib-refuses", "cf-refuses", "values"};

static dk_known g_known;
/* The judged sides, named in the rule file with the key `-`: the harness
   decides from typed value locations whether the case is theirs. */
static cf_bool g_leap_second;
static cf_bool g_year_zero;
static cf_bool g_float_underflow;

static cf_bool td_judged_side(const char* side, const char* key, unsigned line) {
    cf_bool* flag;

    if (strcmp(side, "leap-second") == 0) {
        flag = &g_leap_second;
    } else if (strcmp(side, "year-zero") == 0) {
        flag = &g_year_zero;
    } else if (strcmp(side, "float-underflow") == 0) {
        flag = &g_float_underflow;
    } else {
        return CF_FALSE;
    }
    if (strcmp(key, "-") != 0) {
        dk_die(&g_known, "the key of a judged side is -", line);
    }
    *flag = CF_TRUE;
    return CF_TRUE;
}

/* A judged side only applies when it is the whole reason for the refusal:
   the input is rewritten without the feature (td_rewrite_value) and must then parse in
   tomlc17, or be refused for a reason that a lib-refuses rule documents: one input may
   hold two known differences. A match inside a comment or a string alone cannot hide
   another refusal that way. */
static cf_bool td_parses(const char* p, size_t n) {
    toml_result_t r = toml_parse(p, (int)n);
    cf_bool ok = (r.ok || dk_covered(&g_known, TD_LIB_REFUSES, (const unsigned char*)p,
                                     n, r.errmsg))
                     ? CF_TRUE
                     : CF_FALSE;

    toml_free(r);
    return ok;
}

/* Record source lines only for a known library refusal. The ConfigForge
   value callbacks then point at numbers and times, never keys or strings. */
typedef struct td_rewrite {
    const char* original;
    char        copy[TD_INPUT_MAX];
    size_t      lines[TD_INPUT_MAX + 1];
    size_t      length;
    size_t      nlines;
    cf_bool     time_refusal;
    cf_bool     date_refusal;
    cf_bool     float_refusal;
    cf_bool     time_changed;
    cf_bool     date_changed;
    cf_bool     float_changed;
} td_rewrite;

static void td_rewrite_begin(td_rewrite* r, const cf_blob* in, const char* msg) {
    size_t i;

    r->time_refusal  = g_leap_second && strstr(msg, "invalid time") != NULL;
    r->date_refusal  = g_year_zero && strstr(msg, "invalid date") != NULL;
    r->float_refusal = g_float_underflow && strstr(msg, "error parsing float") != NULL;
    r->time_changed  = CF_FALSE;
    r->date_changed  = CF_FALSE;
    r->float_changed = CF_FALSE;
    if (!r->time_refusal && !r->date_refusal && !r->float_refusal) {
        return;
    }
    r->original = in->p;
    r->length   = in->n;
    r->nlines   = 1;
    r->lines[0] = cf_blob_skip_bom(in);
    memcpy(r->copy, in->p, in->n);
    for (i = r->lines[0]; i < r->length; ++i) {
        if (in->p[i] == '\n') {
            r->lines[r->nlines++] = i + 1;
        }
    }
}

static cf_bool td_digit(char c) {
    return c >= '0' && c <= '9';
}

/* The callbacks supply the first byte of the already validated token.
   Preserve lengths so edits from either exception share one source map. */
static void td_rewrite_value(td_rewrite* r, const cf_value* v, cf_bool textual,
                             const cf_loc* at) {
    const char* p;
    size_t      start, room;

    if ((!r->time_refusal && !r->date_refusal && !r->float_refusal) || at == NULL ||
        at->line == 0 || at->line > r->nlines || at->col == 0) {
        return;
    }
    start = r->lines[at->line - 1] + (size_t)at->col - 1;
    if (start >= r->length || (at->line < r->nlines && start >= r->lines[at->line])) {
        return;
    }
    room = r->length - start;
    p    = r->original + start;
    if (g_leap_second && textual && v->type == CF_TYPE_TEXT) {
        size_t i = room >= 19 && p[4] == '-' && p[7] == '-' ? 11 : 0;
        if (room >= i + 8 && td_digit(p[i]) && td_digit(p[i + 1]) && p[i + 2] == ':' &&
            td_digit(p[i + 3]) && td_digit(p[i + 4]) && p[i + 5] == ':' &&
            p[i + 6] == '6' && p[i + 7] == '0') {
            r->copy[start + i + 6] = '5';
            r->copy[start + i + 7] = '9';
            r->time_changed        = CF_TRUE;
        }
    }
    if (g_year_zero && textual && v->type == CF_TYPE_TEXT && room >= 10 &&
        memcmp(p, "0000-", 5) == 0) {
        r->copy[start]  = '2'; /* a leap year, as year 0 is */
        r->date_changed = CF_TRUE;
    }
#if CF_WITH_REAL
    if (g_float_underflow && v->type == CF_TYPE_REAL && fabs(v->u.r) <= DBL_MIN) {
        char   t[TD_INPUT_MAX + 1];
        char*  end;
        size_t n = 0, m = 0;
        double parsed;

        while (n < room && (td_digit(p[n]) || p[n] == '_' || p[n] == '.' ||
                            p[n] == '+' || p[n] == '-' || p[n] == 'e' || p[n] == 'E')) {
            if (p[n] != '_') {
                t[m++] = p[n];
            }
            ++n;
        }
        if (n < 3 || m < 3) {
            return;
        }
        t[m]   = '\0';
        errno  = 0;
        parsed = strtod(t, &end);
        if (errno == ERANGE && *end == '\0' && fabs(parsed) <= DBL_MIN &&
            strpbrk(t, "eE") != NULL) {
            memcpy(r->copy + start, "1.0", 3);
            memset(r->copy + start + 3, ' ', n - 3);
            r->float_changed = CF_TRUE;
        }
    }
#endif
}

/* The dotted key of the value being written. */
typedef struct td_path {
    char   p[TD_PATH_MAX];
    size_t n;
} td_path;

/* Appends `.` (below the root) and `name` to `path`; the old length, or
   (size_t)-1 when it does not fit. A `\`, a `.` and a NUL in `name` are
   written `\\`, `\.` and `\0`, so the dot between parts is the only bare
   one: `"a.b" = 1` and `a.b = 2`, or `["a\u0000b"]` and `[a.b]`, are two paths
   (Codex's two findings on #244). */
static size_t td_push(td_path* path, cf_bool below_root, const char* name, size_t n) {
    size_t saved = path->n;
    size_t need  = path->n + (below_root ? 1u : 0u);
    size_t i;

    for (i = 0; i < n; ++i) {
        need += (name[i] == '\\' || name[i] == '.' || name[i] == '\0') ? 2u : 1u;
    }
    if (need >= sizeof path->p) {
        return (size_t)-1;
    }
    if (below_root) {
        path->p[path->n++] = '.';
    }
    for (i = 0; i < n; ++i) {
        char c = name[i];

        if (c == '\\' || c == '.' || c == '\0') {
            path->p[path->n++] = '\\';
            c                  = (c == '\0') ? '0' : c;
        }
        path->p[path->n++] = c;
    }
    return saved;
}

/* One line: the key, the kind, the text. */
static void td_line(dk_out* o, const td_path* path, const char* kind, const char* text,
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

/* A string's line, its bytes as the reader decoded them. The specification
   lets a parser normalise a newline of a multi-line string (Multi-line basic
   strings: "TOML parsers should feel free to normalize newline to whatever
   makes sense for their platform"): ConfigForge reads CRLF as LF and tomlc17
   keeps it. That is settled on the source, not here (td_lf_copy): a CR that
   an escape wrote is a value byte, and folding it here would hide a reader
   that lost it (Codex on #244). */
static void td_string(dk_out* o, const td_path* path, const char* t, size_t n) {
    td_line(o, path, "text", t, n, CF_TRUE);
}

static void td_real(dk_out* o, const td_path* path, double r) {
    char text[64];

    if (r != r) {
        strcpy(text, "nan"); /* its sign is no value */
    } else if (r > 1.7976931348623157e308) {
        strcpy(text, "inf");
    } else if (r < -1.7976931348623157e308) {
        strcpy(text, "-inf");
    } else {
        sprintf(text, "%.17g", r);
    }
    td_line(o, path, "real", text, strlen(text), CF_FALSE);
}

/* A date, a time or a date-time as one text: `YYYY-MM-DD`, `HH:MM:SS.uuuuuu`,
   the two joined by `T`, and an offset as `+HH:MM`. A field below zero is
   absent. */
static void td_date(dk_out* o, const td_path* path, int y, int mo, int d, int h, int mi,
                    int s, int us, int tz) {
    char text[64];
    int  n = 0;

    if (y >= 0) {
        n += sprintf(text + n, "%04d-%02d-%02d", y, mo, d);
    }
    if (y >= 0 && h >= 0) {
        text[n++] = 'T';
    }
    if (h >= 0) {
        n += sprintf(text + n, "%02d:%02d:%02d.%06d", h, mi, s, us);
    }
    if (tz > -100000) {
        int a = tz < 0 ? -tz : tz;

        n += sprintf(text + n, "%c%02d:%02d", tz < 0 ? '-' : '+', a / 60, a % 60);
    }
    td_line(o, path, "text", text, (size_t)n, CF_FALSE);
}

/* What ConfigForge reads as text that is no string: a date or a time, as the
   text it was written in (toml_datetime has checked its form, so only its
   fields are taken), or inf and nan (the library holds no such real), which
   are the reals tomlc17 reads. */
static void td_cf_date(dk_out* o, const td_path* path, const char* t, size_t n) {
    int    y = -1, mo = 0, d = 0, h = -1, mi = 0, s = 0, us = 0, tz = -100000;
    size_t i  = 0;
    int    ok = 1;

    if (n >= 3 &&
        (memcmp(t + n - 3, "inf", 3) == 0 || memcmp(t + n - 3, "nan", 3) == 0)) {
        if (t[n - 1] == 'n') {
            td_line(o, path, "real", "nan", 3, CF_FALSE); /* its sign is no value */
        } else if (t[0] == '-') {
            td_line(o, path, "real", "-inf", 4, CF_FALSE);
        } else {
            td_line(o, path, "real", "inf", 3, CF_FALSE);
        }
        return;
    }
#define TD_2(v, at) ((v) = (t[(at)] - '0') * 10 + (t[(at) + 1] - '0'))
    if (n >= 10 && t[4] == '-') {
        y = ((t[0] - '0') * 10 + (t[1] - '0')) * 100 + (t[2] - '0') * 10 + (t[3] - '0');
        TD_2(mo, 5);
        TD_2(d, 8);
        i = 10;
        if (i < n && (t[i] == 'T' || t[i] == 't' || t[i] == ' ')) {
            ++i;
        } else if (i < n) {
            ok = 0;
        }
    }
    if (ok && i + 5 <= n) {
        TD_2(h, i);
        TD_2(mi, i + 3);
        i += 5;
        if (i + 3 <= n && t[i] == ':') {
            TD_2(s, i + 1);
            i += 3;
            if (i < n && t[i] == '.') {
                int f = 100000;

                for (++i; i < n && t[i] >= '0' && t[i] <= '9'; ++i) {
                    us += (t[i] - '0') * f;
                    f /= 10;
                }
            }
        }
        if (i < n && (t[i] == 'Z' || t[i] == 'z')) {
            tz = 0;
            ++i;
        } else if (i + 6 <= n && (t[i] == '+' || t[i] == '-')) {
            int oh, om;

            TD_2(oh, i + 1);
            TD_2(om, i + 4);
            tz = (oh * 60 + om) * (t[i] == '-' ? -1 : 1);
            i += 6;
        }
    }
#undef TD_2
    if (!ok || i != n) {
        td_line(o, path, "text?", t, n, CF_TRUE); /* not a form toml_datetime writes */
        return;
    }
    td_date(o, path, y, mo, d, h, mi, s, us, tz);
}

/* ------------------------------------------------------------------ *
 * ConfigForge's side: the codec's events, as conform.c follows them
 * ------------------------------------------------------------------ */

typedef struct td_frame {
    size_t        saved;
    size_t        rsaved;
    unsigned long index;
    cf_bool       is_array;
} td_frame;

typedef struct td_cf {
    td_rewrite* rewrite;
    dk_out*     o;
    td_path     path;
    td_path     rk; /* the same path, its parts each after a NUL: no dot is ambiguous */
    td_frame    stack[TD_DEPTH];
    int         depth;
} td_cf;

/* The key of the next member or element appended; false when it does not
   fit (the output is then marked too large to compare). */
static cf_bool td_cf_name(td_cf* c, const char* name, size_t n, size_t* saved,
                          size_t* rsaved) {
    char num[32];

    *saved  = c->path.n;
    *rsaved = c->rk.n;
    if (c->depth >= 0 && c->stack[c->depth].is_array) {
        n    = (size_t)sprintf(num, "%lu", c->stack[c->depth].index++);
        name = num;
    } else if (name == NULL) {
        return CF_TRUE; /* the root */
    }
    if (td_push(&c->path, (cf_bool)(c->depth >= 1), name, n) == (size_t)-1 ||
        td_push(&c->rk, CF_TRUE, name, n) == (size_t)-1) {
        c->o->over = CF_TRUE;
        return CF_FALSE;
    }
    if (c->rk.p[*rsaved] == '.') {
        c->rk.p[*rsaved] = '\0';
    }
    return CF_TRUE;
}

/* The tables and arrays opened so far, by path: the codec opens a table again
   for each header that enters it (`[a.b]` then `[a.c]` opens `a` twice) and
   enters the last element of an array of tables as the array's name
   (`[a.q]` after `[[a]]`), where the sink merges them into one tree. */
enum { TD_RECS = 4096, TD_POOL = 262144 };

typedef struct td_rec {
    size_t        at;
    size_t        n;
    unsigned long elems; /* an array's elements so far */
    cf_bool       is_array;
} td_rec;

static td_rec g_rec[TD_RECS];
static size_t g_nrec;
static char   g_pool[TD_POOL];
static size_t g_pool_n;

static td_rec* td_find(const td_path* path) {
    size_t i;

    for (i = 0; i < g_nrec; ++i) {
        if (g_rec[i].n == path->n &&
            memcmp(g_pool + g_rec[i].at, path->p, path->n) == 0) {
            return &g_rec[i];
        }
    }
    return NULL;
}

/* Records `path`; false when there is no room (too large to compare). */
static td_rec* td_add(const td_path* path, cf_bool is_array) {
    td_rec* r;

    if (g_nrec >= TD_RECS || g_pool_n + path->n > TD_POOL) {
        return NULL;
    }
    r = &g_rec[g_nrec++];
    memcpy(g_pool + g_pool_n, path->p, path->n);
    r->at       = g_pool_n;
    r->n        = path->n;
    r->elems    = 0;
    r->is_array = is_array;
    g_pool_n += path->n;
    return r;
}

static cf_bool td_cf_open(td_cf* c, const char* name, size_t n, cf_bool is_array) {
    size_t  saved, rsaved;
    td_rec* r;
    cf_bool again = CF_FALSE;

    if (c->depth + 1 >= TD_DEPTH) {
        c->o->over = CF_TRUE;
        return CF_FALSE;
    }
    if (c->depth < 0) {
        g_nrec   = 0;
        g_pool_n = 0;
    }
    if (c->depth >= 0 && c->stack[c->depth].is_array) {
        /* an element of the array open: counted in its record */
        r = td_find(&c->rk);
        if (r != NULL) {
            r->elems = c->stack[c->depth].index + 1u;
        }
    }
    if (!td_cf_name(c, name, n, &saved, &rsaved)) {
        return CF_FALSE;
    }
    r = td_find(&c->rk);
    if (r != NULL && !is_array) {
        if (r->is_array && r->elems > 0) {
            /* the array's name enters its last element */
            char   num[32];
            size_t k = (size_t)sprintf(num, "%lu", r->elems - 1u);

            if (td_push(&c->path, CF_TRUE, num, k) == (size_t)-1 ||
                td_push(&c->rk, CF_TRUE, num, k) == (size_t)-1) {
                c->o->over = CF_TRUE;
                return CF_FALSE;
            }
            c->rk.p[c->rk.n - k - 1u] = '\0';
        }
        again = CF_TRUE;
    }
    if (!again) {
        /* A line for the container itself: an empty one, or an array read
           as a table, is a difference too. */
        if (td_add(&c->rk, is_array) == NULL) {
            c->o->over = CF_TRUE;
            return CF_FALSE;
        }
        td_line(c->o, &c->path, is_array ? "array" : "table", "", 0, CF_FALSE);
    }
    ++c->depth;
    c->stack[c->depth].saved    = saved;
    c->stack[c->depth].rsaved   = rsaved;
    c->stack[c->depth].index    = 0;
    c->stack[c->depth].is_array = is_array;
    return CF_TRUE;
}

static cf_bool td_cf_table(void* ctx, const char* name, size_t n) {
    return td_cf_open((td_cf*)ctx, name, n, CF_FALSE);
}

static cf_bool td_cf_array(void* ctx, const char* name, size_t n) {
    return td_cf_open((td_cf*)ctx, name, n, CF_TRUE);
}

static cf_bool td_cf_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                            cf_bool textual, const cf_loc* at) {
    td_cf* c = (td_cf*)ctx;
    size_t saved, rsaved;

    td_rewrite_value(c->rewrite, v, textual, at);
    if (!td_cf_name(c, name, n, &saved, &rsaved)) {
        return CF_FALSE;
    }
    switch (v->type) {
    case CF_TYPE_NULL:
        td_line(c->o, &c->path, "null", "null", 4, CF_FALSE);
        break;
    case CF_TYPE_BOOL:
        td_line(c->o, &c->path, "bool", v->u.b ? "true" : "false", v->u.b ? 4u : 5u,
                CF_FALSE);
        break;
    case CF_TYPE_INT: {
        char text[CF_VALUE_TEXT_MAX + 1];

        text[cf_value_to_text(v, text, sizeof text)] = '\0';
        td_line(c->o, &c->path, "int", text, strlen(text), CF_FALSE);
        break;
    }
    case CF_TYPE_REAL:
#if CF_WITH_REAL
        td_real(c->o, &c->path, v->u.r);
#else
        td_line(c->o, &c->path, "real", "?", 1, CF_FALSE);
#endif
        break;
    case CF_TYPE_TEXT:
        if (textual) {
            td_cf_date(c->o, &c->path, v->u.t.p, v->u.t.n);
        } else {
            td_string(c->o, &c->path, v->u.t.p, v->u.t.n);
        }
        break;
    }
    c->path.n = saved;
    c->rk.n   = rsaved;
    return CF_TRUE;
}

static cf_bool td_cf_end(void* ctx) {
    td_cf* c = (td_cf*)ctx;

    if (c->depth < 0) {
        return CF_FALSE;
    }
    c->path.n = c->stack[c->depth].saved;
    c->rk.n   = c->stack[c->depth].rsaved;
    --c->depth;
    return CF_TRUE;
}

static char* td_cf_text(void* ctx, size_t n) {
    return (char*)cf_arena_alloc(((td_cf*)ctx)->o->ar, n);
}

static void* td_cf_work(void* ctx, size_t n) {
    return cf_arena_alloc(((td_cf*)ctx)->o->ar, n);
}

/* Reads `in` through ConfigForge's TOML codec into `o`: the result. */
static cf_bool td_run_cf(const cf_blob* in, dk_out* o, cf_error* err,
                         td_rewrite* rewrite) {
    static td_cf    c;
    cf_doc_sink     sink;
    cf_bool         ok;
    const cf_codec* codec = cf_codec_by_name("toml");

    o->n    = 0;
    o->over = CF_FALSE;
    o->ar   = cf_arena_new(NULL, 0);
    if (o->ar == NULL || codec == NULL) {
        cf_arena_free(o->ar);
        o->ar   = NULL;
        o->over = CF_TRUE;
        return CF_FALSE;
    }
    c.rewrite = rewrite;
    c.o       = o;
    c.path.n  = 0;
    c.rk.n    = 0;
    c.depth   = -1;
    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = td_cf_table;
    sink.begin_array  = td_cf_array;
    sink.scalar       = td_cf_scalar;
    sink.end          = td_cf_end;
    sink.ctx          = &c;
    sink.reserve_text = td_cf_text;
    sink.reserve_work = td_cf_work;
    ok                = cf_codec_decode(codec, in, &sink, err);
    cf_arena_free(o->ar);
    o->ar = NULL;
    return ok;
}

/* ------------------------------------------------------------------ *
 * tomlc17's side: its table walked in order
 * ------------------------------------------------------------------ */

static void td_lib_value(dk_out* o, td_path* path, const toml_datum_t* v, int depth);

/* The members or elements of `v`, below `path` (empty: the root). */
static void td_lib_children(dk_out* o, td_path* path, const toml_datum_t* v,
                            int depth) {
    cf_bool below = (cf_bool)(depth >= 1);
    int     i;

    if (depth >= TD_DEPTH) {
        o->over = CF_TRUE;
        return;
    }
    if (v->type == TOML_TABLE) {
        for (i = 0; i < v->u.tab.size; ++i) {
            size_t saved =
                td_push(path, below, v->u.tab.key[i], (size_t)v->u.tab.len[i]);

            if (saved == (size_t)-1) {
                o->over = CF_TRUE;
                return;
            }
            td_lib_value(o, path, &v->u.tab.value[i], depth + 1);
            path->n = saved;
        }
    } else {
        for (i = 0; i < v->u.arr.size; ++i) {
            char   num[32];
            size_t saved = td_push(path, below, num, (size_t)sprintf(num, "%d", i));

            if (saved == (size_t)-1) {
                o->over = CF_TRUE;
                return;
            }
            td_lib_value(o, path, &v->u.arr.elem[i], depth + 1);
            path->n = saved;
        }
    }
}

static void td_lib_value(dk_out* o, td_path* path, const toml_datum_t* v, int depth) {
    switch (v->type) {
    case TOML_TABLE:
    case TOML_ARRAY:
        td_line(o, path, v->type == TOML_ARRAY ? "array" : "table", "", 0, CF_FALSE);
        td_lib_children(o, path, v, depth);
        break;
    case TOML_BOOLEAN:
        td_line(o, path, "bool", v->u.boolean ? "true" : "false",
                v->u.boolean ? 4u : 5u, CF_FALSE);
        break;
    case TOML_INT64: {
        char text[32];

        sprintf(text, "%lld", (long long)v->u.int64);
        td_line(o, path, "int", text, strlen(text), CF_FALSE);
        break;
    }
    case TOML_FP64:
        td_real(o, path, v->u.fp64);
        break;
    case TOML_STRING:
        td_string(o, path, v->u.str.ptr, (size_t)v->u.str.len);
        break;
    case TOML_DATE:
        td_date(o, path, v->u.ts.year, v->u.ts.month, v->u.ts.day, -1, 0, 0, 0,
                -100000);
        break;
    case TOML_TIME:
        td_date(o, path, -1, 0, 0, v->u.ts.hour, v->u.ts.minute, v->u.ts.second,
                v->u.ts.usec, -100000);
        break;
    case TOML_DATETIME:
    case TOML_DATETIMETZ:
        td_date(o, path, v->u.ts.year, v->u.ts.month, v->u.ts.day, v->u.ts.hour,
                v->u.ts.minute, v->u.ts.second, v->u.ts.usec,
                v->type == TOML_DATETIMETZ ? v->u.ts.tz : -100000);
        break;
    default:
        td_line(o, path, "?", "?", 1, CF_FALSE);
        break;
    }
}

/* Reads `in` through tomlc17 into `o`; on a refusal, its message in `msg`. */
static cf_bool td_run_lib(const cf_blob* in, dk_out* o, char* msg, size_t room) {
    static td_path path;
    toml_result_t  r;

    o->n    = 0;
    o->over = CF_FALSE;
    o->ar   = NULL;
    msg[0]  = '\0';
    r       = toml_parse(in->p, (int)in->n);
    if (!r.ok) {
        sprintf(msg, "%.*s", (int)(room - 1u), r.errmsg);
        toml_free(r);
        return CF_FALSE;
    }
    path.n = 0;
    td_lib_value(o, &path, &r.toptab, 0);
    toml_free(r);
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * The order of the lines
 * ------------------------------------------------------------------ */

/* A table has no order (TOML 1.1, Table): tomlc17 keeps its keys in an
   order of its own, ConfigForge in the document's. An element's index is in
   its key, so sorting a side's lines loses no order that means something. */
enum { TD_LINES = 32768 };

static char  g_sort_tmp[DK_OUT_MAX];
static char* g_line[TD_LINES];

static int td_cmp(const void* a, const void* b) {
    size_t i = (size_t)(*(char* const*)a - g_sort_tmp);
    size_t j = (size_t)(*(char* const*)b - g_sort_tmp);
    size_t la, lb;
    int    c;

    for (la = 0; g_sort_tmp[i + la] != '\n'; ++la) {
    }
    for (lb = 0; g_sort_tmp[j + lb] != '\n'; ++lb) {
    }
    c = memcmp(g_sort_tmp + i, g_sort_tmp + j, la < lb ? la : lb);
    return c != 0 ? c : (la < lb ? -1 : (la > lb ? 1 : 0));
}

/* `o`'s lines in byte order; false when there are too many to sort (the
   side is then too large to compare). */
static cf_bool td_sort(dk_out* o) {
    size_t i, n = 0, at = 0;

    memcpy(g_sort_tmp, o->b, o->n);
    for (i = 0; i < o->n; ++i) {
        if (g_sort_tmp[i] == '\n') {
            if (n >= TD_LINES) {
                return CF_FALSE;
            }
            g_line[n++] = g_sort_tmp + at;
            at          = i + 1;
        }
    }
    qsort(g_line, n, sizeof g_line[0], td_cmp);
    o->n = 0;
    for (i = 0; i < n; ++i) {
        size_t k = 0;

        while (g_line[i][k] != '\n') {
            ++k;
        }
        memcpy(o->b + o->n, g_line[i], k + 1);
        o->n += k + 1;
    }
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * The comparison
 * ------------------------------------------------------------------ */

static void td_tail(const char* who, const dk_out* o, size_t from) {
    size_t left = o->n - from;

    fprintf(stderr, "  %s values from the first difference:\n%.*s", who,
            (int)((left < 400u) ? left : 400u), o->b + from);
}

static void td_report(const char* side, const unsigned char* d, size_t n, cf_bool a_ok,
                      const dk_out* a, const char* am, cf_bool b_ok, const dk_out* b,
                      const char* bm) {
    size_t i = 0;

    fprintf(stderr, "tomldiff: undocumented difference, side %s\n", side);
    fprintf(stderr, "  configforge: %s%s\n",
            a_ok ? "accepts" : "refuses: ", a_ok ? "" : am);
    fprintf(stderr, "  tomlc17:     %s%s\n",
            b_ok ? "accepts" : "refuses: ", b_ok ? "" : bm);
    if (a_ok && b_ok) {
        while (getenv("TD_ALL") == NULL && i < a->n && i < b->n && a->b[i] == b->b[i]) {
            ++i;
        }
        while (i > 0 && a->b[i - 1] != '\n') {
            --i;
        }
        td_tail("configforge", a, i);
        td_tail("tomlc17", b, i);
    }
    fprintf(stderr, "  input (%lu bytes, hex):", (unsigned long)n);
    for (i = 0; i < n; ++i) {
        fprintf(stderr, "%s%02x", (i % 32u == 0) ? "\n   " : " ", (unsigned)d[i]);
    }
    fprintf(stderr, "\n");
}

/* tomlc17's copy of the input, every CRLF written as LF. TOML reads the
   two newlines alike, so the document is the same; a lone CR stays and both
   readers still meet it. A CRLF right after a lone CR stays whole: without
   its own CR the lone one would become a CRLF, and tomlc17 would read a
   document that ConfigForge is right to refuse. In a document both read,
   tomlc17 then has no CRLF left to keep in a multi-line string, and an
   escaped CR reaches both sides as it was. */
static size_t td_lf_copy(char* out, const unsigned char* in, size_t n) {
    size_t i, k = 0;

    for (i = 0; i < n; ++i) {
        if (in[i] == '\r' && i + 1u < n && in[i + 1u] == '\n' &&
            (i == 0 || in[i - 1u] != '\r')) {
            continue;
        }
        out[k++] = (char)in[i];
    }
    return k;
}

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size) {
    static dk_out        a;
    static dk_out        b;
    static unsigned char in[TD_INPUT_MAX];
    static char          lf[TD_INPUT_MAX];
    static char          bm[CF_MESSAGE_MAX + 64];
    static td_rewrite    rewrite;
    cf_error             ae = CF_ERROR_INIT;
    cf_blob              blob;
    cf_blob              lib;
    cf_bool              a_ok;
    cf_bool              b_ok;
    int                  side = -1;

    if (!g_known.loaded) {
        dk_load(&g_known, "tomldiff", TD_KNOWN, g_sides, TD_SIDES, TD_VALUES,
                td_judged_side);
    }
    if (size > sizeof in) {
        size = sizeof in;
    }
    if (size > 0) {
        memcpy(in, data, size);
    }
    blob.p    = (const char*)in;
    blob.n    = size;
    blob.name = "fuzz.toml";
    lib.p     = lf;
    lib.n     = td_lf_copy(lf, in, size);
    lib.name  = blob.name;
    b_ok      = td_run_lib(&lib, &b, bm, sizeof bm);
    td_rewrite_begin(&rewrite, &blob, b_ok ? "" : bm);
    a_ok = td_run_cf(&blob, &a, &ae, &rewrite);
    if (a.over || b.over || (a_ok && !td_sort(&a)) || (b_ok && !td_sort(&b))) {
        return 0;
    }
    if (a_ok && !b_ok) {
        side = TD_LIB_REFUSES;
    } else if (!a_ok && b_ok) {
        side = TD_CF_REFUSES;
    } else if (a_ok && (a.n != b.n || memcmp(a.b, b.b, a.n) != 0)) {
        side = TD_VALUES;
    }
    if (side >= 0 &&
        !(side == TD_LIB_REFUSES &&
          ((rewrite.time_refusal && rewrite.time_changed) ||
           (rewrite.date_refusal && rewrite.date_changed) ||
           (rewrite.float_refusal && rewrite.float_changed)) &&
          td_parses(rewrite.copy, rewrite.length)) &&
        !dk_covered(&g_known, side, in, size,
                    (side == TD_LIB_REFUSES) ? bm : ae.message)) {
        td_report(g_sides[side], in, size, a_ok, &a, ae.message, b_ok, &b, bm);
        abort();
    }
    return 0;
}
