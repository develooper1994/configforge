/*
 * errors.c - the errors of one build, every one with its place (D-209).
 *
 * Without cf_builder_errors a build stops at its first error. With
 * `collect`, an error of one key or one source is handed to the program and
 * the build goes on, as far as what follows can still be read rightly; it
 * fails at the end, with the first.
 */

#include "configforge/cf_define.h"
#include "configforge/cf_error.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_log.h"
#include "configforge/cf_port.h"

#include <stddef.h>

void cfi_entry_fail(cf_entry* e) {
    cf_candidate* c;

    for (c = (e != NULL) ? e->chain : NULL; c != NULL; c = c->next) {
        c->flags |= (unsigned)CF_CAND_FAILED;
    }
}

cf_bool cfi_entry_null(const cf_entry* e) {
    const cf_candidate* c = (e != NULL) ? e->chain : NULL;

    while ((c != NULL) && (c->outcome != CF_OUT_NULL)) {
        c = c->next;
    }
    return (c != NULL) ? CF_TRUE : CF_FALSE;
}

cf_bool cfi_entry_failed(const cf_entry* e) {
    return ((e != NULL) && (e->chain != NULL) &&
            ((e->chain->flags & (unsigned)CF_CAND_FAILED) != 0u))
               ? CF_TRUE
               : CF_FALSE;
}

void cfi_errors_hand(cfi_errors* s, const cf_error* e) {
    if (s != NULL) {
        ++s->count;
        if (s->handler != NULL) {
            s->handler(e, (int)CF_LOG_ERROR, s->user);
        }
    }
}

cf_bool cfi_errors_keep(cfi_errors* s, cf_error* e) {
    /* Without memory nothing that follows says anything. */
    if ((s == NULL) || (s->collect == CF_FALSE) || (e->code == CF_E_MEMORY)) {
        return CF_FALSE;
    }
    if (s->count == 0u) {
        cf_error_copy(&s->first, e);
    }
    cfi_errors_hand(s, e);
    cf_error_clear(e);
    return CF_TRUE;
}
