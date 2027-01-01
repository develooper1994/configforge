/*
 * provenance.c - the record that an adapter makes of somebody else's resolution
 * (D-345): a key space and a definition set for cf_report_write, which no program
 * could make for itself. C89.
 */

#include "configforge/cf_provenance.h"

#include "configforge/cf_alloc.h"
#include "configforge/cf_define.h"
#include "configforge/cf_error.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_port.h"
#include "configforge/cf_report.h"
#include "configforge/cf_source.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

typedef struct prov_source {
    struct prov_source* next;
    cf_source           source;
    cf_source_vtable    vt; /* its kind, and nothing to call */
} prov_source;

struct cf_provenance {
    cf_arena*         arena; /* which holds this struct too */
    cf_keyspace       ks;
    cf_defset         secrets;
    prov_source*      first;
    prov_source*      last;
    size_t            count;
    const cf_source** view; /* NULL until the record is closed */
    cf_bool           all_secret;
};

cf_provenance* cf_provenance_new(const cf_allocator* a) {
    cf_arena*      arena = cf_arena_new(a, 0);
    cf_provenance* p     = NULL;

    if (arena != NULL) {
        p = (cf_provenance*)cf_arena_calloc(arena, sizeof *p);
    }
    if ((p == NULL) || !cf_ks_init(&p->ks, arena, 64) ||
        !cf_defset_init(&p->secrets, arena, 0)) {
        cf_arena_free(arena);
        return NULL;
    }
    p->arena = arena;
    return p;
}

void cf_provenance_free(cf_provenance* p) {
    if (p != NULL) {
        cf_arena_free(p->arena);
    }
}

static cf_bool prov_has_rank(const cf_provenance* p, int rank) {
    const prov_source* s = p->first;

    while ((s != NULL) && (s->source.rank != rank)) {
        s = s->next;
    }
    return (s != NULL) ? CF_TRUE : CF_FALSE;
}

cf_bool cf_provenance_source(cf_provenance* p, const char* name, const char* kind,
                             int rank) {
    prov_source* s;

    if ((p == NULL) || (name == NULL) || (kind == NULL) || (p->view != NULL) ||
        prov_has_rank(p, rank)) {
        return CF_FALSE;
    }
    s = (prov_source*)cf_arena_calloc(p->arena, sizeof *s);
    if (s == NULL) {
        return CF_FALSE;
    }
    s->source.name = cf_arena_dup(p->arena, name, strlen(name));
    s->vt.kind     = cf_arena_dup(p->arena, kind, strlen(kind));
    if ((s->source.name == NULL) || (s->vt.kind == NULL)) {
        return CF_FALSE;
    }
    s->vt.size     = sizeof s->vt;
    s->source.vt   = &s->vt;
    s->source.rank = rank;
    if (p->last != NULL) {
        p->last->next = s;
    } else {
        p->first = s;
    }
    p->last = s;
    ++p->count;
    return CF_TRUE;
}

cf_bool cf_provenance_add(cf_provenance* p, int rank, const char* key, size_t n,
                          const cf_value* v, cf_bool as_text, const char* at) {
    if ((p == NULL) || (key == NULL) || (v == NULL) || (p->view != NULL)) {
        return CF_FALSE;
    }
    if ((as_text != CF_FALSE) && (v->type == CF_TYPE_TEXT)) {
        return cf_ks_add_text(&p->ks, key, n, rank, v->u.t.p, v->u.t.n, at);
    }
    return cf_ks_add(&p->ks, key, n, rank, v, at);
}

/* The definition that has the key shown as a secret. */
static cf_bool prov_define(cf_provenance* p, const char* key, size_t n) {
    cf_error    err = CF_ERROR_INIT;
    const char* own;
    cf_bool     ok = CF_TRUE;

    if (cf_defset_find(&p->secrets, key, n) == NULL) {
        own = cf_arena_dup(p->arena, key, n); /* a definition keeps its key */
        ok  = ((own != NULL) &&
               cf_def_text(&p->secrets, own, NULL, (unsigned)CF_SENSITIVE, &err))
                  ? CF_TRUE
                  : CF_FALSE;
        cf_error_clear(&err);
    }
    return ok;
}

cf_bool cf_provenance_secret(cf_provenance* p, const char* key, size_t n) {
    if ((p == NULL) || (p->view != NULL)) {
        return CF_FALSE;
    }
    if (key == NULL) {
        p->all_secret = CF_TRUE;
        return CF_TRUE;
    }
    return cf_key_valid(key, n) ? prov_define(p, key, n) : CF_FALSE;
}

/* No more is recorded: what wins is settled, and every value has its source. */
static cf_bool prov_close(cf_provenance* p) {
    const cf_source**   view;
    const prov_source*  s;
    const cf_candidate* c;
    size_t              i;

    view = (const cf_source**)cf_arena_alloc(p->arena, (p->count + 1u) * sizeof *view);
    if ((view == NULL) || !cf_ks_resolve(&p->ks)) {
        return CF_FALSE;
    }
    for (i = 0u; i < cf_ks_count(&p->ks); ++i) {
        for (c = cf_ks_at(&p->ks, i)->chain; c != NULL; c = c->next) {
            if (!prov_has_rank(p, c->source)) {
                return CF_FALSE;
            }
        }
    }
    if (p->all_secret != CF_FALSE) {
        for (i = 0u; i < cf_ks_count(&p->ks); ++i) {
            const cf_entry* const e = cf_ks_at(&p->ks, i);

            if (!prov_define(p, e->key, e->keylen)) {
                return CF_FALSE;
            }
        }
    }
    cf_defset_seal(&p->secrets);
    i = 0u;
    for (s = p->first; s != NULL; s = s->next) {
        view[i] = &s->source;
        ++i;
    }
    p->view = view;
    return CF_TRUE;
}

size_t cf_provenance_report(cf_provenance* p, const cf_report_info* info, char* buf,
                            size_t cap) {
    cf_source_view view;

    if ((buf != NULL) && (cap != 0u)) {
        buf[0] = '\0';
    }
    if ((p == NULL) || ((p->view == NULL) && !prov_close(p))) {
        return 0u;
    }
    view.items = p->view;
    view.count = p->count;
    return cf_report_write(&p->ks, &p->secrets, &view, info, buf, cap);
}
