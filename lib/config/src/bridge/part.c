/*
 * part.c - one table of a document, read as if it were the document. C89.
 *
 * A file that several programs share holds each one's settings in a table of its
 * own: `[tool.myapp]` in pyproject.toml. This stands between the reader and the
 * flattener and passes on what is in that table and nothing else, so the names
 * outside it need not be keys (D-293).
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

static cf_bool part_open(cfi_part* p, const char* name, size_t n, cf_bool is_array) {
    part_what what = PART_IN;
    size_t    at   = 0u;

    if (p->skipped != 0u) {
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
static cf_bool part_value(cfi_part* p, const char** name, size_t* n, const cf_loc* at,
                          cf_bool* ok) {
    part_what what = PART_IN;
    size_t    to   = 0u;

    *ok = CF_TRUE;
    if (p->skipped != 0u) {
        return CF_FALSE;
    }
    if (p->in == 0u) {
        what = (p->ways == 0u) ? PART_WAY : part_step(p, name, n, &to);
    }
    if (what == PART_WAY) {
        *ok = part_refuse(p, at);
    }
    return (what == PART_IN) ? CF_TRUE : CF_FALSE;
}

static cf_bool part_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                           cf_bool textual, const cf_loc* at) {
    cfi_part* p = (cfi_part*)ctx;
    cf_bool   ok;

    return part_value(p, &name, &n, at, &ok)
               ? p->up->scalar(p->up->ctx, name, n, v, textual, at)
               : ok;
}

static cf_bool part_number(void* ctx, const char* name, size_t n, const cf_value* v,
                           const char* text, size_t len, const cf_loc* at) {
    cfi_part* p = (cfi_part*)ctx;
    cf_bool   ok;

    return part_value(p, &name, &n, at, &ok)
               ? cf_sink_number(p->up, name, n, v, text, len, at)
               : ok;
}

static cf_bool part_end(void* ctx) {
    cfi_part* p  = (cfi_part*)ctx;
    cf_bool   ok = CF_TRUE;

    if (p->skipped != 0u) {
        --p->skipped;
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

static char* part_text(void* ctx, size_t n) {
    const cfi_part* p = (const cfi_part*)ctx;

    return p->up->reserve_text(p->up->ctx, n);
}

static void* part_work(void* ctx, size_t n) {
    const cfi_part* p = (const cfi_part*)ctx;

    return p->up->reserve_work(p->up->ctx, n);
}

void cfi_flatten_part(cf_flatten* f, cfi_part* p, const char* name) {
    (void)memset(p, 0, sizeof *p);
    p->up   = &f->sink;
    p->name = name;
    p->n    = strlen(name);
    p->sink = f->sink;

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
    (void)cf_error_set(err, CF_E_SOURCE, NULL, path,
                       "'%s': '%s' is to be read from it, and is not a table", path,
                       p->name);
    cf_error_place(err, CF_REASON_STRUCTURE, p->line, p->col);
    return CF_FALSE;
}

#else

typedef int cf_part_unused;

#endif /* CF_WITH_INCLUDE */
