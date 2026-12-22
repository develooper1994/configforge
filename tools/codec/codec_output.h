#ifndef CONFIGFORGE_CODEC_OUTPUT_H
#define CONFIGFORGE_CODEC_OUTPUT_H

#include "codec.h"

#include <stdio.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

/* Output failures discovered after opening a named file. Opening
   failure does not remove anything, and stdout has no file to remove. */
typedef enum codec_partial_output {
    CODEC_KEEP_PARTIAL,
    CODEC_REMOVE_PARTIAL
} codec_partial_output;

/* Keep the policy visible to the compiler in each of the two tools'
   command translation units. A null path is binary stdout. */
static int codec_write_bytes(const char* path, const char* data, size_t n,
                             codec_partial_output partial) {
    FILE*   f = stdout;
    cf_bool ok;

    if (path != NULL) {
        f = fopen(path, "wb");
        if (f == NULL) {
            fprintf(stderr, "codec: cannot write %s\n", path);
            return 2;
        }
    } else {
#ifdef _WIN32
        (void)_setmode(_fileno(stdout), _O_BINARY);
#endif
    }
    ok = ((partial == CODEC_KEEP_PARTIAL && n == 0) || fwrite(data, 1, n, f) == n)
             ? CF_TRUE
             : CF_FALSE;
    if (path != NULL) {
        if (fclose(f) != 0) {
            ok = CF_FALSE;
        }
    } else if (fflush(f) != 0) {
        ok = CF_FALSE;
    }
    if (!ok) {
        if (path != NULL && partial == CODEC_REMOVE_PARTIAL) {
            (void)remove(path);
        }
        fprintf(stderr, "codec: cannot write %s\n",
                (path != NULL) ? path : "standard output");
        return 2;
    }
    return 0;
}

#endif
