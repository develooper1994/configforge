/*
 * sql_out.c - a document's tree as a script of SQL (Q-2, D-315): its nodes, a row
 * each, in the order of the document. C89.
 *
 * A text stands in the script between single quotes with each ' doubled, and a name
 * between double ones with each " doubled; there is no other way out of either in the
 * two dialects, PostgreSQL's backslashes being switched off by the script itself.
 */

#include "sql_out.h"

#include "../node_path.h"

#include <stdlib.h>
#include <float.h>
#include <string.h>

#define SQ_BLOCK ((size_t)1 << 16)

/* ------------------------------------------------------------------ *
 * The bytes
 * ------------------------------------------------------------------ */

cf_bool sq_open(sq_out* o, FILE* to, sq_dialect dialect) {
    memset(o, 0, sizeof *o);
    o->to      = to;
    o->dialect = dialect;
    o->p       = (char*)malloc(SQ_BLOCK);
    o->cap     = (o->p != NULL) ? SQ_BLOCK : 0u;
    o->failed  = (o->p == NULL) ? CF_TRUE : CF_FALSE;
    return (o->p != NULL) ? CF_TRUE : CF_FALSE;
}

void sq_close(sq_out* o) {
    free(o->p);
    memset(o, 0, sizeof *o);
}

cf_bool sq_flush(sq_out* o) {
    if (o->to != NULL && !o->failed && o->n != 0u) {
        o->failed = (fwrite(o->p, 1, o->n, o->to) != o->n) ? CF_TRUE : CF_FALSE;
        o->n      = 0u;
    }
    return o->failed ? CF_FALSE : CF_TRUE;
}

/* Room for `n` bytes more, `n` no more than a block when there is a file. */
static cf_bool sq_room(sq_out* o, size_t n) {
    char*  p;
    size_t cap = o->cap;

    if (o->failed) {
        return CF_FALSE;
    }
    if (n <= o->cap - o->n) {
        return CF_TRUE;
    }
    if (o->to != NULL) {
        return sq_flush(o);
    }
    while (cap - o->n < n) {
        if (cap > (size_t)-1 / 2u) {
            o->failed = CF_TRUE;
            return CF_FALSE;
        }
        cap *= 2u;
    }
    p = (char*)realloc(o->p, cap);
    if (p == NULL) {
        o->failed = CF_TRUE;
        return CF_FALSE;
    }
    o->p   = p;
    o->cap = cap;
    return CF_TRUE;
}

void sq_put(sq_out* o, const char* p, size_t n) {
    while (n != 0u) {
        const size_t some = (n < SQ_BLOCK) ? n : SQ_BLOCK;

        if (!sq_room(o, some)) {
            return;
        }
        memcpy(o->p + o->n, p, some);
        o->n += some;
        p += some;
        n -= some;
    }
}

void sq_puts(sq_out* o, const char* z) {
    sq_put(o, z, strlen(z));
}

/* ------------------------------------------------------------------ *
 * Names and texts
 * ------------------------------------------------------------------ */

/* `p` with each `quote` in it twice. */
static void sq_doubled(sq_out* o, const char* p, size_t n, char quote) {
    while (n != 0u) {
        const char* q    = (const char*)memchr(p, quote, n);
        size_t      some = (q != NULL) ? (size_t)(q - p) + 1u : n;

        sq_put(o, p, some);
        if (q != NULL) {
            sq_put(o, &quote, 1);
        }
        p += some;
        n -= some;
    }
}

void sq_name(sq_out* o, const char* p, size_t n) {
    sq_put(o, "\"", 1);
    sq_doubled(o, p, n, '"');
    sq_put(o, "\"", 1);
}

/* The sqlite3 program drops a carriage return at the end of a line of its input, in a
   text too, so one is written as a mark that the text does not hold and that SQLite
   replaces: '{', one 'r' more than any run of them in the text, '}'. */
static void sq_returns(sq_out* o, const char* p, size_t n) {
    size_t longest = 0, run = 0, i;

    for (i = 0; i < n; ++i) {
        run     = (p[i] == 'r') ? run + 1u : 0u;
        longest = (run > longest) ? run : longest;
    }
    sq_puts(o, "replace('");
    while (n != 0u) {
        const char* q    = (const char*)memchr(p, '\r', n);
        size_t      some = (q != NULL) ? (size_t)(q - p) : n;

        sq_doubled(o, p, some, '\'');
        if (q != NULL) {
            sq_puts(o, "{");
            for (i = 0; i <= longest; ++i) {
                sq_puts(o, "r");
            }
            sq_puts(o, "}");
            ++some;
        }
        p += some;
        n -= some;
    }
    sq_puts(o, "','{");
    for (i = 0; i <= longest; ++i) {
        sq_puts(o, "r");
    }
    sq_puts(o, "}',char(13))");
}

/* A value of COPY's text form, whose four bytes that mean something have a backslash.
 */
static void sq_copied(sq_out* o, const char* p, size_t n) {
    size_t from = 0, i;

    for (i = 0; i < n; ++i) {
        const char  c    = p[i];
        const char* with = (c == '\\')   ? "\\\\"
                           : (c == '\t') ? "\\t"
                           : (c == '\n') ? "\\n"
                           : (c == '\r') ? "\\r"
                                         : NULL;

        if (with != NULL) {
            sq_put(o, p + from, i - from);
            sq_put(o, with, 2u);
            from = i + 1u;
        }
    }
    sq_put(o, p + from, n - from);
}

void sq_text(sq_out* o, const char* p, size_t n) {
    if (o->data) {
        if (n != 0u) {
            sq_copied(o, p, n);
        }
        return;
    }
    if (o->dialect == SQ_SQLITE && n != 0u && memchr(p, '\r', n) != NULL) {
        sq_returns(o, p, n);
        return;
    }
    sq_put(o, "'", 1);
    sq_doubled(o, p, n, '\'');
    sq_put(o, "'", 1);
}

/* ------------------------------------------------------------------ *
 * The script
 * ------------------------------------------------------------------ */

void sq_begin(sq_out* o) {
    const cf_bool lite = (o->dialect == SQ_SQLITE) ? CF_TRUE : CF_FALSE;

    sq_puts(o, "BEGIN;\n");
    /* The program sqlite3 goes on behind an error, into a table that was there already,
       and would commit; so how many tables there are is kept for sq_commit. PostgreSQL
       and DuckDB refuse the rest of a transaction by themselves. */
    if (lite) {
        sq_puts(o, "CREATE TEMP TABLE \"_configforge_made\" (\"n\" INTEGER NOT NULL);\n"
                   "INSERT INTO temp.\"_configforge_made\" SELECT count(*) FROM "
                   "main.sqlite_master WHERE type = 'table';\n");
    }
    if (o->dialect == SQ_POSTGRES) {
        sq_puts(o, "SET LOCAL standard_conforming_strings = on;\n"
                   "SET LOCAL client_encoding = 'UTF8';\n");
    }
    sq_puts(o, "CREATE TABLE \"_configforge\" (\"version\" INTEGER NOT NULL, "
               "\"name\" TEXT NOT NULL, \"shape\" TEXT NOT NULL, \"parent\" TEXT, "
               "\"path\" TEXT NOT NULL, \"key\" TEXT);\n"
               "CREATE TABLE \"_configforge_columns\" (\"table\" TEXT NOT NULL, "
               "\"column\" TEXT NOT NULL, \"path\" TEXT NOT NULL, "
               "\"type\" TEXT NOT NULL, \"made\" INTEGER NOT NULL, "
               "\"null\" TEXT);\n");
    o->tables = 2u;
}

void sq_table(sq_out* o, const char* name, size_t n) {
    sq_puts(o, "CREATE TABLE ");
    sq_name(o, name, n);
    ++o->tables;
}

void sq_commit(sq_out* o) {
    if (o->dialect == SQ_SQLITE) {
        char num[CF_VALUE_TEXT_MAX + 1];

        (void)cf_fmt(num, sizeof num, "%zu", o->tables);
        /* A table less than were made: a NULL that is refused, and all is undone. The
           name is temp's in each, for then there may be one of the database's. */
        sq_puts(o,
                "INSERT OR ROLLBACK INTO temp.\"_configforge_made\" SELECT CASE WHEN "
                "(SELECT count(*) FROM main.sqlite_master WHERE type = 'table') = "
                "\"n\" + ");
        sq_puts(o, num);
        sq_puts(o, " THEN 0 END FROM temp.\"_configforge_made\";\n"
                   "DROP TABLE temp.\"_configforge_made\";\n");
    }
    sq_puts(o, "COMMIT;\n");
}

void sq_row(sq_out* o, const char* table, size_t n) {
    if (o->rows == SQ_ROWS) {
        sq_rows_end(o);
    }
    if (o->rows == 0u) {
        sq_puts(o, "INSERT INTO ");
        sq_name(o, table, n);
        sq_puts(o, " VALUES\n(");
    } else {
        sq_puts(o, ",\n(");
    }
    ++o->rows;
}

void sq_data_row(sq_out* o, const char* table, size_t n) {
    if (!o->copy) {
        sq_row(o, table, n);
        return;
    }
    if (!o->data) {
        sq_puts(o, "COPY ");
        sq_name(o, table, n);
        sq_puts(o, " FROM stdin;\n");
        o->data = CF_TRUE;
    }
}

void sq_comma(sq_out* o) {
    sq_puts(o, o->data ? "\t" : ",");
}

void sq_data_end(sq_out* o) {
    sq_puts(o, o->data ? "\n" : ")");
}

void sq_null(sq_out* o) {
    sq_puts(o, o->data ? "\\N" : "NULL");
}

void sq_rows_end(sq_out* o) {
    if (o->data) {
        sq_puts(o, "\\.\n");
        o->data = CF_FALSE;
    }
    if (o->rows != 0u) {
        sq_puts(o, ";\n");
    }
    o->rows = 0u;
}

/* `p` begins with `with`, whatever its case. */
static cf_bool sq_starts(const char* p, size_t n, const char* with) {
    const size_t len = strlen(with);
    size_t       i;

    if (n < len) {
        return CF_FALSE;
    }
    for (i = 0; i < len; ++i) {
        const int c   = (int)(unsigned char)p[i];
        const int low = (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;

        if (low != (int)(unsigned char)with[i]) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

int sq_table_ok(const char* p, size_t n, sq_dialect dialect, cf_error* err) {
    const char* why = NULL;

    if (n == 0u) {
        why = "a table needs a name: give it with --table";
    } else if (memchr(p, '\0', n) != NULL || memchr(p, '\r', n) != NULL) {
        why = "a table's name cannot hold a NUL or a carriage return";
    } else if ((n == 12u || n == 17u || n == 20u) && sq_starts(p, n, "_configforge") &&
               (n == 12u || (n == 17u && sq_starts(p + 12, n - 12u, "_made")) ||
                (n == 20u && sq_starts(p + 12, n - 12u, "_columns")))) {
        why = "the tables _configforge, _configforge_columns and _configforge_made are "
              "the script's own";
    } else if (dialect == SQ_SQLITE && sq_starts(p, n, "sqlite_")) {
        why = "SQLite keeps the names that begin with sqlite_ for itself";
    } else if (dialect == SQ_POSTGRES && n > 63u) {
        why = "PostgreSQL cuts a name at 63 bytes, and the table's is longer";
    } else {
        return 0;
    }
    (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL, "%s", why);
    return 1;
}

/* ------------------------------------------------------------------ *
 * The nodes
 * ------------------------------------------------------------------ */

/* The path of the node the walk is at, as a script's text holds it. */
typedef struct sq_path {
    char*  p;
    size_t n;
    size_t cap;
} sq_path;

/* `n`'s own part after the path of its parent. CF_FALSE when there is no memory. */
static cf_bool sq_enter(sq_path* path, const cv_node* n) {
    q_seg   seg;
    cf_sink s;

    memset(&seg, 0, sizeof seg);
    seg.is_index = (n->parent->kind == CVN_ARRAY) ? 1 : 0;
    seg.index    = n->pos;
    seg.key      = (n->name != NULL) ? n->name : "";
    seg.keylen   = n->nlen;
    for (;;) {
        cf_sink_init(&s, (path->p != NULL) ? path->p + path->n : NULL,
                     path->cap - path->n);
        q_path_put(&s, path->n, &seg);
        if (s.len < path->cap - path->n) {
            path->n += s.len;
            return CF_TRUE;
        } else {
            const size_t cap = (path->n + s.len + 1u) * 2u;
            char*        p   = (char*)realloc(path->p, cap);

            if (p == NULL) {
                return CF_FALSE;
            }
            path->p   = p;
            path->cap = cap;
        }
    }
}

/* The next node of the document's order; `path` follows. NULL at the end, or with
   `nomem` set. */
static const cv_node* sq_next(const cv_node* n, sq_path* path, size_t* lens,
                              size_t* depth, cf_bool* nomem) {
    if (n->kind != CVN_VALUE && n->first != NULL) {
        lens[(*depth)++] = path->n;
        n                = n->first;
    } else {
        while (n->next == NULL) {
            if (n->parent == NULL || n->parent->parent == NULL) {
                return NULL;
            }
            n = n->parent;
            --*depth;
        }
        n       = n->next;
        path->n = lens[*depth - 1u];
    }
    if (!sq_enter(path, n)) {
        *nomem = CF_TRUE;
        return NULL;
    }
    return n;
}

#if CF_WITH_REAL
cf_bool sq_nan(double r) {
    const double most = DBL_MAX;

    if (r <= most) {
        return CF_FALSE;
    }
    return (r > most) ? CF_FALSE : CF_TRUE;
}

static cf_bool sq_is_nan(const cf_value* v) {
    return (v->type == CF_TYPE_REAL) ? sq_nan(v->u.r) : CF_FALSE;
}
#else
static cf_bool sq_is_nan(const cf_value* v) {
    (void)v;
    return CF_FALSE;
}
#endif

static const char* sq_type(const cv_node* n) {
    if (n->kind != CVN_VALUE) {
        return (n->kind == CVN_TABLE) ? "table" : "array";
    }
    switch (n->value.type) {
    case CF_TYPE_BOOL:
        return "bool";
    case CF_TYPE_INT:
        return "int";
    case CF_TYPE_REAL:
        return "real";
    case CF_TYPE_TEXT:
        return "string";
    case CF_TYPE_NULL:
        break;
    }
    return "null";
}

#if CF_WITH_REAL
/* `digits`, six digits of `tail` and the power of ten as a double. */
static double sq_probe(cf_u64 digits, unsigned long tail, int power) {
    char          text[64];
    cf_value      v;
    size_t        len = cf_fmt(text, sizeof text, "%U", digits);
    unsigned long unit;

    for (unit = 100000u; unit != 0u; unit /= 10u) {
        text[len++] = (char)('0' + (tail / unit) % 10u);
    }
    len += cf_fmt(text + len, sizeof text - len, "e%d", power - 6);
    return cf_value_from_text(CF_TYPE_REAL, text, len, &v) ? v.u.r : 0.0;
}

/* Whether the number that `text` spells lies so near the middle between two doubles
   that a reader of some 64 bits, as SQLite's was up to 3.45 at the least, may take the
   other one: a little more and a little less than its digits are then two doubles. */
static cf_bool sq_near_middle(const char* text) {
    cf_u64        digits = 0u;
    unsigned long off;
    int           n = 0, power = 0, places = 0;
    cf_bool       point = CF_FALSE;

    for (; *text != '\0' && *text != 'e'; ++text) {
        if (*text == '.') {
            point = CF_TRUE;
        } else if (*text >= '0' && *text <= '9') {
            n += (n != 0 || *text != '0') ? 1 : 0;
            digits = digits * 10u + (cf_u64)(unsigned)(*text - '0');
            places += point ? 1 : 0;
        } else {
            /* its sign */
        }
    }
    if (n == 0 || n > 17) {
        return (n != 0) ? CF_TRUE : CF_FALSE;
    }
    if (*text == 'e') {
        const cf_bool minus = (text[1] == '-') ? CF_TRUE : CF_FALSE;

        for (text += (text[1] == '-' || text[1] == '+') ? 2 : 1; *text != '\0';
             ++text) {
            power = power * 10 + (*text - '0');
        }
        power = minus ? -power : power;
    }
    power -= places;
    /* The change is 2^-61 of the number, and 2^-57 where a reader multiplies by more
       than one power of ten. */
    off = (power >= -22 && power <= 22) ? 4337u : 69389u;
    for (; n < 17; ++n) {
        digits *= 10u;
        --power;
    }
    off *= (unsigned long)(digits / ((cf_u64)100000000u * 100000000u)) + 1u;
    return (sq_probe(digits, off, power) !=
            sq_probe(digits - 1u, 1000000u - off, power))
               ? CF_TRUE
               : CF_FALSE;
}

/* `r` as a whole number times or over powers of two, each of which any reader takes
   exactly, and the arithmetic of doubles with them. */
static void sq_exact(sq_out* o, double r, const char* text) {
    const double full = 4503599627370496.0; /* 2^52 */
    double       a    = (r < 0.0) ? -r : r;
    int          k    = 0;
    char         num[CF_VALUE_TEXT_MAX + 1];
    size_t       len;
    cf_value     v;

    while (a < full) {
        a *= 2.0;
        ++k;
    }
    while (a >= 2.0 * full) {
        a /= 2.0;
        --k;
    }
    cf_value_int(&v, (r < 0.0) ? -(cf_i64)a : (cf_i64)a);
    sq_puts(o, "(");
    len = cf_value_to_text(&v, num, sizeof num);
    sq_put(o, num, len);
    while (k != 0) {
        const int some = (k > 32 || k < -32) ? 32 : ((k < 0) ? -k : k);

        cf_value_int(&v, (cf_i64)1 << some);
        sq_puts(o, (k > 0) ? "/" : "*");
        sq_put(o, num, cf_value_to_text(&v, num, sizeof num));
        sq_puts(o, ".0");
        k += (k > 0) ? -some : some;
    }
    sq_puts(o, " /* ");
    sq_puts(o, text);
    sq_puts(o, " */)");
}

/* Every SQLite up to 3.45 at the least reads some three numbers in 10,000 a last place
   wrong, 79.0116619 among them; those that can be are written exactly, with the number
   beside it. */
void sq_real(sq_out* o, double r) {
    char     text[CF_VALUE_TEXT_MAX + 4];
    cf_value v;
    size_t   len;

    if (r > DBL_MAX || r < -DBL_MAX) { /* an infinity: a NaN has been refused */
        sq_puts(o, (r < 0.0) ? "-" : "");
        sq_puts(o, (o->dialect == SQ_SQLITE) ? "9e999" : "Infinity");
        return;
    }
    cf_value_real(&v, r);
    len = cf_value_to_text(&v, text, sizeof text);
    if (strpbrk(text, ".e") == NULL) {
        memcpy(text + len, ".0", sizeof ".0");
    }
    if (o->dialect == SQ_SQLITE && r != 0.0 && sq_near_middle(text)) {
        sq_exact(o, r, text);
    } else {
        sq_puts(o, text);
    }
}
#endif

/* A scalar of the column `value`: in its own type where the dialect's column has none,
   else as text. A number with more digits than a double has is its digits. */
static void sq_node_value(sq_out* o, const cv_node* n) {
    char        text[CF_VALUE_TEXT_MAX + 1];
    const char* quote = (o->dialect == SQ_SQLITE || o->data) ? "" : "'";

    if (n->kind != CVN_VALUE || n->value.type == CF_TYPE_NULL) {
        sq_null(o);
    } else if (n->digits != NULL) {
        sq_text(o, n->digits, n->ndigits);
    } else if (n->value.type == CF_TYPE_TEXT) {
        sq_text(o, n->value.u.t.p, n->value.u.t.n);
    } else {
        sq_puts(o, quote);
        if (n->value.type == CF_TYPE_BOOL) {
            sq_puts(o, n->value.u.b ? "1" : "0");
#if CF_WITH_REAL
        } else if (n->value.type == CF_TYPE_REAL) {
            sq_real(o, n->value.u.r);
#endif
        } else {
            const size_t len = cf_value_to_text(&n->value, text, sizeof text);

            sq_put(o, text, len);
        }
        sq_puts(o, quote);
    }
}

/* What no script holds, before a byte of one is written. */
static int sq_check(const cv_tree* t, sq_path* path, size_t* lens, cf_error* err) {
    const cv_node* n     = t->root;
    size_t         depth = 0;
    cf_bool        nomem = CF_FALSE;

    path->n = 0;
    while (n != NULL) {
        const char* what = NULL;

        /* A NUL in a name is \u0000 in the path. */
        if (n->kind == CVN_VALUE && sq_is_nan(&n->value) && n->digits == NULL) {
            what = "a NaN";
        } else if (n->kind == CVN_VALUE && n->value.type == CF_TYPE_TEXT &&
                   n->value.u.t.n != 0u &&
                   memchr(n->value.u.t.p, '\0', n->value.u.t.n) != NULL) {
            what = "text with a NUL byte";
        }
        if (what != NULL) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                               "%S: %s, which SQL cannot hold", path->p, path->n, what);
            return 1;
        }
        n = sq_next(n, path, lens, &depth, &nomem);
    }
    return nomem ? 2 : 0;
}

static int sq_depth(const cv_tree* t) {
    const cv_node* n    = t->root;
    int            deep = 1, d = 1;

    while (n != NULL) {
        if (n->kind != CVN_VALUE && n->first != NULL) {
            n    = n->first;
            deep = (++d > deep) ? d : deep;
            continue;
        }
        while (n != NULL && n->next == NULL) {
            n = n->parent;
            --d;
        }
        n = (n != NULL) ? n->next : NULL;
    }
    return deep;
}

void sq_kept(cv_tree* t) {
    cv_node* n = t->root;

    while (n != NULL) {
        cv_node* k;
        cv_node* after;

        for (k = n->first; k != NULL; k = after) {
            after = k->next;
            if (k->left_out) {
                *((k->prev != NULL) ? &k->prev->next : &n->first) = k->next;
                *((k->next != NULL) ? &k->next->prev : &n->last)  = k->prev;
                --n->count;
            }
        }
        if (n->first != NULL) {
            n = n->first;
            continue;
        }
        while (n != NULL && n->next == NULL) {
            n = n->parent;
        }
        n = (n != NULL) ? n->next : NULL;
    }
}

int sq_nodes(sq_out* o, const cv_tree* t, const char* table, cf_error* err) {
    const cv_node* n = t->root;
    sq_path        path;
    size_t*        lens;
    size_t         depth = 0, seq = 0;
    cf_bool        nomem = CF_FALSE;
    char           num[CF_VALUE_TEXT_MAX + 1];
    int            rc = sq_table_ok(table, strlen(table), o->dialect, err);

    if (rc != 0) {
        return rc;
    }
    memset(&path, 0, sizeof path);
    lens = (size_t*)malloc(((size_t)sq_depth(t) + 1u) * sizeof *lens);
    rc   = (lens != NULL) ? sq_check(t, &path, lens, err) : 2;
    if (rc == 0) {
        sq_begin(o);
        sq_puts(o, "INSERT INTO \"_configforge\" VALUES\n(1,");
        sq_text(o, table, strlen(table));
        sq_puts(o, ",'nodes',NULL,'',NULL);\n");
        sq_table(o, table, strlen(table));
        sq_puts(o, (o->dialect == SQ_SQLITE)
                       ? " (\"seq\" INTEGER PRIMARY KEY, \"path\" TEXT NOT NULL, "
                         "\"type\" TEXT NOT NULL, \"value\");\n"
                       : " (\"seq\" BIGINT PRIMARY KEY, \"path\" TEXT NOT NULL, "
                         "\"type\" TEXT NOT NULL, \"value\" TEXT);\n");
        path.n = 0;
    }
    while (rc == 0 && n != NULL && !o->failed) {
        const size_t len = cf_fmt(num, sizeof num, "%zu", seq);

        sq_data_row(o, table, strlen(table));
        ++seq;
        sq_put(o, num, len);
        sq_comma(o);
        sq_text(o, path.p, path.n);
        sq_comma(o);
        sq_text(o, sq_type(n), strlen(sq_type(n)));
        sq_comma(o);
        sq_node_value(o, n);
        sq_data_end(o);
        n = sq_next(n, &path, lens, &depth, &nomem);
    }
    if (rc == 0) {
        sq_rows_end(o);
        sq_commit(o);
        rc = nomem ? 2 : 0;
    }
    free(lens);
    free(path.p);
    return rc;
}
