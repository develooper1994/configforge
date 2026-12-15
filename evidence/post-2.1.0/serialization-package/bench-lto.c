#define _POSIX_C_SOURCE 200809L
#include <configforge/cf_serialize.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct result { unsigned long scalars, sum, depth; } result;
static cf_bool on_open(void* ctx, const char* name, size_t n) {
    result* r = (result*)ctx;
    (void)name;
    r->depth++;
    r->sum += (unsigned long)n;
    return CF_TRUE;
}
static cf_bool on_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* at) {
    result* r = (result*)ctx;
    (void)name;
    (void)textual;
    (void)at;
    r->scalars++;
    r->sum += (unsigned long)n;
    if (v->type == CF_TYPE_INT) { r->sum += (unsigned long)v->u.i; }
    if (v->type == CF_TYPE_TEXT) { r->sum += (unsigned long)v->u.t.n; }
    return CF_TRUE;
}
static cf_bool on_end(void* ctx) {
    result* r = (result*)ctx;
    if (!r->depth) return CF_FALSE;
    r->depth--;
    return CF_TRUE;
}
static double cpu(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t)) exit(3);
    return 1e9 * (double)t.tv_sec + (double)t.tv_nsec;
}
int main(int argc, char** argv) {
    FILE* f;
    long len, n, i;
    char* data;
    cf_blob b;
    cf_doc_sink d;
    cf_error e = CF_ERROR_INIT;
    const cf_codec* codec = cf_codec_by_name("json");
    result r = {0, 0, 0};
    double start;
    if (argc != 3 || codec == NULL) return 2;
    f = fopen(argv[1], "rb");
    n = strtol(argv[2], NULL, 10);
    if (f == NULL || n <= 0 || fseek(f, 0L, SEEK_END)) return 4;
    len = ftell(f);
    if (len <= 0 || fseek(f, 0L, SEEK_SET)) return 5;
    data = (char*)malloc((size_t)len);
    if (data == NULL || fread(data, 1u, (size_t)len, f) != (size_t)len) return 6;
    fclose(f);
    memset(&d, 0, sizeof d);
    d.size = sizeof d; d.ctx = &r; d.begin_table = on_open;
    d.begin_array = on_open; d.scalar = on_scalar; d.end = on_end;
    cf_blob_mem(&b, data, (size_t)len, "bench.json");
    if (!cf_codec_decode(codec, &b, &d, &e) || r.depth) return 7;
    r.scalars = 0; r.sum = 0;
    start = cpu();
    for (i = 0; i < n; ++i) {
        if (!cf_codec_decode(codec, &b, &d, &e) || r.depth) return 8;
    }
    printf("%.1f %lu %lu\n", (cpu() - start)/(double)n, r.scalars, r.sum);
    cf_error_clear(&e);
    free(data);
    return 0;
}
