/*
 * update.h - UPDATE of configforge-query (Q-8, D-320).
 */

#ifndef CONFIGFORGE_QUERY_UPDATE_H
#define CONFIGFORGE_QUERY_UPDATE_H

#include "result.h"
#include "source.h"

typedef struct q_update {
    const q_entry*  e;
    const cf_codec* codec;
    cf_arena*       ar;
    cf_blob         in; /* the file as it was before its rows were read */
} q_update;

/* The one source, which must be a document, read as it is: 0, or 2. Closed by
   q_update_close in either case. */
int  q_update_open(q_update* u, const q_entries* list, char* err, size_t cap);
void q_update_close(q_update* u);
/* The item of a bound UPDATE made the number of the row: 0, or 2. */
int q_update_row(q_plan* plan, char* err, size_t cap);
/* The rows of `r` changed as the plan says. What changes goes to standard output, a
   line each; the file is replaced whole with `write`, unless another program wrote it
   meanwhile. 0; 1 when there is a change and it was not written; 2 with the reason and
   the file as it was. */
int q_update_make(q_update* u, const q_plan* plan, const q_result* r,
                  const q_limits* lim, cf_bool write, char* err, size_t cap);

#endif /* CONFIGFORGE_QUERY_UPDATE_H */
