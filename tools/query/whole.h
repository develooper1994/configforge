/*
 * whole.h - a database as one document (Q-4, D-317): the tables that a source has,
 * whatever it is, and the document made of them.
 */

#ifndef CONFIGFORGE_QUERY_WHOLE_H
#define CONFIGFORGE_QUERY_WHOLE_H

#include "../codec/convert_tree.h"
#include "source.h"

/* The limits of --document, which the three flags lower. */
#define W_ROWS 10000000L                     /* of the source */
#define W_BYTES ((size_t)1024 * 1024 * 1024) /* of its values, or its script */
#define W_HEAP ((size_t)1024 * 1024 * 1024)  /* SQLite's */
#define W_DEADLINE_MS 600000UL               /* the whole run */

#define W_NONE ((size_t)-1)

typedef struct w_col {
    const char* name;
    const char* sql;     /* the same as an identifier of `w_db.db` */
    cf_bool     boolean; /* declared so */
} w_col;

/* A foreign key of one column. */
typedef struct w_link {
    size_t      col;
    const char* table;
    const char* to; /* its column; NULL: the key of the table */
} w_link;

typedef struct w_rel {
    const char* name;
    const char* sql;   /* as `db` calls it */
    const char* order; /* the columns the rows are ordered by; "" for none */
    w_col*      col;
    size_t      ncols;
    w_link*     link;
    size_t      nlinks;
    size_t      key; /* the column that is the primary key alone, or W_NONE */
} w_rel;

/* The tables in the order the source has them. All but `db` is in `ar`. */
typedef struct w_db {
    cf_arena*       ar;
    sqlite3*        db;
    const char*     name; /* the source, for messages */
    const q_limits* lim;
    w_rel*          rel;
    size_t          n;
    int             late;
    size_t          views; /* what a database has and a document does not */
    size_t          triggers;
    cf_bool         exact; /* names that differ in case alone are two: PostgreSQL */
} w_db;

/* What a --source of --document is. */
typedef enum w_kind { W_ENTRIES, W_SQLITE, W_SCRIPT, W_SCHEMA } w_kind;

/* `sqlite:<db>`, `sql:<file>` and `postgres:<profile>/<schema>`, whose rest is put in
 *rest; else W_ENTRIES. */
w_kind w_source(const char* arg, const char** rest);

/* The source opened: 0, or 2 with the reason. w_close in either case. */
int w_open(w_db* w, w_kind kind, const char* rest, const q_entries* list, char* err,
           size_t cap);
/* The same for a script that is in memory. */
int  w_run(w_db* w, const char* text, char* err, size_t cap);
void w_close(w_db* w);

/* `p` in the arena as SQL's "name", or NULL without room. */
const char* w_quoted(cf_arena* ar, const char* p);
char*       w_kept(cf_arena* ar, const char* p, size_t n);
int         w_no_room(char* err, size_t cap);

/* The document of the tables, `nest` being the --nest there were: 0, or 2. */
int w_tree(w_db* w, const char* const* nest, size_t nnest, cv_tree* t, char* err,
           size_t cap);

#if defined(CF_WITH_PQ) && CF_WITH_PQ
/* pg.c: every table of `<profile>/<schema>`, read in one transaction into `w->db`. */
int q_pg_whole(w_db* w, const char* where, q_budget* b, char* err, size_t cap);
#endif

#endif /* CONFIGFORGE_QUERY_WHOLE_H */
