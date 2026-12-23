/*
 * inflate_diff.c - any bytes as a deflate stream to the built-in inflate and to
 * zlib (Y-21-m, D-202): both take it or both refuse it, and what they take is
 * the same bytes, ended at the same place. inflate.c is compiled here, so that
 * a build whose gzip is zlib's has the target, too.
 */

#include "configforge/cf_build_options.h"

#undef CF_WITH_INFLATE
#define CF_WITH_INFLATE 1
#include "inflate.c" /* NOLINT(bugprone-suspicious-include) */

#include <stdlib.h>

#define ZLIB_CONST
#include <zlib.h>

/* More than this is cut: the two are compared up to it. */
#define MOST 262144u

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size);

/* A small step each time, so that a match often runs across one. */
static cf_bool step(cfi_inflate_io* io) {
    unsigned char* p;

    if (io->room == MOST) {
        return CF_FALSE;
    }
    p = (unsigned char*)malloc(MOST);
    if (p == NULL) {
        abort();
    }
    if (io->out != NULL) {
        memcpy(p, io->out, io->used);
        free(io->out);
    }
    io->out  = p;
    io->room = (io->room < 1024u) ? io->room + 61u : MOST;
    return CF_TRUE;
}

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size) {
    static if_work       work;
    static unsigned char theirs[MOST];
    cfi_inflate_io       io;
    cfi_inflated         got;
    z_stream             z;
    int                  rc;

    memset(&io, 0, sizeof io);
    io.in   = data;
    io.n    = size;
    io.more = step;
    got     = cfi_inflate(&io, &work);

    memset(&z, 0, sizeof z);
    if (inflateInit2(&z, -MAX_WBITS) != Z_OK) {
        abort();
    }
    z.next_in   = data;
    z.avail_in  = (uInt)size;
    z.next_out  = theirs;
    z.avail_out = MOST;
    rc          = inflate(&z, Z_FINISH);
    if (got == CFI_INFLATE_FULL || z.avail_out == 0) {
        if (io.used != MOST && got != CFI_INFLATE_DONE) {
            abort();
        }
    } else if ((got == CFI_INFLATE_DONE) != (rc == Z_STREAM_END)) {
        abort();
    } else if (got == CFI_INFLATE_DONE &&
               (io.at != z.total_in || io.used != z.total_out)) {
        abort();
    }
    if ((got == CFI_INFLATE_DONE || got == CFI_INFLATE_FULL) && io.used != 0 &&
        memcmp(io.out, theirs, io.used) != 0) {
        abort();
    }
    (void)inflateEnd(&z);
    free(io.out);
    return 0;
}
