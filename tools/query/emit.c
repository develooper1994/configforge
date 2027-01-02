/*
 * emit.c - a bound plan written again as SQL (Y-44, D-246): the
 * coordinator's, which is SQLite's, and the standard's for --emit-sql,
 * with the binding manifest. Nothing here reads the statement's text: a
 * source() is lowered from the plan to a named relation.
 */

#include "source.h"

#include <configforge/cf_encoding.h>

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ *
 * The statement
 * ------------------------------------------------------------------ */

/* `s` between `q`s, a `q` inside doubled. */
static void quote(cf_sink* out, const char* s, char q) {
    cf_sink_putc(out, q);
    for (; *s != '\0'; ++s) {
        if (*s == q) {
            cf_sink_putc(out, q);
        }
        cf_sink_putc(out, *s);
    }
    cf_sink_putc(out, q);
}

static void name(cf_sink* out, const char* s) {
    quote(out, s, '"');
}

static void expr(cf_sink* out, const q_plan* p, const q_expr* e);

/* A condition inside another: AND and OR in parentheses. */
static void inner(cf_sink* out, const q_plan* p, const q_expr* e) {
    int wrap = e->kind == QX_AND || e->kind == QX_OR;

    cf_sink_puts(out, wrap ? "(" : "");
    expr(out, p, e);
    cf_sink_puts(out, wrap ? ")" : "");
}

static void expr(cf_sink* out, const q_plan* p, const q_expr* e) {
    const q_expr* a = e->args;

    switch (e->kind) {
    case QX_COLUMN:
        name(out, p->rel[e->rel].written);
        cf_sink_putc(out, '.');
        name(out, p->rel[e->rel].table->column[e->col]);
        break;
    case QX_STAR:
        cf_sink_putc(out, '*');
        break;
    case QX_NUMBER:
        cf_sink_puts(out, e->negated ? "-" : "");
        cf_sink_puts(out, e->text);
        break;
    case QX_STRING:
        quote(out, e->text, '\'');
        break;
    case QX_BLOB:
        cf_sink_putc(out, 'X');
        quote(out, e->text, '\'');
        break;
    case QX_CALL:
        cf_sink_puts(out, e->text);
        cf_sink_putc(out, '(');
        expr(out, p, a);
        cf_sink_putc(out, ')');
        break;
    case QX_TEXT:
        cf_sink_puts(out, e->text);
        for (; a != NULL; a = a->next) {
            cf_sink_puts(out, (a == e->args) ? "(" : ", ");
            expr(out, p, a);
        }
        cf_sink_putc(out, ')');
        break;
    case QX_JOIN:
        /* In parentheses: engines differ in what binds before it. */
        for (; a != NULL; a = a->next) {
            cf_sink_puts(out, (a == e->args) ? "(" : " || ");
            expr(out, p, a);
        }
        cf_sink_putc(out, ')');
        break;
    case QX_COMPARE:
        expr(out, p, a);
        cf_sink_putc(out, ' ');
        cf_sink_puts(out, e->text);
        cf_sink_putc(out, ' ');
        expr(out, p, a->next);
        break;
    case QX_ISNULL:
        expr(out, p, a);
        cf_sink_puts(out, e->negated ? " IS NOT NULL" : " IS NULL");
        break;
    case QX_IN:
        expr(out, p, a);
        cf_sink_puts(out, e->negated ? " NOT IN (" : " IN (");
        for (a = a->next; a != NULL; a = a->next) {
            expr(out, p, a);
            cf_sink_puts(out, (a->next != NULL) ? ", " : ")");
        }
        break;
    case QX_BETWEEN:
        expr(out, p, a);
        cf_sink_puts(out, e->negated ? " NOT BETWEEN " : " BETWEEN ");
        expr(out, p, a->next);
        cf_sink_puts(out, " AND ");
        expr(out, p, a->next->next);
        break;
    case QX_LIKE:
        expr(out, p, a);
        cf_sink_puts(out, e->negated ? " NOT LIKE " : " LIKE ");
        expr(out, p, a->next);
        if (a->next->next != NULL) {
            cf_sink_puts(out, " ESCAPE ");
            expr(out, p, a->next->next);
        }
        break;
    case QX_NOT:
        cf_sink_puts(out, "NOT ");
        inner(out, p, a);
        break;
    case QX_AND:
    case QX_OR:
        for (; a != NULL; a = a->next) {
            inner(out, p, a);
            if (a->next != NULL) {
                cf_sink_puts(out, (e->kind == QX_AND) ? " AND " : " OR ");
            }
        }
        break;
    }
}

static void table_ref(cf_sink* out, const q_relation* r, q_dialect d) {
    if (r->locator != NULL && d == Q_SQL_COORDINATOR) {
        cf_sink_puts(out, Q_SOURCE_FUNCTION "(");
        quote(out, r->locator, '\'');
        cf_sink_putc(out, ')');
    } else if (r->locator != NULL) {
        name(out, r->lowered);
    } else {
        /* The default namespace has no name in the standard, and is named
           only where the bare name could be another schema's table. */
        if (d == Q_SQL_COORDINATOR || r->main_named ||
            sqlite3_stricmp(r->table->schema, "main") != 0) {
            name(out, r->table->schema);
            cf_sink_putc(out, '.');
        }
        name(out, r->table->name);
    }
    cf_sink_puts(out, " AS ");
    name(out, r->written);
}

static void sort_keys(cf_sink* out, const q_plan* p, q_dialect d) {
    const q_sort* s;

    for (s = p->order; s != NULL; s = s->next) {
        int first = (s->nulls != 0) ? s->nulls == 1 : !s->desc;

        cf_sink_puts(out, (s == p->order) ? " ORDER BY " : ", ");
        if (s->output != NULL) {
            name(out, s->output);
        } else {
            expr(out, p, s->e);
        }
        cf_sink_puts(out, s->desc ? " DESC" : " ASC");
        /* The standard leaves the place of NULLs to the engine, so it is
           always said; SQLite has them first ascending, and says so only
           when the statement asked for the other. */
        if (d == Q_SQL_STANDARD || first == s->desc) {
            cf_sink_puts(out, first ? " NULLS FIRST" : " NULLS LAST");
        }
    }
}

static int has_aggregate(const q_expr* e) {
    for (; e != NULL; e = e->next) {
        if (e->kind == QX_CALL || has_aggregate(e->args)) {
            return 1;
        }
    }
    return 0;
}

/* Whether the plan is one group with no GROUP BY and no aggregate among its
   items, only in HAVING or ORDER BY. The standard has this, and SQLite
   takes it for a statement that is not grouped and refuses it. */
static int group_unseen(const q_plan* p) {
    const q_item* it;
    const q_sort* s;

    if (p->group != NULL) {
        return 0;
    }
    for (it = p->items; it != NULL; it = it->next) {
        if (has_aggregate(it->e)) {
            return 0;
        }
    }
    for (s = p->order; s != NULL; s = s->next) {
        if (s->output == NULL && has_aggregate(s->e)) {
            return 1;
        }
    }
    return has_aggregate(p->having);
}

void q_plan_sql(cf_sink* out, const q_plan* p, q_dialect d) {
    const q_item* it;
    const q_expr* g;
    size_t        i;

    cf_sink_puts(out, "SELECT ");
    for (it = p->items; it != NULL; it = it->next) {
        /* A count that is always there, over no rows as well, makes the group
           seen; the item keeps its value. */
        const int show = it == p->items && group_unseen(p);

        cf_sink_puts(out, show ? "CASE WHEN count(*) >= 0 THEN " : "");
        expr(out, p, it->e);
        cf_sink_puts(out, show ? " END AS " : " AS ");
        name(out, it->name);
        cf_sink_puts(out, (it->next != NULL) ? ", " : "");
    }
    for (i = 0; i < p->nrel; ++i) {
        const q_relation* r = &p->rel[i];

        cf_sink_puts(out, (i == 0)         ? " FROM "
                          : (r->join == 0) ? ", "
                          : (r->join == 1) ? " JOIN "
                                           : " LEFT JOIN ");
        table_ref(out, r, d);
        if (r->on != NULL) {
            cf_sink_puts(out, " ON ");
            expr(out, p, r->on);
        }
    }
    if (p->where != NULL) {
        cf_sink_puts(out, " WHERE ");
        expr(out, p, p->where);
    }
    for (g = p->group; g != NULL; g = g->next) {
        cf_sink_puts(out, (g == p->group) ? " GROUP BY " : ", ");
        expr(out, p, g);
    }
    if (p->having != NULL) {
        cf_sink_puts(out, " HAVING ");
        expr(out, p, p->having);
    }
    sort_keys(out, p, d);
    if (p->limit != NULL && d == Q_SQL_STANDARD) {
        cf_sink_puts(out, " FETCH FIRST ");
        cf_sink_puts(out, p->limit);
        cf_sink_puts(out, " ROWS ONLY");
    } else if (p->limit != NULL) {
        cf_sink_puts(out, " LIMIT ");
        cf_sink_puts(out, p->limit);
    }
}

/* ------------------------------------------------------------------ *
 * The binding manifest
 * ------------------------------------------------------------------ */

static void member(cf_sink* out, const char* key, const char* value) {
    cf_sink_json_string(out, key, strlen(key));
    cf_sink_puts(out, ": ");
    if (value == NULL) {
        cf_sink_puts(out, "null");
    } else {
        cf_sink_json_string(out, value, strlen(value));
    }
}

/* One relation; its keys always in this order. A connection is its
   profile's name, never a credential. */
static void relation(cf_sink* out, const q_relation* r) {
    const q_table* t = r->table;
    size_t         i;

    cf_sink_putc(out, '{');
    member(out, "name", (r->locator != NULL) ? r->lowered : t->name);
    cf_sink_puts(out, ", ");
    member(out, "schema",
           (r->locator == NULL &&
            (r->main_named || sqlite3_stricmp(t->schema, "main") != 0))
               ? t->schema
               : NULL);
    cf_sink_puts(out, ", ");
    member(out, "adapter", t->adapter);
    cf_sink_puts(out, ", ");
    member(out, "profile", t->profile);
    cf_sink_puts(out, ", ");
    member(out, "locator", t->locator);
    cf_sink_puts(out, ", ");
    member(out, "selector", t->selector);
    cf_sink_puts(out, ", \"columns\": [");
    for (i = 0; i < t->ncols; ++i) {
        cf_sink_puts(out, (i == 0) ? "{" : ", {");
        member(out, "name", t->column[i]);
        cf_sink_puts(out, ", ");
        member(out, "type", t->type[i]);
        cf_sink_putc(out, '}');
    }
    cf_sink_puts(out, "]");
    if (t->file != NULL) {
        cf_sink_puts(out, ", \"files\": [");
        for (i = 0; i < t->files; ++i) {
            cf_sink_puts(out, (i == 0) ? "" : ", ");
            cf_sink_json_string(out, t->file[i], strlen(t->file[i]));
        }
        cf_sink_putc(out, ']');
    }
    cf_sink_putc(out, '}');
}

/* The statement, "---", the manifest: relations in order of appearance, a
   bound source once however often it is read, each source() its own. No
   parameter is bound, so there is none. No time, nothing of the run. */
static void export_text(cf_sink* out, const q_plan* p) {
    size_t i, j;
    int    first = 1;

    q_plan_sql(out, p, Q_SQL_STANDARD);
    cf_sink_puts(out, "\n---\n{\"relations\": [");
    for (i = 0; i < p->nrel; ++i) {
        for (j = 0; j < i; ++j) {
            if (p->rel[i].locator == NULL && p->rel[j].table == p->rel[i].table) {
                break;
            }
        }
        if (j < i) {
            continue;
        }
        cf_sink_puts(out, first ? "" : ", ");
        first = 0;
        relation(out, &p->rel[i]);
    }
    cf_sink_puts(out, "], \"parameters\": []}\n");
}

char* q_emit(const q_plan* p, char* err, size_t cap) {
    cf_sink s;
    char*   text;

    if (p->nrel == 0) {
        (void)cf_fmt(err, cap, "a SELECT without FROM has no standard spelling");
        return NULL;
    }
    cf_sink_init(&s, NULL, 0);
    export_text(&s, p);
    text = (char*)malloc(s.len + 1u);
    if (text == NULL) {
        (void)cf_fmt(err, cap, "no room for the export");
        return NULL;
    }
    cf_sink_init(&s, text, s.len + 1u);
    export_text(&s, p);
    cf_sink_terminate(&s);
    if (!cf_encoding_check(NULL, text, s.len, NULL)) {
        (void)cf_fmt(err, cap,
                     "a name or a locator is not UTF-8: the manifest cannot hold it");
        free(text);
        return NULL;
    }
    return text;
}
