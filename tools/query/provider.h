/*
 * provider.h - what a source of configforge-query is (Y-45, D-246).
 *
 * A provider resolves an entry to a relation - its columns, their types and
 * an identity that holds no secret - and then gives its typed rows in
 * batches. The staging of the rows into the coordinator, and the budget of
 * the run, are source.c's and the same for every provider.
 */

#ifndef CONFIGFORGE_QUERY_PROVIDER_H
#define CONFIGFORGE_QUERY_PROVIDER_H

#include "source.h"

/* A value as its source holds it. */
typedef enum q_dkind { Q_D_NULL, Q_D_INT, Q_D_REAL, Q_D_TEXT, Q_D_BLOB } q_dkind;

typedef struct q_datum {
    q_dkind     kind;
    cf_i64      i;
    double      r; /* in every build: a real of SQLite's is no value of CF_WITH_REAL */
    const char* p; /* a text's or a blob's bytes, the provider's until its next
                      batch */
    size_t n;
    size_t cost; /* what the value is charged to the staging budget */
} q_datum;

/* What of a column's comparisons a provider can make for the coordinator,
   because they are the coordinator's own (D-246). */
typedef enum q_push {
    Q_PUSH_NONE, /* not even IS NULL */
    Q_PUSH_NULL, /* IS [NOT] NULL only: `reason` says why no more */
    Q_PUSH_INT,  /* and with an integer */
    Q_PUSH_BOOL, /* and with 0 or 1 */
    Q_PUSH_TEXT  /* and with a text, its order being that of the bytes */
} q_push;

/* What an UPDATE may put in a column, so that it reads back as it was given. */
typedef enum q_takes {
    Q_T_ANY,     /* each value as it is */
    Q_T_INT,     /* `width` bytes of it */
    Q_T_REAL,    /* a float where `width` is 4 */
    Q_T_NUMERIC, /* a number, or a text that reads as none */
    Q_T_TEXT,
    Q_T_BOOL,
    Q_T_BLOB, /* which no literal is */
    Q_T_NONE, /* a type that is not read */
    Q_T_MADE  /* the database's own to compute */
} q_takes;

typedef struct q_column {
    const char* name;
    const char* type; /* as the staged table declares it; "" for none */
    q_push      push;
    const char* reason;
    q_takes     takes;
    unsigned    width;  /* of a text the letters it may have; 0: any */
    cf_bool     padded; /* spaces at the end are not the value's */
} q_column;

typedef struct q_relation_desc {
    const char* identity; /* for messages; never a secret */
    q_column*   column;
    size_t      count;
    /* Of a run that is no SELECT: the columns of the primary key, or none where a row
       is found by the number that q_provider's `number` gives; and what would run. */
    const size_t* key;
    size_t        nkey;
    unsigned long triggers;
} q_relation_desc;

/* column <op> value, a condition that every row the statement can use has. */
typedef struct q_filter {
    size_t      column;
    const char* op;    /* "=", "<>", "<", "<=", ">", ">=", "IS NULL" or
                          "IS NOT NULL" */
    const char* value; /* the literal's text, a number's with its sign; NULL
                          for the last two */
} q_filter;

/* What of the relation the statement reads. */
typedef struct q_scan {
    unsigned char* want; /* a flag for each column */
    q_filter*      filter;
    size_t         filters;
    cf_bool        project; /* a column not wanted may be left out */
    cf_bool        explain; /* say on standard error what is run, and what is not
                               sent and why */
} q_scan;

typedef struct q_batch {
    const q_datum* at; /* rows * columns */
    size_t         rows;
} q_batch;

/* An UPDATE of a table: a value a column, in each row that is named. */
typedef struct q_changes {
    const size_t*  col;
    const q_datum* to; /* a row's values after another's */
    size_t         cols;
    const q_datum* key; /* a row's key after another's, or its number */
    size_t         rows;
    size_t         at;   /* the row that was not changed, after an error */
    size_t         more; /* rows that triggers and foreign keys changed with them, where
                            the database counts them */
} q_changes;

/* Each returns 0, or 2 with the reason in `err`. `close` takes what `open`
   made, after an error too, and NULL. */
typedef struct q_provider {
    cf_bool pushes; /* a scan waits until the statement is bound */
    int (*open)(void** state, const q_entry* e, q_budget* b, q_relation_desc* d,
                char* err, size_t cap);
    /* What to give of the relation; NULL where `pushes` is false, all of it. */
    int (*scan)(void* state, const q_scan* want, char* err, size_t cap);
    /* The next rows; none at the end. */
    int (*next)(void* state, q_batch* out, char* err, size_t cap);
    void (*close)(void* state);
    /* The next two are NULL where a source is no table. The number of the row given
       as the `row`th, from 0. */
    cf_i64 (*number)(void* state, size_t row);
    /* All of it made and kept, or none. */
    int (*change)(void* state, q_changes* c, char* err, size_t cap);
} q_provider;

extern const q_provider q_provider_documents; /* documents.c */
extern const q_provider q_provider_sqlite;    /* lite.c */
#if defined(CF_WITH_PQ) && CF_WITH_PQ
extern const q_provider q_provider_postgres; /* pg.c */
#endif

/* A source on its way into the coordinator: zeroed first, freed by
   q_staged_free after an error too. */
typedef struct q_staged {
    const q_provider* p;
    void*             state;
    const q_entry*    e;
    q_relation_desc   d;
} q_staged;

/* `name` in double quotes, each in it doubled. */
void q_name_sql(cf_sink* out, const char* name);

/* The table that `d` describes made for `e`, in a schema that is there: 0, or 2. */
int q_make(sqlite3* db, const q_entry* e, const q_relation_desc* d, char* err,
           size_t cap);
/* The entry opened and its table made, empty: 0, or 2. */
int q_relate(sqlite3* db, const q_entry* e, q_budget* b, q_staged* s, char* err,
             size_t cap);
/* Its rows, or those `want` leaves, put in the table: 0, or 2. */
int  q_fill(sqlite3* db, q_staged* s, const q_scan* want, q_budget* b, char* err,
            size_t cap);
void q_staged_free(q_staged* s);

/* What the bound statement reads of `t`, whose provider described it as `d`,
   push.c. With `on`, the columns it does not read are left out, and a
   condition that every row it can use has, and that the provider compares as
   the coordinator does, is a filter. The coordinator evaluates the whole
   statement in either case. In `ar`; 0, or 2 without room. */
int q_push_plan(cf_arena* ar, const q_plan* plan, const q_table* t,
                const q_relation_desc* d, cf_bool on, q_scan* out, char* err,
                size_t cap);

#endif /* CONFIGFORGE_QUERY_PROVIDER_H */
