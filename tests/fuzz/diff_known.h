/*
 * diff_known.h - what the differential fuzz targets share (K-4a): the file
 * of documented differences, its rules and their escapes, and the buffer a
 * side writes its lines into. yamldiff.c (N-12) and jsondiff.c use it.
 *
 * A rule file holds one rule a line, three fields separated by tabs: the
 * side, a key, and the reason. The sides are the target's (for YAML
 * lib-refuses, bi-refuses, events; for JSON lib-refuses, cf-refuses,
 * values). The key of a refusal is a part, 8 bytes at least, of the
 * message of the side that refuses; the key of the side compared on the
 * input (events, values) is a byte string, 3 bytes at least, that the input
 * holds. Escapes: \n \t \\ and \xHH. A line that is empty or starts with
 * `#` is a comment. C89, public headers only.
 */

#ifndef CONFIGFORGE_TESTS_FUZZ_DIFF_KNOWN_H
#define CONFIGFORGE_TESTS_FUZZ_DIFF_KNOWN_H

#include "configforge/cf_alloc.h"
#include "configforge/cf_error.h"

#include <stddef.h>

enum { DK_OUT_MAX = 262144, DK_RULES = 64, DK_NEEDLE_MAX = 64 };

typedef struct dk_rule {
    int    side;
    size_t n;
    char   needle[DK_NEEDLE_MAX];
} dk_rule;

/* A side the target handles itself (a scan, say): called with the side's
   name and the key's text for a side that is not in `sides`; true when it
   takes the line. It may call dk_die. */
typedef cf_bool (*dk_extra)(const char* side, const char* key, unsigned line);

/* The rules of one file and what they are read against. */
typedef struct dk_known {
    const char*        prog;  /* the target's name, for messages */
    const char*        path;  /* the rule file */
    const char* const* sides; /* the names of the sides */
    int                nsides;
    int                input_side; /* the side whose key is in the input */
    dk_rule            rules[DK_RULES];
    size_t             nrules;
    int                loaded;
} dk_known;

/* One side's lines, and the room its reader asked for. */
typedef struct dk_out {
    char      b[DK_OUT_MAX];
    size_t    n;
    cf_bool   over;
    cf_arena* ar;
} dk_out;

/* Prints `<prog>: <path>: line <line>: <what>` and aborts. */
void dk_die(const dk_known* k, const char* what, unsigned line);

/* A hex digit's value, or -1. */
int dk_hex(int c);

/* A key's bytes, from its escaped text, into `out` (DK_NEEDLE_MAX bytes);
   the length, or 0 for a bad one. */
size_t dk_unescape(const char* s, size_t len, char* out);

/* Reads the rule file `path`, whose sides are `sides[0..nsides)`, once into
   `k`; a side not among them goes to `extra` (NULL: none). A file that is
   missing or has a bad line ends the run. */
void dk_load(dk_known* k, const char* prog, const char* path, const char* const* sides,
             int nsides, int input_side, dk_extra extra);

/* Whether `d` holds the `m` bytes of `needle`. */
cf_bool dk_has(const unsigned char* d, size_t n, const char* needle, size_t m);

/* Whether a rule of `side` covers the difference: for the input side its
   key is in the input `d`, for a refusal in `msg`, the message of the
   side that refuses. */
cf_bool dk_covered(const dk_known* k, int side, const unsigned char* d, size_t n,
                   const char* msg);

void dk_put(dk_out* o, const char* s, size_t n);
void dk_puts(dk_out* o, const char* s);
/* Text, quoted, with nothing in it that starts a line of its own. */
void dk_quoted(dk_out* o, const char* p, size_t n);

#endif /* CONFIGFORGE_TESTS_FUZZ_DIFF_KNOWN_H */
