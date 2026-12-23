/*
 * docedit_internal.h - what the editors of wave 6 share (F-3b, F-3c, F-3d).
 * Private to lib/serialize/src: not CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_DOCEDIT_INTERNAL_H
#define CONFIGFORGE_DOCEDIT_INTERNAL_H

#include "configforge/cf_docedit_engine.h"
#include "configforge/cf_port.h"

#include <stddef.h>

/* Where the line `at` is in starts. */
size_t cfi_doc_line(const cf_doc_text* t, size_t at);

/* Whether only blanks are before `at` on its line, and a line is before it. */
cf_bool cfi_doc_own_line(const cf_doc_text* t, size_t at);

/* How many bytes the blanks at `at` are. */
size_t cfi_doc_blanks(const cf_doc_text* t, size_t at);

/* How long the line break at `at` is, 0 for none. */
size_t cfi_doc_break(const cf_doc_text* t, size_t at);

/* Past the blanks and the comments that end on `at`'s line. `comment` is '#',
   or a '/' for the two of JSON5; one that goes on past the line is not its. */
size_t cfi_doc_tail(const cf_doc_text* t, size_t at, char comment);

/* Where a line above the first header, which is at `header`, goes when no other
   is there: above the comment on the header, too, when a blank line is between
   that comment and what is before it. */
size_t cfi_doc_top(const cf_doc_text* t, size_t header);

/* The comments of `t` cut out, for a format that has any (doc_comments.c). */
cf_bool cfi_doc_uncomment(cf_doc_text* t, cf_error* err);

/* A member of a table written in braces: its name's first byte, the end of its
   value, the commas beside it or CF_DOC_NOWHERE, and the table's '{'. */
typedef struct cf_doc_member {
    size_t open;
    size_t from;
    size_t to;
    size_t before;
    size_t after;
} cf_doc_member;

/* The member and one comma removed, with its lines when it has them alone. */
cf_bool cfi_doc_drop(cf_doc_text* t, const cf_doc_member* m, char comment);

#endif /* CONFIGFORGE_DOCEDIT_INTERNAL_H */
