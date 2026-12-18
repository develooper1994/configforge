#include "configforge/cf_flatten.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_error.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_serialize.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    unsigned n = (unsigned)strtoul(argv[1], NULL, 10);
    unsigned reps = (unsigned)strtoul(argv[2], NULL, 10);
    const cf_codec* codec = cf_codec_by_name("cbor");
    unsigned char* doc = malloc(n + 7);
    size_t at = 0;
    cf_blob blob;
    double elapsed = 0;
    unsigned rep, i;
    if (!codec || !doc || n > 65535) return 2;
    doc[at++] = 0xa1;
    doc[at++] = 0x61;
    doc[at++] = 'a';
    doc[at++] = 0x99;
    doc[at++] = (unsigned char)(n >> 8);
    doc[at++] = (unsigned char)n;
    for (i = 0; i < n; ++i) doc[at++] = (unsigned char)(i % 24u);
    cf_blob_mem(&blob, (const char*)doc, at, "array");
    for (rep = 0; rep <= reps; ++rep) {
        cf_arena* arena = cf_arena_new(NULL, 0);
        cf_keyspace ks;
        cf_flatten fl;
        cf_error err = CF_ERROR_INIT;
        clock_t start;
        if (!arena || !cf_ks_init(&ks, arena, n + 1)) return 3;
        cf_flatten_init(&fl, &ks, 10);
        start = clock();
        if (!codec->decode(&blob, cf_flatten_sink(&fl), &err)) return 4;
        if (rep) elapsed += (double)(clock() - start);
        if (!rep) {
            cf_ks_resolve(&ks);
            if (cf_ks_count(&ks) != n + 1) return 5;
            for (i = 0; i <= n; ++i) {
                char key[32];
                const cf_value* v;
                if (i == n) strcpy(key, "a.count");
                else snprintf(key, sizeof key, "a.%u", i);
                v = cf_ks_get(&ks, key, strlen(key));
                if (!v || v->type != CF_TYPE_INT ||
                    v->u.i != (i == n ? (cf_i64)n : (cf_i64)(i % 24u))) return 6;
            }
        }
        cf_arena_free(arena);
    }
    printf("%.9f\n", elapsed / CLOCKS_PER_SEC);
    free(doc);
    return 0;
}
