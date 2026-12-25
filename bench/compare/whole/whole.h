/*
 * whole.h - one small program, written once for each configuration library
 * (D-281).
 *
 * The task: the 24 settings of whole_keys.def, each with a default, then a file,
 * then the environment (WHOLE_SERVER__PORT), then the command line
 * (--server.port=9000), typed and checked, in one struct. whole.c is the main of
 * them all; whole_<library>.c does the task the way the library's manual does,
 * and what the library does not do is done by whole_layers.c, whose code is then
 * the program's.
 */
#ifndef CFB_WHOLE_H
#define CFB_WHOLE_H

#include <stddef.h>

#define WHOLE_TEXT_MAX 64

typedef struct whole_settings {
#define WHOLE_INT(s, n, d, lo, hi) long s##_##n;
#define WHOLE_BOOL(s, n, d) int s##_##n;
#define WHOLE_REAL(s, n, d) double s##_##n;
#define WHOLE_TEXT(s, n, d) char s##_##n[WHOLE_TEXT_MAX];
#define WHOLE_BEGIN(s)
#define WHOLE_END(s)
#include "whole_keys.def"
} whole_settings;

typedef enum whole_kind {
    WHOLE_KIND_INT,
    WHOLE_KIND_BOOL,
    WHOLE_KIND_REAL,
    WHOLE_KIND_TEXT
} whole_kind;

typedef struct whole_value {
    long        i; /* an integer, or a boolean */
    double      r;
    const char* t;
} whole_value;

/* ---- what each library's program is ------------------------------------- */

/* The settings into `out`, and the loaded configuration, which whole_free
   releases, into `kept`. 0, with the reason on stderr and nothing kept, for a
   file that is not there or not right and a value that is refused. */
int whole_load(const char* file, int argc, char** argv, whole_settings* out,
               void** kept);

/* One key of the loaded configuration by its text, as its type; 0 when it is not
   there. A library that keeps only what the file set has the others not there. */
int whole_lookup(void* kept, const char* key, whole_kind kind, whole_value* v);

void whole_free(void* kept);

/* ---- by hand, for what a library does not do (whole_layers.c) ----------- */

void whole_defaults(whole_settings* s);

/* A text of one setting's type into the struct; 0 when it is not of that type. */
int whole_set(whole_settings* s, const char* key, const char* text);

/* The variable of a key, WHOLE_SERVER__PORT for server.port, or NULL. */
const char* whole_variable(const char* key);

/* The value of `--key=value`, and its key into `key`; NULL for anything else. */
const char* whole_option(const char* arg, char* key, size_t cap);

/* The environment, then the command line, over what is in `s`; 0 for an option
   that is no setting and a value that is not of its type. */
int whole_environment(whole_settings* s);
int whole_arguments(whole_settings* s, int argc, char** argv);

/* Whether every integer is in its range; the first that is not is named. */
int whole_in_range(const whole_settings* s);

/* A text into a setting's array; 0 when it does not fit. */
int whole_copy(char* dst, const char* text);

#endif /* CFB_WHOLE_H */
