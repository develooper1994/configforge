/* Count every byte requested through the actual YAML work-sink contract. */
#include "configforge/cf_serialize.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "valgrind/cachegrind.h"

struct tally {
    void* blocks[1024];
    size_t used, bytes, events;
};

static void* reserve(void* ctx, size_t n) {
    struct tally* t = ctx;
    void* p;
    if (t->used == sizeof t->blocks / sizeof t->blocks[0])
        return NULL;
    p = malloc(n);
    if (p != NULL) {
        t->blocks[t->used++] = p;
        t->bytes += n;
    }
    return p;
}
static char* reserve_text(void* ctx, size_t n) {
    return reserve(ctx, n);
}
static cf_bool begin(void* ctx, const char* key, size_t n) {
    struct tally* t = ctx;
    (void)key;
    (void)n;
    ++t->events;
    return CF_TRUE;
}
static cf_bool end(void* ctx) {
    return begin(ctx, NULL, 0u);
}
static cf_bool scalar(void* ctx, const char* key, size_t n, const cf_value* value,
                      cf_bool textual, const cf_loc* loc) {
    (void)value;
    (void)textual;
    (void)loc;
    return begin(ctx, key, n);
}
int main(int argc, char** argv) {
    struct tally t;
    cf_doc_sink sink;
    cf_blob blob;
    const cf_codec* c;
    cf_error err = CF_ERROR_INIT;
    FILE* f;
    long n;
    char* buf;
    unsigned long i, count;
    size_t j;
    clock_t start, ticks = 0;
    if (argc != 3 || (f = fopen(argv[1], "rb")) == NULL ||
        fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) <= 0 ||
        fseek(f, 0, SEEK_SET) != 0)
        return 2;
    buf = malloc((size_t)n);
    if (!buf || fread(buf, 1u, (size_t)n, f) != (size_t)n || fclose(f) != 0)
        return 2;
    c = cf_codec_by_name("yaml");
    if (c == NULL || (count = strtoul(argv[2], NULL, 10)) == 0u)
        return 2;
    cf_blob_mem(&blob, buf, (size_t)n, "fixture.yaml");
    memset(&sink, 0, sizeof sink);
    sink.size = sizeof sink;
    sink.ctx = &t;
    sink.begin_table = begin;
    sink.begin_array = begin;
    sink.scalar = scalar;
    sink.end = end;
    sink.reserve_text = reserve_text;
    sink.reserve_work = reserve;
    for (i = 0; i < count + 2u; ++i) {
        t.used = t.bytes = t.events = 0;
        start = clock();
        if (i >= 2u)
            CACHEGRIND_START_INSTRUMENTATION;
        if (!cf_codec_decode(c, &blob, &sink, &err)) {
            fprintf(stderr, "%s\n", err.message);
            return 3;
        }
        if (i >= 2u)
            CACHEGRIND_STOP_INSTRUMENTATION;
        if (i >= 2u)
            ticks += clock() - start;
        for (j = 0; j < t.used; ++j)
            free(t.blocks[j]);
    }
    printf("%lu,%lu,%lu,%.9f\n", (unsigned long)t.events,
           (unsigned long)t.used, (unsigned long)t.bytes,
           (double)ticks / CLOCKS_PER_SEC / count);
    free(buf);
    return 0;
}
