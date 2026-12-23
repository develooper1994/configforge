/*
 * inflate.h - one deflate stream decoded (Y-21-m, D-202), for gzip.c in a
 * build without zlib, and for the fuzz target that holds it to zlib.
 */

#ifndef CONFIGFORGE_INFLATE_H
#define CONFIGFORGE_INFLATE_H

#include "configforge/cf_port.h"

#include <stddef.h>

typedef enum cfi_inflated {
    CFI_INFLATE_DONE = 0,
    CFI_INFLATE_SHORT, /* the input ends before the stream does */
    CFI_INFLATE_BAD,   /* it is not deflate */
    CFI_INFLATE_FULL   /* `more` gave no room */
} cfi_inflated;

typedef struct cfi_inflate_io {
    const unsigned char* in;
    size_t               n;
    size_t               at;  /* read up to here; exact when the stream is done */
    unsigned char*       out; /* everything made is kept: it is the window */
    size_t               used;
    size_t               room;
    unsigned             block;                 /* the block it stopped in, from 1 */
    cf_bool (*more)(struct cfi_inflate_io* io); /* room beyond `used`; may move `out` */
    void* ctx;
} cfi_inflate_io;

/* What the decoder needs beside the output: about 3.6 KB. */
size_t cfi_inflate_work(void);

/* The stream at io->at decoded after io->used. `work` is cfi_inflate_work()
   bytes, aligned for a pointer. */
cfi_inflated cfi_inflate(cfi_inflate_io* io, void* work);

#endif /* CONFIGFORGE_INFLATE_H */
