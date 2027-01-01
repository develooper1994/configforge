/*
 * query.h - configforge-query (Y-43, D-246): one read-only SQL statement
 * over documents read by ConfigForge's own readers and SQLite tables.
 *
 * A document is a relation of its nodes, (path, type, value, present),
 * filled from the codec's cf_doc_sink events: no JSON in between, and no
 * document rebuilt from dotted keys. A selector names a table or array of
 * tables whose members become the rows of a relation of their own.
 */

#ifndef CONFIGFORGE_QUERY_H
#define CONFIGFORGE_QUERY_H

#include "../node_path.h"

#include <configforge/configforge.h>

#include <stdio.h>

/* The limits of a run (D-246: finite from the first card). --max-rows,
   --max-input-bytes and --timeout-ms can only lower the three they name. */
#define Q_MAX_SOURCE_BYTES ((size_t)16 * 1024 * 1024) /* a source's bytes */
#define Q_MAX_ROWS 100000L                            /* a source's rows */
#define Q_HEAP_LIMIT ((size_t)64 * 1024 * 1024)       /* SQLite's heap */
#define Q_STAGING_BYTES ((size_t)64 * 1024 * 1024)    /* the tool's staging */
#define Q_DECODE_BYTES ((size_t)32 * 1024 * 1024)     /* a decode's scratch */
#define Q_RESULT_ROWS 10000L                          /* rows of the result */
#define Q_RESULT_BYTES ((size_t)16 * 1024 * 1024)     /* bytes of the result */
#define Q_DEADLINE_MS 10000UL                         /* the whole run */

typedef struct q_limits {
    long   source_rows; /* a source's rows */
    size_t heap;        /* SQLite's, of --document */
    size_t staging;     /* the bytes that are staged */
    long   rows;        /* rows of the result */
    size_t doc_bytes;   /* a document's bytes */
    size_t table_bytes; /* the values copied from one SQLite table;
                           only --max-input-bytes bounds them */
    unsigned long timeout_ms;
    unsigned long start_ms; /* cf_platform_now_ms at the start */
} q_limits;

/* The limits as they are without a flag, the clock started. */
void q_limits_init(q_limits* lim);
/* CF_TRUE once the run has taken its time. */
cf_bool q_expired(const q_limits* lim);

/* A node's type, as the node view's `type` column spells it. */
typedef enum q_type {
    Q_TABLE,
    Q_ARRAY,
    Q_STRING,
    Q_INT,
    Q_REAL,
    Q_BOOL,
    Q_NULL,
    Q_BINARY
} q_type;

const char* q_type_name(q_type t);

/* One node of a document, in document order. */
typedef struct q_node {
    const char* path; /* reversible: see q_path_write */
    const char* key;  /* the key as the document holds it; NULL for an
                         array's element and for the root */
    size_t  keylen;   /* bytes of `key` */
    long    parent;   /* the parent's index; -1 for the root */
    q_type  type;
    cf_bool bare;   /* a text that the file has as something else: a date of TOML, or
                       anything in a format of texts alone */
    cf_value value; /* a scalar's value; text in the view's arena */
} q_node;

/* A document's nodes. */
typedef struct q_view {
    cf_arena* ar;
    q_node*   rows;
    size_t    count;
    size_t    cap;
    size_t    held; /* the bytes of the rows, paths, keys and texts */
    size_t    read; /* the file's bytes */
} q_view;

/* `file` read by its codec into `v`: 0, or 2 with the reason in `err`
   (the codec's own diagnostic and place, or the path of a value the view
   cannot hold as it is). The bytes are read from `open_as` when it is not
   NULL, the file that `file` was found to name; the codec and the messages
   are `file`'s. The view's rows, paths, keys and texts may take `budget`
   bytes, and a view still being built when the run's time is up is
   refused. `v` is freed by q_view_free in either case. */
int q_view_read(q_view* v, const char* file, const char* open_as, size_t budget,
                const q_limits* lim, char* err, size_t cap);
/* The same of the bytes `in`, as `file` would be read if it had them. */
int  q_view_of(q_view* v, const char* file, const cf_blob* in, size_t budget,
               const q_limits* lim, char* err, size_t cap);
void q_view_free(q_view* v);

/* The row whose path is `path`, or -1. */
long q_view_find(const q_view* v, const char* path);

/* ------------------------------------------------------------------ *
 * The portable subset (Y-44): a statement as a plan, and the plan as SQL
 * ------------------------------------------------------------------ */

#define Q_PLAN_TOKENS 100000u /* a statement's tokens */
#define Q_PLAN_DEPTH 64       /* parentheses and NOTs within each other */
#define Q_PLAN_RELATIONS 32   /* relations of one FROM */
#define Q_PLAN_COLUMNS 2000u  /* columns of the result, as SQLite's */

typedef enum q_xkind {
    QX_COLUMN,
    QX_STAR, /* count(*)'s argument */
    QX_NUMBER,
    QX_STRING,
    QX_BLOB,
    QX_CALL, /* one of the five aggregates */
    QX_TEXT, /* a function of one row: its arguments */
    QX_JOIN, /* ||: the values that are joined */
    QX_COMPARE,
    QX_ISNULL,
    QX_IN,      /* the value, then the list */
    QX_BETWEEN, /* the value, the low, the high */
    QX_LIKE,    /* the value, the pattern, and the escape if any */
    QX_NOT,
    QX_AND,
    QX_OR
} q_xkind;

typedef struct q_expr {
    q_xkind        kind;
    int            negated; /* IS NOT, NOT IN, NOT BETWEEN, NOT LIKE, -number */
    const char*    text;    /* a literal's spelling, an operator, a function */
    struct q_expr* args;
    struct q_expr* next;
    /* A column, as written: [[schema.]relation.]column. */
    const char* schema;
    const char* relation;
    const char* column;
    int         rel, col; /* and as bound: the relation and its column */
    size_t      at, end;  /* its span in the statement */
} q_expr;

/* A relation's columns, as the coordinator holds it, and where it came
   from, for the manifest. */
typedef struct q_table {
    const char*  schema; /* "main" for the default */
    const char*  name;
    const char*  adapter; /* "yaml-records", "yaml-nodes", "sqlite", ... */
    const char*  locator;
    const char*  selector; /* or NULL */
    const char*  profile;  /* a connection's, or NULL */
    char* const* file;     /* a pattern's files, or NULL */
    size_t       files;
    size_t       ncols;
    const char** column;
    const char** type; /* the declared type; "" for none */
} q_table;

typedef struct q_relation {
    const char* schema;  /* as written, or NULL */
    const char* name;    /* NULL for source() */
    const char* alias;   /* as written, or NULL */
    const char* locator; /* source()'s argument */
    int         join;    /* 0 starts a chain, 1 inner, 2 left */
    q_expr*     on;
    size_t      at; /* the table's name, or source()'s argument */
    /* Bound. */
    const q_table* table;
    const char*    exposed;    /* the name its columns are read under */
    const char*    written;    /* the same, or one of its own when two have it */
    const char*    lowered;    /* source(): the relation it is exported as */
    int            main_named; /* in "main", and another schema's table has its name */
} q_relation;

typedef struct q_item {
    q_expr*        e; /* NULL: '*' or relation.'*', expanded by the binder */
    const char*    star_of;
    const char*    alias;
    const char*    name; /* the result column's name, once bound */
    size_t         at, end;
    struct q_item* next;
} q_item;

typedef struct q_sort {
    q_expr*        e;
    const char*    output; /* a result column's name, or NULL: `e` */
    int            desc;
    int            nulls; /* 0 as the engine has it, 1 first, 2 last */
    struct q_sort* next;
} q_sort;

/* column = value, of an UPDATE. `made` is a value of the row's own: q_set_of()
   gives what it is in each. */
typedef struct q_set {
    q_expr*       to;   /* the column, bound as any */
    const q_expr* as;   /* a number or a string; NULL for a word */
    const char*   word; /* "null", "true" or "false" */
    q_expr*       made; /* a function of texts or values joined, or NULL */
    int           from; /* the column of the rows that holds it */
    struct q_set* next;
} q_set;

typedef struct q_plan {
    const char* sql; /* the statement the plan was read from */
    q_item*     items;
    q_relation  rel[Q_PLAN_RELATIONS];
    size_t      nrel;
    q_expr*     where;
    q_expr*     group; /* a list of columns */
    q_expr*     having;
    q_sort*     order;
    const char* limit; /* the row limit's digits, or NULL */
    q_set*      set;   /* an UPDATE's; NULL for a SELECT. Its items are the row, then
                          each value that is made */
} q_plan;

/* `sql` read as a statement of the portable subset into a plan kept in
   `ar`; NULL with the reason and the place in `err`. */
q_plan* q_parse(cf_arena* ar, const char* sql, char* err, size_t cap);
/* Each source() argument held to the source() policy, with the place in
   `err`; no file is touched. 0, or 2. */
int q_bind_locators(const q_plan* p, char* err, size_t cap);
/* The plan's names bound to `tables`, '*' expanded and the statement's
   rules checked. `tables` holds the bound sources; source()'s are
   `views[i]` for p->rel[i]. 0, or 2. */
int q_bind(cf_arena* ar, q_plan* p, const q_table* tables, size_t ntables,
           const q_table* const* views, char* err, size_t cap);

/* The plan as SQL: for the coordinator (SQLite), or for --emit-sql
   standard. */
typedef enum q_dialect { Q_SQL_COORDINATOR, Q_SQL_STANDARD } q_dialect;
void q_plan_sql(cf_sink* out, const q_plan* p, q_dialect d);
/* The export: the standard statement, a line of "---" and the binding
   manifest, into a malloc'd text; NULL with the reason. */
char* q_emit(const q_plan* p, char* err, size_t cap);
/* The plan as a C function called `name` that reads a document's events (emit_c.c,
   D-334). As q_emit. */
char* q_emit_c(const q_plan* p, const char* name, char* err, size_t cap);

#endif /* CONFIGFORGE_QUERY_H */
