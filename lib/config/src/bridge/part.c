/*
 * part.c - one table of a document, read as if it were the document. C89.
 *
 * A file that several programs share holds each one's settings in a table of its
 * own: `[tool.myapp]` in pyproject.toml. This stands between the reader and the
 * flattener and passes on what is in that table and nothing else, so the names
 * outside it need not be keys (D-293). It passes over the table whose tables are the
 * settings of profiles too: the source that reads one of them has it as its part
 * (D-301).
 */

#include "configforge/cf_flatten.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"

#include <string.h>

#if CF_WITH_INCLUDE

typedef enum part_what { PART_OTHER, PART_WAY, PART_IN } part_what;

/* What the member `name` is to the part: no way to it, one more step to it, whose
   length goes to `at`, or in it, and `name` is then what is left of the name. A name
   with dots is as many steps. */
static part_what part_step(const cfi_part* p, const char** name, size_t* n,
                           size_t* at) {
    const size_t done = p->at[p->ways - 1u];
    const char*  rest = &p->name[done];
    const size_t left = p->n - done;

    *at = done;
    if (left == 0u) {
        return PART_IN;
    }
    if (*name == NULL) {
        return PART_OTHER;
    }
    if (*n <= left) {
        if ((memcmp(*name, rest, *n) != 0) || ((*n < left) && (rest[*n] != '.'))) {
            return PART_OTHER;
        }
        *at = (*n < left) ? (done + *n + 1u) : p->n;
        return PART_WAY;
    }
    if ((memcmp(*name, rest, left) != 0) || ((*name)[left] != '.')) {
        return PART_OTHER;
    }
    *name += left + 1u;
    *n -= left + 1u;
    return PART_IN;
}

/* The part, or a table on the way to it, is no table. */
static cf_bool part_refuse(cfi_part* p, const cf_loc* at) {
    p->refused = CF_TRUE;
    p->line    = (at != NULL) ? at->line : 0u;
    p->col     = (at != NULL) ? at->col : 0u;
    return CF_FALSE;
}

/* Whether the member `name` of the part is the table of the profiles; `rest` is what
   follows it in the name, and has no length for the table itself. */
static cf_bool part_profiles(const cfi_part* p, const char* name, size_t n,
                             size_t* rest) {
    size_t len;

    if ((p->profiles == NULL) || (name == NULL)) {
        return CF_FALSE;
    }
    len = strlen(p->profiles);
    if ((n < len) || (memcmp(name, p->profiles, len) != 0) ||
        ((n > len) && (name[len] != '.'))) {
        return CF_FALSE;
    }
    *rest = (n > len) ? (n - len - 1u) : 0u;
    return CF_TRUE;
}

/* Whether the name is in a profile's table, as "prod.port" is. */
static cf_bool part_inside(const char* name, size_t n) {
    return ((name != NULL) && (n != 0u) && (memchr(name, '.', n) != NULL)) ? CF_TRUE
                                                                           : CF_FALSE;
}

/* What stands where a profile's table is to be is none. */
static cf_bool part_misplaced(cfi_part* p, const cf_loc* at) {
    p->misplaced = CF_TRUE;
    return part_refuse(p, at);
}

static cf_bool part_open(cfi_part* p, const char* name, size_t n, cf_bool is_array) {
    part_what what = PART_IN;
    size_t    at   = 0u;
    size_t    rest = 0u;

    if (p->skipped != 0u) {
        if ((p->in_them != CF_FALSE) && (p->skipped == 1u) && (is_array != CF_FALSE) &&
            !part_inside(name, n)) {
            return part_misplaced(p, NULL);
        }
        ++p->skipped;
        return CF_TRUE;
    }
    if (p->in == 0u) {
        if (p->ways == 0u) { /* the document's own table */
            if (is_array != CF_FALSE) {
                return part_refuse(p, NULL);
            }
            p->ways  = 1u;
            p->at[0] = 0u;
            return p->up->begin_table(p->up->ctx, name, n);
        }
        what = part_step(p, &name, &n, &at);
        if ((what == PART_IN) && part_profiles(p, name, n, &rest)) {
            if ((is_array != CF_FALSE) && !part_inside(name + (n - rest), rest)) {
                return part_misplaced(p, NULL);
            }
            /* [profile.prod] is a table in the table that nothing else opened. */
            p->in_them = (rest == 0u) ? CF_TRUE : CF_FALSE;
            what       = PART_OTHER;
        }
    }
    if (what == PART_OTHER) {
        p->skipped = 1u;
        return CF_TRUE;
    }
    if (what == PART_WAY) {
        if (is_array != CF_FALSE) {
            return part_refuse(p, NULL);
        }
        p->at[p->ways] = at; /* a step has a dot less than the part has names */
        ++p->ways;
        return CF_TRUE;
    }
    ++p->in;
    return (is_array != CF_FALSE) ? p->up->begin_array(p->up->ctx, name, n)
                                  : p->up->begin_table(p->up->ctx, name, n);
}

static cf_bool part_table(void* ctx, const char* name, size_t n) {
    return part_open((cfi_part*)ctx, name, n, CF_FALSE);
}

static cf_bool part_array(void* ctx, const char* name, size_t n) {
    return part_open((cfi_part*)ctx, name, n, CF_TRUE);
}

/* Whether a value goes on, by the name that is left of its own; `ok` is what the
   reader is told when it does not. */
static cf_bool part_value(cfi_part* p, const char** name, size_t* n, const cf_value* v,
                          const cf_loc* at, cf_bool* ok) {
    /* `tool:` with nothing behind it is a table with nothing in it. */
    const cf_bool none =
        ((v != NULL) && (v->type == CF_TYPE_NULL)) ? CF_TRUE : CF_FALSE;

    part_what what = PART_IN;
    size_t    to   = 0u;
    size_t    rest = 0u;

    *ok = CF_TRUE;
    if (p->skipped != 0u) {
        if ((none == CF_FALSE) && (p->in_them != CF_FALSE) && (p->skipped == 1u) &&
            !part_inside(*name, *n)) {
            *ok = part_misplaced(p, at);
        }
        return CF_FALSE;
    }
    if (p->in == 0u) {
        what = (p->ways == 0u) ? PART_WAY : part_step(p, name, n, &to);
        if ((what == PART_IN) && part_profiles(p, *name, *n, &rest)) {
            if ((none == CF_FALSE) && !part_inside(*name + (*n - rest), rest)) {
                *ok = part_misplaced(p, at);
            }
            return CF_FALSE;
        }
    }
    if ((what == PART_WAY) && ((none == CF_FALSE) || (p->ways == 0u))) {
        *ok = part_refuse(p, at);
    }
    return (what == PART_IN) ? CF_TRUE : CF_FALSE;
}

static cf_bool part_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                           cf_bool textual, const cf_loc* at) {
    cfi_part* p = (cfi_part*)ctx;
    cf_bool   ok;

    return part_value(p, &name, &n, v, at, &ok)
               ? p->up->scalar(p->up->ctx, name, n, v, textual, at)
               : ok;
}

static cf_bool part_number(void* ctx, const char* name, size_t n, const cf_value* v,
                           const char* text, size_t len, const cf_loc* at) {
    cfi_part* p = (cfi_part*)ctx;
    cf_bool   ok;

    return part_value(p, &name, &n, v, at, &ok)
               ? cf_sink_number(p->up, name, n, v, text, len, at)
               : ok;
}

static cf_bool part_end(void* ctx) {
    cfi_part* p  = (cfi_part*)ctx;
    cf_bool   ok = CF_TRUE;

    if (p->skipped != 0u) {
        --p->skipped;
        if (p->skipped == 0u) {
            p->in_them = CF_FALSE;
        }
    } else if (p->in != 0u) {
        --p->in;
        ok = p->up->end(p->up->ctx);
    } else if (p->ways != 0u) {
        --p->ways;
        if (p->ways == 0u) {
            ok = p->up->end(p->up->ctx);
        }
    } else {
        ok = CF_FALSE;
    }
    return ok;
}

/* public signature: cf_doc_sink fixes it */
/* cppcheck-suppress constParameterCallback */
static char* part_text(void* ctx, size_t n) {
    const cfi_part* p = (const cfi_part*)ctx;

    return p->up->reserve_text(p->up->ctx, n);
}

/* public signature: cf_doc_sink fixes it */
/* cppcheck-suppress constParameterCallback */
static void* part_work(void* ctx, size_t n) {
    const cfi_part* p = (const cfi_part*)ctx;

    return p->up->reserve_work(p->up->ctx, n);
}

void cfi_flatten_part(cf_flatten* f, cfi_part* p, const char* name,
                      const char* profiles) {
    (void)memset(p, 0, sizeof *p);
    p->up       = &f->sink;
    p->name     = (name != NULL) ? name : "";
    p->n        = strlen(p->name);
    p->profiles = profiles;
    p->sink     = f->sink;

    p->sink.ctx          = p;
    p->sink.begin_table  = part_table;
    p->sink.begin_array  = part_array;
    p->sink.scalar       = part_scalar;
    p->sink.number       = part_number;
    p->sink.end          = part_end;
    p->sink.reserve_text = part_text;
    p->sink.reserve_work = part_work;
    p->sink.numbers |= CF_SINK_TEXT_LENT; /* as the flattener's own (flatten.c) */
    f->part = p;
}

cf_bool cfi_part_verdict(const cfi_part* p, cf_bool ok, const char* path,
                         cf_error* err) {
    if (p->refused == CF_FALSE) {
        return ok;
    }
    if (p->misplaced != CF_FALSE) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, path,
                           "'%s': '%s' has a table for each profile, and there is "
                           "something else in it or in its place",
                           path, p->profiles);
    } else {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, path,
                           "'%s': '%s' is to be read from it, and is not a table", path,
                           p->name);
    }
    cf_error_place(err, CF_REASON_STRUCTURE, p->line, p->col);
    return CF_FALSE;
}

#else

typedef int cf_part_unused;

#endif /* CF_WITH_INCLUDE */
