/*
 * detect.c - `configforge codec detect` and `configforge codec check`,
 * and the one way both read a file (codec_read), which the commands
 * that follow them read with too. They ask of bytes what format they
 * are and whether they are one; neither needs a contract or any
 * configuration. C89.
 */

#include "../say.h"
#include "codec.h"

#include <stdio.h>
#include <string.h>

#ifdef CF_CODEC_VALIDATION_ONLY_EXPERIMENT
#include "projection-pilot.h"

static cf_bool ignore_value_text(void* ctx, const char* key, size_t len) {
    (void)ctx;
    (void)key;
    (void)len;
    return CF_TRUE;
}

/* A sink that keeps nothing: every event is welcome, and the room a
   reader asks for is lent from the file's arena, so that none refuses a
   long string for want of it. */
static cf_bool keep_table(void* ctx, const char* name, size_t n) {
    (void)ctx;
    (void)name;
    (void)n;
    return CF_TRUE;
}

static cf_bool keep_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                           cf_bool textual, const cf_loc* at) {
    (void)ctx;
    (void)name;
    (void)n;
    (void)v;
    (void)textual;
    (void)at;
    return CF_TRUE;
}

static cf_bool keep_end(void* ctx) {
    (void)ctx;
    return CF_TRUE;
}

static char* lend_text(void* ctx, size_t n) {
    return (char*)cf_arena_alloc((cf_arena*)ctx, n);
}

static void* lend_work(void* ctx, size_t n) {
    return cf_arena_alloc((cf_arena*)ctx, n);
}

/* cf_codec_check for strict JSON, the values' texts checked and not kept. */
static cf_bool check_strict_json(const cf_blob* blob, cf_arena* ar, cf_error* err) {
    const cf_projection_probe discard = {ignore_value_text, NULL};
    cf_doc_sink               sink;

    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = keep_table;
    sink.begin_array  = keep_table;
    sink.scalar       = keep_scalar;
    sink.end          = keep_end;
    sink.ctx          = ar;
    sink.reserve_text = lend_text;
    sink.reserve_work = lend_work;
    return cfi_json_projection_probe(blob, &sink, err, &discard);
}
#endif

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

/* Standard input is read in chunks of this many bytes. */
#define STDIN_CHUNK 65536u

/* Standard input, whole, into `ar`, named `stdin`. False when it cannot be
   read or there is no room. */
static cf_bool read_stdin(cf_arena* ar, cf_blob* out) {
    size_t cap = STDIN_CHUNK;
    size_t n   = 0;
    char*  buf = (char*)cf_arena_alloc(ar, cap);

#ifdef _WIN32
    (void)_setmode(_fileno(stdin), _O_BINARY);
#endif
    if (buf == NULL) {
        return CF_FALSE;
    }
    for (;;) {
        size_t got;

        if (cap - n < STDIN_CHUNK) {
            char* bigger = (char*)cf_arena_alloc(ar, cap * 2);

            if (bigger == NULL) {
                return CF_FALSE;
            }
            memcpy(bigger, buf, n);
            buf = bigger;
            cap *= 2;
        }
        got = fread(buf + n, 1, STDIN_CHUNK, stdin);
        n += got;
        if (got < STDIN_CHUNK) {
            break;
        }
    }
    if (ferror(stdin)) {
        return CF_FALSE;
    }
    cf_blob_mem(out, buf, n, "stdin");
    return CF_TRUE;
}

int codec_named(const char* name, const cf_codec** out) {
    const cf_codec* c = cf_codec_by_name(name);

    if (c == NULL) {
        const char* option = cf_format_option(name);

        if (option != NULL) {
            fprintf(stderr, "codec: format '%s' is not compiled into this build; ",
                    name);
            fprintf(stderr, "turn on %s\n", option);
        } else {
            fprintf(stderr, "codec: no format called '%s'\n", name);
        }
        return 2;
    }
    *out = c;
    return 0;
}

int codec_read(const char* path, const char* as, codec_packing packing, cf_arena* ar,
               cf_blob* out, const cf_codec** codec, cf_detect* how,
               const char** method, codec_schema* by) {
    const cf_codec* c;
    const char*     inner = path;

    memset(how, 0, sizeof *how);
    *codec = NULL;
    if (strcmp(path, "-") == 0) {
        if (!read_stdin(ar, out)) {
            fprintf(stderr, "codec: cannot read %s\n", path);
            return 2;
        }
    } else {
        cf_error err = CF_ERROR_INIT;

        if (!cf_blob_file(out, ar, path, &err)) {
            fprintf(stderr, "codec: cannot read %s\n", path);
            return 2;
        }
    }

    if (packing != CODEC_AS_IS) {
        int rc = codec_unpack(path, (cf_bool)(packing == CODEC_REFUSE), ar, out, &inner,
                              method);

        if (rc != 0) {
            return rc;
        }
    }
    if (as != NULL) {
        int rc = (by != NULL && by->path != NULL) ? codec_schema_open(by, as, ar, &c)
                                                  : codec_named(as, &c);

        if (rc != 0) {
            return rc;
        }
        how->how = CF_DETECT_NAMED;
    } else {
        c = cf_codec_detect(NULL, 0, out, (strcmp(path, "-") == 0) ? NULL : inner, NULL,
                            how);
        if (c == NULL) {
            if (how->first != NULL && how->second != NULL) {
                fprintf(stderr, "codec: %s reads as %s and as %s, differently; ", path,
                        how->first->name, how->second->name);
                fputs("name its format with --as\n", stderr);
            } else {
                fprintf(stderr, "codec: cannot tell the format of %s; ", path);
                fputs("name it with --as\n", stderr);
            }
            return 1;
        }
    }
    if (!cf_codec_can_read(c)) {
        fprintf(stderr, "codec: format '%s' can be written but not read\n", c->name);
        return 2;
    }
    *codec = c;
    return 0;
}

int codec_detect(int argc, char** argv) {
    cf_arena*       ar;
    cf_blob         blob;
    const cf_codec* c;
    cf_detect       how;
    codec_packing   packing = CODEC_UNPACK;
    const char*     file    = NULL;
    const char*     method  = NULL;
    int             files   = 0;
    int             rc;
    int             a;

    for (a = 0; a < argc; ++a) {
        if (strcmp(argv[a], "--no-unpack") == 0) {
            packing = CODEC_REFUSE;
        } else {
            file = argv[a];
            ++files;
        }
    }
    if (files != 1) {
        fprintf(stderr, "codec: detect <file> [--no-unpack]\n");
        return 2;
    }
    ar = cf_arena_new(NULL, 0);
    if (ar == NULL) {
        fprintf(stderr, "codec: out of memory\n");
        return 2;
    }
    rc = codec_read(file, NULL, packing, ar, &blob, &c, &how, &method, NULL);
    if (rc == 0) {
        if (method != NULL) {
            printf("%s, then ", method);
        }
        printf("%s (%s)\n", c->name,
               (how.how == CF_DETECT_EXTENSION) ? "extension" : "content");
    }
    cf_arena_free(ar);
    return rc;
}

static int ck_usage(void) {
    fprintf(stderr,
            "codec: check <file>... [--as <format>] [--no-unpack] " SCHEMA_USAGE "\n");
    return 2;
}

int codec_check(int argc, char** argv) {
    const char*   as      = NULL;
    codec_packing packing = CODEC_UNPACK;
    int           worst   = 0;
    int           files   = 0;
    int           a;
    codec_schema  by;
#ifdef CF_CODEC_VALIDATION_ONLY_EXPERIMENT
    const cf_codec* strict_json;
#endif

    memset(&by, 0, sizeof by);
    for (a = 0; a < argc; ++a) {
        if (strcmp(argv[a], "--as") == 0) {
            if (a + 1 >= argc) {
                return ck_usage();
            }
            as = argv[++a];
        } else if (strcmp(argv[a], "--no-unpack") == 0) {
            packing = CODEC_REFUSE;
        } else if (codec_schema_flag(&by, argv[a])) {
            continue;
        } else {
            const int took =
                codec_schema_option(&by, argv[a], (a + 1 < argc) ? argv[a + 1] : NULL);

            if (took < 0) {
                return ck_usage();
            }
            if (took > 0) {
                ++a;
            } else {
                ++files;
            }
        }
    }
    if (files == 0 || !codec_schema_whole(&by, as)) {
        return ck_usage();
    }

#ifdef CF_CODEC_VALIDATION_ONLY_EXPERIMENT
    /* codec_read returns a built-in descriptor for both named and
       detected formats. Find strict JSON once per invocation. */
    strict_json = cf_codec_by_name("json");
#endif
    for (a = 0; a < argc; ++a) {
        cf_arena*       ar;
        cf_blob         blob;
        const cf_codec* c;
        cf_detect       how;
        const char*     method = NULL;
        cf_error        err    = CF_ERROR_INIT;
        int             rc;

        if (strcmp(argv[a], "--as") == 0 || strcmp(argv[a], "--schema") == 0 ||
            strcmp(argv[a], "--message") == 0 || strcmp(argv[a], "--unknown") == 0) {
            ++a;
            continue;
        }
        if (strcmp(argv[a], "--no-unpack") == 0 || codec_schema_flag(&by, argv[a])) {
            continue;
        }
        ar = cf_arena_new(NULL, 0);
        if (ar == NULL) {
            fprintf(stderr, "codec: out of memory\n");
            return 2;
        }
        rc = codec_read(argv[a], as, packing, ar, &blob, &c, &how, &method, &by);
        if (rc == 0) {
#ifdef CF_CODEC_VALIDATION_ONLY_EXPERIMENT
            cf_bool ok = (c == strict_json) ? check_strict_json(&blob, ar, &err)
                                            : cf_codec_check(c, &blob, ar, &err);
#else
            cf_bool ok = cf_codec_check(c, &blob, ar, &err);
#endif
            if (ok) {
                printf("%s: ok\n", argv[a]);
            } else {
                printf("%s: ", argv[a]);
                tool_line(stdout, err.message);
                fflush(stdout);
                codec_report(&err);
                rc = 1;
            }
        }
        if (rc > worst) {
            worst = rc;
        }
        cf_arena_free(ar);
    }
    return worst;
}
