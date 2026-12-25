/*
 * edit_tree.h - documents merged and taken apart by their values, for
 * `configforge combine` and `configforge split` (D-257), and changed, for
 * `configforge patch` (D-260). C89.
 *
 * A path is a JSON pointer (RFC 6901): "/server/port", with ~1 for a slash
 * and ~0 for a tilde in a name. What is printed of a document is its paths,
 * its places and the kinds of its values, never a value.
 */

#ifndef CONFIGFORGE_CODEC_EDIT_TREE_H
#define CONFIGFORGE_CODEC_EDIT_TREE_H

#include "convert_tree.h"

#include <stdio.h>

typedef enum et_rule {
    ET_ERROR, /* a conflict is reported, and nothing is taken */
    ET_FIRST, /* what an earlier document has stays */
    ET_LAST   /* what a later one has takes its place, where it was */
} et_rule;

typedef struct et_conflict {
    struct et_conflict* next;
    const cv_node*      a; /* the earlier document's */
    const cv_node*      b;
    const char*         path;
} et_conflict;

typedef struct et_merge {
    cv_tree*      into;
    et_rule       rule;
    et_conflict*  first;
    et_conflict** last;
    size_t        n; /* conflicts */
} et_merge;

void et_merge_init(et_merge* m, cv_tree* into, et_rule rule);
/* The members of `from`, read beside `into` and used up, into the merge: tables
   member by member, and all else whole. False when there is no memory. */
cf_bool et_merge_add(et_merge* m, const cv_tree* from);

/* The value at `path` in `t`: 0 with *out set, else 2 with why in `err`. */
int et_find(const cv_tree* t, const char* path, cv_node** out, cf_error* err);
/* Whether `a` and `b`, both in `t`'s member table, are equal and of one type: a table's
   members in any order, an array's in theirs. `spelt`: a word without quotes is not the
   text of its characters, whatever the format's reader says of types. */
cf_bool et_same(const cv_tree* t, const cv_node* a, const cv_node* b, cf_bool spelt);
/* The table of `t` that the last name of `path` is or would be in: the deepest there is
   on the way to it. */
const cv_node* et_toward(const cv_tree* t, const char* path);
/* Whether one of them holds the other, or both are one. */
cf_bool et_overlap(const cv_node* a, const cv_node* b);
/* `n` moved from `t` into a document of its own, `part`, in tables of the names it
   was in; a table of `t` that had nothing else in it goes too. False when there is
   no memory. */
cf_bool et_take(cv_tree* part, cv_tree* t, cv_node* n);
/* The first value of `t` that is left, or NULL; `n` how many its root has. */
const cv_node* et_left(const cv_tree* t, size_t* n);

/* The three changes of `configforge patch`. Each is 0, or 2 with why in `err`; `t` is
   of no further use after one that is refused. */

/* `n`, in no table and made beside `t`, at `path`: in the place of what is there,
   which *was is then set to, or at the end of its table (*was NULL). Tables on the
   way that are not there are made. */
int et_set(cv_tree* t, const char* path, cv_node* n, const cv_node** was,
           cf_error* err);
/* The value at `path` taken out; *was is it. */
int et_remove(const cv_tree* t, const char* path, const cv_node** was, cf_error* err);
/* The value at `from`, whole, to `path`, where nothing may be. */
int et_move(cv_tree* t, const char* from, const char* path, const cv_node** was,
            cf_error* err);
/* A value in no table, for et_set; NULL when there is no memory. */
cv_node* et_value(cv_tree* t, const cf_value* v);

/* "an integer", "a table". */
const char* et_kind(const cv_node* n);
/* The pointer to `n`, in `ar`; NULL when there is no memory. */
const char* et_pointer(cf_arena* ar, const cv_node* n);
/* "app.toml:3 an integer". */
void et_place(FILE* to, const cv_node* n);

#endif /* CONFIGFORGE_CODEC_EDIT_TREE_H */
