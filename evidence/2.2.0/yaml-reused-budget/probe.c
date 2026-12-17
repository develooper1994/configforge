/* Fixed ConfigForge arena for all parser work; dump exact event order separately. */
#include "configforge/cf_alloc.h"
#include "configforge/cf_serialize.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void* work(void* ctx, size_t n) {
    return cf_arena_alloc(ctx, n);
}
static char* text(void* ctx, size_t n) {
    return cf_arena_alloc(ctx, n);
}
static void name_bytes(const char* key, size_t n) {
    (void)printf("%d:%lu:", key != NULL, (unsigned long)n);
    if (key != NULL)
        (void)fwrite(key, 1u, n, stdout);
}
static cf_bool table(void* ctx, const char* key, size_t n) {
    (void)ctx;
    (void)printf("table:");
    name_bytes(key, n);
    (void)putchar('\n');
    return CF_TRUE;
}
static cf_bool array(void* ctx, const char* key, size_t n) {
    (void)ctx;
    (void)printf("array:");
    name_bytes(key, n);
    (void)putchar('\n');
    return CF_TRUE;
}
static cf_bool end(void* ctx) {
    (void)ctx;
    (void)puts("end");
    return CF_TRUE;
}
static cf_bool scalar(void* ctx, const char* key, size_t n, const cf_value* value,
                      cf_bool textual, const cf_loc* loc) {
    char buf[256];
    size_t len;
    (void)ctx;
    (void)printf("scalar:");
    name_bytes(key, n);
    (void)printf(":%s:%d:%u:%u:", cf_type_name(value->type), (int)textual,
                 loc->line, loc->col);
    if (value->type == CF_TYPE_TEXT) {
        (void)printf("%lu:", (unsigned long)value->u.t.n);
        (void)fwrite(value->u.t.p, 1u, value->u.t.n, stdout);
    } else {
        len = cf_value_to_text(value, buf, sizeof buf);
        if (len >= sizeof buf)
            return CF_FALSE;
        (void)printf("%lu:", (unsigned long)len);
        (void)fwrite(buf, 1u, len, stdout);
    }
    (void)putchar('\n');
    return CF_TRUE;
}
int main(int argc, char** argv) {
    char* data;
    void* memory;
    unsigned long limit;
    long size;
    FILE* file;
    const cf_codec* codec;
    cf_blob in;
    cf_doc_sink sink;
    cf_error err = CF_ERROR_INIT;
    cf_bool ok;
    cf_arena* arena;
    if (argc != 3 || (file = fopen(argv[1], "rb")) == NULL ||
        fseek(file, 0, SEEK_END) || (size = ftell(file)) <= 0 ||
        fseek(file, 0, SEEK_SET))
        return 2;
    limit = strtoul(argv[2], NULL, 10);
    data = malloc((size_t)size);
    memory = malloc((size_t)limit);
    if (!data || !memory || fread(data, 1u, (size_t)size, file) != (size_t)size ||
        fclose(file) || (arena = cf_arena_fixed(memory, (size_t)limit)) == NULL)
        return 2;
    if (!cf_arena_is_fixed(arena) || (codec = cf_codec_by_name("yaml")) == NULL)
        return 2;
    cf_blob_mem(&in, data, (size_t)size, "fixture.yaml");
    memset(&sink, 0, sizeof sink);
    sink.size = sizeof sink;
    sink.ctx = arena;
    sink.begin_table = table;
    sink.begin_array = array;
    sink.end = end;
    sink.scalar = scalar;
    sink.reserve_text = text;
    sink.reserve_work = work;
    ok = cf_codec_decode(codec, &in, &sink, &err);
    (void)fprintf(stderr, "%d,%d,%u,%u,%lu,%lu\n", err.code, err.reason,
                  err.where.line, err.where.col, (unsigned long)err.offset,
                  (unsigned long)cf_arena_used(arena));
    cf_error_clear(&err);
    cf_arena_free(arena);
    free(memory);
    free(data);
    return ok ? 0 : 4;
}
