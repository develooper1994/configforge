/*
 * build.h - what `gen build` was asked for: by its options (build.c), or by
 * a build file (buildfile.c).
 */

#ifndef CONFIGFORGE_GEN_BUILD_H
#define CONFIGFORGE_GEN_BUILD_H

#include "diagnostics.h"

#include <configforge/configforge.h>

#include <stddef.h>

/* The sources one builder takes, and one more for it to refuse. */
#define BUILD_SOURCES 17

/* The ranks of cf_source.h, the strongest first. A definition's default is
   the contract's, not a file's, so its rank is not one of them. A source has
   its rank's name, which is what an x-sources names. */
typedef struct build_rank {
    const char* name;
    int         rank;
} build_rank;

#define BUILD_RANKS 8

extern const build_rank build_ranks[BUILD_RANKS];

typedef struct build_source {
    const char*       path;
    const build_rank* rank;
} build_source;

/* The files a run may not write over, found so far: the build file, which it
   only reads, and at most three of each target. */
#define BUILD_TARGETS 64

typedef struct build_outputs {
    const char* path[(3 * BUILD_TARGETS) + 1];
    size_t      n;
    size_t      nread; /* how many of the first are only read */
} build_outputs;

typedef struct build_args {
    const char*          dir; /* what a relative path is under, with its separator */
    size_t               ndir;
    const char*          schema;
    const char*          profile;
    const char*          target;
    const char*          out;
    const char*          manifest;
    const char*          symbol; /* what the names of a C target begin with */
    cf_unknown_policy    unknown;
    build_source         source[BUILD_SOURCES];
    int                  nsource;
    cf_bool              runtime_given;
    cf_bool              runtime[BUILD_RANKS]; /* by build_ranks */
    cf_bool              defaults;
    cf_bool              secrets;
    cf_bool              provenance;
    cf_bool              manifest_in_image;
    cf_bool              int64; /* C's integers are long long */
    cf_bool              verbose;
    gen_diagnostics*     list;    /* --json: every error goes here, or NULL */
    const build_outputs* outputs; /* what the whole run writes */
} build_args;

/* The usage on stderr, and 2. */
int build_usage(void);

/* The rank `n` bytes at `s` name, or NULL with what is one on stderr. */
const build_rank* build_rank_of(const char* s, size_t n);

/* `path` as it is opened: under `a->dir` when it is relative and there is
   one. In `arena`; NULL without room. */
char* build_path(const build_args* a, const char* path, cf_arena* arena);

/* Whether the target can be made as asked; the reason on stderr. */
cf_bool build_target_known(const char* target);
cf_bool build_target_sound(const build_args* a);

/* Whether what `a` writes is apart from what it reads, from each other and
   from `taken`, to which it is added; the reason on stderr. Asked before the
   first write. What a source includes is known once it is
   loaded: build_run holds that to `a->outputs`. */
cf_bool build_outputs_apart(const build_args* a, build_outputs* taken, cf_arena* arena);

/* One target made and written: the exit code. */
int build_run(const build_args* a);

/* Every target of the build file at `path`, in its order (D-212). */
int build_file(const char* path);

#endif /* CONFIGFORGE_GEN_BUILD_H */
