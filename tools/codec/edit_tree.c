/*
 * edit_tree.c - documents merged and taken apart by their values
 * (edit_tree.h, D-257). C89.
 *
 * The recursions are as deep as a document nests, which its reader bounds.
 */

#include "../control.h"
#include "edit_tree.h"

#include <string.h>

/* ------------------------------------------------------------------ *
 * Paths
 * ------------------------------------------------------------------ */

static size_t et_put(char* out, size_t at, const char* p, size_t n) {
    if (out != NULL) {
        memcpy(out + at, p, n);
    }
    return at + n;
}

/* `n`'s pointer into `out` at `at` (NULL: measured); a control byte as \xNN,
   which no pointer means and a terminal does not obey. */
static size_t et_write(const cv_node* n, char* out, size_t at) {
    size_t i;

    if (n->parent == NULL) {
        return at;
    }
    at = et_put(out, et_write(n->parent, out, at), "/", 1u);
    if (n->name == NULL) {
        char num[32];

        sprintf(num, "%lu", (unsigned long)n->pos);
        return et_put(out, at, num, strlen(num));
    }
    for (i = 0; i < n->nlen; ++i) {
        const unsigned char c = (unsigned char)n->name[i];

        if (c == '~' || c == '/') {
            at = et_put(out, at, (c == '~') ? "~0" : "~1", 2u);
        } else if (tool_is_control(n->name, i, n->nlen)) {
            char hex[5];

            sprintf(hex, "\\x%02x", (unsigned)c);
            at = et_put(out, at, hex, 4u);
        } else {
            at = et_put(out, at, &n->name[i], 1u);
        }
    }
    return at;
}

const char* et_pointer(cf_arena* ar, const cv_node* n) {
    const size_t len = et_write(n, NULL, 0u);
    char*        out = (char*)cf_arena_alloc(ar, len + 1u);

    if (out != NULL) {
        out[et_write(n, out, 0u)] = '\0';
    }
    return out;
}

const char* et_kind(const cv_node* n) {
    if (n->kind != CVN_VALUE) {
        return (n->kind == CVN_TABLE) ? "a table" : "an array";
    }
    switch (n->value.type) {
    case CF_TYPE_INT:
        return "an integer";
    case CF_TYPE_REAL:
        return "a real number";
    case CF_TYPE_BOOL:
        return "a boolean";
    case CF_TYPE_NULL:
        return "a null";
    case CF_TYPE_TEXT:
        break;
    }
    return "a text";
}

void et_place(FILE* to, const cv_node* n) {
    fputs((n->file->name != NULL) ? n->file->name : "", to);
    if (n->line != 0u) {
        fprintf(to, ":%lu", (unsigned long)n->line);
    }
    fprintf(to, " %s", et_kind(n));
}

/* The name of one step of a path, unescaped into `out`: its length, or
   (size_t)-1 for a tilde that is neither ~0 nor ~1. */
static size_t et_step(const char* p, size_t n, char* out) {
    size_t i;
    size_t len = 0;

    for (i = 0; i < n; ++i) {
        char c = p[i];

        if (c == '~') {
            ++i;
            if (i == n || (p[i] != '0' && p[i] != '1')) {
                return (size_t)-1;
            }
            c = (p[i] == '0') ? '~' : '/';
        }
        out[len++] = c;
    }
    return len;
}

/* One step of `path`, which is at `*p`, from the table `n`: its name, unescaped into
 *name, and `*p` past it. 0, or 2 with why in `err`. */
static int et_next(const cv_tree* t, const cv_node* n, const char* path, const char** p,
                   char** name, size_t* len, cf_error* err) {
    const char*  from = *p + 1;
    const size_t raw  = strcspn(from, "/");

    *name = (char*)cf_arena_alloc(t->ar, raw + 1u);
    if (*name == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "out of memory");
        return 2;
    }
    *len = et_step(from, raw, *name);
    if (*len == (size_t)-1) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                           "'%s' has a ~ that is neither ~0 (a tilde) nor ~1 (a "
                           "slash)",
                           path);
        return 2;
    }
    if (n->kind != CVN_TABLE) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                           "'%s' goes into %s at '%S', which is taken whole", path,
                           et_kind(n), path, (size_t)(*p - path));
        return 2;
    }
    *p = from + raw;
    return 0;
}

static int et_is_path(const char* path, cf_error* err) {
    if (*path != '/') {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                           "'%s' is not a path: one is /table/name", path);
        return 2;
    }
    return 0;
}

/* The member of that name that was not taken out or replaced, or NULL. */
static cv_node* et_member(const cv_tree* t, const cv_node* in, const char* name,
                          size_t n) {
    cv_node* m = cv_look(t, in, name, n);

    return (m != NULL && !m->left_out) ? m : NULL;
}

int et_find(const cv_tree* t, const char* path, cv_node** out, cf_error* err) {
    cv_node*    n  = t->root;
    const char* p  = path;
    int         rc = et_is_path(path, err);

    while (rc == 0 && *p == '/') {
        char*  name;
        size_t len;

        rc = et_next(t, n, path, &p, &name, &len, err);
        if (rc == 0) {
            n = et_member(t, n, name, len);
            if (n == NULL) {
                (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL, "%s has no '%S'",
                                   (t->file->name != NULL) ? t->file->name
                                                           : "the document",
                                   path, (size_t)(p - path));
                rc = 2;
            }
        }
    }
    *out = n;
    return rc;
}

const cv_node* et_toward(const cv_tree* t, const char* path) {
    static cf_error err = CF_ERROR_INIT; /* the frames stay under 2 KB */
    const cv_node*  n   = t->root;
    const char*     p   = path;

    cf_error_clear(&err);
    while (*p == '/') {
        const cv_node* m;
        char*          name;
        size_t         len;

        if (et_next(t, n, path, &p, &name, &len, &err) != 0 || *p != '/') {
            break;
        }
        m = et_member(t, n, name, len);
        if (m == NULL) {
            break;
        }
        n = m;
    }
    return n;
}

/* ------------------------------------------------------------------ *
 * Comparing
 * ------------------------------------------------------------------ */

static size_t et_live(const cv_node* n) {
    const cv_node* c;
    size_t         live = 0;

    for (c = n->first; c != NULL; c = c->next) {
        live += c->left_out ? 0u : 1u;
    }
    return live;
}

static cf_bool et_typed(const cv_node* n) {
    return ((n->file->codec->caps & CF_CODEC_TYPED) != 0u) ? CF_TRUE : CF_FALSE;
}

/* Equal and of one type. A text a typed format has as something else (a TOML
   date, a number no 64 bits hold) is no string of the same characters; one from
   a format with no types is only its characters. */
static cf_bool et_same_value(const cv_node* a, const cv_node* b, cf_bool spelt) {
    if (a->digits != NULL || b->digits != NULL) { /* the doubles may be one */
        return (a->digits != NULL && b->digits != NULL && a->ndigits == b->ndigits &&
                memcmp(a->digits, b->digits, a->ndigits) == 0)
                   ? CF_TRUE
                   : CF_FALSE;
    }
    if (a->value.type != b->value.type) {
        return CF_FALSE;
    }
    switch (a->value.type) {
    case CF_TYPE_INT:
        return (a->value.u.i == b->value.u.i) ? CF_TRUE : CF_FALSE;
    case CF_TYPE_BOOL:
        return (a->value.u.b == b->value.u.b) ? CF_TRUE : CF_FALSE;
    case CF_TYPE_REAL:
#if CF_WITH_REAL
    {
        /* its bits: a NaN is itself, and -0 is not 0 */
        unsigned char one[sizeof a->value.u.r];
        unsigned char two[sizeof b->value.u.r];

        memcpy(one, &a->value.u.r, sizeof one);
        memcpy(two, &b->value.u.r, sizeof two);
        return (memcmp(one, two, sizeof one) == 0) ? CF_TRUE : CF_FALSE;
    }
#endif
    case CF_TYPE_NULL:
        break;
    case CF_TYPE_TEXT:
        return (a->value.u.t.n == b->value.u.t.n &&
                memcmp(a->value.u.t.p, b->value.u.t.p, a->value.u.t.n) == 0 &&
                (a->textual == b->textual ||
                 (!spelt && (!et_typed(a) || !et_typed(b)))))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    return CF_TRUE;
}

cf_bool et_same(const cv_tree* t, const cv_node* a, const cv_node* b, cf_bool spelt) {
    const cv_node* x;
    const cv_node* y = b->first;

    if (a->kind != b->kind) {
        return CF_FALSE;
    }
    if (a->kind == CVN_VALUE) {
        return et_same_value(a, b, spelt);
    }
    if (et_live(a) != et_live(b)) {
        return CF_FALSE;
    }
    for (x = a->first; x != NULL; x = x->next) {
        if (x->left_out) {
            continue;
        }
        if (a->kind == CVN_TABLE) {
            y = cv_look(t, b, x->name, x->nlen);
        }
        if (y == NULL || y->left_out || !et_same(t, x, y, spelt)) {
            return CF_FALSE;
        }
        y = y->next;
    }
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * Merging
 * ------------------------------------------------------------------ */

void et_merge_init(et_merge* m, cv_tree* into, et_rule rule) {
    memset(m, 0, sizeof *m);
    m->into = into;
    m->rule = rule;
    m->last = &m->first;
}

static cf_bool et_conflicts(et_merge* m, cv_node* a, cv_node* b) {
    et_conflict* c = (et_conflict*)cf_arena_calloc(m->into->ar, sizeof *c);

    if (c == NULL) {
        return CF_FALSE;
    }
    c->a     = a;
    c->b     = b;
    c->path  = et_pointer(m->into->ar, a);
    *m->last = c;
    m->last  = &c->next;
    ++m->n;
    if (m->rule == ET_LAST && !cv_adopt(m->into, a->parent, b, a)) {
        return CF_FALSE;
    }
    return (c->path != NULL) ? CF_TRUE : CF_FALSE;
}

/* The members of `b` into `a`, taken out of `b`. */
static cf_bool et_table(et_merge* m, cv_node* a, cv_node* b) {
    cv_node* c  = b->first;
    cf_bool  ok = CF_TRUE;

    while (ok && c != NULL) {
        cv_node* next = c->next; /* `c` may leave this list */
        cv_node* mine;

        if (!c->left_out) {
            mine = cv_look(m->into, a, c->name, c->nlen);
            if (mine == NULL) {
                ok = cv_adopt(m->into, a, c, NULL);
            } else if (mine->kind == CVN_TABLE && c->kind == CVN_TABLE) {
                ok = et_table(m, mine, c);
            } else if (!et_same(m->into, mine, c, CF_FALSE)) {
                ok = et_conflicts(m, mine, c);
            } else {
                /* both have it */
            }
        }
        c = next;
    }
    return ok;
}

cf_bool et_merge_add(et_merge* m, const cv_tree* from) {
    return et_table(m, m->into->root, from->root);
}

/* ------------------------------------------------------------------ *
 * Taking apart
 * ------------------------------------------------------------------ */

cf_bool et_overlap(const cv_node* a, const cv_node* b) {
    const cv_node* n;

    for (n = a; n != NULL; n = n->parent) {
        if (n == b) {
            return CF_TRUE;
        }
    }
    for (n = b; n != NULL; n = n->parent) {
        if (n == a) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* `n` out of the list of the table it is in. */
static void et_unlink(cv_node* n) {
    cv_node* in = n->parent;

    if (n->prev != NULL) {
        n->prev->next = n->next;
    } else {
        in->first = n->next;
    }
    if (n->next != NULL) {
        n->next->prev = n->prev;
    } else {
        in->last = n->prev;
    }
}

/* The table `n` and those above it, opened in `part` from the root down. */
static cf_bool et_open(cv_tree* part, const cv_node* n) {
    if (n->parent != NULL && !et_open(part, n->parent)) {
        return CF_FALSE;
    }
    part->cur = cv_member(part, CVN_TABLE, n->name, n->nlen, NULL);
    return (part->cur != NULL) ? CF_TRUE : CF_FALSE;
}

cf_bool et_take(cv_tree* part, cv_tree* t, cv_node* n) {
    cv_node* in = n->parent;
    cf_bool  ok;

    cv_beside(part, t);
    ok = et_open(part, in);
    if (ok) {
        et_unlink(n);
        ok = cv_adopt(part, part->cur, n, NULL);
        while (in->parent != NULL && et_live(in) == 0u) {
            in->left_out = CF_TRUE;
            in           = in->parent;
        }
    }
    cv_shared(t, part);
    return ok;
}

const cv_node* et_left(const cv_tree* t, size_t* n) {
    const cv_node* c = t->root->first;

    *n = et_live(t->root);
    while (c != NULL && c->left_out) {
        c = c->next;
    }
    return c;
}

/* ------------------------------------------------------------------ *
 * Changing
 * ------------------------------------------------------------------ */

static int et_no_memory(cf_error* err) {
    (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "out of memory");
    return 2;
}

/* `n` as the member of `in` of that name. */
static int et_put_in(cv_tree* t, cv_node* in, cv_node* n, char* name, size_t len,
                     cv_node* old, cf_error* err) {
    n->name = name;
    n->nlen = len;
    return cv_adopt(t, in, n, old) ? 0 : et_no_memory(err);
}

/* A node in no table: the value `v`, or an empty table. */
static cv_node* et_made(cv_tree* t, cv_nkind kind, const cf_value* v) {
    cv_tree  made;
    cv_node* n = NULL;

    cv_beside(&made, t);
    made.cur = cv_member(&made, CVN_TABLE, NULL, 0u, NULL);
    if (made.cur != NULL) {
        n = cv_member(&made, kind, "", 0u, v);
    }
    cv_shared(t, &made);
    return n;
}

cv_node* et_value(cv_tree* t, const cf_value* v) {
    return et_made(t, CVN_VALUE, v);
}

/* The table that `path` is a name in, made when it is not there, and that name. */
static int et_reach(cv_tree* t, const char* path, cv_node** in, char** name,
                    size_t* len, cf_error* err) {
    cv_node*    n  = t->root;
    const char* p  = path;
    int         rc = et_is_path(path, err);

    while (rc == 0) {
        cv_node* m;

        rc = et_next(t, n, path, &p, name, len, err);
        if (rc != 0 || *p != '/') {
            break;
        }
        m = et_member(t, n, *name, *len);
        if (m == NULL) {
            m  = et_made(t, CVN_TABLE, NULL);
            rc = (m != NULL) ? et_put_in(t, n, m, *name, *len, NULL, err)
                             : et_no_memory(err);
        }
        n = m;
    }
    *in = n;
    return rc;
}

int et_set(cv_tree* t, const char* path, cv_node* n, const cv_node** was,
           cf_error* err) {
    cv_node* in = NULL;
    cv_node* old;
    char*    name = NULL;
    size_t   len  = 0;
    int      rc   = et_reach(t, path, &in, &name, &len, err);

    if (rc != 0) {
        return rc;
    }
    old  = et_member(t, in, name, len);
    *was = old;
    return et_put_in(t, in, n, name, len, old, err);
}

int et_remove(const cv_tree* t, const char* path, const cv_node** was, cf_error* err) {
    cv_node*  n;
    const int rc = et_find(t, path, &n, err);

    if (rc == 0) {
        n->left_out = CF_TRUE;
        *was        = n;
    }
    return rc;
}

int et_move(cv_tree* t, const char* from, const char* path, const cv_node** was,
            cf_error* err) {
    cv_node*       n;
    cv_node*       in = NULL;
    const cv_node* up;
    char*          name = NULL;
    size_t         len  = 0;
    int            rc   = et_find(t, from, &n, err);

    if (rc == 0) {
        rc = et_reach(t, path, &in, &name, &len, err);
    }
    if (rc != 0) {
        return rc;
    }
    if (et_member(t, in, name, len) != NULL) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                           "'%s' is there; --remove it first", path);
        return 2;
    }
    for (up = in; up != NULL; up = up->parent) {
        if (up == n) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL, "'%s' is inside '%s'",
                               path, from);
            return 2;
        }
    }
    et_unlink(n);
    *was = n;
    return et_put_in(t, in, n, name, len, NULL, err);
}
