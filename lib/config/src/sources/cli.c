/*
 * cli.c - the command line as a source. C89.
 *
 * A wrapper over cf_lex_cli. Keys are written with dots: a command
 * line can carry one, so there is no reason to invent the ambiguous
 * escape the environment needs.
 */

#include "configforge/cf_entry.h"
#include "configforge/cf_source.h"
#include "configforge/cf_define.h"
#include "configforge/cf_error.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include <string.h>
/* iwyu asks for this include and against it by turns (cf_keyspace.h
   and cf_error.h carry each other's names): it is kept. */
/* IWYU pragma: begin_keep */
#include "configforge/cf_keyspace.h"
/* IWYU pragma: end_keep */

/* The spec is built from the definition set when there is one. Without
   it the lexer gets NULL and falls back to the two forms that need no
   knowledge - the same shape as the environment's two spellings. */
static cf_cli_kind cli_kind_of(const void* ctx, const char* key, size_t klen) {
    const cf_defset* ds = (const cf_defset*)ctx;
    const cf_def*    d  = cf_defset_find(ds, key, klen);

    if (d == NULL) {
        return CF_CLI_UNKNOWN;
    }
    return (((d->type == CF_TYPE_BOOL) && (d->list_mode == CF_LIST_NONE)) ||
            ((d->flags & (unsigned)CF_COUNTED) != 0u))
               ? CF_CLI_FLAG
               : CF_CLI_VALUE;
}

static size_t cli_alias_of(const void* ctx, const char* raw, size_t rawlen, char* out,
                           size_t cap) {
    const cf_defset* ds = (const cf_defset*)ctx;
    size_t           i;
    size_t           j;

    for (i = 0; i < cf_defset_count(ds); ++i) {
        const cf_def* d = cf_defset_at(ds, i);
        if ((d == NULL) || (d->aliases == NULL)) {
            continue;
        }
        for (j = 0; d->aliases[j] != NULL; ++j) {
            size_t n = strlen(d->aliases[j]);
            if ((n != rawlen) || (memcmp(d->aliases[j], raw, n) != 0)) {
                continue;
            }
            n = strlen(d->key);
            if ((n + 1u) > cap) {
                return 0;
            }
            (void)memcpy(out, d->key, n + 1u);
            return n;
        }
    }
    return 0;
}

/* The key of an argument (D-295): its own turn's, or the list's before it. */
static size_t cli_argument_of(const void* ctx, size_t turn, char* out, size_t cap) {
    const cf_argument* a     = (const cf_argument*)ctx;
    const cf_argument* found = NULL;
    size_t             left  = turn;
    size_t             n     = 0u;

    for (; (a != NULL) && (found == NULL); a = a->next) {
        --left;
        found = ((left == 0u) || a->rest) ? a : NULL;
    }
    if (found != NULL) {
        n = strlen(found->key);
        if (n < cap) {
            (void)memcpy(out, found->key, n + 1u);
        } else {
            n = 0u;
        }
    }
    return n;
}

/* How often each CF_COUNTED option was there, before the sink that records. */
typedef struct cli_count {
    struct cli_count* next;
    const cf_def*     def;
    cf_i64            n;
} cli_count;

typedef struct cli_counts {
    cf_entry_sink        sink;
    const cf_entry_sink* to;
    const cf_defset*     defs;
    cf_arena*            arena;
    cli_count*           first;
} cli_counts;

static cf_bool cli_counts_text(void* ctx, const char* key, size_t klen,
                               const char* value, size_t n, const char* at) {
    cli_counts*   out = (cli_counts*)ctx;
    const cf_def* d   = cf_defset_find(out->defs, key, klen);
    cli_count*    c   = out->first;
    cf_i64        given;
    cf_value      v;

    if ((d == NULL) || ((d->flags & (unsigned)CF_COUNTED) == 0u)) {
        return out->to->text(out->to->ctx, key, klen, value, n, at);
    }
    while ((c != NULL) && (c->def != d)) {
        c = c->next;
    }
    if (c == NULL) {
        c = (cli_count*)cf_arena_calloc(out->arena, sizeof *c);
        if (c == NULL) {
            return CF_FALSE;
        }
        c->def     = d;
        c->next    = out->first;
        out->first = c;
    }
    if (strcmp(value, "true") == 0) {
        c->n = (c->n < CF_I64_MAX) ? (c->n + 1) : c->n;
    } else if (strcmp(value, "false") == 0) {
        c->n = 0;
    } else if (cf_text_to_i64(value, n, &given, NULL)) {
        c->n = given;
    } else {
        /* refused as it was written */
        return out->to->text(out->to->ctx, key, klen, value, n, at);
    }
    cf_value_int(&v, c->n);
    return out->to->typed(out->to->ctx, key, klen, &v, at);
}

static cf_bool cli_counts_typed(void* ctx, const char* key, size_t klen,
                                const cf_value* value, const char* at) {
    const cli_counts* out = (const cli_counts*)ctx;

    return out->to->typed(out->to->ctx, key, klen, value, at);
}

/* Whether any key is counted: where none is, nothing is asked of each option. */
static cf_bool cli_counts_any(const cf_defset* ds) {
    unsigned all = 0u;
    size_t   i;

    for (i = 0; i < cf_defset_count(ds); ++i) {
        all |= cf_defset_at(ds, i)->flags;
    }
    return ((all & (unsigned)CF_COUNTED) != 0u) ? CF_TRUE : CF_FALSE;
}

static cf_bool cf_cli_load(const cf_source* s, cf_keyspace* ks) {
    const cf_defset*         ds = (const cf_defset*)s->ref;
    cf_listsink              out;
    cf_keymap                map;
    cf_cli_spec              built;
    const cf_cli_spec*       spec = NULL;
    cf_error                 err  = CF_ERROR_INIT;
    const cf_entry_sink*     to;
    const cfi_cli_arguments* arguments = NULL;
    cfi_cli_arguments        given;
    cli_counts               counts;

    if (ds != NULL) {
        built.classify = cli_kind_of;
        built.alias    = cli_alias_of;
        built.ctx      = ds;
        spec           = &built;
    }

    if (!cf_listsink_init(&out, ks, s->rank, ds, CF_TRUE)) {
        return CF_FALSE;
    }
    to = cf_listsink_of(&out);
    if (ds != NULL) {
        if (ds->arguments != NULL) {
            given.key = cli_argument_of;
            given.ctx = ds->arguments;
            arguments = &given;
        }
        if (cli_counts_any(ds)) {
            counts.sink.text  = cli_counts_text;
            counts.sink.typed = cli_counts_typed;
            counts.sink.ctx   = &counts;
            counts.to         = to;
            counts.defs       = ds;
            counts.arena      = cf_ks_arena(ks);
            counts.first      = NULL;
            to                = &counts.sink;
        }
    }
    cf_keymap_init(&map, CF_KEYMAP_DIRECT, NULL);
    if (!cfi_lex_cli(s->u.cli.argc, s->u.cli.argv, &map, spec, arguments, to, &err)) {
        cfi_ks_refuse(ks, &err);
        return CF_FALSE;
    }
    return cf_listsink_finish(&out);
}

static void cf_cli_destroy(cf_source* s) {
    (void)s;
}

static const cf_source_vtable cf_cli_vt = {
    sizeof(cf_source_vtable), "cli", cf_cli_load, cf_cli_destroy, NULL, NULL, NULL};

cf_bool cf_source_cli(cf_source* s, const char* name, int rank, int argc,
                      char* const* argv) {
    if (s == NULL) {
        return CF_FALSE;
    }
    s->vt         = &cf_cli_vt;
    s->name       = (name != NULL) ? name : "cli";
    s->rank       = rank;
    s->ext        = NULL;
    s->ref        = NULL;
    s->u.cli.argc = argc;
    s->u.cli.argv = argv;
    return CF_TRUE;
}

void cf_source_cli_defs(cf_source* s, const cf_defset* ds) {
    if (s != NULL) {
        s->ref = ds;
    }
}
