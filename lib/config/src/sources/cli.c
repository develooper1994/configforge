/*
 * cli.c - the command line as a source. C89.
 *
 * A wrapper over cf_lex_cli. Keys are written with dots: a command
 * line can carry one, so there is no reason to invent the ambiguous
 * escape the environment needs.
 */

#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_entry.h"
#include "configforge/cf_numeric.h"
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

#if CF_WITH_CLI

/* The spec is built from the definition set when there is one. Without
   it the lexer gets NULL and falls back to the two forms that need no
   knowledge - the same shape as the environment's two spellings. */
typedef struct cli_scope {
    const cf_defset*  defs;
    size_t            turn;              /* the arguments taken */
    size_t            n;                 /* the length of the scope */
    char              under[CF_KEY_MAX]; /* the scope (D-296) */
    cfi_cli_arguments arguments;
} cli_scope;

static cf_cli_kind cli_kind_of(const void* ctx, const char* key, size_t klen) {
    const cli_scope* in = (const cli_scope*)ctx;
    const cf_def*    d  = cf_defset_find(in->defs, key, klen);

    if (d == NULL) {
        return CF_CLI_UNKNOWN;
    }
    return (((d->type == CF_TYPE_BOOL) && (d->list_mode == CF_LIST_NONE)) ||
            ((d->flags & (unsigned)CF_COUNTED) != 0u))
               ? CF_CLI_FLAG
               : CF_CLI_VALUE;
}

/* The key that `raw` is the name of in the scope, or in one around it: --port after
   `serve` is serve.port. At the root it is its own name, and nothing is found. */
static size_t cli_scoped(const cli_scope* in, const char* raw, size_t rawlen, char* out,
                         size_t cap) {
    size_t n = in->n;

    while ((n != 0u) && ((n + rawlen) < cap)) {
        (void)memcpy(out, in->under, n);
        (void)memcpy(&out[n], raw, rawlen);
        out[n + rawlen] = '\0';
        if (cf_defset_find(in->defs, out, n + rawlen) != NULL) {
            return n + rawlen;
        }
        do {
            --n;
        } while ((n != 0u) && (in->under[n - 1u] != '.'));
    }
    return 0u;
}

static size_t cli_alias_of(const void* ctx, const char* raw, size_t rawlen, char* out,
                           size_t cap) {
    const cli_scope* in = (const cli_scope*)ctx;
    const cf_defset* ds = in->defs;
    size_t           i;
    size_t           j;

    for (i = 0; i < cf_defset_count(ds); ++i) {
        const cf_def* d = cf_defset_at(ds, i);
        if ((d == NULL) || (d->aliases == NULL) ||
            (cfi_command_in(ds, in->under, d->key) != CFI_COMMAND_IN)) {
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
    return cli_scoped(in, raw, rawlen, out, cap);
}

/* Whether the letter is an alias of any key, in use or not. */
static cf_bool cli_letter_of(const void* ctx, char letter) {
    const cf_defset* ds = ((const cli_scope*)ctx)->defs;
    size_t           i;
    size_t           j;

    for (i = 0; i < cf_defset_count(ds); ++i) {
        const cf_def* d = cf_defset_at(ds, i);

        for (j = 0; (d->aliases != NULL) && (d->aliases[j] != NULL); ++j) {
            if ((d->aliases[j][0] == letter) && (d->aliases[j][1] == '\0')) {
                return CF_TRUE;
            }
        }
    }
    return CF_FALSE;
}

/* The key of an argument: the command that is still to be named, else its own turn's
   (D-295), or the list's before it. */
static size_t cli_argument_of(void* ctx, const char* text, cf_bool last, char* out,
                              size_t cap) {
    cli_scope*         in = (cli_scope*)ctx;
    const cf_argument* a  = in->defs->arguments;
    const cf_def*      d =
        (last == CF_FALSE) ? cfi_command_at(in->defs, in->under, in->n) : NULL;
    const char* key = NULL;
    size_t      n   = strlen(text);

    if (d != NULL) {
        key = d->key;
        if (cfi_command_is(d, text, n) && ((in->n + n + 2u) <= sizeof in->under)) {
            (void)memcpy(&in->under[in->n], text, n);
            in->n += n;
            in->under[in->n] = '.';
            ++in->n;
            in->under[in->n] = '\0';
        } else {
            in->arguments.done = CF_TRUE; /* refused as any value that is not allowed */
        }
    } else {
        size_t left = in->turn + 1u;

        in->turn = left;

        for (; (a != NULL) && (key == NULL); a = a->next) {
            if (cfi_command_in(in->defs, in->under, a->key) == CFI_COMMAND_IN) {
                --left;
                key = ((left == 0u) || a->rest) ? a->key : NULL;
            }
        }
    }
    n = (key != NULL) ? strlen(key) : 0u;
    if ((n == 0u) || (n >= cap)) {
        return 0u;
    }
    (void)memcpy(out, key, n + 1u);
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
    } else if (cf_text_to_i64(value, n, &given, NULL) != CF_FALSE) {
        c->n = given;
    } else {
        /* refused as it was written */
        return out->to->text(out->to->ctx, key, klen, value, n, at);
    }
    cf_value_int(&v, c->n);
    return out->to->typed(out->to->ctx, key, klen, &v, at);
}

/* public signature: the sink fixes it */
/* cppcheck-suppress constParameterCallback */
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
    const cf_defset*     ds = (const cf_defset*)s->ref;
    cf_listsink          out;
    cf_keymap            map;
    cf_cli_spec          built;
    const cf_cli_spec*   spec = NULL;
    cf_error             err  = CF_ERROR_INIT;
    const cf_entry_sink* to;
    cfi_cli_arguments*   arguments = NULL;
    cli_scope            in;
    cli_counts           counts;

    if (ds != NULL) {
        in.defs             = ds;
        in.turn             = 0u;
        in.n                = 0u;
        in.under[0]         = '\0';
        in.arguments.key    = cli_argument_of;
        in.arguments.letter = cli_letter_of;
        in.arguments.ctx    = &in;
        in.arguments.done   = CF_FALSE;
        built.classify      = cli_kind_of;
        built.alias         = cli_alias_of;
        built.ctx           = &in;
        spec                = &built;
    }

    if (!cf_listsink_init(&out, ks, s->rank, ds, CF_TRUE)) {
        return CF_FALSE;
    }
    to = cf_listsink_of(&out);
    if (ds != NULL) {
        if ((ds->arguments != NULL) || (ds->commands != NULL)) {
            arguments = &in.arguments;
        }
        if (cli_counts_any(ds) != CF_FALSE) {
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

#else /* !CF_WITH_CLI */

/* As for the environment: present, and failing by name. */
static cf_bool cf_cli_load(const cf_source* s, cf_keyspace* ks) {
    cf_error err = CF_ERROR_INIT;

    (void)cf_error_set(&err, CF_E_CAPABILITY, NULL, s->name,
                       "'%s' reads the command line, and this build was compiled "
                       "without CF_WITH_CLI",
                       s->name);
    cfi_ks_refuse(ks, &err);
    return CF_FALSE;
}

#endif /* CF_WITH_CLI */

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
