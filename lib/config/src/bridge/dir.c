/*
 * dir.c - a drop-in directory as a source. C89 where it can be.
 *
 * conf.d is how systemd, sudo, apt and a dozen others let a package add
 * configuration without editing a file it does not own. Each file is
 * read in lexical order, so 10-base.ini losing to 90-site.ini is
 * precedence rather than a merge rule, and explain() names the file
 * that won.
 *
 * The ordering falls out of a decision made elsewhere: within one
 * source the later candidate wins. Every file here shares a rank, so
 * reading them in order is all it takes.
 *
 * Directory listing is the one thing C89 has no answer for, so it comes
 * from the platform layer and this file never names a platform. A
 * target with no listing gets an error that says so rather than an
 * empty directory, which looks exactly like an empty configuration.
 */

#include "format_choice.h"
#include "unpack.h"

#include "configforge/cf_encoding.h"
#include "configforge/configforge.h"
#include "configforge/cf_platform.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_port.h"

#include <string.h>

#define CF_DIR_MAX_FILES 256
#define CF_DIR_PATH_MAX CF_PLATFORM_NAME_MAX

typedef struct dir_state {
    const char*            path;
    const char*            format; /* explicit override, or NULL for by-extension */
    unsigned               flags;
    cf_error               err;
    cf_bool                failed;
    const cf_codec* const* codecs; /* the program's own, looked at first */
    size_t                 ncodecs;
    cfi_unpackers          unpackers; /* the program's own methods, borrowed */
    const char**           files; /* what the includes of the last load read (Y-42) */
    size_t                 nfiles;
    size_t                 cap;
    const char*            profiles; /* the profiles' table of each file, or NULL */
    const char*            active;   /* and the active one's in it (D-301) */
} dir_state;

#if CF_WITH_DIR

/* Insertion sort over the names. A drop-in directory holds tens of
   files and the comparison is byte-wise, so this is both the fastest
   and the least code. Byte-wise and not strcoll: the order decides
   which file wins, and an order that depends on the reader's locale is
   a configuration that depends on it too. */
/* One name, as a type. A pointer to an array spelled out in place is
   the one declarator clang-format 18 and 22 space differently, and a
   format gate that depends on the formatter's version is a gate one of
   the two CI jobs fails. */
typedef char dir_name[CF_DIR_PATH_MAX];

static void dir_sort(dir_name* names, int n) {
    int i;

    for (i = 1; i < n; ++i) {
        char tmp[CF_DIR_PATH_MAX];
        int  j;
        memcpy(tmp, names[i], CF_DIR_PATH_MAX);
        tmp[CF_DIR_PATH_MAX - 1] = '\0'; /* each name is; said for /analyze */
        j                        = i;
        while (j > 0 &&
               cf_cmp_bytes(names[j - 1], strlen(names[j - 1]), tmp, strlen(tmp)) > 0) {
            memcpy(names[j], names[j - 1], CF_DIR_PATH_MAX);
            --j;
        }
        memcpy(names[j], tmp, CF_DIR_PATH_MAX);
    }
}

/* ------------------------------------------------------------------ *
 * Loading
 * ------------------------------------------------------------------ */

/* The files an include of one drop-in read, kept with the ones before it for
   the watchers: from the key space's arena, which lives as long as they are
   watched. False when it is full. */
static cf_bool dir_note(dir_state* st, cf_arena* ar, const cfi_include_opts* io) {
    size_t k, i;

    for (k = 0; k < io->nfiles; ++k) {
        cf_bool known = CF_FALSE;

        for (i = 0; i < st->nfiles && !known; ++i) {
            known = (strcmp(st->files[i], io->files[k]) == 0) ? CF_TRUE : CF_FALSE;
        }
        if (known) {
            continue;
        }
        if (st->nfiles == st->cap) {
            size_t       cap = (st->cap == 0) ? 8 : st->cap * 2;
            const char** grown =
                (const char**)cf_arena_alloc(ar, cap * sizeof(const char*));

            if (grown == NULL) {
                return CF_FALSE;
            }
            if (st->nfiles > 0) {
                memcpy((void*)grown, (const void*)st->files,
                       st->nfiles * sizeof(char*));
            }
            st->files = grown;
            st->cap   = cap;
        }
        st->files[st->nfiles++] = io->files[k];
    }
    return CF_TRUE;
}

/* Every file of the directory, in order, its bytes and the listing in
   `scratch`. */
static cf_bool dir_read(dir_state* st, const cf_source* s, cf_keyspace* ks,
                        cf_arena* scratch) {
    static const char dir_untrusted[] =
        "'%s': this platform cannot say who may write to a directory, which "
        "CF_TRUSTED_DIR asks";
    dir_name* names;
    char      full[CF_DIR_PATH_MAX];
    int       n, i;

    cf_error_clear(&st->err);
    /* Asked for a check the platform cannot make: an error, not a
       directory read as if it had passed (D-83). */
    if ((st->flags & CF_TRUSTED_DIR) != 0 && !cf_platform_has_trusted_dir()) {
        return cf_error_set(&st->err, CF_E_CAPABILITY, NULL, st->path, dir_untrusted,
                            st->path);
    }
    names = (scratch != NULL) ? (dir_name*)cf_arena_alloc(
                                    scratch, (size_t)CF_DIR_MAX_FILES * CF_DIR_PATH_MAX)
                              : NULL;
    if (names == NULL) {
        return cf_error_set(&st->err, CF_E_MEMORY, NULL, st->path,
                            "no room to list '%s'", st->path);
    }
    if ((st->flags & CF_TRUSTED_DIR) != 0) {
        n = cf_platform_dir_list_trusted(st->path, names, CF_DIR_MAX_FILES, &st->err);
    } else {
        n = cf_platform_dir_list(st->path, names, CF_DIR_MAX_FILES, &st->err);
    }
    if (n < 0) {
        /* -2 is a directory read but not whole: more files than fit, or
           one that cannot be read as a file. Optional is for a directory
           that is not there, never for one missing a file. */
        if (n == -1 && cfi_source_excused(st->flags, st->path, &st->err)) {
            return CFI_SOURCE_ABSENT;
        }
        return CF_FALSE;
    }
    dir_sort(names, n);

    for (i = 0; i < n; ++i) {
        const cf_codec*  codec;
        const char*      inner;  /* full, without a compression's extension */
        const char*      method; /* what unpacked it: its name shows it */
        cf_bool          packed;
        cf_blob          raw;
        cf_blob          blob;
        cf_blob          text;
        unsigned         enc;
        unsigned         packing;
        cf_bool          by_content;
        cfi_include_opts io;

        if (cf_fmt(full, sizeof full, "%s/%s", st->path, names[i]) >= sizeof full) {
            /* Named, not skipped, by the rule below: the file left out
               could be the one that decides a value. */
            return cf_error_set(&st->err, CF_E_SOURCE, NULL, st->path,
                                "a path in '%s' is too long: '%s'", st->path, names[i]);
        }
        packing = cfi_unpack_flags(st->flags, NULL, st->codecs, st->ncodecs, st->format,
                                   full);
        inner   = cfi_unpack_inner(packing, &st->unpackers, full, &packed, scratch);
        if (inner == NULL) {
            return cf_error_set(&st->err, CF_E_MEMORY, NULL, full,
                                "no room to read '%s'", full);
        }
        codec = cfi_bridge_codec(st->codecs, st->ncodecs, st->format, inner);
        if (codec == NULL) {
            /* A file the build cannot read is named, not skipped: a
               directory that silently ignores half its contents is the
               worst possible place for a build option to hide. */
            const char* fmt = cfi_bridge_format(NULL, inner);
            if (fmt != NULL) {
                return cf_error_set(&st->err, CF_E_CAPABILITY, NULL, full,
                                    "'%s' requires %s support; this build "
                                    "was compiled without %s",
                                    full, fmt, cf_format_option(fmt));
            }
            if (st->format != NULL) {
                const char* option = cf_format_option(st->format);

                return cf_error_set(&st->err, CF_E_CAPABILITY, NULL, full,
                                    "format '%s' is not compiled into this build%s%s",
                                    st->format, (option != NULL) ? "; turn on " : "",
                                    (option != NULL) ? option : "");
            }
            /* In a directory only a name with no extension at all is for
               the content to decide. An extension no format claims is
               refused, as before: `app.toml~` or `app.toml.bak` is an
               editor's or a package manager's copy, and read by its
               content it would win over the file it was copied from. */
            if (strchr(inner + strlen(st->path) + 2, '.') != NULL) {
                return cf_error_set(&st->err, CF_E_CAPABILITY, NULL, full,
                                    "cannot tell the format of '%s' from its "
                                    "name; set one for the whole directory",
                                    full);
            }
        }
        if (!cf_blob_file(&raw, scratch, full, &st->err) ||
            !cfi_unpack(packing, &st->unpackers, &raw, &blob, &method, scratch,
                        &st->err)) {
            return CF_FALSE;
        }
        /* A name with no extension is for the content to decide (D-73),
           as for a file; it was an error before. Every file shares the source's rank,
           so the later one wins by the same rule that makes --port=2
           beat --port=1. */
        /* The bytes as UTF-8 first (D-108), the encoding the source names
           for every file that has one to name. */
        if (!cfi_source_text(st->flags, st->codecs, st->ncodecs, &codec, &blob, &text,
                             &enc, &by_content, scratch, &st->err)) {
            return CF_FALSE;
        }
        /* A file named app.cfx.toml includes and imports (D-228): from its
           own directory, which is this one, and below. */
        memset(&io, 0, sizeof io);
        io.extensions = CF_EXT_REF;
        io.folding    = ((st->flags & CF_FOLD_NAMES) != 0u) ? scratch : NULL;
        io.profiles   = st->profiles;
        io.active     = st->active;
        if (cfi_path_is_cfx(inner)) {
            io.extensions |= CF_EXT_INCLUDE | CF_EXT_IMPORT | CF_EXT_EXPR;
            io.max_depth    = 16;
            io.expr_max_ops = 256;
            io.flags        = st->flags;
            io.own          = st->codecs;
            io.nown         = st->ncodecs;
            io.unpackers    = st->unpackers.list;
            io.nunpackers   = st->unpackers.n;
        }
        if (!cfi_source_read(s, ks, codec, &text, full, &io, &st->err)) {
            return CF_FALSE;
        }
        if (!dir_note(st, cf_ks_arena(ks), &io)) {
            return cf_error_set(&st->err, CF_E_MEMORY, NULL, full,
                                "no room to read '%s'", full);
        }
    }
    return CF_TRUE;
}

static cf_bool dir_load(const cf_source* s, cf_keyspace* ks) {
    dir_state* st = (dir_state*)s->ext;
    cf_arena*  ar = cf_ks_arena(ks);
    /* The listing and each file's bytes only while the directory is read
       (D-61): the key space keeps copies of the values. */
    cf_arena* scratch = cf_blob_arena(ar);
    cf_bool   ok;

    st->failed = CF_FALSE;
    st->files  = NULL;
    st->nfiles = 0;
    st->cap    = 0;
    ok         = dir_read(st, s, ks, scratch);
    cf_blob_arena_done(scratch, ar);
    if (!ok) {
        st->failed = CF_TRUE;
    }
    return ok;
}

#else /* !CF_WITH_DIR */

/* Compiled without the drop-in directory source. The source still
   exists, so a program that adds one fails when its configuration is
   built and says why: not at link time, which would make the option a
   breaking change, and never by reading nothing, which looks exactly
   like an empty directory. */
static cf_bool dir_load(const cf_source* s, cf_keyspace* ks) {
    dir_state* st = (dir_state*)s->ext;

    (void)ks;
    st->failed = CF_TRUE;
    return cf_error_set(&st->err, CF_E_CAPABILITY, NULL, st->path,
                        "'%s' is a drop-in directory, and this build was compiled "
                        "without CF_WITH_DIR",
                        st->path);
}

#endif /* CF_WITH_DIR */

static void dir_destroy(cf_source* s) {
    (void)s;
}

static const char* dir_path(const cf_source* s) {
    const dir_state* st = (const dir_state*)s->ext;
    return (st != NULL) ? st->path : NULL;
}

/* The files the includes of its drop-ins read (Y-42). */
static size_t dir_extra_paths(const cf_source* s, const char* const** list) {
    const dir_state* st = (const dir_state*)s->ext;

    *list = st->files;
    return (st->files != NULL) ? st->nfiles : 0u;
}

static const cf_source_vtable cf_dir_vt = {
    sizeof(cf_source_vtable), "dir", dir_load, dir_destroy, dir_path, NULL,
    dir_extra_paths};

size_t cf_source_dir_state_size(void) {
    return sizeof(dir_state);
}

cf_bool cf_source_dir(cf_source* s, const char* name, int rank, const char* path,
                      const char* format, unsigned flags, void* state,
                      size_t state_size) {
    dir_state* st = (dir_state*)state;

    if ((s == NULL) || (path == NULL) || (st == NULL) ||
        (state_size < sizeof(dir_state)) ||
        ((flags & CF_ENCODING_MASK) > (unsigned)CF_ENCODING_LAST)) {
        return CF_FALSE;
    }
    (void)memset(st, 0, sizeof *st);
    st->path     = path;
    st->format   = format;
    st->flags    = flags;
    st->err.size = sizeof(cf_error);

    s->vt   = &cf_dir_vt;
    s->name = (name != NULL) ? name : path;
    s->rank = rank;
    s->ext  = st;
    s->ref  = NULL;
    return CF_TRUE;
}

const cf_error* cf_source_dir_error(const cf_source* s) {
    const dir_state* st;

    if ((s == NULL) || (s->vt != &cf_dir_vt) || (s->ext == NULL)) {
        return NULL;
    }
    st = (const dir_state*)s->ext;
    return st->failed ? &st->err : NULL;
}

void cf_source_dir_codecs(cf_source* s, const struct cf_codec* const* codecs,
                          size_t n) {
    dir_state* st;

    if ((s == NULL) || (s->vt != &cf_dir_vt) || (s->ext == NULL)) {
        return;
    }
    st          = (dir_state*)s->ext;
    st->codecs  = codecs;
    st->ncodecs = (codecs != NULL) ? n : 0u;
}

void cfi_source_dir_profiles(const cf_source* s, const char* profiles,
                             const char* active) {
    dir_state* st;

    if ((s == NULL) || (s->vt != &cf_dir_vt) || (s->ext == NULL)) {
        return;
    }
    st           = (dir_state*)s->ext;
    st->profiles = profiles;
    st->active   = active;
}

void cf_source_dir_unpackers(cf_source* s, const struct cf_unpacker* const* list,
                             size_t n) {
    dir_state* st;

    if ((s == NULL) || (s->vt != &cf_dir_vt) || (s->ext == NULL)) {
        return;
    }
    st                 = (dir_state*)s->ext;
    st->unpackers.list = list;
    st->unpackers.n    = (list != NULL) ? n : 0u;
}
