/*
 * detect.c - `configforge codec detect` and `configforge codec check`,
 * and the one way both read a file (codec_read), which the commands
 * that follow them read with too. They ask of bytes what format they
 * are and whether they are one; neither needs a contract or any
 * configuration. C89.
 */

#include "../jobs.h"
#include "../say.h"
#include "codec.h"
#include "../out_file.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef CF_CODEC_VALIDATION_ONLY_EXPERIMENT
#include "projection-pilot.h"

static cf_bool ignore_value_text(void* ctx, const char* key, size_t len) {
    (void)ctx;
    (void)key;
    (void)len;
    return CF_TRUE;
}

/* cf_codec_check for strict JSON, the values' texts checked and not kept. */
static cf_bool check_strict_json(const cf_blob* blob, cf_arena* ar, size_t depth,
                                 cf_error* err) {
    const cf_projection_probe discard = {ignore_value_text, NULL};
    cf_doc_sink               sink;

    codec_empty_sink(&sink, ar);
    sink.max_depth = (depth > (size_t)CF_MAX_DEPTH) ? depth : 0u;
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
    if (by != NULL && by->depth != 0u) {
        cf_error err = CF_ERROR_INIT;

        if (!codec_within(by->depth, c, out, &err)) {
            fputs("codec: ", stderr);
            tool_line(stderr, err.message);
            codec_report(&err);
            return 1;
        }
    }
    *codec = c;
    return 0;
}

cf_bool codec_missing_word(const char* s, codec_missing* out) {
    static const char* const words[] = {"error", "warn", "ignore"};
    size_t                   i;

    for (i = 0; i < sizeof words / sizeof words[0]; ++i) {
        if (strcmp(s, words[i]) == 0) {
            *out = (codec_missing)i;
            return CF_TRUE;
        }
    }
    fprintf(stderr, "codec: --missing takes error, warn or ignore, not '%s'\n", s);
    return CF_FALSE;
}

cf_bool codec_left_out(const char* path, codec_missing how) {
    if (how == CODEC_MISSING_ERROR || strcmp(path, "-") == 0 || out_file_there(path)) {
        return CF_FALSE;
    }
    if (how == CODEC_MISSING_WARN) {
        fprintf(stderr, "codec: %s is not there; it is left out\n", path);
    }
    return CF_TRUE;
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
    fprintf(stderr, "codec: check <file>... [--as <format>] [--no-unpack] [--jobs "
                    "<n>] [--missing error|warn|ignore] " SCHEMA_USAGE "\n");
    return 2;
}

/* What a thread found of a file; 0 before one looked. */
#define CK_HOLDS ((unsigned char)1u)  /* well formed */
#define CK_LOOKED ((unsigned char)2u) /* it is ck_file's to say what it is */

/* What `check` was asked, and with --jobs what is known of its files before the first
   line is printed. */
typedef struct ck_run {
    char**          file; /* argv's own, moved together */
    size_t          files;
    const char*     as;
    codec_packing   packing;
    unsigned        jobs;
    cf_bool         most; /* --jobs 0: as many as serve, not a number that was asked */
    codec_missing   missing;
    codec_schema    by;
    size_t          depth; /* --max-depth, said of each file by ck_file */
    const cf_codec* named; /* --as, for ck_job */
    unsigned char*  held;  /* one a file: 1 when ck_job found it well formed */
#ifdef CF_CODEC_VALIDATION_ONLY_EXPERIMENT
    const cf_codec* strict_json;
#endif
} ck_run;

static cf_bool ck_holds(const ck_run* r, const cf_codec* c, const cf_blob* blob,
                        cf_arena* ar, cf_error* err) {
    if (!codec_within(r->depth, c, blob, err)) {
        return CF_FALSE;
    }
#ifdef CF_CODEC_VALIDATION_ONLY_EXPERIMENT
    if (c == r->strict_json) {
        return check_strict_json(blob, ar, r->depth, err);
    }
#endif
    /* cf_codec_check holds the build's number: a larger one is asked of the reader. */
    if (r->depth > (size_t)CF_MAX_DEPTH) {
        cf_doc_sink sink;

        codec_empty_sink(&sink, ar);
        sink.max_depth = r->depth;
        return cf_codec_decode(c, blob, &sink, err);
    }
    return cf_codec_check(c, blob, ar, err);
}

/* The file `i`, on any thread, without a word: well formed, or for ck_file to look at
   again. So a refusal is found and said in one place, whatever --jobs is, and what
   that place uses no thread shares. */
static void ck_job(void* ctx, size_t i) {
    ck_run* const r    = (ck_run*)ctx;
    const char*   path = r->file[i];
    /* What is read once only, a pipe or standard input, is ck_file's alone. */
    cf_arena* const ar =
        (r->held[i] == 0u && strcmp(path, "-") != 0 && out_file_regular(path))
            ? cf_arena_new(NULL, 0)
            : NULL;
    cf_error err = CF_ERROR_INIT;
    cf_blob  blob;

    if (ar == NULL) {
        return;
    }
    if (cf_blob_file(&blob, ar, path, &err) && !codec_is_packed(path, &blob)) {
        const cf_codec* c = r->named;

        if (c == NULL) {
            cf_detect how;

            c = cf_codec_detect(NULL, 0, &blob, path, NULL, &how);
        }
        if (c != NULL && cf_codec_can_read(c) && ck_holds(r, c, &blob, ar, &err)) {
            r->held[i] = CK_HOLDS;
        }
    }
    cf_arena_free(ar);
}

/* The same for a file of CK_SMALL bytes at most, and any other is left as it is. A
   small file that is not in memory is a wait for the disk, not work, so of these many
   more are read at once than there are processors: 5000 of them took 25 us each by 4
   threads and 10 by 32, and in memory the same by both. What is held stays 32 MiB. */
#define CK_SMALL (1024ul * 1024ul)
#define CK_MANY ((size_t)256u)
#define CK_WAITING 32u

static void ck_small(void* ctx, size_t i) {
    ck_run* const r = (ck_run*)ctx;

    if (strcmp(r->file[i], "-") != 0 && out_file_small(r->file[i], CK_SMALL)) {
        ck_job(ctx, i);
        if (r->held[i] == 0u) {
            r->held[i] = CK_LOOKED;
        }
    }
}

/* JSON Lines is the one format whose borders are certain without reading it: a line is
   an object, and an object ends on its line. So one large file is checked in pieces,
   each by itself (D-336). Fewer bytes than CK_LARGE are read sooner than the threads
   are there; a piece is small beside a thread's share, so that all end together. */
#define CK_LARGE ((size_t)4u * 1024u * 1024u)
#define CK_PIECE ((size_t)1024u * 1024u)

typedef struct ck_cut {
    const ck_run*   run;
    const cf_codec* c;
    const char*     p;
    const size_t*   at;   /* where the pieces begin, and the end behind the last */
    unsigned char*  held; /* one a piece */
} ck_cut;

/* The signature is tool_job's. */
/* cppcheck-suppress constParameterCallback */
static void ck_piece(void* ctx, size_t i) {
    const ck_cut* const k   = (const ck_cut*)ctx;
    cf_arena* const     ar  = cf_arena_new(NULL, 0);
    cf_error            err = CF_ERROR_INIT;
    cf_blob             one;

    if (ar != NULL) {
        cf_blob_mem(&one, k->p + k->at[i], k->at[i + 1u] - k->at[i], "");
        k->held[i] = ck_holds(k->run, k->c, &one, ar, &err) ? 1u : 0u;
        cf_arena_free(ar);
    }
}

/* Whether a document may be cut before p[i], behind a line feed: the line before is no
   empty one, which is refused between two objects and allowed at the end, and what
   follows is no mark that is allowed at the start alone. */
static cf_bool ck_border(const char* p, size_t i) {
    size_t k = i - 1u;

    while (k > 0u && (p[k - 1u] == ' ' || p[k - 1u] == '\t' || p[k - 1u] == '\r')) {
        --k;
    }
    return (k > 0u && p[k - 1u] != '\n' && p[i] == '{') ? CF_TRUE : CF_FALSE;
}

/* Where the pieces of `in` begin; their number, or 0 where it is not to be cut. */
static size_t ck_borders(const cf_blob* in, size_t* at, size_t most) {
    size_t n = 0u;
    size_t i = 0u;

    while (i < in->n && n < most) {
        const char* end;

        at[n++] = i;
        if ((in->n - i) <= CK_PIECE) {
            break;
        }
        end = (const char*)memchr(in->p + i + CK_PIECE, '\n', in->n - i - CK_PIECE);
        if (end == NULL || (size_t)(end + 1 - in->p) == in->n) {
            break;
        }
        i = (size_t)(end + 1 - in->p);
        if (!ck_border(in->p, i)) {
            return 0u;
        }
    }
    at[n] = in->n;
    return n;
}

/* The file at `path` in pieces, on all the threads and without a word: CF_TRUE when it
   is well formed. In any other case it is for ck_file. */
static cf_bool ck_pieces(const ck_run* r, const char* path) {
    const cf_codec* const c = cf_codec_by_name("jsonl");
    cf_arena*             ar;
    cf_blob               blob;
    cf_error              err = CF_ERROR_INIT;
    cf_bool               ok  = CF_FALSE;

    if (c == NULL || strcmp(path, "-") == 0 ||
        ((r->named != NULL) ? (r->named != c)
                            : (cf_codec_among(&c, 1, NULL, path) == NULL)) ||
        !out_file_regular(path)) {
        return CF_FALSE;
    }
    ar = cf_arena_new(NULL, 0);
    if (ar == NULL) {
        return CF_FALSE;
    }
    if (cf_blob_file(&blob, ar, path, &err) && blob.n >= CK_LARGE &&
        !codec_is_packed(path, &blob)) {
        const size_t most = (blob.n / CK_PIECE) + 1u;
        ck_cut       k;
        size_t*      at = (size_t*)cf_arena_alloc(ar, (most + 1u) * sizeof *at);

        k.run  = r;
        k.c    = c;
        k.p    = blob.p;
        k.at   = at;
        k.held = (unsigned char*)cf_arena_alloc(ar, most);
        if (at != NULL && k.held != NULL) {
            const size_t n = ck_borders(&blob, at, most);
            size_t       i;

            (void)memset(k.held, 0, most);
            tool_jobs_run(r->jobs, n, ck_piece, &k);
            for (i = 0u; i < n && k.held[i] != 0u; ++i) {
            }
            ok = (n != 0u && i == n) ? CF_TRUE : CF_FALSE;
        }
    }
    cf_arena_free(ar);
    return ok;
}

/* One file, and what is said of it. */
static int ck_file(ck_run* r, const char* path) {
    cf_arena* const ar = cf_arena_new(NULL, 0);
    cf_blob         blob;
    const cf_codec* c;
    cf_detect       how;
    const char*     method = NULL;
    cf_error        err    = CF_ERROR_INIT;
    int             rc;

    if (ar == NULL) {
        fprintf(stderr, "codec: out of memory\n");
        return 2;
    }
    rc = codec_read(path, r->as, r->packing, ar, &blob, &c, &how, &method, &r->by);
    if (rc == 0) {
        if (ck_holds(r, c, &blob, ar, &err)) {
            printf("%s: ok\n", path);
        } else {
            printf("%s: ", path);
            tool_line(stdout, err.message);
            fflush(stdout);
            codec_report(&err);
            rc = 1;
        }
    }
    cf_arena_free(ar);
    return rc;
}

/* --jobs' number: 0 is the processors there are. CF_FALSE with the reason said. */
static cf_bool ck_jobs(const char* s, unsigned* out) {
    unsigned    n = 0u;
    const char* p;

    for (p = s; *p >= '0' && *p <= '9' && n <= TOOL_JOBS_MOST; ++p) {
        n = n * 10u + (unsigned)(*p - '0');
    }
    if (p == s || *p != '\0' || n > TOOL_JOBS_MOST) {
        fprintf(stderr, "codec: --jobs takes a number from 0 to %u, not '%s'\n",
                TOOL_JOBS_MOST, s);
        return CF_FALSE;
    }
    if (n > 1u && !tool_jobs_threaded()) {
        fprintf(stderr, "codec: this build has no threads: --jobs takes 0 or 1\n");
        return CF_FALSE;
    }
    *out = (n == 0u) ? tool_jobs_processors() : n;
    return CF_TRUE;
}

/* The arguments into `r`: 0, or 2 with the reason said. */
static int ck_args(ck_run* r, int argc, char** argv) {
    int a;

    memset(r, 0, sizeof *r);
    r->file    = argv;
    r->packing = CODEC_UNPACK;
    r->jobs    = 1u;
    for (a = 0; a < argc; ++a) {
        if (strcmp(argv[a], "--as") == 0) {
            if (a + 1 >= argc) {
                return ck_usage();
            }
            r->as = argv[++a];
        } else if (strcmp(argv[a], "--jobs") == 0) {
            if (a + 1 >= argc) {
                return ck_usage();
            }
            if (!ck_jobs(argv[++a], &r->jobs)) {
                return 2;
            }
            r->most = (argv[a][strspn(argv[a], "0")] == '\0') ? CF_TRUE : CF_FALSE;
        } else if (strcmp(argv[a], "--missing") == 0) {
            if (a + 1 >= argc) {
                return ck_usage();
            }
            if (!codec_missing_word(argv[++a], &r->missing)) {
                return 2;
            }
        } else if (strcmp(argv[a], "--no-unpack") == 0) {
            r->packing = CODEC_REFUSE;
        } else if (codec_schema_flag(&r->by, argv[a])) {
            continue;
        } else {
            const int took = codec_schema_option(&r->by, argv[a],
                                                 (a + 1 < argc) ? argv[a + 1] : NULL);

            if (took < 0) {
                return ck_usage();
            }
            if (took > 0) {
                ++a;
            } else {
                r->file[r->files++] = argv[a];
            }
        }
    }
    r->depth    = r->by.depth;
    r->by.depth = 0u;
    return (r->files == 0u || !codec_schema_whole(&r->by, r->as)) ? ck_usage() : 0;
}

int codec_check(int argc, char** argv) {
    ck_run r;
    int    worst = ck_args(&r, argc, argv);
    size_t out   = 0;
    size_t i;

    if (worst != 0) {
        return worst;
    }
#ifdef CF_CODEC_VALIDATION_ONLY_EXPERIMENT
    /* codec_read returns a built-in descriptor for both named and
       detected formats. Find strict JSON once per invocation. */
    r.strict_json = cf_codec_by_name("json");
#endif
    if (r.as != NULL) {
        r.named = cf_codec_by_name(r.as);
    }
    /* A schema's codec is made anew for each file, and an unknown name is refused. */
    if (r.jobs > 1u && r.by.path == NULL && (r.as == NULL || r.named != NULL)) {
        r.held = (unsigned char*)calloc(r.files, 1u);
        /* Files enough for every thread: a file each, and nothing to share out. */
        if (r.held != NULL && r.files >= r.jobs) {
            if (r.most && r.files >= CK_MANY) {
                tool_jobs_run(CK_WAITING, r.files, ck_small, &r);
            }
            tool_jobs_run(r.jobs, r.files, ck_job, &r);
        } else if (r.held != NULL) {
            for (i = 0; i < r.files; ++i) {
                r.held[i] = ck_pieces(&r, r.file[i]) ? CK_HOLDS : 0u;
            }
            if (r.files > 1u) {
                tool_jobs_run(r.jobs, r.files, ck_job, &r);
            }
        } else {
            /* as without --jobs */
        }
    }
    for (i = 0; i < r.files; ++i) {
        if (r.held != NULL && r.held[i] == CK_HOLDS) {
            printf("%s: ok\n", r.file[i]);
        } else if (codec_left_out(r.file[i], r.missing)) {
            ++out;
        } else {
            const int rc = ck_file(&r, r.file[i]);

            worst = (rc > worst) ? rc : worst;
        }
    }
    free(r.held);
    if (out == r.files) {
        fprintf(stderr, "codec: none of the files is there\n");
        worst = 2;
    }
    return worst;
}
