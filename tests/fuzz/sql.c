/*
 * sql.c - any document as a script of SQL (Q-2, D-315): SQLite reads the script as the
 * statements that were meant and no other, and its rows are the document's nodes. The
 * first byte picks the reader.
 */

#include "../codec/sql_back.h"

#include <stdlib.h>

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size);

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size) {
    static const char* const codecs[] = {"json", "yaml", "toml", "json"};
    static const char* const tables[] = {"t", "a\"'b", ";--", "\n"};
    const cf_codec*          c;
    cf_arena*                ar;
    cf_error                 err = CF_ERROR_INIT;
    const char*              why = NULL;
    cf_blob                  in;
    cv_tree                  t;

    if (size == 0u) {
        return 0;
    }
    c  = cf_codec_by_name(codecs[data[0] & 3u]);
    ar = cf_arena_new(NULL, 0);
    if (c != NULL && ar != NULL) {
        cf_blob_mem(&in, (const char*)data + 1, size - 1u, "sql");
        if (cv_read(ar, &in, c, &t, &err) != 0) {
            /* no document */
        } else if (sq_kept(&t),
                   sb_related(&t, &why, &err) < 0 ||
                       sb_check(&t, tables[(data[0] >> 2) & 3u], &why, &err) < 0) {
            fprintf(stderr, "sql: %s\n", why);
            abort();
        }
    }
    cf_arena_free(ar);
    return 0;
}
