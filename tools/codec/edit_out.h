/*
 * edit_out.h - what `combine`, `split` and `patch` write: each output made in memory
 * and checked before the first of them is written (D-257). C89.
 */

#ifndef CONFIGFORGE_CODEC_EDIT_OUT_H
#define CONFIGFORGE_CODEC_EDIT_OUT_H

#include "convert_tree.h"

typedef struct eo_file {
    const char*     path; /* NULL: standard output */
    const char*     to;   /* the format asked for, or NULL */
    const cf_codec* codec;
    const char*     method; /* of compression, or NULL */
    const char*     bytes;
    size_t          n;
    const char*     old; /* what `path` held, when it is written over */
    size_t          old_n;
    int             was; /* there before */
} eo_file;

/* The format of `f`: asked for, else its extension's, else, for a name that
   has none, `none` (NULL: refused). 0, or 2 with the reason on stderr. */
int eo_format(eo_file* f, const char* cmd, const cf_codec* none);
/* Whether `f` may be written: it is not there, or `overwrite`. As above. */
int eo_may(const eo_file* f, const char* cmd, cf_bool overwrite);
/* `t` as the bytes of `f`. A document the format cannot hold whole is refused:
   0, or the exit code with the reasons on stderr. */
int eo_make(eo_file* f, const char* cmd, cv_tree* t);
/* All of them written, in order. When one cannot be, those before it are put
   back as they were: 0, or 2 with the reason on stderr. */
int eo_publish(eo_file* f, size_t n, const char* cmd, cf_arena* ar);

/* The one line that says how deep the command looks. */
void eo_depth(const char* cmd);

#endif /* CONFIGFORGE_CODEC_EDIT_OUT_H */
