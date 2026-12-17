/* Compare nested mappings by their typed reader events. An array of tables
   or scalar arrays is compared by element: element i of the array a has
   path ["a"][i]. Each member of an indexed table is an entry, and each
   indexed array is one entry. Only one indexed level is supported. */
#include "configforge/cf_define.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_serialize.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DIFF_FLOOR ((size_t)1048576)
#define DIFF_FACTOR 64u
#define DIFF_SEGMENTS 64u

/* A name segment is {p, n}; an index segment has p == NULL and n the number. */
typedef struct seg {
    const char* p;
    size_t      n;
} seg;

enum { ENTRY_SCALAR, ENTRY_ARRAY, ENTRY_TABLES, ENTRY_ARRAYS };

typedef struct array_item {
    struct array_item* next;
    cf_value           value;
} array_item;

typedef struct entry {
    struct entry* next;
    const seg*    path;
    size_t        depth;
    size_t        ordinal;
    int           kind;
    union {
        cf_value    scalar;
        array_item* items;
    } value;
} entry;

typedef struct side {
    cf_arena*    arena;
    size_t       remaining;
    size_t       count;
    entry*       first;
    entry*       last;
    entry**      ordered;
    size_t       tables;
    cf_bool      seen;
    seg*         stack;
    array_item** array_next;
    entry*       array;
    entry*       outer;
    cf_bool      in_inner;
    cf_bool      in_element;
    size_t       element;
    size_t       element_tables;
} side;

static void* reserve_work(void* ctx, size_t n) {
    side* s = (side*)ctx;
    if (n == 0) {
        n = 1;
    }
    if (n > s->remaining) {
        return NULL;
    }
    s->remaining -= n;
    return cf_arena_alloc(s->arena, n);
}

static char* reserve_text(void* ctx, size_t n) {
    return (char*)reserve_work(ctx, n);
}

static char* copy_span(side* s, const char* p, size_t n) {
    char* copy = reserve_text(s, n);
    if (copy != NULL && n != 0) {
        memcpy(copy, p, n);
    }
    return copy;
}

static cf_bool begin_table(void* ctx, const char* name, size_t n) {
    side* s = (side*)ctx;
    if (name == NULL && s->array != NULL) {
        entry* a = s->array;
        if (s->in_element || s->outer != NULL || s->tables + 2 > DIFF_SEGMENTS) {
            return CF_FALSE;
        }
        if (a->kind == ENTRY_ARRAY) {
            if (a->value.items != NULL) {
                return CF_FALSE;
            }
            a->kind       = ENTRY_TABLES;
            s->array_next = NULL;
            s->element    = 0;
        }
        s->stack[s->tables - 1] = a->path[a->depth - 1];
        s->stack[s->tables].p   = NULL;
        s->stack[s->tables].n   = s->element++;
        s->tables += 2;
        s->element_tables = s->tables;
        s->in_element     = CF_TRUE;
        return CF_TRUE;
    }
    if (s->array_next != NULL || (s->array != NULL && !s->in_element)) {
        return CF_FALSE;
    }
    if (name == NULL) {
        if (s->tables != 0) {
            return CF_FALSE;
        }
        s->tables = 1;
        s->seen   = CF_TRUE;
        return CF_TRUE;
    }
    if (s->tables == 0 || s->tables >= DIFF_SEGMENTS) {
        return CF_FALSE;
    }
    s->stack[s->tables - 1].p = copy_span(s, name, n);
    if (s->stack[s->tables - 1].p == NULL) {
        return CF_FALSE;
    }
    s->stack[s->tables - 1].n = n;
    ++s->tables;
    return CF_TRUE;
}

/* Guarantee: link a completed path only when there is room for the entry. */
static entry* append_entry(side* s, const seg* path, size_t depth) {
    entry* e = (entry*)reserve_work(s, sizeof *e);
    if (e == NULL) {
        return NULL;
    }
    e->path    = path;
    e->depth   = depth;
    e->ordinal = s->count++;
    e->next    = NULL;
    if (s->last != NULL) {
        s->last->next = e;
    } else {
        s->first = e;
    }
    s->last = e;
    return e;
}

static entry* record_entry(side* s, const char* name, size_t n) {
    seg* path;
    if (s->tables == 0 || name == NULL) {
        return NULL;
    }
    path = (seg*)reserve_work(s, s->tables * sizeof *path);
    if (path == NULL) {
        return NULL;
    }
    memcpy(path, s->stack, (s->tables - 1) * sizeof *path);
    path[s->tables - 1].p = copy_span(s, name, n);
    if (path[s->tables - 1].p == NULL) {
        return NULL;
    }
    path[s->tables - 1].n = n;
    return append_entry(s, path, s->tables);
}

/* Guarantee: extend the outer path by one segment within DIFF_SEGMENTS. */
static entry* record_indexed(side* s, const entry* outer, size_t index) {
    const size_t depth = outer->depth + 1;
    seg*         path;
    if (depth > DIFF_SEGMENTS) {
        return NULL;
    }
    path = (seg*)reserve_work(s, depth * sizeof *path);
    if (path == NULL) {
        return NULL;
    }
    memcpy(path, outer->path, outer->depth * sizeof *path);
    path[outer->depth].p = NULL;
    path[outer->depth].n = index;
    return append_entry(s, path, depth);
}

static cf_bool begin_array(void* ctx, const char* name, size_t n) {
    side*  s = (side*)ctx;
    entry* e;
    if (name == NULL && s->array != NULL && !s->in_element && !s->in_inner) {
        entry* a = s->array;
        if (a->kind == ENTRY_ARRAY && a->value.items == NULL) {
            a->kind    = ENTRY_ARRAYS;
            s->outer   = a;
            s->element = 0;
        }
        if (a->kind != ENTRY_ARRAYS) {
            return CF_FALSE;
        }
        e = record_indexed(s, s->outer, s->element++);
        if (e == NULL) {
            return CF_FALSE;
        }
        e->kind        = ENTRY_ARRAY;
        e->value.items = NULL;
        s->array_next  = &e->value.items;
        s->in_inner    = CF_TRUE;
        return CF_TRUE;
    }
    if (s->array_next != NULL || (s->array != NULL && !s->in_element)) {
        return CF_FALSE;
    }
    e = record_entry(s, name, n);
    if (e == NULL) {
        return CF_FALSE;
    }
    e->kind        = ENTRY_ARRAY;
    e->value.items = NULL;
    s->array_next  = &e->value.items;
    if (!s->in_element) {
        s->array = e;
    }
    return CF_TRUE;
}

static cf_bool end_container(void* ctx) {
    side* s = (side*)ctx;
    if (s->in_inner) {
        s->array_next = NULL;
        s->in_inner   = CF_FALSE;
        return CF_TRUE;
    }
    if (s->array_next != NULL) {
        s->array_next = NULL;
        if (!s->in_element) {
            s->array = NULL;
        }
        return CF_TRUE;
    }
    if (s->in_element && s->tables == s->element_tables) {
        s->tables -= 2;
        s->in_element = CF_FALSE;
        return CF_TRUE;
    }
    if (s->array != NULL && !s->in_element) {
        s->array = NULL;
        s->outer = NULL;
        return CF_TRUE;
    }
    if (s->tables == 0) {
        return CF_FALSE;
    }
    --s->tables;
    return CF_TRUE;
}

static cf_bool copy_value(side* s, cf_value* dest, const cf_value* src) {
    *dest = *src;
    if (src->type == CF_TYPE_TEXT) {
        dest->u.t.p = copy_span(s, src->u.t.p, src->u.t.n);
        return dest->u.t.p != NULL;
    }
    return CF_TRUE;
}

static cf_bool scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                      cf_bool textual, const cf_loc* at) {
    side*  s = (side*)ctx;
    entry* e;
    (void)textual;
    (void)at;
    if (s->array_next != NULL) {
        array_item* item;
        if (name != NULL) {
            return CF_FALSE;
        }
        item = (array_item*)reserve_work(s, sizeof *item);
        if (item == NULL || !copy_value(s, &item->value, v)) {
            return CF_FALSE;
        }
        item->next     = NULL;
        *s->array_next = item;
        s->array_next  = &item->next;
        return CF_TRUE;
    }
    if (s->outer != NULL) {
        return CF_FALSE;
    }
    e = record_entry(s, name, n);
    if (e == NULL) {
        return CF_FALSE;
    }
    e->kind = ENTRY_SCALAR;
    return copy_value(s, &e->value.scalar, v);
}

static int key_order(const entry* a, const entry* b) {
    size_t depth = a->depth < b->depth ? a->depth : b->depth;
    size_t i;
    for (i = 0; i < depth; ++i) {
        const seg* x = &a->path[i];
        const seg* y = &b->path[i];
        size_t     n;
        int        cmp;
        if (x->p == NULL || y->p == NULL) {
            if (x->p != y->p) {
                return x->p == NULL ? -1 : 1;
            }
            if (x->n != y->n) {
                return x->n > y->n ? 1 : -1;
            }
            continue;
        }
        n   = x->n < y->n ? x->n : y->n;
        cmp = memcmp(x->p, y->p, n);
        if (cmp != 0) {
            return cmp;
        }
        if (x->n != y->n) {
            return x->n > y->n ? 1 : -1;
        }
    }
    return (a->depth > b->depth) - (a->depth < b->depth);
}

/* Equality does not need lexical ordering or prefix comparisons. */
static cf_bool key_equal(const entry* a, const entry* b) {
    size_t i;
    if (a->depth != b->depth) {
        return CF_FALSE;
    }
    for (i = 0; i < a->depth; ++i) {
        const seg* x = &a->path[i];
        const seg* y = &b->path[i];
        if (x->n != y->n || (x->p != y->p && (x->p == NULL || y->p == NULL ||
                                              memcmp(x->p, y->p, x->n) != 0))) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

static int entry_order(const void* pa, const void* pb) {
    const entry* a   = *(entry* const*)pa;
    const entry* b   = *(entry* const*)pb;
    int          cmp = key_order(a, b);
    if (cmp != 0) {
        return cmp;
    }
    return (b->ordinal > a->ordinal) - (b->ordinal < a->ordinal);
}

static size_t next_key(const side* s, size_t i) {
    const entry* first = s->ordered[i++];
    while (i < s->count && key_equal(first, s->ordered[i])) {
        ++i;
    }
    return i;
}

/* A name that holds an indexed array is defined once: a repeat would leave
   earlier indexed entries behind. */
static cf_bool no_repeated_tables(const side* s) {
    size_t i = 0;
    while (i < s->count) {
        size_t next = next_key(s, i);
        if (next - i > 1) {
            size_t k;
            for (k = i; k < next; ++k) {
                const int kind = s->ordered[k]->kind;
                if (kind == ENTRY_TABLES || kind == ENTRY_ARRAYS) {
                    return CF_FALSE;
                }
            }
        }
        i = next;
    }
    return CF_TRUE;
}

static cf_bool read_side(side* s, const char* path, const char* format) {
    cf_blob         blob;
    cf_doc_sink     sink;
    cf_error        err = CF_ERROR_INIT;
    const cf_codec* codec;
    entry*          e;

    s->arena = cf_arena_new(NULL, 0);
    s->stack = s->arena == NULL
                   ? NULL
                   : (seg*)cf_arena_alloc(s->arena, DIFF_SEGMENTS * sizeof *s->stack);
    if (s->stack == NULL || !cf_blob_file(&blob, s->arena, path, &err)) {
        return CF_FALSE;
    }
    codec = format != NULL ? cf_codec_by_name(format)
                           : cf_codec_detect(NULL, 0, &blob, path, NULL, NULL);
    if (codec == NULL || !cf_codec_can_read(codec)) {
        return CF_FALSE;
    }
    s->remaining = blob.n > ((size_t)-1 - DIFF_FLOOR) / DIFF_FACTOR
                       ? (size_t)-1
                       : DIFF_FLOOR + DIFF_FACTOR * blob.n;
    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.ctx          = s;
    sink.begin_table  = begin_table;
    sink.begin_array  = begin_array;
    sink.scalar       = scalar;
    sink.end          = end_container;
    sink.reserve_work = reserve_work;
    sink.reserve_text = reserve_text;
    if (!cf_codec_decode(codec, &blob, &sink, &err) || !s->seen || s->tables != 0 ||
        s->array_next != NULL || s->array != NULL || s->outer != NULL || s->in_inner ||
        s->in_element) {
        return CF_FALSE;
    }
    if (s->count == 0) {
        return CF_TRUE;
    }
    if (s->count > s->remaining / sizeof *s->ordered) {
        return CF_FALSE;
    }
    s->ordered = (entry**)reserve_work(s, s->count * sizeof *s->ordered);
    if (s->ordered == NULL) {
        return CF_FALSE;
    }
    for (e = s->first; e != NULL; e = e->next) {
        s->ordered[e->ordinal] = e;
    }
    qsort((void*)s->ordered, s->count, sizeof *s->ordered, entry_order);
    return no_repeated_tables(s);
}

static cf_bool write_segment(const seg* g) {
    static const char hex[] = "0123456789abcdef";
    size_t            i;
    if (g->p == NULL) {
        return fprintf(stdout, "[%lu]", (unsigned long)g->n) < 0 ? CF_FALSE : CF_TRUE;
    }
    if (fputs("[\"", stdout) == EOF) {
        return CF_FALSE;
    }
    for (i = 0; i < g->n; ++i) {
        unsigned char c = (unsigned char)g->p[i];
        if (c < 32 || c > 126) {
            if (fputs("\\x", stdout) == EOF || putchar(hex[c >> 4]) == EOF ||
                putchar(hex[c & 15]) == EOF) {
                return CF_FALSE;
            }
        } else {
            if ((c == '\\' || c == '"') && putchar('\\') == EOF) {
                return CF_FALSE;
            }
            if (putchar(c) == EOF) {
                return CF_FALSE;
            }
        }
    }
    return fputs("\"]", stdout) == EOF ? CF_FALSE : CF_TRUE;
}

/* The contract's definition for an entry whose path is all names without a
   dot (nothing inside an array of tables or of arrays), or NULL. */
static const cf_def* entry_def(const cf_defset* ds, const entry* e) {
    char   key[CF_KEY_MAX];
    size_t len = 0, i;
    if (ds == NULL || e->depth == 0) {
        return NULL;
    }
    for (i = 0; i < e->depth; ++i) {
        const seg* g = &e->path[i];
        if (g->p == NULL || memchr(g->p, '.', g->n) != NULL ||
            g->n + (i != 0 ? 1u : 0u) > sizeof key - len) {
            return NULL;
        }
        if (i != 0) {
            key[len++] = '.';
        }
        memcpy(key + len, g->p, g->n);
        len += g->n;
    }
    return cf_defset_find(ds, key, len);
}

/* A text in the definition's unit becomes the int in its base; a text that
   does not parse stays text. */
static void unit_value(const cf_def* d, cf_value* v) {
    cf_i64 out;
    if (d != NULL && d->unit != NULL && d->type == CF_TYPE_INT &&
        v->type == CF_TYPE_TEXT &&
        cf_unit_parse(d->unit, v->u.t.p, v->u.t.n, &out, NULL)) {
        cf_value_int(v, out);
    }
}

#define FLAG_RANGE 1u
#define FLAG_SECRET 2u

/* A third field naming what the contract says of the key, never a value or
   a bound (D-115): the flags in a fixed order, joined by a comma. */
static cf_bool write_head(const char* kind, const entry* e) {
    size_t i;
    if (e == NULL || fputs(kind, stdout) == EOF || fputs("\t$", stdout) == EOF) {
        return CF_FALSE;
    }
    for (i = 0; i < e->depth; ++i) {
        if (!write_segment(&e->path[i])) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

static cf_bool write_change(const char* kind, const entry* e, unsigned flags) {
    if (!write_head(kind, e)) {
        return CF_FALSE;
    }
    if (flags != 0 &&
        (putchar('\t') == EOF ||
         ((flags & FLAG_RANGE) != 0 && fputs("out-of-range", stdout) == EOF) ||
         (flags == (FLAG_RANGE | FLAG_SECRET) && putchar(',') == EOF) ||
         ((flags & FLAG_SECRET) != 0 && fputs("secret", stdout) == EOF))) {
        return CF_FALSE;
    }
    return putchar('\n') == EOF ? CF_FALSE : CF_TRUE;
}

static cf_bool value_equal(const cf_def* d, const cf_value* a, const cf_value* b) {
    if (d != NULL && d->unit != NULL && d->type == CF_TYPE_INT) {
        cf_value x = *a, y = *b;
        unit_value(d, &x);
        unit_value(d, &y);
        return cf_value_equal(&x, &y);
    }
    return cf_value_equal(a, b);
}

static cf_bool entry_equal(const cf_def* d, const entry* a, const entry* b) {
    const array_item* x;
    const array_item* y;
    if (a->kind != b->kind) {
        return CF_FALSE;
    }
    if (a->kind == ENTRY_TABLES || a->kind == ENTRY_ARRAYS) {
        return CF_TRUE;
    }
    if (a->kind == ENTRY_SCALAR) {
        return value_equal(d != NULL && d->list_mode == CF_LIST_NONE ? d : NULL,
                           &a->value.scalar, &b->value.scalar);
    }
    if (d != NULL && d->list_mode == CF_LIST_NONE) {
        d = NULL;
    }
    x = a->value.items;
    y = b->value.items;
    while (x != NULL && y != NULL) {
        if (!value_equal(d, &x->value, &y->value)) {
            return CF_FALSE;
        }
        x = x->next;
        y = y->next;
    }
    return x == NULL && y == NULL;
}

/* Whether a value of the right side is outside what the definition permits.
   A text in the definition's unit is converted first; a value of another
   type is not the contract's question. */
static cf_bool value_refused(const cf_def* d, const cf_value* v) {
    cf_value   x = *v;
    cf_refusal k;
    unit_value(d, &x);
    k = cf_def_refusal(d, &x);
    return (k == CF_REFUSAL_RANGE || k == CF_REFUSAL_ALLOWED ||
            k == CF_REFUSAL_TOO_SHORT || k == CF_REFUSAL_TOO_LONG)
               ? CF_TRUE
               : CF_FALSE;
}

/* What the contract says of an entry: out of range only for the right
   side's value of an added or changed key, secret for every kind. */
static unsigned flags_for_def(const cf_def* d, const entry* e, cf_bool judge) {
    unsigned flags = 0;
    if (d == NULL || e->kind == ENTRY_TABLES || e->kind == ENTRY_ARRAYS) {
        return 0;
    }
    if (judge) {
        if (e->kind == ENTRY_SCALAR) {
            if (value_refused(d, &e->value.scalar)) {
                flags |= FLAG_RANGE;
            }
        } else {
            const array_item* x;
            for (x = e->value.items; x != NULL; x = x->next) {
                if (value_refused(d, &x->value)) {
                    flags |= FLAG_RANGE;
                    break;
                }
            }
        }
    }
    if ((d->flags & CF_SENSITIVE) != 0) {
        flags |= FLAG_SECRET;
    }
    return flags;
}

static unsigned entry_flags(const cf_defset* ds, const entry* e, cf_bool judge) {
    return flags_for_def(entry_def(ds, e), e, judge);
}

static int compare(const cf_defset* ds, const side* left, const side* right) {
    size_t i = 0, j = 0;
    int    rc = 0;
    while (i < left->count || j < right->count) {
        const entry* a     = i < left->count ? left->ordered[i] : NULL;
        const entry* b     = j < right->count ? right->ordered[j] : NULL;
        int          order = a == NULL ? 1 : (b == NULL ? -1 : key_order(a, b));
        const char*  kind  = NULL;
        if (order < 0) {
            kind = "removed";
        } else if (order > 0) {
            kind = "added";
        } else if (!entry_equal(entry_def(ds, a), a, b)) {
            kind = "changed";
        }
        if (kind != NULL) {
            if (!write_change(kind, order > 0 ? b : a,
                              entry_flags(ds, order >= 0 ? b : a,
                                          order >= 0 ? CF_TRUE : CF_FALSE))) {
                return 2;
            }
            rc = 1;
        }
        if (order <= 0) {
            i = next_key(left, i);
        }
        if (order >= 0) {
            j = next_key(right, j);
        }
    }
    return fflush(stdout) == EOF ? 2 : rc;
}

static void usage(FILE* out) {
    (void)fputs("usage: configforge diff [--as-left FORMAT] [--as-right FORMAT] "
                "[--schema SCHEMA] [--] LEFT RIGHT\n"
                "       configforge diff --all [--as FORMAT] [--schema SCHEMA] [--] "
                "FILE...\n",
                out);
}

#define DRIFT_MAX 1024u

/* One line for a path the files do not all agree on: the groups of files
   (by 1-based position) that agree, smallest first, ties by first file; a
   group of files without the key is marked "-". No value (D-117). With a
   contract, then `out-of-range=` and the positions of the files whose value
   it refuses, and `secret` for a sensitive key (D-247). */
static cf_bool write_drift(const entry* e, const size_t* gid, const size_t* gfirst,
                           const size_t* gsize, const cf_bool* gabsent, size_t groups,
                           size_t n, const cf_bool* refused, cf_bool secret) {
    size_t   g, k, done = 0;
    cf_bool  first_refused = CF_TRUE;
    cf_bool* shown         = (cf_bool*)calloc(groups, sizeof *shown);
    if (shown == NULL || !write_head("drift", e)) {
        free(shown);
        return CF_FALSE;
    }
    while (done < groups) {
        size_t  best  = groups;
        cf_bool first = CF_TRUE;
        for (g = 0; g < groups; ++g) {
            if (!shown[g] && (best == groups || gsize[g] < gsize[best] ||
                              (gsize[g] == gsize[best] && gfirst[g] < gfirst[best]))) {
                best = g;
            }
        }
        if (best >= groups) {
            free(shown);
            return CF_FALSE;
        }
        shown[best] = CF_TRUE;
        ++done;
        if (putchar('\t') == EOF || (gabsent[best] && putchar('-') == EOF)) {
            free(shown);
            return CF_FALSE;
        }
        for (k = 0; k < n; ++k) {
            if (gid[k] == best) {
                if ((!first && putchar(',') == EOF) ||
                    fprintf(stdout, "%lu", (unsigned long)(k + 1)) < 0) {
                    free(shown);
                    return CF_FALSE;
                }
                first = CF_FALSE;
            }
        }
    }
    free(shown);
    if (refused != NULL) {
        for (k = 0; k < n; ++k) {
            if (!refused[k]) {
                continue;
            }
            if (fputs(first_refused ? "\tout-of-range=" : ",", stdout) == EOF ||
                fprintf(stdout, "%lu", (unsigned long)(k + 1)) < 0) {
                return CF_FALSE;
            }
            first_refused = CF_FALSE;
        }
    }
    if (secret && fputs("\tsecret", stdout) == EOF) {
        return CF_FALSE;
    }
    return putchar('\n') == EOF ? CF_FALSE : CF_TRUE;
}

/* N-way merge over the sorted entries: a cursor a file. `ds`, when not
   NULL, is the contract each file's value is judged by (C-12). */
static int drift(const cf_defset* ds, const char* format, char** files, size_t n) {
    side*         sides   = (side*)calloc(n, sizeof *sides);
    size_t*       cur     = (size_t*)calloc(n, sizeof *cur);
    size_t*       gid     = (size_t*)calloc(n, sizeof *gid);
    size_t*       gfirst  = (size_t*)calloc(n, sizeof *gfirst);
    size_t*       gsize   = (size_t*)calloc(n, sizeof *gsize);
    const entry** grep    = (const entry**)calloc(n, sizeof *grep);
    cf_bool*      gabsent = (cf_bool*)calloc(n, sizeof *gabsent);
    cf_bool*      refused = ds != NULL ? (cf_bool*)calloc(n, sizeof *refused) : NULL;
    size_t        k;
    int           rc = 2;
    if (sides == NULL || cur == NULL || gid == NULL || gfirst == NULL ||
        gsize == NULL || grep == NULL || gabsent == NULL ||
        (ds != NULL && refused == NULL)) {
        (void)fputs("diff: out of memory\n", stderr);
        goto done;
    }
    for (k = 0; k < n; ++k) {
        if (!read_side(&sides[k], files[k], format)) {
            (void)fprintf(stderr, "diff: input %lu refused\n", (unsigned long)(k + 1));
            goto done;
        }
    }
    rc = 0;
    for (;;) {
        const entry*  least  = NULL;
        size_t        groups = 0, absent = n;
        cf_bool       secret = CF_FALSE;
        const cf_def* def;
        for (k = 0; k < n; ++k) {
            if (cur[k] < sides[k].count &&
                (least == NULL || key_order(sides[k].ordered[cur[k]], least) < 0)) {
                least = sides[k].ordered[cur[k]];
            }
        }
        if (least == NULL) {
            break;
        }
        /* All entries in this group have the same path, independent of kind. */
        def = entry_def(ds, least);
        for (k = 0; k < n; ++k) {
            const entry* e = cur[k] < sides[k].count ? sides[k].ordered[cur[k]] : NULL;
            size_t       g;
            if (e != NULL && !key_equal(e, least)) {
                e = NULL;
            }
            if (refused != NULL) {
                unsigned flags = e != NULL ? flags_for_def(def, e, CF_TRUE) : 0;
                refused[k]     = (flags & FLAG_RANGE) != 0 ? CF_TRUE : CF_FALSE;
                if ((flags & FLAG_SECRET) != 0) {
                    secret = CF_TRUE;
                }
            }
            if (e == NULL) {
                g = absent == n ? groups : absent;
            } else {
                for (g = 0; g < n && g < groups; ++g) {
                    if (grep[g] != NULL && entry_equal(def, grep[g], e)) {
                        break;
                    }
                }
            }
            if (g >= n) {
                rc = 2;
                (void)fputs("diff: group limit exceeded\n", stderr);
                goto done;
            }
            if (g == groups) {
                ++groups;
                gfirst[g]  = k;
                gsize[g]   = 0;
                gabsent[g] = e == NULL ? CF_TRUE : CF_FALSE;
                grep[g]    = e;
                if (e == NULL) {
                    absent = g;
                }
            }
            gid[k] = g;
            ++gsize[g];
            if (e != NULL) {
                cur[k] = next_key(&sides[k], cur[k]);
            }
        }
        if (groups > 1) {
            if (!write_drift(least, gid, gfirst, gsize, gabsent, groups, n, refused,
                             secret)) {
                rc = 2;
                (void)fputs("diff: cannot write output\n", stderr);
                goto done;
            }
            rc = 1;
        }
    }
    if (fflush(stdout) == EOF) {
        rc = 2;
        (void)fputs("diff: cannot write output\n", stderr);
    }
done:
    if (sides != NULL) {
        for (k = 0; k < n; ++k) {
            cf_arena_free(sides[k].arena);
        }
    }
    free(sides);
    free(cur);
    free(gid);
    free(gfirst);
    free(gsize);
    free((void*)grep);
    free(gabsent);
    free(refused);
    return rc;
}

static int run_all(int argc, char** argv) {
    const char* format = NULL;
    const char* schema = NULL;
    cf_arena*   arena  = NULL;
    cf_defset   ds;
    int         i = 2, rc;
    while (i < argc && argv[i][0] == '-') {
        const char** slot;
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        slot = strcmp(argv[i], "--as") == 0       ? &format
               : strcmp(argv[i], "--schema") == 0 ? &schema
                                                  : NULL;
        if (slot == NULL || *slot != NULL || i + 1 == argc || argv[i + 1][0] == '-') {
            usage(stderr);
            return 2;
        }
        *slot = argv[i + 1];
        i += 2;
    }
    if (argc - i < 2 || argc - i > (int)DRIFT_MAX) {
        (void)fputs("diff: at least 2 and at most 1024 files\n", stderr);
        return 2;
    }
    /* Read as for two files, and before any of the files (C-12). */
    if (schema != NULL) {
        cf_error err = CF_ERROR_INIT;
        arena        = cf_arena_new(NULL, 0);
        if (arena == NULL || !cf_defset_init(&ds, arena, 0) ||
            !cf_defset_schema_file(&ds, schema, &err)) {
            (void)fprintf(stderr, "diff: schema refused: %s\n",
                          arena == NULL ? "cannot start" : err.message);
            cf_arena_free(arena);
            return 2;
        }
    }
    rc = drift(schema != NULL ? &ds : NULL, format, argv + i, (size_t)(argc - i));
    cf_arena_free(arena);
    return rc;
}

int main(int argc, char** argv) {
    const char* formats[2] = {NULL, NULL};
    const char* schema     = NULL;
    side        left, right;
    cf_arena*   schema_arena = NULL;
    cf_defset   ds;
    int         i = 1, ended = 0, rc = 2;
    if (argc == 2 && strcmp(argv[1], "--help") == 0) {
        usage(stdout);
        if (fflush(stdout) == EOF || ferror(stdout)) {
            (void)fputs("diff: cannot write output\n", stderr);
            return 2;
        }
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "--all") == 0) {
        return run_all(argc, argv);
    }
    while (i < argc && argv[i][0] == '-') {
        int index;
        if (strcmp(argv[i], "--") == 0) {
            ++i;
            ended = 1;
            break;
        }
        if (strcmp(argv[i], "--as-left") == 0) {
            index = 0;
        } else if (strcmp(argv[i], "--as-right") == 0) {
            index = 1;
        } else if (strcmp(argv[i], "--schema") == 0) {
            ++i;
            if (schema != NULL || i == argc || argv[i][0] == '-') {
                usage(stderr);
                return 2;
            }
            schema = argv[i++];
            continue;
        } else {
            usage(stderr);
            return 2;
        }
        ++i;
        if (formats[index] != NULL || i == argc || argv[i][0] == '-') {
            usage(stderr);
            return 2;
        }
        formats[index] = argv[i++];
    }
    if (argc - i != 2 || (!ended && argv[i + 1][0] == '-')) {
        usage(stderr);
        return 2;
    }
    memset(&left, 0, sizeof left);
    memset(&right, 0, sizeof right);
    if (schema != NULL) {
        cf_error err = CF_ERROR_INIT;
        schema_arena = cf_arena_new(NULL, 0);
        if (schema_arena == NULL || !cf_defset_init(&ds, schema_arena, 0) ||
            !cf_defset_schema_file(&ds, schema, &err)) {
            (void)fprintf(stderr, "diff: schema refused: %s\n",
                          schema_arena == NULL ? "cannot start" : err.message);
            cf_arena_free(schema_arena);
            return 2;
        }
    }
    if (!read_side(&left, argv[i], formats[0])) {
        (void)fputs("diff: left input refused\n", stderr);
    } else if (!read_side(&right, argv[i + 1], formats[1])) {
        (void)fputs("diff: right input refused\n", stderr);
    } else {
        rc = compare(schema != NULL ? &ds : NULL, &left, &right);
        if (rc == 2) {
            (void)fputs("diff: cannot write output\n", stderr);
        }
    }
    cf_arena_free(right.arena);
    cf_arena_free(left.arena);
    cf_arena_free(schema_arena);
    return rc;
}
