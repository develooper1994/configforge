/*
 * inflate.c - read a .toml.gz with the program's own zlib.
 *
 * ConfigForge links no compressor. A program that has zlib supplies the
 * inflating itself, as the repair of a composed codec (D-103): the repair
 * receives the compressed bytes and returns the text, and the TOML codec
 * reads what it returns. The codec is named only and read only: it is
 * used when the program says so, never chosen from content.
 *
 *     ./inflate
 */

#include <configforge/configforge.h>

#include <zlib.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef INFLATE_DATA
#define INFLATE_DATA "app.toml.gz"
#endif

/* The program's own bound on what a file may inflate to. It is this
   program's choice, not the library's: the library bounds nothing here. */
#define MAX_TEXT (1024UL * 1024UL)

typedef struct gz_state {
    unsigned char* text; /* the repair's memory, kept until the decode returns */
} gz_state;

static cf_bool gz_repair(void* ctx, const cf_blob* in, cf_blob* out, cf_error* err) {
    gz_state*      st = (gz_state*)ctx;
    z_stream       zs;
    unsigned char* buf;
    size_t         cap  = 4096;
    size_t         used = 0;
    int            rc;

    free(st->text);
    st->text = NULL;
    memset(&zs, 0, sizeof zs);
    if (inflateInit2(&zs, 16 + MAX_WBITS) != Z_OK) { /* 16: gzip framing */
        return cf_error_set(err, CF_E_SOURCE, NULL, in->name, "zlib refused to start");
    }
    memcpy(&zs.next_in, &in->p, sizeof zs.next_in); /* zlib takes non-const */
    zs.avail_in = (uInt)in->n;
    buf         = (unsigned char*)malloc(cap);
    if (buf == NULL) {
        inflateEnd(&zs);
        return cf_error_set(err, CF_E_SOURCE, NULL, in->name, "out of memory");
    }
    do {
        if (used == cap) {
            unsigned char* bigger;
            if (cap >= MAX_TEXT) {
                free(buf);
                inflateEnd(&zs);
                return cf_error_set(err, CF_E_SOURCE, NULL, in->name,
                                    "inflates past the 1 MiB limit");
            }
            cap *= 2;
            bigger = (unsigned char*)realloc(buf, cap);
            if (bigger == NULL) {
                free(buf);
                inflateEnd(&zs);
                return cf_error_set(err, CF_E_SOURCE, NULL, in->name, "out of memory");
            }
            buf = bigger;
        }
        zs.next_out  = buf + used;
        zs.avail_out = (uInt)(cap - used);
        rc           = inflate(&zs, Z_NO_FLUSH);
        used         = cap - zs.avail_out;
    } while (rc == Z_OK);
    inflateEnd(&zs);
    if (rc != Z_STREAM_END) {
        free(buf);
        return cf_error_set(err, CF_E_SOURCE, NULL, in->name,
                            "not a complete gzip stream");
    }
    st->text = buf;
    out->p   = (const char*)buf;
    out->n   = used;
    return CF_TRUE;
}

int main(void) {
    cf_error    err = CF_ERROR_INIT;
    gz_state    state;
    cf_compose  spec = CF_COMPOSE_INIT;
    cf_codec    gz_toml;
    cf_builder* b;
    cf_config*  cfg;
    FILE*       f;
    char*       raw;
    size_t      n;

    state.text = NULL;
    f          = fopen(INFLATE_DATA, "rb");
    if (f == NULL) {
        fprintf(stderr, "inflate: cannot open %s\n", INFLATE_DATA);
        return 1;
    }
    raw = (char*)malloc(65536);
    n   = raw ? fread(raw, 1, 65536, f) : 0;
    fclose(f);

    spec.name       = "toml+gzip";
    spec.base       = cf_codec_by_name("toml");
    spec.repair     = gz_repair;
    spec.repair_ctx = &state;
    if (n == 0 || !cf_codec_compose(&gz_toml, &spec, &err)) {
        fprintf(stderr, "inflate: %s\n", err.message);
        free(raw);
        return 1;
    }
    b = cf_build(NULL);
    cf_builder_codec(b, &gz_toml);
    cf_builder_document(b, "app.toml.gz", CF_RANK_USER_FILE, raw, n, spec.name, 0);
    cf_builder_int(b, "server.port", 80, 1, 65535, 0);
    cfg = cf_builder_create(b, &err);
    free(raw);
    if (cfg == NULL) {
        fprintf(stderr, "inflate: %s\n", err.message);
        free(state.text);
        return 1;
    }
    printf("server.port = %d\n", (int)cf_get_int(cfg, "server.port", 0));
    cf_config_free(cfg);
    free(state.text);
    return 0;
}
