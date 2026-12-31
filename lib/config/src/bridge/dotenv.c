/*
 * dotenv.c - a .env file as a source. C89.
 *
 * A bridge component because it reads bytes and produces key space
 * entries; the lexer it calls is pure and lives in src/sources.
 */

#include "configforge/cf_encoding.h"
#include "configforge/cf_entry.h"
#include "configforge/cf_define.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_source.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_port.h"

#include <string.h>

typedef struct dotenv_state {
    const char* path;
    const char* prefix;
    unsigned    flags;
    cf_error    err;
    cf_bool     failed;
} dotenv_state;

#if CF_WITH_DOTENV

/* The file, its bytes in `bytes`, through the environment's mapping. */
static cf_bool dotenv_read(dotenv_state* st, const cf_source* s, cf_keyspace* ks,
                           cf_arena* bytes) {
    cf_listsink         out;
    cf_keymap           map;
    cfi_env_turn        names = {NULL, 0u};
    const cfi_env_turn* given = NULL;
    cf_blob             blob;
    cf_blob             text;
    unsigned            enc;

    if (bytes == NULL) {
        st->failed = CF_TRUE;
        return cf_error_set(&st->err, CF_E_MEMORY, NULL, st->path,
                            "no room to read '%s'", st->path);
    }
    if (!cf_blob_file(&blob, bytes, st->path, &st->err)) {
        if (cfi_source_excused(st->flags, st->path, &st->err)) {
            return CFI_SOURCE_ABSENT;
        }
        st->failed = CF_TRUE;
        return CF_FALSE;
    }
    /* UTF-8 for the lexer, whatever the file was written in (D-108). */
    if (!cfi_source_recode(st->flags, NULL, &blob, &text, &enc, bytes, &st->err)) {
        st->failed = CF_TRUE;
        return CF_FALSE;
    }
    if (!cf_listsink_init(&out, ks, s->rank, (const cf_defset*)s->ref, CF_FALSE)) {
        st->failed = CF_TRUE;
        return cf_error_set(&st->err, CF_E_MEMORY, NULL, st->path,
                            "no room to read '%s'", st->path);
    }
    cf_keymap_init(&map, CF_KEYMAP_ENV, st->prefix);
    if (cf_defset_count((const cf_defset*)s->ref) != 0) {
        const cf_defset* const ds = (const cf_defset*)s->ref;

        /* as cf_env_load reads them */
        names.defs = ds;
        given      = (ds->env_names != NULL) ? &names : NULL;
        for (names.turn = ds->env_turns; names.turn != 0u; --names.turn) {
            if (!cfi_lex_dotenv(text.p, text.n, st->path, &map, &names,
                                cf_listsink_of(&out), &st->err)) {
                st->failed = CF_TRUE;
                return CF_FALSE;
            }
        }
        out.natural_pass = CF_TRUE;
        if (!cfi_lex_dotenv(text.p, text.n, st->path, &map, given, cf_listsink_of(&out),
                            &st->err)) {
            st->failed = CF_TRUE;
            return CF_FALSE;
        }
        out.natural_pass = CF_FALSE;
    }
    if (!cfi_lex_dotenv(text.p, text.n, st->path, &map, given, cf_listsink_of(&out),
                        &st->err)) {
        st->failed = CF_TRUE;
        return CF_FALSE;
    }
    if (!cf_listsink_finish(&out)) {
        st->failed = CF_TRUE;
        return cf_error_set(&st->err, CF_E_MEMORY, NULL, st->path,
                            "no room to record lists from '%s'", st->path);
    }
    return CF_TRUE;
}

static cf_bool dotenv_load(const cf_source* s, cf_keyspace* ks) {
    dotenv_state* st = (dotenv_state*)s->ext;
    cf_arena*     ar = cf_ks_arena(ks);
    /* The file's bytes only while it is read (D-61). */
    cf_arena* bytes = cf_blob_arena(ar);
    cf_bool   ok;

    st->failed = CF_FALSE;
    cf_error_clear(&st->err);
    ok = dotenv_read(st, s, ks, bytes);
    cf_blob_arena_done(bytes, ar);
    return ok;
}

#else /* !CF_WITH_DOTENV */

/* As for the directory source: present, and failing by name. */
static cf_bool dotenv_load(const cf_source* s, cf_keyspace* ks) {
    dotenv_state* st = (dotenv_state*)s->ext;

    (void)ks;
    st->failed = CF_TRUE;
    return cf_error_set(&st->err, CF_E_CAPABILITY, NULL, st->path,
                        "'%s' is a .env file, and this build was compiled without "
                        "CF_WITH_DOTENV",
                        st->path);
}

#endif /* CF_WITH_DOTENV */

static void dotenv_destroy(cf_source* s) {
    (void)s;
}

static const char* dotenv_path(const cf_source* s) {
    const dotenv_state* st = (const dotenv_state*)s->ext;
    return (st != NULL) ? st->path : NULL;
}

static const cf_source_vtable cf_dotenv_vt = {sizeof(cf_source_vtable),
                                              "dotenv",
                                              dotenv_load,
                                              dotenv_destroy,
                                              dotenv_path,
                                              NULL,
                                              NULL};

size_t cf_source_dotenv_state_size(void) {
    return sizeof(dotenv_state);
}

cf_bool cf_source_dotenv(cf_source* s, const char* name, int rank, const char* path,
                         const char* prefix, unsigned flags, void* state,
                         size_t state_size) {
    dotenv_state* st = (dotenv_state*)state;

    if ((s == NULL) || (path == NULL) || (st == NULL) ||
        (state_size < sizeof(dotenv_state)) ||
        ((flags & CF_ENCODING_MASK) > (unsigned)CF_ENCODING_LAST)) {
        return CF_FALSE;
    }
    (void)memset(st, 0, sizeof *st);
    st->path     = path;
    st->prefix   = prefix;
    st->flags    = flags;
    st->err.size = sizeof(cf_error);

    s->vt   = &cf_dotenv_vt;
    s->name = (name != NULL) ? name : path;
    s->rank = rank;
    s->ext  = st;
    s->ref  = NULL;
    return CF_TRUE;
}

const cf_error* cf_source_dotenv_error(const cf_source* s) {
    const dotenv_state* st;

    if ((s == NULL) || (s->vt != &cf_dotenv_vt) || (s->ext == NULL)) {
        return NULL;
    }
    st = (const dotenv_state*)s->ext;
    return st->failed ? &st->err : NULL;
}

void cf_source_dotenv_defs(cf_source* s, const cf_defset* ds) {
    if (s != NULL) {
        s->ref = ds;
    }
}
