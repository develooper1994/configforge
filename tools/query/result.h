/*
 * result.h - the rows of a statement, held until it has finished, and their writing as
 * a document of a format that has a writer (Q-1, D-314).
 */

#ifndef CONFIGFORGE_QUERY_RESULT_H
#define CONFIGFORGE_QUERY_RESULT_H

#include <configforge/cf_serialize.h>

#include <stddef.h>

typedef struct q_cell {
    int type; /* SQLITE_INTEGER, SQLITE_FLOAT, SQLITE_TEXT, SQLITE_BLOB, SQLITE_NULL */
    char*  text;
    size_t n;
    cf_i64 i; /* an integer, */
    double r; /* and a real, whose text has fewer digits */
} q_cell;

typedef struct q_result {
    int     cols;
    q_cell* names; /* the columns' names, one per column */
    q_cell* cells; /* rows * cols */
    long    rows;
    long    cap;
    size_t  bytes;
} q_result;

/* The writer called `format`, for a list under `name` or, for NULL, at the top; NULL,
   with the reason in err, when it has no such writer or cannot hold the list so. */
const cf_codec* q_result_codec(const char* format, const char* name, char* err,
                               size_t cap);

/* The rows as a document of `c`: *out is the caller's to free. 0, or 2 with the reason
   and nothing in *out. */
int q_result_document(const q_result* r, const cf_codec* c, const char* name,
                      char** out, size_t* n, char* err, size_t cap);

/* A text as JSON writes it, on standard output (main.c). */
void q_print_text(const char* p, size_t n);

#endif
