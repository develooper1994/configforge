/*
 * update.h - UPDATE of configforge-query (Q-8, D-320).
 */

#ifndef CONFIGFORGE_QUERY_UPDATE_H
#define CONFIGFORGE_QUERY_UPDATE_H

#include "result.h"
#include "source.h"

struct q_staged;

typedef struct q_update {
    const q_entry*  e;
    const cf_codec* codec;
    cf_arena*       ar;
    cf_blob         in;    /* the file as it was before its rows were read */
    cf_bool         table; /* a database's, and no document: q_update_table */
} q_update;

/* The one source: a document, read as it is, or a table of a database: 0, or 2. Closed
   by q_update_close in either case. */
int  q_update_open(q_update* u, const q_entries* list, char* err, size_t cap);
void q_update_close(q_update* u);
/* The item of a bound UPDATE made the number of the row: 0, or 2. */
int q_update_row(q_plan* plan, char* err, size_t cap);
/* `set` as it is for row `k` of `r`: a value that is made becomes the literal in
   `as`, whose text is the row's or in `digits`. 0, or 2. */
int q_set_of(q_set* out, q_expr* as, char digits[CF_VALUE_TEXT_MAX], const q_set* set,
             const q_result* r, long k, char* err, size_t cap);
/* The number of row `k`. */
cf_i64 q_row_of(const q_result* r, long k);
/* The rows of `r` changed as the plan says. What changes goes to standard output, a
   line each; the file is replaced whole with `write`, unless another program wrote it
   meanwhile. 0; 1 when there is a change and it was not written; 2 with the reason and
   the file as it was. */
int q_update_make(q_update* u, const q_plan* plan, const q_result* r,
                  const q_limits* lim, cf_bool write, char* err, size_t cap);

/* The same for a table, with the coordinator that holds the rows read of it and the
   source still open (update_db.c, Q-13). */
int q_update_table(sqlite3* db, q_update* u, struct q_staged* s, const q_plan* plan,
                   const q_result* r, const q_limits* lim, cf_bool write, char* err,
                   size_t cap);

#endif /* CONFIGFORGE_QUERY_UPDATE_H */
