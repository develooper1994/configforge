/*
 * whole_empty.c - no library: what every program of the comparison has, whose
 * size is taken from theirs (D-281).
 */
#include "whole.h"

int whole_load(const char* file, int argc, char** argv, whole_settings* out,
               void** kept) {
    (void)file;
    (void)argc;
    (void)argv;
    (void)out;
    *kept = out;
    return 1;
}

int whole_lookup(void* kept, const char* key, whole_kind kind, whole_value* v) {
    (void)kept;
    (void)key;
    (void)kind;
    (void)v;
    return 0;
}

void whole_free(void* kept) {
    (void)kept;
}
