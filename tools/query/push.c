/*
 * push.c - which columns and conditions of a bound statement a provider may
 * be given (Y-45, D-246). A condition is sent only when its answer there is
 * the coordinator's own: a column of the one use of the relation, compared
 * with a literal of its type, joined to the rest of WHERE by AND alone, and
 * never under the side of an outer join that makes NULLs.
 */

#include "provider.h"

#include <string.h>

/* Every column of `t` that the list of expressions reads. */
static void wanted(const q_plan* p, const q_table* t, const q_expr* e,
                   unsigned char* want) {
    for (; e != NULL; e = e->next) {
        if (e->kind == QX_COLUMN && p->rel[e->rel].table == t) {
            want[e->col] = 1u;
        }
        wanted(p, t, e->args, want);
    }
}

/* A literal that is a whole number of at most 18 digits, which no integer
   type of a provider's comparison cuts. */
static cf_bool whole(const q_expr* v) {
    size_t i;

    if (v->kind != QX_NUMBER) {
        return CF_FALSE;
    }
    for (i = 0; v->text[i] >= '0' && v->text[i] <= '9'; ++i) {
    }
    return (v->text[i] == '\0' && i != 0u && i <= 18u) ? CF_TRUE : CF_FALSE;
}

/* Why `v` cannot be compared with the column by the provider, or NULL. */
static const char* refused(const q_column* c, const q_expr* v) {
    const char* why = NULL;

    switch (c->push) {
    case Q_PUSH_INT:
        why = whole(v) ? NULL : "the literal is no whole number";
        break;
    case Q_PUSH_BOOL:
        why = (whole(v) && !v->negated &&
               (strcmp(v->text, "0") == 0 || strcmp(v->text, "1") == 0))
                  ? NULL
                  : "a boolean is compared with 0 or 1";
        break;
    case Q_PUSH_TEXT:
        why = (v->kind == QX_STRING) ? NULL : "the literal is no text";
        break;
    case Q_PUSH_NONE:
    case Q_PUSH_NULL:
    default:
        why = (c->reason != NULL) ? c->reason : "the column's type is compared here";
        break;
    }
    return why;
}

/* The operator with its sides changed over. */
static const char* turned(const char* op) {
    static const char* const pair[][2] = {
        {"<", ">"}, {"<=", ">="}, {">", "<"}, {">=", "<="}};
    size_t i;

    for (i = 0; i < sizeof pair / sizeof pair[0]; ++i) {
        if (strcmp(op, pair[i][0]) == 0) {
            return pair[i][1];
        }
    }
    return op;
}

static const char* spelled(cf_arena* ar, const q_expr* v) {
    const size_t n = strlen(v->text);
    char*        s = cf_arena_dup(ar, v->text, n);

    if (v->negated) {
        s = (char*)cf_arena_alloc(ar, n + 2u);
        if (s != NULL) {
            (void)cf_fmt(s, n + 2u, "-%s", v->text);
        }
    }
    return s;
}

/* One condition of WHERE as a filter over `t`: 1 taken, 0 not, with the
   reason in *why when it is about `t` alone, -1 without room. */
static int filter(cf_arena* ar, const q_plan* p, const q_table* t,
                  const q_relation_desc* d, const q_expr* e, q_filter* f,
                  const char** why) {
    const q_expr* a  = e->args;
    const q_expr* v  = (a != NULL) ? a->next : NULL;
    const char*   op = e->text;

    *why = NULL;
    if (a == NULL) {
        return 0;
    }
    if (e->kind == QX_COMPARE && a->kind != QX_COLUMN) {
        const q_expr* side = a;
        a                  = v;
        v                  = side;
        op                 = turned(op);
    }
    if (a == NULL || a->kind != QX_COLUMN || p->rel[a->rel].table != t) {
        return 0;
    }
    if (e->kind == QX_ISNULL) {
        if (d->column[a->col].push == Q_PUSH_NONE) {
            *why = d->column[a->col].reason;
            return 0;
        }
        f->column = (size_t)a->col;
        f->op     = e->negated ? "IS NOT NULL" : "IS NULL";
        f->value  = NULL;
        return 1;
    }
    if (e->kind != QX_COMPARE || v->kind == QX_TEXT || v->kind == QX_JOIN) {
        *why = "only a comparison with a literal and IS NULL are sent";
        return 0;
    }
    if (v->kind == QX_COLUMN) {
        return 0;
    }
    *why = refused(&d->column[a->col], v);
    if (*why != NULL) {
        return 0;
    }
    f->column = (size_t)a->col;
    f->op     = op;
    f->value  = spelled(ar, v);
    return (f->value != NULL) ? 1 : -1;
}

static void not_sent(const q_plan* p, const q_relation_desc* d, const q_expr* e,
                     const char* why) {
    fprintf(stderr, "query: %s: evaluated here: ", d->identity);
    (void)fwrite(p->sql + e->at, 1, e->end - e->at, stderr);
    fprintf(stderr, " (%s)\n", why);
}

/* The one use of `t` in the statement, or -1 with the reason. */
static int only_use(const q_plan* p, const q_table* t, const char** why) {
    int    use = -1;
    size_t i;

    *why = NULL;
    for (i = 0; i < p->nrel; ++i) {
        if (p->rel[i].table == t) {
            if (use >= 0) {
                *why = "the statement reads the table more than once";
                return -1;
            }
            use = (int)i;
        }
    }
    if (use >= 0 && p->rel[use].join == 2) {
        *why = "the table is the right side of a LEFT JOIN";
        use  = -1;
    }
    return use;
}

int q_push_plan(cf_arena* ar, const q_plan* plan, const q_table* t,
                const q_relation_desc* d, cf_bool on, q_scan* out, char* err,
                size_t cap) {
    const q_expr* e = plan->where;
    const q_item* it;
    const q_sort* o;
    const char*   whole_why;
    size_t        room = 1u;
    size_t        i;

    out->want    = (unsigned char*)cf_arena_calloc(ar, d->count + 1u);
    out->project = on;
    if (e != NULL && e->kind == QX_AND) {
        for (e = e->args; e != NULL; e = e->next) {
            ++room;
        }
        e = plan->where->args;
    }
    out->filter = (q_filter*)cf_arena_calloc(ar, room * sizeof *out->filter);
    if (out->want == NULL || out->filter == NULL) {
        (void)cf_fmt(err, cap, "no room for the scan of '%s'", d->identity);
        return 2;
    }
    for (it = plan->items; it != NULL; it = it->next) {
        wanted(plan, t, it->e, out->want);
    }
    for (o = plan->order; o != NULL; o = o->next) {
        /* A result column's name is bound to no relation: its item is above. */
        if (o->output == NULL) {
            wanted(plan, t, o->e, out->want);
        }
    }
    for (i = 0; i < plan->nrel; ++i) {
        wanted(plan, t, plan->rel[i].on, out->want);
    }
    wanted(plan, t, plan->where, out->want);
    wanted(plan, t, plan->group, out->want);
    wanted(plan, t, plan->having, out->want);
    if (!on) {
        return 0;
    }
    if (only_use(plan, t, &whole_why) < 0 && whole_why == NULL) {
        return 0; /* bound, and not read */
    }
    while (e != NULL) {
        const char* why  = NULL;
        int         took = filter(ar, plan, t, d, e, &out->filter[out->filters], &why);

        if (took < 0) {
            (void)cf_fmt(err, cap, "no room for the scan of '%s'", d->identity);
            return 2;
        }
        if (took == 1 && whole_why != NULL) {
            why = whole_why;
        } else if (took == 1) {
            ++out->filters;
        }
        if (why != NULL && out->explain) {
            not_sent(plan, d, e, why);
        }
        e = (plan->where->kind == QX_AND) ? e->next : NULL;
    }
    return 0;
}
