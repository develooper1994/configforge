/*
 * edit_out.c - what `combine` and `split` write (edit_out.h). C89.
 */

#include "edit_out.h"

#include "codec.h"
#include "codec_output.h"
#include "../say.h"

#include <string.h>

int eo_format(eo_file* f, const char* cmd, const cf_codec* none) {
    const char* name = f->to;
    char        plain[CF_PATH_MAX];
    const char* path = f->path;
    int         rc   = codec_pack_method(NULL, path, &f->method);

    if (rc != 0) {
        return rc;
    }
    if (name == NULL && path != NULL) {
        const char* base = strrchr(path, '/');

        if (f->method != NULL) { /* "a.json.gz" is JSON */
            const size_t n = (size_t)(strrchr(path, '.') - path);

            if (n < sizeof plain) {
                memcpy(plain, path, n);
                plain[n] = '\0';
                path     = plain;
                base     = strrchr(path, '/');
            }
        }
        name = cf_format_of_path(path);
        if (name == NULL && strchr((base != NULL) ? base : path, '.') != NULL) {
            fprintf(stderr,
                    "%s: %s: no format has this extension; name one with --to\n", cmd,
                    f->path);
            return 2;
        }
    }
    if (name == NULL) {
        f->codec = none;
        if (none == NULL) {
            fprintf(stderr, "%s: name the output's format with --to\n", cmd);
            return 2;
        }
    } else {
        rc = codec_named(name, &f->codec);
    }
    return (rc != 0) ? rc : codec_writes(f->codec);
}

int eo_may(const eo_file* f, const char* cmd, cf_bool overwrite) {
    if (f->path != NULL && !overwrite && out_file_there(f->path)) {
        fprintf(stderr, "%s: %s is there; --overwrite writes over it\n", cmd, f->path);
        return 2;
    }
    return 0;
}

int eo_encode(cv_tree* t, const cf_codec* to, const char* cmd, const char* where,
              unsigned encode_flags, cf_blob* out) {
    static cf_error err = CF_ERROR_INIT; /* the frames stay under 2 KB */
    cv_result       res;
    int             rc;

    cv_emptied(t->ar, t->root, to, cmd);
    rc = cv_write(t, to, &res, encode_flags, &err);
    if (rc != 0 && rc != 3) {
        fprintf(stderr, "%s: ", cmd);
        tool_line(stderr, err.message);
        return rc;
    }
    (void)codec_losses(cmd, to, &res);
    if (rc == 3) {
        fprintf(stderr, "%s: ", cmd);
        tool_line(stderr, err.message);
        return rc;
    }
    /* A number written as its characters is all there, and is only said. */
    if (res.nfindings != 0u) {
        fprintf(stderr, "%s: %s: %lu value(s) or table(s) %s cannot hold; ", cmd, where,
                (unsigned long)res.nfindings, to->name);
        fputs("nothing written\n", stderr);
        return 1;
    }
    *out = res.out;
    return 0;
}

int eo_make(eo_file* f, const char* cmd, cv_tree* t) {
    cf_blob   out;
    const int rc = eo_encode(t, f->codec, cmd,
                             (f->path != NULL) ? f->path : "standard output", 0u, &out);

    if (rc != 0) {
        return rc;
    }
    f->bytes = out.p;
    f->n     = out.n;
    return codec_pack(f->method, t->ar, &f->bytes, &f->n);
}

/* The files before `n` as they were. */
static void eo_back(eo_file* f, size_t n, const char* cmd) {
    static cf_error err = CF_ERROR_INIT;

    while (n != 0u) {
        int done;

        --n;
        done = f[n].was ? (f[n].old != NULL &&
                           out_file_write(f[n].path, f[n].old, f[n].old_n, &err) == 0)
                        : out_file_remove(f[n].path);

        fprintf(stderr, "%s: %s: %s\n", cmd, f[n].path,
                !done ? "written, and could not be put back"
                      : (f[n].was ? "put back as it was" : "removed again"));
    }
}

int eo_publish(eo_file* f, size_t n, const char* cmd, cf_arena* ar) {
    size_t i;

    if (n == 1u) {
        return codec_write_bytes(f->path, f->bytes, f->n);
    }
    for (i = 0; i < n; ++i) {
        f[i].was = out_file_there(f[i].path);
        /* A device, a FIFO or /dev/stdout is no text to put back. */
        if (f[i].was && out_file_regular(f[i].path)) {
            static cf_error err = CF_ERROR_INIT;
            cf_blob         blob;

            if (cf_blob_file(&blob, ar, f[i].path, &err)) {
                f[i].old   = blob.p;
                f[i].old_n = blob.n;
            } else {
                fprintf(stderr, "%s: nothing written: ", cmd);
                tool_line(stderr, err.message);
                return 2;
            }
        }
    }
    for (i = 0; i < n; ++i) {
        const int rc = codec_write_bytes(f[i].path, f[i].bytes, f[i].n);

        if (rc != 0) {
            eo_back(f, i, cmd);
            return rc;
        }
    }
    return 0;
}
