/*
 * whole_layers.c - what a configuration library may leave to its user: the
 * defaults, the environment, the command line and the ranges, by hand (D-281).
 * A program links what it calls, and that is counted as its own.
 */
#include "whole.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void whole_defaults(whole_settings* s) {
#define WHOLE_INT(sec, n, d, lo, hi) s->sec##_##n = d;
#define WHOLE_BOOL(sec, n, d) s->sec##_##n = d;
#define WHOLE_REAL(sec, n, d) s->sec##_##n = d;
#define WHOLE_TEXT(sec, n, d) strcpy(s->sec##_##n, d);
#define WHOLE_BEGIN(sec)
#define WHOLE_END(sec)
#include "whole_keys.def"
}

int whole_copy(char* dst, const char* text) {
    size_t n = strlen(text);

    if (n >= WHOLE_TEXT_MAX) {
        return 0;
    }
    memcpy(dst, text, n + 1);
    return 1;
}

static int set_int(long* out, const char* text) {
    char* end;

    errno = 0;
    *out  = strtol(text, &end, 10);
    return end != text && *end == '\0' && errno == 0;
}

static int set_real(double* out, const char* text) {
    char* end;

    errno = 0;
    *out  = strtod(text, &end);
    return end != text && *end == '\0' && errno == 0;
}

static int set_bool(int* out, const char* text) {
    *out = strcmp(text, "true") == 0;
    return *out || strcmp(text, "false") == 0;
}

int whole_set(whole_settings* s, const char* key, const char* text) {
#define WHOLE_INT(sec, n, d, lo, hi)                                                   \
    if (strcmp(key, #sec "." #n) == 0) {                                               \
        return set_int(&s->sec##_##n, text);                                           \
    }
#define WHOLE_BOOL(sec, n, d)                                                          \
    if (strcmp(key, #sec "." #n) == 0) {                                               \
        return set_bool(&s->sec##_##n, text);                                          \
    }
#define WHOLE_REAL(sec, n, d)                                                          \
    if (strcmp(key, #sec "." #n) == 0) {                                               \
        return set_real(&s->sec##_##n, text);                                          \
    }
#define WHOLE_TEXT(sec, n, d)                                                          \
    if (strcmp(key, #sec "." #n) == 0) {                                               \
        return whole_copy(s->sec##_##n, text);                                         \
    }
#define WHOLE_BEGIN(sec)
#define WHOLE_END(sec)
#include "whole_keys.def"
    return 0;
}

const char* whole_variable(const char* key) {
    char   name[64] = "WHOLE_";
    size_t o        = 6;

    for (; *key != '\0' && o + 3 < sizeof name; ++key) {
        if (*key == '.') {
            name[o++] = '_';
            name[o++] = '_';
        } else {
            name[o++] = (char)(*key >= 'a' && *key <= 'z' ? *key - 32 : *key);
        }
    }
    name[o] = '\0';
    return getenv(name);
}

const char* whole_option(const char* arg, char* key, size_t cap) {
    const char* eq = strchr(arg, '=');
    size_t      n  = eq != NULL ? (size_t)(eq - arg) : 0;

    if (n < 3 || n >= cap || arg[0] != '-' || arg[1] != '-') {
        return NULL;
    }
    memcpy(key, arg + 2, n - 2);
    key[n - 2] = '\0';
    return eq + 1;
}

int whole_environment(whole_settings* s) {
    static const char* const keys[] = {
#define WHOLE_INT(sec, n, d, lo, hi) #sec "." #n,
#define WHOLE_BOOL(sec, n, d) #sec "." #n,
#define WHOLE_REAL(sec, n, d) #sec "." #n,
#define WHOLE_TEXT(sec, n, d) #sec "." #n,
#define WHOLE_BEGIN(sec)
#define WHOLE_END(sec)
#include "whole_keys.def"
    };
    size_t i;

    for (i = 0; i < sizeof keys / sizeof keys[0]; ++i) {
        const char* text = whole_variable(keys[i]);
        if (text != NULL && !whole_set(s, keys[i], text)) {
            fprintf(stderr, "whole: the environment: '%s' is no %s\n", text, keys[i]);
            return 0;
        }
    }
    return 1;
}

int whole_arguments(whole_settings* s, int argc, char** argv) {
    char key[64];
    int  i;

    for (i = 1; i < argc; ++i) {
        const char* text = whole_option(argv[i], key, sizeof key);
        if (text == NULL || !whole_set(s, key, text)) {
            fprintf(stderr, "whole: '%s' is no option or not of its type\n", argv[i]);
            return 0;
        }
    }
    return 1;
}

int whole_in_range(const whole_settings* s) {
#define WHOLE_INT(sec, n, d, lo, hi)                                                   \
    if (s->sec##_##n < (lo) || s->sec##_##n > (hi)) {                                  \
        fprintf(stderr, "whole: %s.%s is %ld, not in %ld..%ld\n", #sec, #n,            \
                s->sec##_##n, (long)(lo), (long)(hi));                                 \
        return 0;                                                                      \
    }
#define WHOLE_BOOL(sec, n, d)
#define WHOLE_REAL(sec, n, d)
#define WHOLE_TEXT(sec, n, d)
#define WHOLE_BEGIN(sec)
#define WHOLE_END(sec)
#include "whole_keys.def"
    return 1;
}
