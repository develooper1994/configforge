/*
 * dom_internal.h - a document tree's node, for the writers that go over every one of
 * them (D-339): a call for each member, value and name is most of their time. Outside
 * the library a node stays what cf_dom.h says. Private to lib/serialize/src: not
 * CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_DOM_INTERNAL_H
#define CONFIGFORGE_DOM_INTERNAL_H

#include "configforge/cf_build_options.h"
#include "configforge/cf_dom.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"

#include <stddef.h>

#if CF_WITH_DOM

/* What a writer that has a name once needs of a table (TOML). */
typedef struct dom_names {
    struct cf_dom_node* again; /* the next table of its name */
    struct cf_dom_node* head;  /* the first one, in each after it */
    struct cf_dom_node* later; /* the table opened after this one */
} dom_names;

/* What a table or an array holds. */
typedef struct dom_held {
    struct cf_dom_node* first;
    struct cf_dom_node* last;
    dom_names*          names; /* a table's, which lie behind its node; or NULL */
} dom_held;

/* Kept small, for a walk over a document is a walk through memory: 72 bytes where a
   pointer has 8. */
struct cf_dom_node {
    struct cf_dom_node* parent;
    struct cf_dom_node* next;
    const char*         name; /* NULL for the root and inside an array */
    union {
        cf_value value; /* a scalar's */
        dom_held in;    /* a table's and an array's */
    } u;
    cf_loc        at;
    unsigned      nlen;
    unsigned char kind;    /* a cf_dom_node_kind */
    unsigned char textual; /* the reader's flag, given back to an encoder */
    /* A member whose name came before and that cannot be made one with it. */
    unsigned char extra;
};

CF_INLINE cf_bool dom_is(const cf_dom_node* n, cf_dom_node_kind kind) {
    return ((unsigned)n->kind == (unsigned)kind) ? CF_TRUE : CF_FALSE;
}

/* The first member or item; NULL of a scalar. */
CF_INLINE const cf_dom_node* dom_first(const cf_dom_node* n) {
    return dom_is(n, CF_DOM_SCALAR) ? NULL : n->u.in.first;
}

#endif /* CF_WITH_DOM */

#endif /* CONFIGFORGE_DOM_INTERNAL_H */
