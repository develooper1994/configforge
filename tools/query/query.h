/*
 * query.h - configforge-query (Y-43, D-246): one read-only SQL statement
 * over documents read by ConfigForge's own readers and SQLite tables.
 *
 * A document is a relation of its nodes, (path, type, value, present),
 * filled from the codec's cf_doc_sink events: no JSON in between, and no
 * document rebuilt from dotted keys. A selector names a table or array of
 * tables whose members become the rows of a relation of their own.
 */

#ifndef CONFIGFORGE_QUERY_H
#define CONFIGFORGE_QUERY_H

#include <configforge/configforge.h>

#include <stdio.h>
#include <time.h>

/* The pilot's limits (D-246: finite from the first card). Constants, not
   options: Y-44 adds flags that can only lower them. */
#define Q_MAX_SOURCE_BYTES ((size_t)16 * 1024 * 1024) /* a source's bytes */
#define Q_MAX_ROWS 100000L                            /* a source's rows */
#define Q_HEAP_LIMIT ((size_t)64 * 1024 * 1024)       /* SQLite's heap */
#define Q_STAGING_BYTES ((size_t)64 * 1024 * 1024)    /* the tool's staging */
#define Q_DECODE_BYTES ((size_t)32 * 1024 * 1024)     /* a decode's scratch */
#define Q_RESULT_ROWS 10000L                          /* rows of the result */
#define Q_RESULT_BYTES ((size_t)16 * 1024 * 1024)     /* bytes of the result */
#define Q_DEADLINE_SECONDS 10L                        /* the whole run */

/* A node's type, as the node view's `type` column spells it. */
typedef enum q_type {
    Q_TABLE,
    Q_ARRAY,
    Q_STRING,
    Q_INT,
    Q_REAL,
    Q_BOOL,
    Q_NULL,
    Q_BINARY
} q_type;

const char* q_type_name(q_type t);

/* One node of a document, in document order. */
typedef struct q_node {
    const char* path; /* reversible: see q_path_write */
    const char* key;  /* the key as the document holds it; NULL for an
                         array's element and for the root */
    size_t   keylen;  /* bytes of `key` */
    long     parent;  /* the parent's index; -1 for the root */
    q_type   type;
    cf_value value; /* a scalar's value; text in the view's arena */
} q_node;

/* A document's nodes. */
typedef struct q_view {
    cf_arena* ar;
    q_node*   rows;
    size_t    count;
    size_t    cap;
} q_view;

/* `file` read by its codec into `v`: 0, or 2 with the reason in `err`
   (the codec's own diagnostic and place, or the path of a value the view
   cannot hold as it is). The view's rows, paths, keys and texts may take
   `budget` bytes, and a view still being built when the run is
   Q_DEADLINE_SECONDS past `start` is refused. `v` is freed by q_view_free
   in either case. */
int  q_view_read(q_view* v, const char* file, size_t budget, time_t start, char* err,
                 size_t cap);
void q_view_free(q_view* v);

/* The row whose path is `path`, or -1. */
long q_view_find(const q_view* v, const char* path);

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

#endif /* CONFIGFORGE_QUERY_H */
