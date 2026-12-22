#ifndef CONFIGFORGE_CODEC_OUTPUT_H
#define CONFIGFORGE_CODEC_OUTPUT_H

#include "../out_file.h"
#include "codec.h"

#include <stdio.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

/* `data` as `--out` takes it (out_file.h), or binary standard output when
   `path` is NULL. 0, or 2 with the reason printed. Shared by the tool's two
   commands that write a document. */
static int codec_write_bytes(const char* path, const char* data, size_t n) {
    cf_error err = CF_ERROR_INIT;
    int      ok;

    if (path != NULL) {
        ok = out_file_write(path, data, n, &err) == 0;
    } else {
#ifdef _WIN32
        (void)_setmode(_fileno(stdout), _O_BINARY);
#endif
        ok = (n == 0 || fwrite(data, 1, n, stdout) == n) && fflush(stdout) == 0;
    }
    if (!ok) {
        fprintf(stderr, "codec: cannot write %s\n",
                (path != NULL) ? path : "standard output");
        return 2;
    }
    return 0;
}

#endif
