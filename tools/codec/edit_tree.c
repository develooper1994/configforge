/*
 * edit_tree.c - documents merged and taken apart by their values
 * (edit_tree.h, D-257). C89.
 *
 * The recursions are as deep as a document nests, which its reader bounds.
 */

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
        } else if (c < 0x20u || c == 0x7Fu) {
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

static const char* et_kind(const cv_node* n) {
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

int et_find(const cv_tree* t, const char* path, cv_node** out, cf_error* err) {
    cv_node*    n = t->root;
    const char* p = path;

    if (*p != '/') {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                           "'%s' is not a path: one is /table/name", path);
        return 2;
    }
    while (*p == '/') {
        const char*  from = p + 1;
        const size_t len  = strcspn(from, "/");
        char*        name = (char*)cf_arena_alloc(t->ar, len + 1u);
        size_t       got;

        if (name == NULL) {
            (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "out of memory");
            return 2;
        }
        got = et_step(from, len, name);
        if (got == (size_t)-1) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                               "'%s' has a ~ that is neither ~0 (a tilde) nor ~1 (a "
                               "slash)",
                               path);
            return 2;
        }
        if (n->kind != CVN_TABLE) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                               "'%s' goes into %s at '%S', which is taken whole", path,
                               et_kind(n), path, (size_t)(p - path));
            return 2;
        }
        n = cv_look(t, n, name, got);
        if (n == NULL) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL, "%s has no '%S'",
                               (t->file->name != NULL) ? t->file->name : "the document",
                               path, (size_t)(from + len - path));
            return 2;
        }
        p = from + len;
    }
    *out = n;
    return 0;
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
static cf_bool et_same_value(const cv_node* a, const cv_node* b) {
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
                (a->textual == b->textual || !et_typed(a) || !et_typed(b)))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    return CF_TRUE;
}

/* `a` and `b`, both in `t`'s member table: a table's members in any order, an
   array's in theirs. */
static cf_bool et_same(const cv_tree* t, const cv_node* a, const cv_node* b) {
    const cv_node* x;
    const cv_node* y = b->first;

    if (a->kind != b->kind) {
        return CF_FALSE;
    }
    if (a->kind == CVN_VALUE) {
        return et_same_value(a, b);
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
        if (y == NULL || !et_same(t, x, y)) {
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
            } else if (!et_same(m->into, mine, c)) {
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
