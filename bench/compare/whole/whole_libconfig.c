/*
 * whole_libconfig.c - the settings with libconfig (D-281), after its manual: the
 * file read whole, and each setting looked up by its path as its type, the
 * struct left alone where it is not there. libconfig has no defaults, other
 * sources or ranges: whole_layers.c has them.
 */
#include "whole.h"

#include <libconfig.h>
#include <stdio.h>
#include <stdlib.h>

/* A setting that is there and is not of its type: a lookup alone says no more
   than that it has nothing. */
static int wrong(const config_t* c, const char* key) {
    const config_setting_t* s = config_lookup(c, key);

    if (s == NULL) {
        return 0;
    }
    fprintf(stderr, "whole: line %d: %s is not of its type\n",
            (int)config_setting_source_line(s), key);
    return 1;
}

static int from_file(const config_t* c, whole_settings* s) {
    long long   i;
    double      r;
    int         b;
    const char* t;

#define WHOLE_INT(sec, n, d, lo, hi)                                                   \
    if (config_lookup_int64(c, #sec "." #n, &i)) {                                     \
        s->sec##_##n = (long)i;                                                        \
    } else if (wrong(c, #sec "." #n)) {                                                \
        return 0;                                                                      \
    }
#define WHOLE_BOOL(sec, n, d)                                                          \
    if (config_lookup_bool(c, #sec "." #n, &b)) {                                      \
        s->sec##_##n = b;                                                              \
    } else if (wrong(c, #sec "." #n)) {                                                \
        return 0;                                                                      \
    }
#define WHOLE_REAL(sec, n, d)                                                          \
    if (config_lookup_float(c, #sec "." #n, &r)) {                                     \
        s->sec##_##n = r;                                                              \
    } else if (wrong(c, #sec "." #n)) {                                                \
        return 0;                                                                      \
    }
#define WHOLE_TEXT(sec, n, d)                                                          \
    if (config_lookup_string(c, #sec "." #n, &t)) {                                    \
        if (!whole_copy(s->sec##_##n, t)) {                                            \
            return 0;                                                                  \
        }                                                                              \
    } else if (wrong(c, #sec "." #n)) {                                                \
        return 0;                                                                      \
    }
#define WHOLE_BEGIN(sec)
#define WHOLE_END(sec)
#include "whole_keys.def"
    return 1;
}

int whole_load(const char* file, int argc, char** argv, whole_settings* out,
               void** kept) {
    config_t* c = (config_t*)malloc(sizeof *c);

    if (c == NULL) {
        return 0;
    }
    config_init(c);
    whole_defaults(out);
    if (!config_read_file(c, file)) {
        fprintf(stderr, "whole: %s:%d: %s\n", file, config_error_line(c),
                config_error_text(c));
    } else if (from_file(c, out) && whole_environment(out) &&
               whole_arguments(out, argc, argv) && whole_in_range(out)) {
        *kept = c;
        return 1;
    }
    whole_free(c);
    return 0;
}

int whole_lookup(void* kept, const char* key, whole_kind kind, whole_value* v) {
    const config_t* c = (const config_t*)kept;
    long long       i = 0;
    int             b = 0;
    int             ok;

    switch (kind) {
    case WHOLE_KIND_INT:
        ok   = config_lookup_int64(c, key, &i);
        v->i = (long)i;
        return ok;
    case WHOLE_KIND_BOOL:
        ok   = config_lookup_bool(c, key, &b);
        v->i = b;
        return ok;
    case WHOLE_KIND_REAL:
        return config_lookup_float(c, key, &v->r);
    case WHOLE_KIND_TEXT:
        return config_lookup_string(c, key, &v->t);
    }
    return 0;
}

void whole_free(void* kept) {
    config_destroy((config_t*)kept);
    free(kept);
}
