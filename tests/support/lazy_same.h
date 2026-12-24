/*
 * lazy_same.h - a document read lazily and whole, held to each other
 * (M-15): used by test_lazy.c and the fuzz target "lazy". C89.
 *
 * Accepted whole: the lazy read opens it and every value, member and count
 * is the tree's. Refused whole: the lazy read refuses its structure no
 * earlier, or the first of its values that is refused is refused in the same
 * words at the same place.
 */

#ifndef CONFIGFORGE_TESTS_LAZY_SAME_H
#define CONFIGFORGE_TESTS_LAZY_SAME_H

#include <configforge/cf_dom.h>
#include <configforge/cf_error.h>
#include <configforge/cf_lazy.h>

#include <stdio.h>
#include <string.h>

static const char* lazy_wrong; /* what differed first */

static int lazy_differs(const char* what) {
    if (lazy_wrong == NULL) {
        lazy_wrong = what;
    }
    return 1;
}

static int lazy_same_value(const cf_value* a, const cf_value* b) {
    if (a->type != b->type) {
        return 0;
    }
    switch (a->type) {
    case CF_TYPE_BOOL:
        return a->u.b == b->u.b;
    case CF_TYPE_INT:
        return a->u.i == b->u.i;
    case CF_TYPE_REAL:
#if CF_WITH_REAL
        return memcmp(&a->u.r, &b->u.r, sizeof a->u.r) == 0;
#endif
    case CF_TYPE_TEXT:
        return a->u.t.n == b->u.t.n && memcmp(a->u.t.p, b->u.t.p, a->u.t.n) == 0;
    case CF_TYPE_NULL:
    default:
        return 1;
    }
}

/* The tree at `n` and the lazy read's at `r`. Recursive, as deep as a reader
   goes. */
static int lazy_same_node(const cf_dom_node* n, cf_lazy_ref r) {
    const cf_dom_node* m;
    cf_lazy_ref        at;
    size_t             count = 0;

    if (cf_dom_kind(n) != cf_lazy_kind(r)) {
        return lazy_differs("a kind");
    }
    if (cf_dom_kind(n) == CF_DOM_SCALAR) {
        cf_value a, b;
        cf_error err = CF_ERROR_INIT;

        return cf_dom_value(n, &a) && cf_lazy_value(r, &b, &err) &&
                       lazy_same_value(&a, &b)
                   ? 0
                   : lazy_differs("a value");
    }
    memset(&at, 0, sizeof at);
    for (m = cf_dom_first(n); m != NULL; m = cf_dom_next(m)) {
        size_t      len  = 0;
        const char* name = cf_dom_name(m, &len);
        cf_lazy_ref by;
        char        buf[80];

        if (!((count == 0) ? cf_lazy_element(r, 0, &at) : cf_lazy_next(at, &at))) {
            return lazy_differs("an element or a member that is missing");
        }
        if (count < 3 &&
            (!cf_lazy_element(r, count, &by) || by.at != at.at || by.end != at.end)) {
            return lazy_differs("an element or a member by its number");
        }
        if (cf_lazy_name(at, buf, sizeof buf) != len ||
            (name != NULL && len < sizeof buf && memcmp(buf, name, len + 1u) != 0)) {
            return lazy_differs("a name");
        }
        if (name != NULL && count < 64 &&
            (!cf_lazy_member(r, name, len, &by) ||
             (cf_dom_find(n, name, len) == m) != (by.at == at.at))) {
            return lazy_differs("a member by its name");
        }
        if (lazy_same_node(m, at) != 0) {
            return 1;
        }
        ++count;
    }
    if (count != 0 && cf_lazy_next(at, &at)) {
        return lazy_differs("one after the last");
    }
    return (cf_lazy_count(r) == count) ? 0 : lazy_differs("a count");
}

/* The first value that is refused, its error in *err. */
static int lazy_first_bad(cf_lazy_ref r, cf_error* err) {
    cf_lazy_ref at;
    cf_value    v;
    cf_bool     more;

    if (cf_lazy_kind(r) == CF_DOM_SCALAR) {
        return !cf_lazy_value(r, &v, err);
    }
    memset(&at, 0, sizeof at);
    for (more = cf_lazy_element(r, 0, &at); more; more = cf_lazy_next(at, &at)) {
        if (lazy_first_bad(at, err)) {
            return 1;
        }
    }
    return 0;
}

/* 0 when the two reads of the document agree. */
static int lazy_same(const cf_codec* c, const char* text, size_t n) {
    cf_blob  in;
    cf_error whole = CF_ERROR_INIT;
    cf_error lazy  = CF_ERROR_INIT;
    cf_dom*  dom;
    cf_lazy* z;
    int      wrong = 0;

    lazy_wrong = NULL;
    cf_blob_mem(&in, text, n, "doc");
    dom = cf_dom_read(c, &in, NULL, &whole);
    z   = cf_lazy_open(c, &in, NULL, &lazy);
    if (dom != NULL) {
        wrong = (z == NULL) ? lazy_differs("a good document is refused")
                            : lazy_same_node(cf_dom_root(dom), cf_lazy_root(z));
    } else if (whole.reason == CF_REASON_TOO_LONG) {
        /* a name longer than the tree's reader holds */
    } else if (z == NULL) {
        if (lazy.offset < whole.offset ||
            (lazy.offset == whole.offset && lazy.reason == whole.reason &&
             strcmp(lazy.message, whole.message) != 0)) {
            wrong = lazy_differs("a refusal's place or words");
        }
    } else if (!lazy_first_bad(cf_lazy_root(z), &lazy)) {
        wrong = lazy_differs("a bad document is read");
    } else if (strcmp(lazy.message, whole.message) != 0 ||
               lazy.where.line != whole.where.line ||
               lazy.where.col != whole.where.col || lazy.offset != whole.offset ||
               lazy.reason != whole.reason || lazy.code != whole.code) {
        wrong = lazy_differs("a value's refusal");
    }
    if (wrong != 0) {
        fprintf(stderr, "lazy: %s differs\n  whole: %s\n  lazy:  %s\n", lazy_wrong,
                whole.message, lazy.message);
    }
    cf_lazy_free(z);
    cf_dom_free(dom);
    return wrong;
}

#endif /* CONFIGFORGE_TESTS_LAZY_SAME_H */
