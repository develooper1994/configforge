/*
 * convert_tree.h - the tree convert_core.c records a document in, for the
 * commands that change it before it is written: combine and split
 * (edit_tree.c, D-257). C89.
 */

#ifndef CONFIGFORGE_CODEC_CONVERT_TREE_H
#define CONFIGFORGE_CODEC_CONVERT_TREE_H

#include "convert_core.h"

typedef enum cv_nkind { CVN_TABLE, CVN_ARRAY, CVN_VALUE } cv_nkind;

/* A document, for the messages about what came from it. */
typedef struct cv_file {
    const char*     name;
    const cf_codec* codec;
} cv_file;

typedef struct cv_node {
    struct cv_node* parent;
    struct cv_node* first;
    struct cv_node* last;
    struct cv_node* next;
    struct cv_node* prev;
    char*           name; /* NULL for the document and inside an array */
    size_t          nlen;
    cf_value        value;
    const cv_file*  file;  /* the document it was read from */
    size_t          line;  /* of a value, in it; 0 when the format has none */
    unsigned long   id;    /* creation order: what the member table is keyed by */
    size_t          hash;  /* of the parent's id and the name */
    size_t          pos;   /* inside an array: its index */
    size_t          count; /* members so far */
    cv_nkind        kind;
    const char*     digits; /* of a real, the number as it was spelt when a double does
                               not hold all of it; else NULL */
    size_t  ndigits;
    cf_bool textual;
    cf_bool left_out;
} cv_node;

/* The recording sink's state, all in one arena. */
typedef struct cv_tree {
    cf_arena* ar;
    cv_file*  file; /* in `ar`: the nodes point to it */
    cv_node*  root;
    cv_node*  cur;
    cv_node** slots; /* members of tables, open addressing */
    size_t    cap;
    size_t    used;
    size_t    seed;  /* of the names' hashes: a document cannot choose its slots */
    cf_bool   moved; /* a member is in a slot it had before (cv_adopt) */
    size_t    serial;
    size_t    spent;
    size_t    budget;
    cv_node*  rows;    /* the list a target that is one table is written from, */
    cv_node*  columns; /* and a table with its records' names */
    cf_bool   over;
    cf_bool   nomem;
    /* --max-depth and, for the writing, the larger of it and --max-write-depth; 0:
       the build's. */
    size_t read_depth;
    size_t write_depth;
} cv_tree;

/* A member of the open node, or NULL with `over` or `nomem` set, or for an
   event out of place. */
cv_node* cv_member(cv_tree* t, cv_nkind kind, const char* name, size_t n,
                   const cf_value* v);
/* A tree of `ar` with nothing in it, for a document that no reader gives but events of
   cv_member's: false without memory. */
cf_bool cv_empty_tree(cv_tree* t, cf_arena* ar, const char* name);
/* The real `n` keeps the digits `p` spells it with where a double does not hold them
   all: false without memory. */
cf_bool cv_digits(cv_tree* t, cv_node* n, const char* p, size_t len);
/* The member of `parent` called `name`, or NULL. */
cv_node* cv_look(const cv_tree* t, const cv_node* parent, const char* name, size_t n);

/* `n`, which is in no list, under the table `parent` with all it holds, and in
   the place of `old` when that is a member of `parent` it replaces. `t` must share
   its member table with the tree `n` was read into (cv_read_beside, cv_beside). False
   when there is no memory. */
cf_bool cv_adopt(cv_tree* t, cv_node* parent, cv_node* n, cv_node* old);
/* A tree with nothing in it that shares `t`'s arena, file, budget and members. */
void cv_beside(cv_tree* made, const cv_tree* t);
/* After `made` was filled: `t` has the members the two share. */
void cv_shared(cv_tree* t, const cv_tree* made);

/* cv_read of a document that may have `depth` levels; 0: the build's. */
int cv_read_within(cf_arena* ar, const cf_blob* in, const cf_codec* from, cv_tree* t,
                   size_t depth, cf_error* err);

/* `in` read through `from` into `t`, which is made here: 0, or the exit code
   convert would give with `err` set (cv_convert). */
int cv_read(cf_arena* ar, const cf_blob* in, const cf_codec* from, cv_tree* t,
            cf_error* err);
/* The same into `t`, whose nodes `with` can then adopt. */
int cv_read_beside(cv_tree* with, const cf_blob* in, const cf_codec* from, cv_tree* t,
                   cf_error* err);
/* `t` written through `to`, as cv_convert does. Its nodes the target cannot hold
   are left out of it. */
int cv_write(cv_tree* t, const cf_codec* to, cv_result* res, unsigned encode_flags,
             cf_error* err);

/* Whether a document of `c` is one table, a list of records under "rows": CSV, TSV. */
cf_bool cv_is_table(const cf_codec* c);
/* Or its one list of tables, "rows": those and JSON Lines. */
cf_bool cv_is_rows(const cf_codec* c);
/* The list called `name` is the one such a target is written from, or the one that was
   read has that name: just one of the two is a table. 0, or 2 with `err` set. */
int cv_rows(cv_tree* t, const char* name, const cf_codec* from, const cf_codec* to,
            cf_error* err);

/* The tables under `n` that hold nothing any more, because all that was in them was
   taken out, left out of it when `to` has no empty table; each is said on stderr. */
void cv_emptied(cf_arena* ar, cv_node* n, const cf_codec* to, const char* cmd);

#endif /* CONFIGFORGE_CODEC_CONVERT_TREE_H */
