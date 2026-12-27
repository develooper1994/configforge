/*
 * node_path.h - the reversible paths that name a document's nodes: `configforge
 * query`'s node view (D-246) and the scripts of SQL that `configforge codec convert`
 * writes (D-315).
 */

#ifndef CONFIGFORGE_NODE_PATH_H
#define CONFIGFORGE_NODE_PATH_H

#include <configforge/cf_serialize.h>

#include <stddef.h>

/* A path is reversible. The root is the empty string; a key is a segment
   joined to its parent by '.' (none before the first); an array's position
   is "[n]". A key that matches [A-Za-z_][A-Za-z0-9_-]* is written bare;
   any other is quoted: '"', the key with "\\" for a backslash, "\"" for a
   double quote and "\u00XX" for a byte below 0x20, every other byte as it
   is, '"'. A bare segment never holds '.', '[', ']' or '"', so a key that
   looks like structure cannot be mistaken for it. */
typedef struct q_seg {
    int         is_index; /* 1: an array's position */
    size_t      index;
    const char* key; /* the key's bytes, when not an index */
    size_t      keylen;
} q_seg;

/* One segment written after `parent_len` bytes of path (a '.' first when
   it is a key and the path is not empty). */
void q_path_put(cf_sink* out, size_t parent_len, const q_seg* seg);
/* Segments in order, written as one path. */
void q_path_write(cf_sink* out, const q_seg* segs, size_t n);
/* `path` split into at most `max` segments, the quoted keys' bytes
   decoded into `buf` (`cap` bytes). 0, or -1 when the path is not one
   q_path_write writes. */
int q_path_parse(const char* path, q_seg* segs, size_t max, size_t* n, char* buf,
                 size_t cap);

#endif
