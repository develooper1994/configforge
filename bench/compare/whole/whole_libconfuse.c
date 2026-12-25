/*
 * whole_libconfuse.c - the settings with libConfuse (D-281), after its manual: a
 * table of options with their defaults, and a function that is called for each
 * value with a range. libConfuse has no environment or command line, and no
 * ranges of its own.
 */
#include "whole.h"

#include <confuse.h>
#include <stdio.h>

#define WHOLE_BEGIN(s)
#define WHOLE_INT(s, n, d, lo, hi)                                                     \
    static int check_##s##_##n(cfg_t* cfg, cfg_opt_t* opt) {                           \
        long v = cfg_opt_getnint(opt, cfg_opt_size(opt) - 1);                          \
        if (v < (lo) || v > (hi)) {                                                    \
            cfg_error(cfg, "%s is %ld, not in %ld..%ld", #s "." #n, v, (long)(lo),     \
                      (long)(hi));                                                     \
            return -1;                                                                 \
        }                                                                              \
        return 0;                                                                      \
    }
#define WHOLE_BOOL(s, n, d)
#define WHOLE_REAL(s, n, d)
#define WHOLE_TEXT(s, n, d)
#define WHOLE_END(s)
#include "whole_keys.def"

#define WHOLE_BEGIN(s) static cfg_opt_t s##_options[] = {
#define WHOLE_INT(s, n, d, lo, hi) CFG_INT(#n, d, CFGF_NONE),
#define WHOLE_BOOL(s, n, d) CFG_BOOL(#n, d ? cfg_true : cfg_false, CFGF_NONE),
#define WHOLE_REAL(s, n, d) CFG_FLOAT(#n, d, CFGF_NONE),
#define WHOLE_TEXT(s, n, d) CFG_STR(#n, d, CFGF_NONE),
#define WHOLE_END(s)                                                                   \
    CFG_END()                                                                          \
    }                                                                                  \
    ;
#include "whole_keys.def"

static cfg_opt_t options[] = {
#define WHOLE_BEGIN(s) CFG_SEC(#s, s##_options, CFGF_NONE),
#define WHOLE_INT(s, n, d, lo, hi)
#define WHOLE_BOOL(s, n, d)
#define WHOLE_REAL(s, n, d)
#define WHOLE_TEXT(s, n, d)
#define WHOLE_END(s)
#include "whole_keys.def"
    CFG_END()};

static int read_struct(cfg_t* cfg, whole_settings* out) {
#define WHOLE_BEGIN(s)
#define WHOLE_INT(s, n, d, lo, hi) out->s##_##n = cfg_getint(cfg, #s "|" #n);
#define WHOLE_BOOL(s, n, d) out->s##_##n = cfg_getbool(cfg, #s "|" #n);
#define WHOLE_REAL(s, n, d) out->s##_##n = cfg_getfloat(cfg, #s "|" #n);
#define WHOLE_TEXT(s, n, d)                                                            \
    if (!whole_copy(out->s##_##n, cfg_getstr(cfg, #s "|" #n))) {                       \
        return 0;                                                                      \
    }
#define WHOLE_END(s)
#include "whole_keys.def"
    return 1;
}

int whole_load(const char* file, int argc, char** argv, whole_settings* out,
               void** kept) {
    cfg_t* cfg = cfg_init(options, CFGF_NONE);
    int    rc;

    if (cfg == NULL) {
        return 0;
    }
#define WHOLE_BEGIN(s)
#define WHOLE_INT(s, n, d, lo, hi)                                                     \
    cfg_set_validate_func(cfg, #s "|" #n, check_##s##_##n);
#define WHOLE_BOOL(s, n, d)
#define WHOLE_REAL(s, n, d)
#define WHOLE_TEXT(s, n, d)
#define WHOLE_END(s)
#include "whole_keys.def"
    rc = cfg_parse(cfg, file);
    if (rc == CFG_FILE_ERROR) {
        perror(file);
    } else if (rc == CFG_SUCCESS && read_struct(cfg, out) && whole_environment(out) &&
               whole_arguments(out, argc, argv) && whole_in_range(out)) {
        *kept = cfg;
        return 1;
    }
    cfg_free(cfg);
    return 0;
}

int whole_lookup(void* kept, const char* key, whole_kind kind, whole_value* v) {
    cfg_t* cfg = (cfg_t*)kept;

    switch (kind) {
    case WHOLE_KIND_INT:
        v->i = cfg_getint(cfg, key);
        return 1;
    case WHOLE_KIND_BOOL:
        v->i = cfg_getbool(cfg, key);
        return 1;
    case WHOLE_KIND_REAL:
        v->r = cfg_getfloat(cfg, key);
        return 1;
    case WHOLE_KIND_TEXT:
        v->t = cfg_getstr(cfg, key);
        return 1;
    }
    return 0;
}

void whole_free(void* kept) {
    cfg_free((cfg_t*)kept);
}
