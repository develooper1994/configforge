/*
 * appfiles.c - where a program's platform keeps its files (D-124). C89.
 *
 * One planner for the three platforms: a function of the platform, the
 * environment and the program's name, and of nothing else - no getenv, no
 * getcwd, no stat - so that every platform's paths are tested on every
 * host. cf_builder_app_files (config.c) adds what it returns.
 *
 * The places and their ranks are decided in D-124: the k-th system base
 * has its file at 30 + 3k, its drop-in directory at 28 + 3k and its
 * profile file at 29 + 3k; the user's file is 20 and its profile file 19.
 * No two share a rank, because explain() and the report name a source by
 * the rank of the candidate it supplied.
 */

#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_entry.h"
#include "configforge/cf_error.h"
#include "configforge/cf_platform_file.h"
#include "configforge/cf_port.h"
#include "configforge/cf_source.h"

#include <string.h>

#if CF_WITH_SEARCH

#define APPF_DIRS_MAX 3

typedef enum appf_kind { APPF_FILE, APPF_DROPIN, APPF_PROFILE } appf_kind;

typedef struct appf_ctx {
    cf_arena*       ar;
    cf_app_platform platform;
    char            sep;
    const char*     name;
    const char*     format;
    const char*     profile;
    cf_app_place*   out;
    size_t          cap;
    size_t          n;
} appf_ctx;

#endif /* CF_WITH_SEARCH */

static int appf_lower(int ch) {
    return ((ch >= 'A') && (ch <= 'Z')) ? (ch + 32) : ch;
}

/* A Windows process's environment spells its variables as it pleases. */
static const char* appf_env_fold(char* const* env, const char* name, size_t* n) {
    const size_t nl = strlen(name);
    size_t       i;

    if (env == NULL) {
        return NULL;
    }
    for (i = 0; env[i] != NULL; ++i) {
        const char* e = env[i];
        size_t      k = 0;

        while (
            (k < nl) && (e[k] != '\0') &&
            (appf_lower((unsigned char)e[k]) == appf_lower((unsigned char)name[k]))) {
            ++k;
        }
        if ((k == nl) && (e[k] == '=')) {
            *n = strlen(e + (k + 1u));
            return e + (k + 1u);
        }
    }
    return NULL;
}

/* A variable's value; an empty one is unset. */
static const char* appf_env(cf_app_platform platform, char* const* env,
                            const char* name, size_t* n) {
    const char* v;

    *n = 0;
    v  = (platform == CF_APP_WINDOWS) ? appf_env_fold(env, name, n)
                                      : cf_env_value(env, name, n);
    return ((v != NULL) && (*n > 0u)) ? v : NULL;
}

#if CF_WITH_SEARCH

static cf_bool appf_absolute(cf_app_platform platform, const char* t, size_t n) {
    if (platform != CF_APP_WINDOWS) {
        return ((n >= 1u) && (t[0] == '/')) ? CF_TRUE : CF_FALSE;
    }
    if ((n >= 3u) && (t[1] == ':') && ((t[2] == '\\') || (t[2] == '/')) &&
        (((t[0] >= 'A') && (t[0] <= 'Z')) || ((t[0] >= 'a') && (t[0] <= 'z')))) {
        return CF_TRUE;
    }
    return ((n >= 2u) && (t[0] == '\\') && (t[1] == '\\')) ? CF_TRUE : CF_FALSE;
}

/* One trailing separator dropped. */
static size_t appf_trim(cf_app_platform platform, const char* t, size_t n) {
    if ((n > 0u) &&
        ((t[n - 1u] == '/') || ((platform == CF_APP_WINDOWS) && (t[n - 1u] == '\\')))) {
        return n - 1u;
    }
    return n;
}

/* Adds <base><sep><name><sep><leaf>, with the leaf the kind says. A path past
   CF_PATH_MAX would not fit the platform layer's buffers: no place at all. */
static cf_bool appf_add(appf_ctx* c, const char* base, size_t blen, appf_kind kind,
                        int rank) {
    const size_t nlen = strlen(c->name);
    const size_t flen = strlen(c->format);
    size_t       llen;
    size_t       total;
    size_t       pos;
    char*        p;
    char         leaf[CF_PATH_MAX];

    blen = appf_trim(c->platform, base, blen);
    if (c->n >= c->cap) {
        return CF_FALSE;
    }
    if (kind == APPF_DROPIN) {
        llen = 6;
    } else if (kind == APPF_FILE) {
        llen = 7u + flen;
    } else {
        llen = 7u + strlen(c->profile) + 1u + flen;
    }
    if ((llen >= sizeof leaf) || (blen >= CF_PATH_MAX) || (nlen >= CF_PATH_MAX)) {
        return CF_FALSE;
    }
    if (kind == APPF_DROPIN) {
        (void)memcpy(leaf, "conf.d", 7);
    } else if (kind == APPF_FILE) {
        (void)memcpy(leaf, "config.", 8);
        (void)memcpy(leaf + 7, c->format, flen + 1u);
    } else {
        const size_t plen = strlen(c->profile);
        (void)memcpy(leaf, "config.", 8);
        (void)memcpy(leaf + 7, c->profile, plen);
        leaf[7u + plen] = '.';
        (void)memcpy(leaf + (8u + plen), c->format, flen + 1u);
    }
    total = blen + 1u + nlen + 1u + llen;
    if (total >= CF_PATH_MAX) {
        return CF_FALSE;
    }
    p = (char*)cf_arena_alloc(c->ar, total + 1u);
    if (p == NULL) {
        return CF_FALSE;
    }
    pos = 0;
    (void)memcpy(p, base, blen);
    pos += blen;
    p[pos++] = c->sep;
    (void)memcpy(p + pos, c->name, nlen);
    pos += nlen;
    p[pos++] = c->sep;
    (void)memcpy(p + pos, leaf, llen + 1u);
    c->out[c->n].path = p;
    c->out[c->n].rank = rank;
    c->out[c->n].dir  = (kind == APPF_DROPIN) ? CF_TRUE : CF_FALSE;
    ++c->n;
    return CF_TRUE;
}

/* The k-th system base: its file, its drop-in directory, its profile file. */
static cf_bool appf_system(appf_ctx* c, const char* base, size_t blen, int k) {
    if (!appf_add(c, base, blen, APPF_FILE, CF_RANK_SYS_FILE + (3 * k)) ||
        !appf_add(c, base, blen, APPF_DROPIN, CF_RANK_SYS_DROPIN + (3 * k))) {
        return CF_FALSE;
    }
    return (c->profile == NULL)
               ? CF_TRUE
               : appf_add(c, base, blen, APPF_PROFILE, CF_RANK_SYS_PROFILE + (3 * k));
}

static cf_bool appf_user(appf_ctx* c, const char* base, size_t blen) {
    if (!appf_add(c, base, blen, APPF_FILE, CF_RANK_USER_FILE)) {
        return CF_FALSE;
    }
    return (c->profile == NULL)
               ? CF_TRUE
               : appf_add(c, base, blen, APPF_PROFILE, CF_RANK_USER_PROFILE);
}

/* The first three absolute entries of a colon-separated list; `found` is how
   many there were. */
static cf_bool appf_xdg_dirs(appf_ctx* c, const char* dirs, size_t dlen, int* found) {
    size_t pos = 0;

    *found = 0;
    while ((pos <= dlen) && (*found < APPF_DIRS_MAX)) {
        size_t end = pos;

        while ((end < dlen) && (dirs[end] != ':')) {
            ++end;
        }
        if (appf_absolute(c->platform, dirs + pos, end - pos) != CF_FALSE) {
            if (!appf_system(c, dirs + pos, end - pos, *found)) {
                return CF_FALSE;
            }
            ++*found;
        }
        pos = end + 1u;
    }
    return CF_TRUE;
}

/* <home><suffix>, in the arena; `home` must be absolute. */
static const char* appf_home(appf_ctx* c, char* const* env, const char* suffix,
                             size_t* blen) {
    size_t      hlen;
    const char* home = appf_env(c->platform, env, "HOME", &hlen);
    size_t      slen = strlen(suffix);
    char*       p;

    if ((home == NULL) || !appf_absolute(c->platform, home, hlen)) {
        return NULL;
    }
    hlen = appf_trim(c->platform, home, hlen);
    if ((hlen + slen) >= CF_PATH_MAX) {
        *blen = (size_t)-1;
        return NULL;
    }
    p = (char*)cf_arena_alloc(c->ar, hlen + slen + 1u);
    if (p == NULL) {
        *blen = (size_t)-1;
        return NULL;
    }
    (void)memcpy(p, home, hlen);
    (void)memcpy(p + hlen, suffix, slen + 1u);
    *blen = hlen + slen;
    return p;
}

/* A user base from $HOME; CF_FALSE when it did not fit. */
static cf_bool appf_user_home(appf_ctx* c, char* const* env, const char* suffix) {
    size_t      blen = 0;
    const char* base = appf_home(c, env, suffix, &blen);

    if (base == NULL) {
        return (blen == (size_t)-1) ? CF_FALSE : CF_TRUE;
    }
    return appf_user(c, base, blen);
}

static cf_bool appf_plan_posix(appf_ctx* c, char* const* env) {
    size_t      n     = 0;
    int         found = 0;
    const char* dirs  = appf_env(c->platform, env, "XDG_CONFIG_DIRS", &n);
    const char* conf;

    if ((dirs != NULL) && !appf_xdg_dirs(c, dirs, n, &found)) {
        return CF_FALSE;
    }
    if ((found == 0) && !appf_system(c, "/etc", 4, 0)) {
        return CF_FALSE;
    }
    conf = appf_env(c->platform, env, "XDG_CONFIG_HOME", &n);
    if ((conf != NULL) && appf_absolute(c->platform, conf, n)) {
        return appf_user(c, conf, n);
    }
    return appf_user_home(c, env, "/.config");
}

static cf_bool appf_plan_windows(appf_ctx* c, char* const* env) {
    size_t      n    = 0;
    const char* data = appf_env(c->platform, env, "PROGRAMDATA", &n);

    if ((data != NULL) && appf_absolute(c->platform, data, n) &&
        !appf_system(c, data, n, 0)) {
        return CF_FALSE;
    }
    data = appf_env(c->platform, env, "APPDATA", &n);
    if ((data != NULL) && appf_absolute(c->platform, data, n)) {
        return appf_user(c, data, n);
    }
    return CF_TRUE;
}

static cf_bool appf_plan_macos(appf_ctx* c, char* const* env) {
    static const char support[] = "/Library/Application Support";

    if (!appf_system(c, support, (sizeof(support) - 1u), 0)) {
        return CF_FALSE;
    }
    return appf_user_home(c, env, support);
}

size_t cfi_app_places(cf_arena* ar, cf_app_platform platform, char* const* environment,
                      const char* name, const char* format, const char* profile,
                      cf_app_place* out, size_t cap) {
    appf_ctx c;
    cf_bool  ok;

    if ((ar == NULL) || (out == NULL) || (name == NULL) || (format == NULL) ||
        (cap < CF_APP_PLACES_MAX)) {
        return (size_t)-1;
    }
    c.ar       = ar;
    c.platform = platform;
    c.sep      = (platform == CF_APP_WINDOWS) ? '\\' : '/';
    c.name     = name;
    c.format   = format;
    c.profile  = ((profile != NULL) && (profile[0] != '\0')) ? profile : NULL;
    c.out      = out;
    c.cap      = cap;
    c.n        = 0;
    if (platform == CF_APP_WINDOWS) {
        ok = appf_plan_windows(&c, environment);
    } else if (platform == CF_APP_MACOS) {
        ok = appf_plan_macos(&c, environment);
    } else {
        ok = appf_plan_posix(&c, environment);
    }
    return ok ? c.n : (size_t)-1;
}

#else /* !CF_WITH_SEARCH */

size_t cfi_app_places(cf_arena* ar, cf_app_platform platform, char* const* environment,
                      const char* name, const char* format, const char* profile,
                      cf_app_place* out, size_t cap) {
    (void)ar;
    (void)platform;
    (void)environment;
    (void)name;
    (void)format;
    (void)profile;
    (void)out;
    (void)cap;
    return (size_t)-1;
}

#endif /* CF_WITH_SEARCH */

/* ------------------------------------------------------------------ *
 * The profile (D-120): a name found in the command line or the
 * environment, which is read before any source is.
 * ------------------------------------------------------------------ */

#define APPF_PROFILE_MAX 32u

static cf_bool appf_name_ok(const char* t, size_t n) {
    size_t i;

    if ((n < 1u) || (n > APPF_PROFILE_MAX)) {
        return CF_FALSE;
    }
    for (i = 0; i < n; ++i) {
        const int ch = (unsigned char)t[i];

        if (!(((ch >= 'a') && (ch <= 'z')) || ((ch >= 'A') && (ch <= 'Z')) ||
              ((ch >= '0') && (ch <= '9')) || (ch == '_') || (ch == '-'))) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The value of the last --profile of argv[1..] before a `--`: NULL for no
   occurrence. A `--profile` with nothing after it, or with `--` after it,
   is no occurrence. */
static const char* appf_cli_profile(int argc, char* const* argv) {
    const char* val = NULL;
    int         i;

    if (argv == NULL) {
        return NULL;
    }
    for (i = 1; (i < argc) && (argv[i] != NULL); ++i) {
        const char* a = argv[i];

        if (strcmp(a, "--") == 0) {
            break;
        }
        if (strncmp(a, "--profile=", 10) == 0) {
            val = a + 10;
        } else if ((strcmp(a, "--profile") == 0) && ((i + 1) < argc) &&
                   (argv[i + 1] != NULL) && (strcmp(argv[i + 1], "--") != 0)) {
            ++i;
            val = argv[i];
        } else {
            /* every other case needs nothing */
        }
    }
    return val;
}

/* <prefix>PROFILE of the environment; NULL for unset or empty. */
static const char* appf_env_profile(char* const* environment, const char* prefix,
                                    size_t* n) {
    char         var[CF_SOURCE_MAX + 8];
    const size_t pl = (prefix != NULL) ? strlen(prefix) : 0u;

    *n = 0;
    if ((environment == NULL) || ((pl + 8u) > sizeof var)) {
        return NULL;
    }
    if (pl > 0u) {
        (void)memcpy(var, prefix, pl);
        var[pl] = '\0';
    }
    (void)memcpy(var + pl, "PROFILE", 8);
    return appf_env(
#if CF_PLATFORM_WIN32
        CF_APP_WINDOWS,
#else
        CF_APP_POSIX,
#endif
        environment, var, n);
}

int cfi_profile_name(const char* val, char* out, size_t cap) {
    const size_t n    = strlen(val);
    const size_t room = (n < (cap - 1u)) ? n : (cap - 1u);

    (void)memcpy(out, val, room);
    out[room] = '\0';
    if (n == 0u) {
        return 0;
    }
    return appf_name_ok(val, n) ? 1 : -1;
}

int cfi_app_profile(int argc, char* const* argv, char* const* environment,
                    const char* prefix, char* out, size_t cap) {
    const char* val  = appf_cli_profile(argc, argv);
    size_t      n    = 0;
    size_t      room = 0;

    if ((out == NULL) || (cap == 0u)) {
        return 0;
    }
    out[0] = '\0';
    if (val != NULL) {
        n = strlen(val);
    } else {
        val = appf_env_profile(environment, prefix, &n);
    }
    if ((val == NULL) || (n == 0u)) {
        return 0;
    }
    room = (n < (cap - 1u)) ? n : (cap - 1u);
    (void)memcpy(out, val, room);
    out[room] = '\0';
    return appf_name_ok(val, n) ? 1 : -1;
}
