/*
 * update_db.c - UPDATE of a table in SQLite or PostgreSQL (Q-13, D-325). The
 * coordinator selects the rows as for a document (update.c); each is then found again
 * in the database by its key, by the provider that read it.
 */

#include "provider.h"
#include "update.h"

#include "configforge/cf_numeric.h"

#include <float.h>
#include <string.h>

/* ------------------------------------------------------------------ *
 * The values
 * ------------------------------------------------------------------ */

static const char* taken(const q_column* c) {
    static const char* const words[] = {"any value",  "a whole number", "a number",
                                        "a number",   "a string",       "a boolean",
                                        "NULL alone", "no value here"};

    return words[(int)c->takes];
}

static int no_fit(const q_update* u, const q_column* c, const char* what, char* err,
                  size_t cap) {
    (void)cf_fmt(err, cap, "%s: the column '%s' takes %s, not %s", u->e->locator,
                 c->name, taken(c), what);
    return 2;
}

/* Whether a column that is to hold numbers would make one of the text. */
static cf_bool reads_as_number(const char* s) {
    size_t digits = 0u;

    s += strspn(s, " \t\n\v\f\r");
    s += (*s == '-' || *s == '+') ? 1 : 0;
    digits += strspn(s, "0123456789");
    s += digits;
    if (*s == '.') {
        const size_t n = strspn(++s, "0123456789");

        digits += n;
        s += n;
    }
    if (digits != 0u && (*s == 'e' || *s == 'E')) {
        const char* p = s + 1;

        p += (*p == '-' || *p == '+') ? 1 : 0;
        if (*p >= '0' && *p <= '9') {
            s = p + strspn(p, "0123456789");
        }
    }
    s += strspn(s, " \t\n\v\f\r");
    return (digits != 0u && *s == '\0') ? CF_TRUE : CF_FALSE;
}

/* A number of a real's place, as the column keeps it. */
static int real_of(q_datum* d, const q_update* u, const q_column* c, double r,
                   char* err, size_t cap) {
    if (r > DBL_MAX || r < -DBL_MAX ||
        (c->width == 4u && (r > (double)FLT_MAX || r < -(double)FLT_MAX))) {
        return no_fit(u, c, "one past the largest it has", err, cap);
    }
    if (c->width == 4u) {
        volatile float f = (float)r;

        r = (double)f;
    }
    d->kind = Q_D_REAL;
    /* No sign on a zero: some versions of SQLite keep none in a column of reals. */
    d->r = (r == 0.0) ? 0.0 : r;
    return 0;
}

static int number_of(q_datum* d, const q_update* u, const q_column* c, const char* text,
                     cf_bool negated, char* err, size_t cap) {
    char     signed_text[64];
    cf_bool  whole = (text[strspn(text, "0123456789")] == '\0') ? CF_TRUE : CF_FALSE;
    cf_value v;

    if (strlen(text) + 2u > sizeof signed_text) {
        return no_fit(u, c, "a number of so many digits", err, cap);
    }
    (void)cf_fmt(signed_text, sizeof signed_text, "%s%s", negated ? "-" : "", text);
    if (c->takes == Q_T_TEXT || c->takes == Q_T_BLOB) {
        return no_fit(u, c, "a number", err, cap);
    }
    if (whole &&
        cf_value_from_text(CF_TYPE_INT, signed_text, strlen(signed_text), &v)) {
        const cf_i64 i = v.u.i;
        const cf_i64 half =
            (c->width != 0u && c->width < 8u) ? (cf_i64)1 << (8u * c->width - 1u) : 0;

        if (c->takes == Q_T_BOOL && i != 0 && i != 1) {
            return no_fit(u, c, "a number but 0 and 1", err, cap);
        }
        if (c->takes == Q_T_REAL) {
            return real_of(d, u, c, (double)i, err, cap);
        }
        if (c->takes == Q_T_INT && half != 0 && (i >= half || i < -half)) {
            return no_fit(u, c, "one past the largest it has", err, cap);
        }
        d->kind = Q_D_INT;
        d->i    = i;
        return 0;
    }
    if (c->takes == Q_T_BOOL || c->takes == Q_T_INT) {
        return no_fit(u, c, whole ? "one past 64 bits" : "a real", err, cap);
    }
    if (whole && c->takes != Q_T_REAL) {
        return no_fit(u, c, "one past 64 bits", err, cap);
    }
#if CF_WITH_REAL
    {
        if (cf_value_from_text(CF_TYPE_REAL, signed_text, strlen(signed_text), &v)) {
            const double r = v.u.r;

            if (c->takes == Q_T_NUMERIC && r > -9.2e18 && r < 9.2e18 &&
                (double)(cf_i64)r == r) {
                d->kind = Q_D_INT; /* which is what the column makes of it */
                d->i    = (cf_i64)r;
                return 0;
            }
            return real_of(d, u, c, r, err, cap);
        }
    }
#endif
    (void)cf_fmt(err, cap, "'%s' is no number this build holds", signed_text);
    return 2;
}

static size_t length_of(const q_datum* d, const q_column* c) {
    size_t n = d->n;

    while (c->padded && n > 0u && d->p[n - 1u] == ' ') {
        --n;
    }
    return n;
}

/* The literal of `set` as the column takes it, so that it reads back as it was given.
 */
static int datum_of(q_datum* d, const q_update* u, const q_column* c, const q_set* set,
                    char* err, size_t cap) {
    memset(d, 0, sizeof *d);
    if (c->takes == Q_T_NONE) {
        return no_fit(u, c, "one of a type that is not read", err, cap);
    }
    if (c->takes == Q_T_MADE) {
        (void)cf_fmt(err, cap, "%s: the database computes '%s', and nothing sets it",
                     u->e->locator, c->name);
        return 2;
    }
    if (set->as == NULL && strcmp(set->word, "null") == 0) {
        return 0;
    }
    if (set->as == NULL) {
        if (c->takes == Q_T_TEXT || c->takes == Q_T_REAL || c->takes == Q_T_BLOB ||
            (c->takes == Q_T_INT && c->width != 0u)) {
            return no_fit(u, c, "a boolean", err, cap);
        }
        d->kind = Q_D_INT;
        d->i    = (set->word[0] == 't') ? 1 : 0;
        return 0;
    }
    if (set->as->kind == QX_NUMBER) {
        return number_of(d, u, c, set->as->text, set->as->negated, err, cap);
    }
    if (c->takes != Q_T_TEXT && c->takes != Q_T_ANY && c->takes != Q_T_NUMERIC) {
        return no_fit(u, c, "a string", err, cap);
    }
    if (c->takes == Q_T_NUMERIC && reads_as_number(set->as->text)) {
        return no_fit(u, c, "a string that reads as one, which it would change", err,
                      cap);
    }
    d->kind = Q_D_TEXT;
    d->p    = set->as->text;
    d->n    = strlen(d->p);
    if (c->takes == Q_T_TEXT && c->width != 0u) {
        const size_t n       = length_of(d, c);
        size_t       letters = 0u;
        size_t       i;

        for (i = 0; i < n; ++i) {
            letters += (((unsigned char)d->p[i] & 0xc0u) != 0x80u) ? 1u : 0u;
        }
        /* The server would cut spaces at the end without a word. */
        if (letters > c->width) {
            return no_fit(u, c, "one that is longer than its type", err, cap);
        }
    }
    return 0;
}

static cf_bool same(const q_datum* a, const q_datum* b, const q_column* c) {
    const size_t n = length_of(a, c);

    if (a->kind != b->kind) {
        return CF_FALSE;
    }
    if (a->kind == Q_D_INT) {
        return (a->i == b->i) ? CF_TRUE : CF_FALSE;
    }
    if (a->kind == Q_D_REAL) {
        return (a->r == b->r) ? CF_TRUE : CF_FALSE;
    }
    return (n == length_of(b, c) && (n == 0u || memcmp(a->p, b->p, n) == 0)) ? CF_TRUE
                                                                             : CF_FALSE;
}

static void show(const q_datum* d, const q_column* c) {
    static const char hex[] = "0123456789abcdef";
    char              text[CF_VALUE_TEXT_MAX];
    cf_value          v;
    size_t            i;

    switch (d->kind) {
    case Q_D_INT:
        if (c != NULL && c->takes == Q_T_BOOL) {
            fputs((d->i != 0) ? "true" : "false", stdout);
            return;
        }
        cf_value_int(&v, d->i);
        break;
    case Q_D_REAL:
#if CF_WITH_REAL
        cf_value_real(&v, d->r);
        break;
#else
        printf("%.17g", d->r);
        return;
#endif
    case Q_D_TEXT:
        q_print_text(d->p, d->n);
        return;
    case Q_D_BLOB:
        fputs("x'", stdout);
        for (i = 0; i < d->n; ++i) {
            putchar(hex[(unsigned char)d->p[i] >> 4]);
            putchar(hex[(unsigned char)d->p[i] & 15u]);
        }
        putchar('\'');
        return;
    case Q_D_NULL:
    default:
        fputs("null", stdout);
        return;
    }
    (void)fwrite(text, 1, cf_value_to_text(&v, text, sizeof text), stdout);
}

/* ------------------------------------------------------------------ *
 * The rows
 * ------------------------------------------------------------------ */

typedef struct found {
    q_changes c;
    q_datum*  key; /* c.key, while it is filled */
    q_datum*  was; /* a row's values of c.col after another's */
    q_datum*  to;  /* and what they are to be, c.to */
    size_t    nkey;
} found;

/* What was read of a row: its key, then the columns that are set. */
static void staged_sql(cf_sink* out, const q_plan* plan, const q_staged* s,
                       const found* f) {
    size_t i;

    cf_sink_puts(out, "SELECT ");
    for (i = 0; i < s->d.nkey; ++i) {
        q_name_sql(out, s->d.column[s->d.key[i]].name);
        cf_sink_puts(out, ", ");
    }
    for (i = 0; i < f->c.cols; ++i) {
        cf_sink_puts(out, (i == 0u) ? "" : ", ");
        q_name_sql(out, s->d.column[f->c.col[i]].name);
    }
    cf_sink_puts(out, " FROM ");
    q_name_sql(out, plan->rel[0].table->schema);
    cf_sink_putc(out, '.');
    q_name_sql(out, plan->rel[0].table->name);
    cf_sink_puts(out, " WHERE ");
    cf_sink_puts(out, plan->items->e->text);
    cf_sink_puts(out, " = ?1");
}

/* A value of the coordinator's, its bytes in the arena. */
static int kept(cf_arena* ar, sqlite3_stmt* st, int i, q_datum* d) {
    const void* p = NULL;
    char*       copy;

    memset(d, 0, sizeof *d);
    switch (sqlite3_column_type(st, i)) {
    case SQLITE_INTEGER:
        d->kind = Q_D_INT;
        d->i    = (cf_i64)sqlite3_column_int64(st, i);
        return 0;
    case SQLITE_FLOAT:
        d->kind = Q_D_REAL;
        d->r    = sqlite3_column_double(st, i);
        return 0;
    case SQLITE_TEXT:
        d->kind = Q_D_TEXT;
        p       = sqlite3_column_text(st, i);
        break;
    case SQLITE_BLOB:
        d->kind = Q_D_BLOB;
        p       = sqlite3_column_blob(st, i);
        break;
    default:
        return 0;
    }
    d->n = (size_t)sqlite3_column_bytes(st, i);
    copy = (char*)cf_arena_alloc(ar, d->n + 1u);
    if (copy == NULL || (p == NULL && d->n != 0u)) {
        return 2;
    }
    if (d->n != 0u) {
        memcpy(copy, p, d->n);
    }
    copy[d->n] = '\0';
    d->p       = copy;
    return 0;
}

static int no_room(char* err, size_t cap) {
    (void)cf_fmt(err, cap, "no room for the changes");
    return 2;
}

/* What the columns of row `k` are to be, into `to`. */
static int values_of(q_datum* to, const q_update* u, const q_staged* s,
                     const q_plan* plan, const q_result* r, long k, char* err,
                     size_t cap) {
    char         digits[CF_VALUE_TEXT_MAX];
    const q_set* set;
    q_set        one;
    q_expr       as;
    int          rc = 0;

    for (set = plan->set; set != NULL && rc == 0; set = set->next) {
        rc = q_set_of(&one, &as, digits, set, r, k, err, cap);
        if (rc == 0) {
            rc = datum_of(to, u, &s->d.column[set->to->col], &one, err, cap);
        }
        ++to;
    }
    return rc;
}

/* The rows of `r` whose values are not yet what they are to be. */
static int find(sqlite3* db, q_update* u, const q_staged* s, const q_plan* plan,
                const q_result* r, found* f, char* err, size_t cap) {
    sqlite3_stmt* st = NULL;
    cf_sink       sql;
    char*         text;
    long          k;
    size_t        i;
    int           rc = 0;

    cf_sink_init(&sql, NULL, 0);
    staged_sql(&sql, plan, s, f);
    text = (char*)cf_arena_alloc(u->ar, sql.len + 1u);
    if (text == NULL) {
        return no_room(err, cap);
    }
    cf_sink_init(&sql, text, sql.len + 1u);
    staged_sql(&sql, plan, s, f);
    cf_sink_terminate(&sql);
    if (sqlite3_prepare_v2(db, text, -1, &st, NULL) != SQLITE_OK) {
        (void)cf_fmt(err, cap, "%s", sqlite3_errmsg(db));
        return 2;
    }
    for (k = 0; k < r->rows && rc == 0; ++k) {
        const cf_i64 row     = q_row_of(r, k);
        q_datum*     key     = &f->key[f->c.rows * f->nkey];
        q_datum*     was     = &f->was[f->c.rows * f->c.cols];
        q_datum*     to      = &f->to[f->c.rows * f->c.cols];
        cf_bool      changes = CF_FALSE;

        if (sqlite3_bind_int64(st, 1, (sqlite3_int64)row) != SQLITE_OK ||
            sqlite3_step(st) != SQLITE_ROW) {
            (void)cf_fmt(err, cap, "%s", sqlite3_errmsg(db));
            rc = 2;
        }
        for (i = 0; i < s->d.nkey + f->c.cols && rc == 0; ++i) {
            q_datum* d = (i < s->d.nkey) ? &key[i] : &was[i - s->d.nkey];

            rc = (kept(u->ar, st, (int)i, d) == 0) ? 0 : no_room(err, cap);
        }
        if (rc == 0) {
            rc = values_of(to, u, s, plan, r, k, err, cap);
        }
        if (rc == 0 && s->d.nkey == 0u) {
            memset(key, 0, sizeof *key);
            key->kind = Q_D_INT;
            key->i    = s->p->number(s->state, (size_t)(row - 1));
        }
        for (i = 0; i < f->c.cols && rc == 0; ++i) {
            if (!same(&was[i], &to[i], &s->d.column[f->c.col[i]])) {
                changes = CF_TRUE;
            }
        }
        f->c.rows += changes ? 1u : 0u;
        (void)sqlite3_reset(st);
    }
    (void)sqlite3_finalize(st);
    return rc;
}

/* t[3], or t["a", 1] for a key of two columns. */
static void show_row(const q_plan* plan, const q_staged* s, const found* f, size_t at) {
    size_t i;

    printf("%s[", plan->rel[0].table->name);
    for (i = 0; i < f->nkey; ++i) {
        fputs((i == 0u) ? "" : ", ", stdout);
        show(&f->key[at * f->nkey + i],
             (s->d.nkey != 0u) ? &s->d.column[s->d.key[i]] : NULL);
    }
    putchar(']');
}

/* The reason with the row it is about: a number as it is, and any other key by the
   place its row has among those that change. */
static void blame(const q_plan* plan, const found* f, char* err, size_t cap) {
    char           why[512];
    const q_datum* key = &f->key[f->c.at * f->nkey];

    (void)cf_fmt(why, sizeof why, "%s", err);
    if (f->nkey == 1u && key->kind == Q_D_INT) {
        (void)cf_fmt(err, cap, "%s[%I]: %s; nothing is changed",
                     plan->rel[0].table->name, key->i, why);
    } else if (f->nkey == 1u && key->kind == Q_D_TEXT) {
        size_t n = (key->n < 60u) ? key->n : 60u;

        while (n < key->n && n > 0u && ((unsigned char)key->p[n] & 0xc0u) == 0x80u) {
            --n; /* not in the middle of a letter */
        }
        (void)cf_fmt(err, cap, "%s[\"%S\"]: %s; nothing is changed",
                     plan->rel[0].table->name, key->p, n, why);
    } else {
        (void)cf_fmt(err, cap, "%s, change %zu: %s; nothing is changed",
                     plan->rel[0].table->name, f->c.at + 1u, why);
    }
}

int q_update_table(sqlite3* db, q_update* u, q_staged* s, const q_plan* plan,
                   const q_result* r, const q_limits* lim, cf_bool write, char* err,
                   size_t cap) {
    const q_set* set;
    found        f;
    size_t*      col;
    q_datum      first;
    size_t       n  = 0u, i, k;
    int          rc = 0;

    memset(&f, 0, sizeof f);
    for (set = plan->set; set != NULL; set = set->next) {
        ++n;
    }
    f.nkey = (s->d.nkey != 0u) ? s->d.nkey : 1u;
    col    = (size_t*)cf_arena_calloc(u->ar, n * sizeof *col);
    f.to  = (q_datum*)cf_arena_calloc(u->ar, ((size_t)r->rows + 1u) * n * sizeof *f.to);
    f.key = (q_datum*)cf_arena_calloc(u->ar,
                                      ((size_t)r->rows + 1u) * f.nkey * sizeof *f.key);
    f.was =
        (q_datum*)cf_arena_calloc(u->ar, ((size_t)r->rows + 1u) * n * sizeof *f.was);
    if (col == NULL || f.to == NULL || f.key == NULL || f.was == NULL) {
        return no_room(err, cap);
    }
    f.c.col = col;
    f.c.to  = f.to;
    f.c.key = f.key;
    for (set = plan->set; set != NULL && rc == 0; set = set->next) {
        col[f.c.cols] = (size_t)set->to->col;
        if (set->made == NULL) {
            /* Said where no row is chosen, too. */
            rc = datum_of(&first, u, &s->d.column[col[f.c.cols]], set, err, cap);
        }
        ++f.c.cols;
    }
    if (rc == 0) {
        rc = find(db, u, s, plan, r, &f, err, cap);
    }
    if (rc == 0 && q_expired(lim)) {
        (void)cf_fmt(err, cap, "%s: the changes ran past %zu ms, the limit",
                     u->e->locator, (size_t)lim->timeout_ms);
        rc = 2;
    }
    if (rc == 0 && write && f.c.rows > 0u) {
        f.c.at = f.c.rows;
        rc     = s->p->change(s->state, &f.c, err, cap);
        if (rc != 0 && f.c.at < f.c.rows) {
            blame(plan, &f, err, cap);
        }
    }
    for (k = 0; k < f.c.rows && rc == 0; ++k) {
        for (i = 0; i < f.c.cols; ++i) {
            const q_column* c   = &s->d.column[col[i]];
            const q_datum*  was = &f.was[k * f.c.cols + i];
            const q_datum*  to  = &f.to[k * f.c.cols + i];

            if (!same(was, to, c)) {
                show_row(plan, s, &f, k);
                printf(".%s: ", c->name);
                show(was, c);
                fputs(" -> ", stdout);
                show(to, c);
                putchar('\n');
            }
        }
    }
    if (rc == 0 && (fflush(stdout) != 0 || ferror(stdout) != 0)) {
        (void)cf_fmt(err, cap, "cannot write the result%s",
                     (write && f.c.rows > 0u) ? "; the changes are made" : "");
        rc = 2;
    }
    if (rc == 0 && f.c.rows > 0u && s->d.triggers != 0u) {
        fprintf(stderr, "query: %s has %lu trigger(s), which %s\n",
                plan->rel[0].table->name, s->d.triggers,
                write ? "the change ran" : "--write will run");
    }
    if (rc == 0 && f.c.more != 0u) {
        fprintf(stderr,
                "query: %lu more change(s) of rows came with them, from triggers or "
                "foreign keys\n",
                (unsigned long)f.c.more);
    }
    return (rc == 0 && f.c.rows > 0u && !write) ? 1 : rc;
}
