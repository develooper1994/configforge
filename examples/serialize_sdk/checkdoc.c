/*
 * checkdoc.c - is this file a valid document? With the serialization SDK
 * alone (lib/serialize/README.md). C89.
 *
 *   checkdoc <format> <file>     0: valid   1: not valid   2: cannot tell
 */

#include <configforge/cf_alloc.h>
#include <configforge/cf_serialize.h>

#include <stdio.h>

int main(int argc, char** argv) {
    cf_error        err = CF_ERROR_INIT;
    const cf_codec* codec;
    cf_arena*       arena;
    cf_blob         doc;
    int             rc = 2;

    if (argc != 3) {
        fprintf(stderr, "usage: checkdoc <format> <file>\n");
        return 2;
    }
    codec = cf_codec_by_name(argv[1]);
    if (codec == NULL) {
        fprintf(stderr, "%s: not in this build of the SDK\n", argv[1]);
        return 2;
    }
    arena = cf_arena_new(NULL, 0);
    if (arena == NULL) {
        fprintf(stderr, "out of memory\n");
        return 2;
    }
    if (!cf_blob_file(&doc, arena, argv[2], &err)) {
        fprintf(stderr, "%s\n", err.message);
    } else if (!cf_codec_check(codec, &doc, arena, &err)) {
        printf("%s\n", err.message);
        rc = 1;
    } else {
        printf("%s: valid %s\n", argv[2], codec->name);
        rc = 0;
    }
    cf_error_clear(&err);
    cf_arena_free(arena);
    return rc;
}
