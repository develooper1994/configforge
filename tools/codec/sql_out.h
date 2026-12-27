/*
 * sql_out.h - a document's tree as a script of SQL (Q-2, D-315): the text that is
 * written, and the script of its nodes. C89.
 */

#ifndef CONFIGFORGE_CODEC_SQL_OUT_H
#define CONFIGFORGE_CODEC_SQL_OUT_H

#include "convert_tree.h"

#include <stdio.h>

typedef enum sq_dialect { SQ_SQLITE, SQ_POSTGRES, SQ_DUCKDB } sq_dialect;

/* An INSERT carries at most so many rows. */
#define SQ_ROWS 500u

/* Where the script goes: a file, a block at a time, or memory that grows. */
typedef struct sq_out {
    FILE*      to; /* NULL: all of it is kept in `p` */
    char*      p;
    size_t     n;
    size_t     cap;
    cf_bool    failed;
    sq_dialect dialect;
    unsigned   rows;   /* of the INSERT that is open */
    size_t     tables; /* that were made */
    cf_bool    copy;   /* data by COPY ... FROM stdin (D-318), for PostgreSQL */
    cf_bool    data;   /* the rows of such a COPY are open */
} sq_out;

/* CF_FALSE when there is no memory. */
cf_bool sq_open(sq_out* o, FILE* to, sq_dialect dialect);
/* What is left goes out. CF_FALSE when something could not be written or kept. */
cf_bool sq_flush(sq_out* o);
void    sq_close(sq_out* o);

void sq_put(sq_out* o, const char* p, size_t n);
void sq_puts(sq_out* o, const char* z);
/* A name in double quotes, and a text in single ones, whatever they hold but NUL. */
void sq_name(sq_out* o, const char* p, size_t n);
void sq_text(sq_out* o, const char* p, size_t n);
#if CF_WITH_REAL
/* A number, which is no NaN, so that it is read as that number and no other. */
void sq_real(sq_out* o, double r);
/* No order holds for a NaN. */
cf_bool sq_nan(double r);
#endif
/* The start of a script, with its two tables of its own, and its end. */
void sq_begin(sq_out* o);
void sq_commit(sq_out* o);
/* "CREATE TABLE" and the name, for every table that is made between the two. */
void sq_table(sq_out* o, const char* name, size_t n);
/* The next row of `table` up to its '(', the values and the ')' being the caller's; and
   the end of the rows, which another table's or another statement needs. */
void sq_row(sq_out* o, const char* table, size_t n);
void sq_rows_end(sq_out* o);

/* The same for a row of the document, by a COPY when `copy` is set: the values, each
   after the first behind a sq_comma, are what sq_null, sq_text and sq_real write. */
void sq_data_row(sq_out* o, const char* table, size_t n);
void sq_comma(sq_out* o);
void sq_data_end(sq_out* o);
void sq_null(sq_out* o);

/* Whether a table can be called so: 0, or 1 with `err` set. */
int sq_table_ok(const char* p, size_t n, sq_dialect dialect, cf_error* err);

/* `t` without the values that a later one of the same name replaced, which the two
   below take for members. */
void sq_kept(cv_tree* t);

/* The script of `t`'s nodes in a table called `table`. 0; 1 with `err` set and nothing
   written for a document that SQL cannot hold; 2 when there is no memory. */
int sq_nodes(sq_out* o, const cv_tree* t, const char* table, cf_error* err);

/* What the user says of the tables: the name of the only one, and the --key and --ref
   there were. */
typedef struct sq_records {
    const char*  table;
    const char** keys;
    size_t       nkeys;
    const char** refs;
    size_t       nrefs;
} sq_records;

/* The script of `t`'s lists of tables as related tables (sql_records.c, D-316); as
   sq_nodes. */
int sq_tables(sq_out* o, const cv_tree* t, const sq_records* how, cf_error* err);

#endif /* CONFIGFORGE_CODEC_SQL_OUT_H */
