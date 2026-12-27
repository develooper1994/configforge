/*
 * cf_yamlparse.h - the built-in YAML parser's interface to yaml.c (D-69).
 * Internal: no function here is exported, and a program has no use for it.
 *
 * The parser reads YAML 1.2 (yaml.org/spec/1.2.2) and calls back with
 * events: a node - a mapping or a sequence opening, a scalar, or the end
 * of a collection - with its tag resolved and its anchor; an alias; the
 * start of a document; the end of the stream. What a node means to a
 * configuration, and anchors' replay, are yaml.c's, as they are for
 * libfyaml's and libyaml's events.
 */

#ifndef CONFIGFORGE_CF_YAMLPARSE_H
#define CONFIGFORGE_CF_YAMLPARSE_H

#include "configforge/cf_serialize.h"

/* Which parser reads YAML (D-62, D-69): the build defines one of these for
   libfyaml or libyaml; with neither, the built-in one does. */
#ifndef CF_YAML_LIBFYAML
#define CF_YAML_LIBFYAML 0
#endif
#ifndef CF_YAML_LIBYAML
#define CF_YAML_LIBYAML 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

enum { CF_YP_MAP, CF_YP_SEQ, CF_YP_SCALAR, CF_YP_END };

#define CF_YP_NOWHERE ((size_t)-1)

typedef struct cf_yp_node {
    int         kind;
    const char* text; /* a scalar's value, decoded; lives until the call returns */
    size_t      n;
    const char* tag; /* resolved: NULL for none, "!" for the non-specific one */
    cf_bool     plain;
    int         style;  /* ':' plain, a quote, '|' or '>' block, '[' or '{' flow */
    const char* anchor; /* in the document, or NULL */
    size_t      alen;
    unsigned    line; /* 1-based */
    unsigned    col;  /* 1-based */
    size_t      off;  /* the byte offset of the node, from 0 */
    /* For an editor (F-3f): the node's own first byte, past its tag and its
       anchor, and the byte after it: a scalar's, or a collection's at
       CF_YP_END, where it is in brackets. Both are where the value would go for
       an empty one: after its ':' or '-' and its properties, or CF_YP_NOWHERE
       when it has no such sign. */
    size_t tok;
    size_t to;
} cf_yp_node;

/* A mapping's entry that is one plain word each side, on one line: "port: 80". */
typedef struct cf_yp_pair {
    const char* key; /* in the document: no NUL behind it */
    size_t      nkey;
    const char* val; /* with a NUL; lives until the call returns */
    size_t      nval;
    unsigned    line; /* 1-based */
    unsigned    ckey; /* the column of each, 1-based */
    unsigned    cval;
    size_t      okey; /* and the byte offset, from 0 */
    size_t      oval;
} cf_yp_pair;

typedef struct cf_yp_events {
    void* ctx;
    cf_bool (*document)(void* ctx, unsigned line, unsigned col);
    cf_bool (*node)(void* ctx, const cf_yp_node* n);
    cf_bool (*alias)(void* ctx, const char* name, size_t n, unsigned line,
                     unsigned col);
    cf_bool (*stream_end)(void* ctx, unsigned line, unsigned col);
    /* Room the parser keeps until it returns: a scalar's decoded text.
       NULL when there is none to lend. */
    void* (*work)(void* ctx, size_t n);
    /* Such an entry in place of the two nodes that it is, or NULL to be given those. */
    cf_bool (*pair)(void* ctx, const cf_yp_pair* e);
} cf_yp_events;

/* Reads the whole document. False with `err` set - "file:line:col: what"
   - at the first thing that is not YAML, or when a callback refuses. */
cf_bool cf_yaml_parse(const cf_blob* in, const char* file, const cf_yp_events* ev,
                      cf_error* err);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_YAMLPARSE_H */
