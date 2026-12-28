/*
 * schema.c - a document read by its compiled schema: --schema, --message,
 * --unknown and --extensions, and what --as means beside them (X-27, D-275; X-29,
 * D-282).
 */

#include "codec.h"

#include <configforge/cf_dom.h>

#include <stdio.h>
#include <string.h>

#include "../say.h"

typedef struct sc_kind {
    const char* name; /* the codec's, and what --as is given */
    int         kind;
} sc_kind;

static const sc_kind sc_kinds[] = {{"protobuf", CF_SCHEMA_PROTOBUF},
                                   {"thrift-binary", CF_SCHEMA_THRIFT_BINARY},
                                   {"thrift-compact", CF_SCHEMA_THRIFT_COMPACT},
                                   {"flatbuffers", CF_SCHEMA_FLATBUFFERS},
                                   {"capnp", CF_SCHEMA_CAPNP},
                                   {"capnp-packed", CF_SCHEMA_CAPNP_PACKED}};

cf_bool codec_schema_flag(codec_schema* s, const char* arg) {
    if (strcmp(arg, "--extensions") != 0) {
        return CF_FALSE;
    }
    s->extensions = CF_TRUE;
    return CF_TRUE;
}

int codec_depth(const char* option, const char* next, size_t* out) {
    const size_t most = (size_t)CF_MAX_DEPTH;
    size_t       n    = 0u;
    const char*  p;

    if (next == NULL || *out != 0u) {
        return -1;
    }
    for (p = next; *p >= '0' && *p <= '9' && n <= most; ++p) {
        n = n * 10u + (size_t)(*p - '0');
    }
    if (p == next || *p != '\0' || n == 0u || n > most) {
        fprintf(stderr,
                "codec: %s takes 1 to %u; a build with -DCF_MAX_DEPTH=<n> "
                "reads deeper\n",
                option, (unsigned)most);
        return -1;
    }
    *out = n;
    return 1;
}

cf_bool codec_within(size_t depth, const cf_codec* c, const cf_blob* blob,
                     cf_error* err) {
    cf_dom* dom;

    if (depth == 0u) {
        return CF_TRUE;
    }
    dom = cf_dom_read_within(c, blob, depth, NULL, err);
    cf_dom_free(dom);
    /* Any other fault is the command's to say; a build with no tree cannot tell. */
    return (dom != NULL ||
            (err->reason != CF_REASON_DEPTH && err->code != CF_E_CAPABILITY))
               ? CF_TRUE
               : CF_FALSE;
}

int codec_schema_option(codec_schema* s, const char* arg, const char* next) {
    const char** slot;

    if (strcmp(arg, "--max-depth") == 0) {
        return codec_depth(arg, next, &s->depth);
    }

    if (strcmp(arg, "--schema") == 0) {
        slot = &s->path;
    } else if (strcmp(arg, "--message") == 0) {
        slot = &s->message;
    } else if (strcmp(arg, "--unknown") == 0) {
        slot = &s->unknown;
    } else {
        return 0;
    }
    if (next == NULL || *slot != NULL) {
        return -1;
    }
    /* Standard input may be the document. */
    if (slot == &s->path && strcmp(next, "-") == 0) {
        return -1;
    }
    if (slot == &s->unknown && strcmp(next, "refuse") != 0 &&
        strcmp(next, "skip") != 0) {
        return -1;
    }
    *slot = next;
    return 1;
}

cf_bool codec_schema_whole(const codec_schema* s, const char* as) {
    if (s->extensions && (as == NULL || strcmp(as, "protobuf") != 0)) {
        return CF_FALSE;
    }
    if (s->path == NULL) {
        return (!s->extensions && s->message == NULL && s->unknown == NULL) ? CF_TRUE
                                                                            : CF_FALSE;
    }
    return (s->message != NULL && as != NULL) ? CF_TRUE : CF_FALSE;
}

int codec_schema_open(codec_schema* s, const char* as, cf_arena* ar,
                      const cf_codec** out) {
    static const cf_codec_schema none = CF_CODEC_SCHEMA_INIT;
    cf_error                     err  = CF_ERROR_INIT;
    cf_blob                      bytes;
    size_t                       i = 0;

    while (i < sizeof sc_kinds / sizeof sc_kinds[0] &&
           strcmp(as, sc_kinds[i].name) != 0) {
        ++i;
    }
    if (i >= sizeof sc_kinds / sizeof sc_kinds[0]) {
        fprintf(stderr, "codec: no schema format '%s'; there are: ", as);
        for (i = 0; i < sizeof sc_kinds / sizeof sc_kinds[0]; ++i) {
            fprintf(stderr, "%s%s", (i == 0u) ? "" : ", ", sc_kinds[i].name);
        }
        fputc('\n', stderr);
        return 2;
    }
    if (!cf_blob_file(&bytes, ar, s->path, &err)) {
        fprintf(stderr, "codec: cannot read %s\n", s->path);
        return 2;
    }
    s->by         = none;
    s->by.kind    = sc_kinds[i].kind;
    s->by.name    = sc_kinds[i].name;
    s->by.bytes   = bytes.p;
    s->by.n       = bytes.n;
    s->by.message = s->message;
    if (s->unknown != NULL && strcmp(s->unknown, "skip") == 0) {
        s->by.unknown = CF_SCHEMA_UNKNOWN_SKIP;
    }
    if (s->extensions) {
        s->by.extend = CF_SCHEMA_EXTEND_READ;
    }
    if (!cf_schema_codec(&s->codec, &s->by, &err)) {
        fputs("codec: ", stderr);
        tool_line(stderr, err.message);
        return 2;
    }
    *out = &s->codec;
    return 0;
}
