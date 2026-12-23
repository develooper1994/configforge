/*
 * unpack.c - any bytes through a method, CF_FUZZ_METHOD (cf_gzip_unpacker,
 * Y-16, cf_zstd_unpacker, Y-17, cf_xz_unpacker or cf_lz4_unpacker, Y-22-m):
 * never a crash,
 * never more than the bound, and no memory for a length that is only
 * claimed. The bound is small, so that a run spends its time in the framing
 * and not in making zeros.
 */

#include <configforge/cf_compress.h>

#include <stddef.h>
#include <stdlib.h>

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size);

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size) {
    cf_error          err = CF_ERROR_INIT;
    cf_unpack_options o;
    cf_arena*         ar    = cf_arena_new(NULL, 0);
    unsigned char*    out   = NULL;
    size_t            out_n = 0;

    if (ar == NULL) {
        return 0;
    }
    cf_unpack_options_init(&o);
    o.min_floor = 4096;
    if (cf_unpack(CF_FUZZ_METHOD(), &o, data, size, ar, &out, &out_n, &err)) {
        if (out_n > cf_unpack_limit(CF_FUZZ_METHOD(), &o, size) ||
            (out_n != 0 && out == NULL)) {
            abort();
        }
    } else if (err.code == CF_OK) {
        abort();
    }
    cf_arena_free(ar);
    return 0;
}
