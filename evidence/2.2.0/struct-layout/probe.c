/* In-memory JSON decoding with a minimal event consumer. No file I/O in timing. */
#include "configforge/cf_serialize.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static char* workspace;
static size_t cap;
static size_t events;

static cf_bool begin(void* ctx, const char* name, size_t n) {
    (void)ctx;
    (void)name;
    (void)n;
    ++events;
    return CF_TRUE;
}

static cf_bool finish(void* ctx) {
    return begin(ctx, NULL, 0);
}

static cf_bool scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                      cf_bool textual, const cf_loc* at) {
    (void)v;
    (void)textual;
    (void)at;
    return begin(ctx, name, n);
}

static char* reserve(void* ctx, size_t n) {
    (void)ctx;
    return n <= cap ? workspace : NULL;
}

int main(int argc, char** argv) {
    FILE* f;
    char* s;
    long size;
    unsigned long i, loops;
    clock_t first, warm, start;
    cf_blob b;
    cf_doc_sink out;
    cf_error err;
    const cf_codec* codec;
    if (argc != 4 || (f = fopen(argv[2], "rb")) == NULL)
        return 2;
    codec = cf_codec_by_name(argv[1]);
    loops = strtoul(argv[3], NULL, 10);
    if (!codec || !loops || fseek(f, 0, SEEK_END) ||
        (size = ftell(f)) <= 0 || fseek(f, 0, SEEK_SET))
        return 2;
    cap = (size_t)size + 1;
    s = malloc(cap);
    workspace = malloc(cap);
    if (!s || !workspace || fread(s, 1, cap - 1, f) != cap - 1 || fclose(f))
        return 2;
    s[cap - 1] = 0;
    memset(&out, 0, sizeof(out));
    out.size = sizeof(out);
    out.begin_table = begin;
    out.begin_array = begin;
    out.end = finish;
    out.scalar = scalar;
    out.reserve_text = reserve;
    cf_blob_mem(&b, s, cap - 1, "input");
    memset(&err, 0, sizeof(err));
    start = clock();
    if (!cf_codec_decode(codec, &b, &out, &err))
        return 3;
    first = clock() - start;
    for (i = 0; i < 4; ++i)
        if (!cf_codec_decode(codec, &b, &out, &err))
            return 3;
    start = clock();
    for (i = 0; i < loops; ++i)
        if (!cf_codec_decode(codec, &b, &out, &err))
            return 3;
    warm = clock() - start;
    printf("%.9f,%.9f,%lu\n", (double)first / CLOCKS_PER_SEC,
           (double)warm / CLOCKS_PER_SEC / loops, (unsigned long)events);
    free(workspace);
    free(s);
    return 0;
}
