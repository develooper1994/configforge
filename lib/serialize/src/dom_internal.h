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

struct cf_dom_node {
    struct cf_dom_node* parent;
    struct cf_dom_node* first;
    struct cf_dom_node* last;
    struct cf_dom_node* next;
    const char*         name; /* NULL for the root and inside an array */
    size_t              nlen;
    union {
        cf_value  value; /* a scalar's */
        dom_names table; /* a table's */
    } u;
    cf_loc           at;
    cf_dom_node_kind kind;
    cf_bool          textual; /* the reader's flag, given back to an encoder */
    /* A member whose name came before and that cannot be made one with it. */
    cf_bool extra;
};

#endif /* CF_WITH_DOM */

#endif /* CONFIGFORGE_DOM_INTERNAL_H */
