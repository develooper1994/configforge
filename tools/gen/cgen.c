/*
 * cgen.c - a built configuration as C (D-208): plain typed code, which
 * needs no library, and the constant tables cf_baked.h reads.
 *
 * The bytes are the same for the same inputs: no date, and the keys in the
 * key space's order, which is that of their bytes.
 */

#include "gen.h"

#include <configforge/cf_text.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The room a member's name takes besides its segment of the key: `k_` before
   it, `_`, `_count` and the NUL after. */
#define CG_AROUND 16u
/* C89 promises a string literal of 509 characters. */
#define CG_LITERAL 500u

typedef struct cg_ctx {
    const gen_c_options* o;
    const cf_config*     c;
    const cf_entry**     keys; /* the ones that are written */
    size_t               count;
    cf_sink              out;
    const char*          bad; /* the key that cannot be written, or NULL */
    char                 why[256];
} cg_ctx;

static cf_bool cg_refuse(cg_ctx* g, const char* key, const char* why) {
    if (g->bad == NULL) {
        g->bad = key;
        (void)cf_fmt(g->why, sizeof g->why, "%s", why);
    }
    return CF_FALSE;
}

/* Text as a literal: every byte that is not printable ASCII, and '"', '\\'
   and '?' (a trigraph's start), as three octal digits, which no digit after
   them can extend. */
static void cg_literal(cf_sink* out, const char* p, size_t n) {
    size_t i;

    cf_sink_putc(out, '"');
    for (i = 0; i < n; ++i) {
        const unsigned ch = (unsigned)(unsigned char)p[i];

        if (ch < 0x20u || ch >= 0x7Fu || ch == '"' || ch == '\\' || ch == '?') {
            cf_sink_putc(out, '\\');
            cf_sink_putc(out, (char)('0' + (int)(ch >> 6)));
            cf_sink_putc(out, (char)('0' + (int)((ch >> 3) & 7u)));
            cf_sink_putc(out, (char)('0' + (int)(ch & 7u)));
        } else {
            cf_sink_putc(out, (char)ch);
        }
    }
    cf_sink_putc(out, '"');
}

/* Text inside a comment: printable, and without the end or a start of one. */
static void cg_comment(cf_sink* out, const char* s) {
    char before = ' ';

    for (; *s != '\0'; ++s) {
        char ch = *s;

        if ((before == '*' && ch == '/') || (before == '/' && ch == '*') ||
            (unsigned char)ch < 0x20u || ch == 0x7F || ch == '\\') {
            ch = '_';
        }
        cf_sink_putc(out, ch);
        before = ch;
    }
}

/* The schema's file, without the directories, which are the machine's. */
static const char* cg_base(const char* path) {
    const char* base = path;

    for (; *path != '\0'; ++path) {
        if (*path == '/' || *path == '\\') {
            base = path + 1;
        }
    }
    return base;
}

cf_bool gen_c_header(const char* path) {
    const char* s;

    for (s = cg_base(path); *s != '\0'; ++s) {
        if ((unsigned char)*s < 0x20u || *s == 0x7F || *s == '"') {
            return CF_FALSE;
        }
    }
#if !defined(_WIN32)
    /* A backslash is part of a name here, and undefined between the quotes. */
    if (strchr(path, '\\') != NULL) {
        return CF_FALSE;
    }
#endif
    return CF_TRUE;
}

static void cg_head(cg_ctx* g, const char* target) {
    cf_sink_fmt(&g->out, "/* Made by `configforge gen build --target %s` from ",
                target);
    cg_comment(&g->out, cg_base(g->o->schema));
    cf_sink_puts(&g->out,
                 ".\n   Do not edit it: change the sources and make it again. */\n\n");
}

/* A text too long for a literal is an array of its own, `<symbol>_text_<i>`,
   before what names it. */
static cf_bool cg_long(const cf_value* v) {
    return (v->type == CF_TYPE_TEXT && v->u.t.n > CG_LITERAL) ? CF_TRUE : CF_FALSE;
}

static void cg_long_texts(cg_ctx* g) {
    cf_bool any = CF_FALSE;
    size_t  i, k;

    for (i = 0; i < g->count; ++i) {
        const cf_value* v = &g->keys[i]->selected->value;

        if (!cg_long(v)) {
            continue;
        }
        any = CF_TRUE;
        cf_sink_fmt(&g->out, "static const char %s_text_%zu[] = {", g->o->symbol, i);
        for (k = 0; k <= v->u.t.n; ++k) {
            cf_sink_puts(&g->out, (k % 16u == 0) ? "\n    " : " ");
            /* As a char is on any machine, whatever its sign. */
            cf_sink_fmt(
                &g->out, "'\\%u%u%u',",
                (k < v->u.t.n) ? ((unsigned)(unsigned char)v->u.t.p[k] >> 6) : 0u,
                (k < v->u.t.n) ? (((unsigned)(unsigned char)v->u.t.p[k] >> 3) & 7u)
                               : 0u,
                (k < v->u.t.n) ? ((unsigned)(unsigned char)v->u.t.p[k] & 7u) : 0u);
        }
        cf_sink_puts(&g->out, "\n};\n");
    }
    if (any) {
        cf_sink_putc(&g->out, '\n');
    }
}

static void cg_text(cg_ctx* g, size_t i) {
    const cf_value* v = &g->keys[i]->selected->value;

    if (cg_long(v)) {
        cf_sink_fmt(&g->out, "%s_text_%zu", g->o->symbol, i);
    } else {
        cg_literal(&g->out, v->u.t.p, v->u.t.n);
    }
}

#if CF_WITH_REAL
/* The shortest text that reads back as the same double, and a real to C. */
static cf_bool cg_real(cg_ctx* g, const cf_entry* e) {
    char   text[CF_VALUE_TEXT_MAX];
    size_t n = cf_value_to_text(&e->selected->value, text, sizeof text);

    if (n == 0 || n >= sizeof text || strchr(text, 'n') != NULL) {
        return cg_refuse(g, e->key, "an infinity or a NaN has no constant in C89");
    }
    cf_sink_puts(&g->out, text);
    if (strcspn(text, ".eE") == n) {
        cf_sink_puts(&g->out, ".0");
    }
    return CF_TRUE;
}
#endif

/* Whether the value is one the output has: gen build leaves the defaults out
   unless they were asked for (D-207). */
static cf_bool cg_written(const gen_c_options* o, const cf_entry* e) {
    return (e->selected != NULL && e->selected->value.type != CF_TYPE_NULL &&
            (o->defaults || e->selected->source != CF_RANK_DEFAULT))
               ? CF_TRUE
               : CF_FALSE;
}

static cf_bool cg_init(cg_ctx* g, const cf_config* c, const gen_c_options* o) {
    const cf_keyspace* ks = cf_keys(c);
    size_t             i;

    memset(g, 0, sizeof *g);
    g->o    = o;
    g->c    = c;
    g->keys = (const cf_entry**)malloc((cf_ks_count(ks) + 1u) * sizeof *g->keys);
    if (g->keys == NULL) {
        return CF_FALSE;
    }
    for (i = 0; i < cf_ks_count(ks); ++i) {
        const cf_entry* e = cf_ks_at(ks, i);

        if (cg_written(o, e)) {
            g->keys[g->count++] = e;
        }
    }
    return CF_TRUE;
}

static const char* cg_source(const cg_ctx* g, const cf_entry* e) {
    const cf_source* s = cfi_cand_source(cf_sources(g->c), e->selected);

    return (s != NULL) ? s->name : "default";
}

/* ------------------------------------------------------------------ *
 * Plain typed code
 * ------------------------------------------------------------------ */

typedef enum cg_part { CG_DECLARE, CG_DEFINE } cg_part;

/* A key's segment as a member: what a C name has no room for as '_', `k_`
   before a digit, `_` after a word C or C++ keeps. */
static void cg_member(char* dst, const char* s, size_t n) {
    size_t i, at = 0;

    if (n == 0 || cf_is_digit((unsigned char)s[0])) {
        dst[at++] = 'k';
        dst[at++] = '_';
    }
    for (i = 0; i < n; ++i) {
        dst[at++] = (char)(cf_is_alnum((unsigned char)s[i]) ? s[i] : '_');
    }
    dst[at] = '\0';
    if (gen_c_reserved_word(dst)) {
        dst[at++] = '_';
        dst[at]   = '\0';
    }
}

static void cg_indent(cg_ctx* g, int depth) {
    for (; depth > 0; --depth) {
        cf_sink_puts(&g->out, "    ");
    }
}

static const char* cg_type(const cg_ctx* g, cf_type t) {
    switch (t) {
    case CF_TYPE_BOOL:
        return "int ";
    case CF_TYPE_INT:
        return NULL; /* the header's own name for it */
    case CF_TYPE_REAL:
        return "double ";
    case CF_TYPE_TEXT:
        return "const char* ";
    case CF_TYPE_NULL:
    default:
        (void)g;
        return "void ";
    }
}

/* `T name`, and `[n]` after it for a list. */
static void cg_declare(cg_ctx* g, cf_type t, const char* name, size_t list) {
    const char* type = cg_type(g, t);

    if (type != NULL) {
        cf_sink_puts(&g->out, type);
    } else {
        cf_sink_fmt(&g->out, "%s_int ", g->o->symbol);
    }
    cf_sink_puts(&g->out, name);
    if (list != 0) {
        cf_sink_fmt(&g->out, "[%zu]", list);
    }
    cf_sink_putc(&g->out, ';');
}

static cf_bool cg_int(cg_ctx* g, const cf_entry* e) {
    const cf_i64 v = e->selected->value.u.i;

    if (!g->o->int64 && (v < -2147483647 || v > 2147483647)) {
        return cg_refuse(g, e->key, "it needs 64 bits: pass --int64");
    }
    if (v == CF_I64_MIN) {
        cf_sink_puts(&g->out, "(-9223372036854775807LL - 1)");
    } else {
        cf_sink_fmt(&g->out, "%I%s", v, g->o->int64 ? "LL" : "L");
    }
    return CF_TRUE;
}

static cf_bool cg_constant(cg_ctx* g, size_t i) {
    const cf_entry* e = g->keys[i];
    const cf_value* v = &e->selected->value;

    switch (v->type) {
    case CF_TYPE_BOOL:
        cf_sink_puts(&g->out, v->u.b ? "1" : "0");
        return CF_TRUE;
    case CF_TYPE_INT:
        return cg_int(g, e);
#if CF_WITH_REAL
    case CF_TYPE_REAL:
        return cg_real(g, e);
#endif
    case CF_TYPE_TEXT:
        if (memchr(v->u.t.p, '\0', v->u.t.n) != NULL) {
            return cg_refuse(g, e->key, "its text holds a NUL, which ends a C string");
        }
        cg_text(g, i);
        return CF_TRUE;
    case CF_TYPE_NULL:
#if !CF_WITH_REAL
    case CF_TYPE_REAL:
#endif
    default:
        return cg_refuse(g, e->key, "its value has no type in C");
    }
}

static void cg_place(cg_ctx* g, const cf_entry* e) {
    cf_sink_puts(&g->out, "/* ");
    cg_comment(&g->out, cg_source(g, e));
    if (e->selected->at != NULL) {
        cf_sink_puts(&g->out, ", ");
        cg_comment(&g->out, e->selected->at);
    }
    cf_sink_puts(&g->out, " */\n");
}

/* The place in keys[lo, hi) of the group's `count`, or hi. */
static size_t cg_count(const cg_ctx* g, size_t lo, size_t hi, size_t at) {
    while (lo < hi && strcmp(g->keys[lo]->key + at, ".count") != 0) {
        ++lo;
    }
    return lo;
}

/* Whether keys[lo, hi), all under one name whose text ends at `at`, are a list
   and not a table. The library decides it from every key it has, so that a
   null, which is not among `keys`, is an element still. */
static cf_bool cg_is_list(const cg_ctx* g, size_t lo, size_t hi, size_t at) {
    const char*  key   = g->keys[lo]->key;
    const size_t count = cg_count(g, lo, hi, at);

    if (count == hi || g->keys[count]->selected->value.type != CF_TYPE_INT ||
        !cfi_ks_is_array(cf_keys(g->c), key, at)) {
        return CF_FALSE;
    }
    if (g->keys[count]->selected->value.u.i == 0) {
        /* A count alone: an empty list, if the contract has a list there. */
        const cf_def* d = cf_defset_find(cf_defs(g->c), key, at);

        if (d == NULL) { /* a list of tables has a definition of its length */
            const char* length = g->keys[count]->key;

            d = cf_defset_find(cf_defs(g->c), length, strlen(length));
            return (d != NULL && cf_defs(g->c)->tables != NULL) ? CF_TRUE : CF_FALSE;
        }
        return (d->list_mode != CF_LIST_NONE) ? CF_TRUE : CF_FALSE;
    }
    return CF_TRUE;
}

/* The first of keys[lo, hi), which are in their order, whose text from `at` on is
   not before `text`. */
static size_t cg_from(const cg_ctx* g, size_t lo, size_t hi, size_t at,
                      const char* text) {
    while (lo < hi) {
        const size_t mid = lo + ((hi - lo) / 2u);

        if (strcmp(g->keys[mid]->key + at, text) < 0) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

/* The place in keys[lo, hi) of the element `index`, or hi. */
static size_t cg_element(const cg_ctx* g, size_t lo, size_t hi, size_t at,
                         size_t index) {
    char   text[24];
    size_t k;

    (void)cf_fmt(text, sizeof text, ".%zu", index);
    k = cg_from(g, lo, hi, at, text);
    return (k < hi && strcmp(g->keys[k]->key + at, text) == 0) ? k : hi;
}

#define CG_NO_LIST                                                                     \
    "an array of arrays, or with a null, an empty table or both tables and values "    \
    "in it, has no plain C form; --target c-baked writes it"

/* A table of an array: its keys, and where in them their names start. */
typedef struct cg_table {
    size_t lo;
    size_t hi;
    size_t skip;
} cg_table;

/* The element `index` of the array keys[lo, hi); CF_FALSE where it is no table
   with something in it. */
static cf_bool cg_table_at(const cg_ctx* g, size_t lo, size_t hi, size_t at,
                           size_t index, cg_table* t) {
    char         text[24];
    const size_t n = cf_fmt(text, sizeof text, ".%zu.", index);

    t->lo   = cg_from(g, lo, hi, at, text);
    t->skip = at + n;
    for (t->hi = t->lo; t->hi < hi && strncmp(g->keys[t->hi]->key + at, text, n) == 0;
         ++t->hi) {
    }
    return (t->lo < t->hi && !cg_is_list(g, t->lo, t->hi, t->skip - 1u)) ? CF_TRUE
                                                                         : CF_FALSE;
}

/* Whether the key at `k`, a count, is an array's length: what is before it. */
static cf_bool cg_is_length(const cg_ctx* g, size_t k) {
    static const char count[] = ".count";
    const char*       key     = g->keys[k]->key;
    const size_t      n       = strlen(key);

    return (n >= sizeof count && strcmp(key + n - (sizeof count - 1u), count) == 0 &&
            g->keys[k]->selected->value.type == CF_TYPE_INT &&
            cfi_ks_is_array(cf_keys(g->c), key, n - (sizeof count - 1u)))
               ? CF_TRUE
               : CF_FALSE;
}

/* Whether `b` has the members, the types and the lengths of `a`: C has one struct
   for both. */
static cf_bool cg_same(cg_ctx* g, const cg_table* a, const cg_table* b) {
    size_t i;

    for (i = 0; i < a->hi - a->lo || i < b->hi - b->lo; ++i) {
        const size_t    ka     = a->lo + i;
        const size_t    kb     = b->lo + i;
        const cf_bool   length = (ka < a->hi) ? cg_is_length(g, ka) : CF_FALSE;
        int             order;
        const cf_value* va;
        const cf_value* vb;

        if (ka >= a->hi) {
            order = 1;
        } else if (kb >= b->hi) {
            order = -1;
        } else {
            order = strcmp(g->keys[ka]->key + a->skip, g->keys[kb]->key + b->skip);
        }
        if (order == 0) {
            va = &g->keys[ka]->selected->value;
            vb = &g->keys[kb]->selected->value;
            if (va->type == vb->type && length == cg_is_length(g, kb) &&
                (!length || va->u.i == vb->u.i)) {
                continue;
            }
        }
        /* The key that the other one has not, or that is another thing in `b`. */
        return cg_refuse(
            g, g->keys[(order < 0) ? ka : kb]->key,
            "the tables of this array differ here, and a C array has "
            "one struct; --include defaults writes every member, or --target "
            "c-baked writes them as they are");
    }
    return CF_TRUE;
}

static cf_bool cg_members(cg_ctx* g, cg_part part, size_t lo, size_t hi, size_t skip,
                          int depth);

/* An array of `n` tables, as an array of structs. */
static cf_bool cg_tables(cg_ctx* g, cg_part part, const char* name, size_t lo,
                         size_t hi, size_t at, size_t n, int depth) {
    cg_table first;
    cg_table t;
    size_t   i;

    memset(&first, 0, sizeof first);
    for (i = 0; i < n; ++i) {
        if (!cg_table_at(g, lo, hi, at, i, &t)) {
            return cg_refuse(g, g->keys[lo]->key, CG_NO_LIST);
        }
        if (i == 0) {
            first = t;
        } else if (!cg_same(g, &first, &t)) {
            return CF_FALSE;
        }
    }
    cg_indent(g, depth);
    if (part == CG_DECLARE) {
        cf_sink_puts(&g->out, "struct {\n");
        if (!cg_members(g, part, first.lo, first.hi, first.skip, depth + 1)) {
            return CF_FALSE;
        }
        cg_indent(g, depth);
        cf_sink_fmt(&g->out, "} %s[%zu];\n", name, n);
        cg_indent(g, depth);
        cf_sink_fmt(&g->out, "unsigned %s_count;\n", name);
        return CF_TRUE;
    }
    cf_sink_puts(&g->out, "{\n");
    for (i = 0; i < n; ++i) {
        (void)cg_table_at(g, lo, hi, at, i, &t);
        cg_indent(g, depth + 1);
        cg_place(g, g->keys[t.lo]);
        cg_indent(g, depth + 1);
        cf_sink_puts(&g->out, "{\n");
        if (!cg_members(g, part, t.lo, t.hi, t.skip, depth + 2)) {
            return CF_FALSE;
        }
        cg_indent(g, depth + 1);
        cf_sink_puts(&g->out, "},\n");
    }
    cg_indent(g, depth);
    cf_sink_fmt(&g->out, "}, %zuu,\n", n);
    return CF_TRUE;
}

static cf_bool cg_list(cg_ctx* g, cg_part part, const char* name, size_t lo, size_t hi,
                       size_t at, int depth) {
    /* As many as the group has, by cg_is_list. */
    const size_t    n = (size_t)g->keys[cg_count(g, lo, hi, at)]->selected->value.u.i;
    const cf_entry* first = g->keys[lo];
    cf_type         type  = CF_TYPE_INT;
    size_t          i;

    if (n == 0) {
        const cf_def* d = cf_defset_find(cf_defs(g->c), first->key, at);

        if (d == NULL) {
            return cg_refuse(g, first->key,
                             "an empty array of tables has no plain C form: nothing "
                             "says what its struct has; --target c-baked writes it");
        }
        type = d->type;
    } else if (cg_element(g, lo, hi, at, 0) == hi) {
        return cg_tables(g, part, name, lo, hi, at, n, depth);
    } else {
        /* a list of values */
    }
    for (i = 0; i < n; ++i) {
        const size_t    k = cg_element(g, lo, hi, at, i);
        const cf_entry* e;

        if (k >= hi) {
            return cg_refuse(g, first->key, CG_NO_LIST);
        }
        e = g->keys[k];
        if (i == 0) {
            type = e->selected->value.type;
        } else if (type != e->selected->value.type) {
            return cg_refuse(g, e->key,
                             "a list of more than one type has no plain C "
                             "form; --target c-baked writes it");
        }
    }
    cg_indent(g, depth);
    if (part == CG_DECLARE) {
        /* C89 has no array of none. */
        cg_declare(g, type, name, (n != 0) ? n : 1u);
        cf_sink_putc(&g->out, ' ');
        cg_place(g, first);
        cg_indent(g, depth);
        cf_sink_fmt(&g->out, "unsigned %s_count;\n", name);
        return CF_TRUE;
    }
    cf_sink_putc(&g->out, '{');
    for (i = 0; i < n; ++i) {
        cf_sink_puts(&g->out, (i == 0) ? "" : ", ");
        if (!cg_constant(g, cg_element(g, lo, hi, at, i))) {
            return CF_FALSE;
        }
    }
    cf_sink_fmt(&g->out, "%s}, %zuu,\n", (n == 0) ? "0" : "", n);
    return CF_TRUE;
}

/* The names one struct has given out. */
typedef struct cg_names {
    char** name;
    size_t count;
} cg_names;

/* The member for the `n` bytes at `segment`, with `suffix`, for the key
   alone. It lives as long as `s`; NULL when it is refused. */
static const char* cg_claim(cg_ctx* g, cg_names* s, const char* key,
                            const char* segment, size_t n, const char* suffix) {
    char*  made = (char*)malloc(n + CG_AROUND);
    size_t i;

    if (made == NULL) {
        (void)cg_refuse(g, key, "no room to write it");
        return NULL;
    }
    cg_member(made, segment, n);
    memcpy(made + strlen(made), suffix, strlen(suffix) + 1u);
    s->name[s->count++] = made;
    for (i = 0; i + 1u < s->count; ++i) {
        if (strcmp(s->name[i], made) == 0) {
            (void)cg_refuse(g, key, "another key makes the same C name");
            return NULL;
        }
    }
    return made;
}

/* The members made from keys[lo, hi), whose first `skip` bytes the caller
   has written: C89 has no name for what is empty, so each is a value, a
   list or a struct with something in it. */
static cf_bool cg_members(cg_ctx* g, cg_part part, size_t lo, size_t hi, size_t skip,
                          int depth) {
    cg_names names; /* a list has two: its own and its number's */
    size_t   i, end;
    cf_bool  ok = CF_TRUE;

    names.count = 0;
    names.name  = (char**)calloc(hi - lo, 2u * sizeof *names.name);
    if (names.name == NULL) {
        return cg_refuse(g, g->keys[lo]->key, "no room to write it");
    }
    for (; lo < hi && ok; lo = end) {
        const char*  key = g->keys[lo]->key;
        const size_t n   = strcspn(key + skip, ".");
        const size_t at  = skip + n;
        const char*  name;
        cf_bool      leaf = (key[at] == '\0') ? CF_TRUE : CF_FALSE;
        cf_bool      list;

        for (end = lo + 1u;
             !leaf && end < hi && strncmp(g->keys[end]->key, key, at + 1u) == 0;
             ++end) {
        }
        list = (!leaf && cg_is_list(g, lo, end, at)) ? CF_TRUE : CF_FALSE;
        name = cg_claim(g, &names, key, key + skip, n, "");
        ok   = (name != NULL &&
                (!list || cg_claim(g, &names, key, key + skip, n, "_count") != NULL))
                   ? CF_TRUE
                   : CF_FALSE;
        if (!ok) {
            break;
        }
        if (leaf) {
            cg_indent(g, depth);
            if (part == CG_DECLARE) {
                cg_declare(g, g->keys[lo]->selected->value.type, name, 0);
                cf_sink_putc(&g->out, ' ');
                cg_place(g, g->keys[lo]);
            } else {
                ok = cg_constant(g, lo);
                cf_sink_puts(&g->out, ",\n");
            }
        } else if (list) {
            ok = cg_list(g, part, name, lo, end, at, depth);
        } else {
            cg_indent(g, depth);
            cf_sink_puts(&g->out, (part == CG_DECLARE) ? "struct {\n" : "{\n");
            ok = cg_members(g, part, lo, end, at + 1u, depth + 1);
            cg_indent(g, depth);
            if (part == CG_DECLARE) {
                cf_sink_fmt(&g->out, "} %s;\n", name);
            } else {
                cf_sink_puts(&g->out, "},\n");
            }
        }
    }
    for (i = 0; i < names.count; ++i) {
        free(names.name[i]);
    }
    free((void*)names.name);
    return ok;
}

static void cg_upper(char* dst, const char* s) {
    for (; *s != '\0'; ++s) {
        *dst++ = (char)((*s >= 'a' && *s <= 'z') ? *s - 'a' + 'A' : *s);
    }
    *dst = '\0';
}

static cf_bool cg_plain(cg_ctx* g, cg_part part) {
    char        upper[GEN_SYMBOL_MAX + 1];
    const char* symbol = g->o->symbol;
    cf_bool     ok;

    cg_upper(upper, symbol);
    cg_head(g, "c");
    if (part == CG_DECLARE) {
        cf_sink_fmt(&g->out,
                    "#ifndef %s_CONFIG_H_INCLUDED\n#define %s_CONFIG_H_INCLUDED\n\n",
                    upper, upper);
        cf_sink_puts(&g->out, "#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n");
        cf_sink_fmt(&g->out, "typedef %s %s_int;\n\nstruct %s_config {\n",
                    g->o->int64 ? "long long" : "long", symbol, symbol);
        ok = cg_members(g, part, 0, g->count, 0, 1);
        cf_sink_fmt(&g->out, "};\n\nextern const struct %s_config %s_CONFIG;\n\n",
                    symbol, upper);
        cf_sink_puts(&g->out, "#ifdef __cplusplus\n}\n#endif\n\n#endif\n");
    } else {
        /* As it is: a header's name is no string literal and has no escapes.
           gen_c_header has refused the names that cannot be written. */
        cf_sink_fmt(&g->out, "#include \"%s\"\n\n", cg_base(g->o->header));
        cg_long_texts(g);
        cf_sink_fmt(&g->out, "const struct %s_config %s_CONFIG = {\n", symbol, upper);
        ok = cg_members(g, part, 0, g->count, 0, 1);
        cf_sink_puts(&g->out, "};\n");
    }
    return ok;
}

/* ------------------------------------------------------------------ *
 * The tables cf_baked.h reads
 * ------------------------------------------------------------------ */

/* A cf_i64 as C89 writes it anywhere: no literal past a 32-bit long. */
static void cg_i64(cf_sink* out, cf_i64 v) {
    if (v == CF_I64_MIN) {
        cf_sink_puts(out, "CF_I64_MIN");
    } else if (v >= -2147483647 && v <= 2147483647) {
        cf_sink_fmt(out, "%I", v);
    } else {
        const cf_u64 mag = (v < 0) ? (cf_u64)(-v) : (cf_u64)v;

        cf_sink_fmt(out, "%s(((cf_i64)%UUL << 31) | (cf_i64)%UUL)", (v < 0) ? "-" : "",
                    mag >> 31, mag & 0x7FFFFFFFu);
    }
}

static cf_bool cg_baked_entry(cg_ctx* g, size_t i) {
    static const char* const kinds[] = {"", "BOOL", "INT", "REAL", "TEXT"};
    const cf_entry*          e       = g->keys[i];
    const cf_value*          v       = &e->selected->value;
    char                     shown[CF_VALUE_TEXT_MAX];
    size_t                   n    = 0;
    int                      kind = 0;

    switch (v->type) {
    case CF_TYPE_BOOL:
        kind = 1;
        break;
    case CF_TYPE_INT:
        kind = 2;
        break;
    case CF_TYPE_REAL:
        kind = 3;
        break;
    case CF_TYPE_TEXT:
        kind = 4;
        n    = v->u.t.n;
        break;
    case CF_TYPE_NULL:
    default:
        return cg_refuse(g, e->key, "its value has no type in C");
    }
    cf_sink_puts(&g->out, "    CF_BAKED_ENTRY(");
    cg_literal(&g->out, e->key, strlen(e->key));
    cf_sink_fmt(&g->out, ", CF_BAKED_%s, ", kinds[kind]);
    if (v->type == CF_TYPE_INT) {
        cg_i64(&g->out, v->u.i);
    } else {
        cf_sink_puts(&g->out, (v->type == CF_TYPE_BOOL && v->u.b) ? "1" : "0");
    }
    cf_sink_puts(&g->out, ", ");
#if CF_WITH_REAL
    if (v->type == CF_TYPE_REAL) {
        if (!cg_real(g, e)) {
            return CF_FALSE;
        }
    } else
#endif
    {
        cf_sink_puts(&g->out, "0.0");
    }
    cf_sink_puts(&g->out, ", ");
    if (v->type == CF_TYPE_TEXT) {
        cg_text(g, i);
    } else {
        const size_t len = cf_value_to_text(v, shown, sizeof shown);

        cg_literal(&g->out, shown, len);
    }
    cf_sink_fmt(&g->out, ", %zuu, %s, ", n,
                gen_is_secret(g->c, e) ? "CF_TRUE" : "CF_FALSE");
    cg_literal(&g->out, cg_source(g, e), strlen(cg_source(g, e)));
    cf_sink_puts(&g->out, ", ");
    if (e->selected->at != NULL) {
        cg_literal(&g->out, e->selected->at, strlen(e->selected->at));
    } else {
        cf_sink_puts(&g->out, "NULL");
    }
    cf_sink_puts(&g->out, "),\n");
    return CF_TRUE;
}

static cf_bool cg_baked(cg_ctx* g) {
    const char* symbol = g->o->symbol;
    size_t      i;

    cg_head(g, "c-baked");
    cf_sink_fmt(&g->out,
                "#include <configforge/cf_baked.h>\n\n#include <stddef.h>\n\n"
                "extern const cf_baked %s;\n\n",
                symbol);
    cg_long_texts(g);
    cf_sink_fmt(&g->out, "static const cf_baked_entry %s_entries[] = {\n", symbol);
    for (i = 0; i < g->count; ++i) {
        if (!cg_baked_entry(g, i)) {
            return CF_FALSE;
        }
    }
    cf_sink_fmt(
        &g->out,
        "};\n\nconst cf_baked %s = {sizeof(cf_baked), %uu, %zuu, %s_entries};\n",
        symbol, 1u, g->count, symbol);
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * Both
 * ------------------------------------------------------------------ */

static cf_bool cg_write(cg_ctx* g, gen_c_part part, char* buf, size_t cap) {
    cf_bool ok;

    cf_sink_init(&g->out, buf, cap);
    if (part == GEN_C_BAKED) {
        ok = cg_baked(g);
    } else {
        ok = cg_plain(g, (part == GEN_C_HEADER) ? CG_DECLARE : CG_DEFINE);
    }
    cf_sink_terminate(&g->out);
    return ok;
}

char* gen_c_make(const cf_config* c, const gen_c_options* o, gen_c_part part, size_t* n,
                 cf_error* err) {
    cg_ctx g;
    char*  buf = NULL;

    if (!cg_init(&g, c, o)) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room to write C");
        return NULL;
    }
    if (g.count == 0) {
        (void)cf_error_set(err, CF_E_CONVERT, NULL, NULL, "there is nothing to write");
    } else if (!cg_write(&g, part, NULL, 0)) {
        (void)cf_error_set(err, CF_E_CONVERT, g.bad, NULL, "'%s': %s", g.bad, g.why);
    } else {
        *n  = g.out.len;
        buf = (char*)malloc(*n + 1u);
        if (buf == NULL) {
            (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room to write C");
        } else {
            (void)cg_write(&g, part, buf, *n + 1u);
        }
    }
    free((void*)g.keys);
    return buf;
}
