/*
 * codec.c - the codec registry. C89.
 *
 * The table is static const, so it is not mutable global state: a
 * build's format set is fixed when the build is, which is the whole
 * point of the compile-time options.
 */

#include "doc_sink_internal.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_encoding.h"
#include "codecs_internal.h"
#include "bson_internal.h"
#include "braces_internal.h"
#include "cbor_internal.h"
#include "csv_internal.h"
#include "ini_internal.h"
#include "properties_internal.h"
#include "json_internal.h"
#include "kdl_internal.h"
#include "msgpack_internal.h"
#include "plist_internal.h"
#include "ion_internal.h"
#include "bencode_internal.h"
#include "smile_internal.h"
#include "toml_internal.h"
#include "ubjson_internal.h"
#include "xml_internal.h"
#include "yaml_internal.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"

#include <stddef.h>
#include <string.h>

static const cf_codec* const cf_codecs[] = {
#if CF_WITH_INI
    &cf_codec_ini,
#endif
#if CF_WITH_JSON
    &cf_codec_json,
    &cf_codec_json5,
#endif
#if CF_WITH_TOML
    &cf_codec_toml,
#endif
#if CF_WITH_YAML
    &cf_codec_yaml,
#endif
#if CF_WITH_XML
    &cf_codec_xml,
#endif
#if CF_WITH_PROPERTIES
    &cf_codec_properties,
#endif
#if CF_WITH_CSV
    &cf_codec_csv,
    &cf_codec_tsv,
#endif
#if CF_WITH_JSONL
    &cf_codec_jsonl,
#endif
#if CF_WITH_CBOR
    &cf_codec_cbor,
#endif
#if CF_WITH_MSGPACK
    &cf_codec_msgpack,
#endif
#if CF_WITH_BSON
    &cf_codec_bson,
#endif
#if CF_WITH_UBJSON
    &cf_codec_ubjson,
#endif
#if CF_WITH_SMILE
    &cf_codec_smile,
#endif
#if CF_WITH_ION
    &cf_codec_ion,
#endif
#if CF_WITH_BENCODE
    &cf_codec_bencode,
#endif
#if CF_WITH_AVRO
    &cf_codec_avro,
#endif
#if CF_WITH_HCL
    &cf_codec_hcl,
#endif
#if CF_WITH_HOCON
    &cf_codec_hocon,
#endif
#if CF_WITH_HTML
    &cf_codec_html,
#endif
#if CF_WITH_KDL
    &cf_codec_kdl,
#endif
#if CF_WITH_PLIST
    &cf_codec_plist,
    &cf_codec_bplist,
#endif
    NULL};

size_t cf_codec_count(void) {
    size_t n = 0;
    while (cf_codecs[n] != NULL) {
        ++n;
    }
    return n;
}

const cf_codec* cf_codec_at(size_t i) {
    return (i < cf_codec_count()) ? cf_codecs[i] : NULL;
}

size_t cf_codec_select(unsigned all_of, unsigned none_of, const cf_codec** out,
                       size_t cap) {
    size_t i;
    size_t n = 0;

    for (i = 0; cf_codecs[i] != NULL; ++i) {
        unsigned caps = cf_codecs[i]->caps;
        if (((caps & all_of) != all_of) || ((caps & none_of) != 0u)) {
            continue;
        }
        if ((out != NULL) && (n < cap)) {
            out[n] = cf_codecs[i];
        }
        ++n;
    }
    return n;
}

/* Appends `t` to buf[*len..cap) as far as it fits, and counts all of it
   in *len, which is the length snprintf would report. */
static void kind_add(char* buf, size_t cap, size_t* len, const char* t) {
    size_t n = strlen(t);

    if ((buf != NULL) && (*len < cap)) {
        size_t room = cap - *len;
        (void)memcpy(buf + *len, t, (n < room) ? n : room);
    }
    *len += n;
}

size_t cf_codec_kind(const cf_codec* c, char* buf, size_t cap) {
    const char* arrays;
    const char* io;
    size_t      len = 0;

    if (c == NULL) {
        if ((buf != NULL) && (cap > 0u)) {
            buf[0] = '\0';
        }
        return 0;
    }
    if ((c->caps & CF_CODEC_ARRAYS) != 0u) {
        arrays = "arrays";
    } else if ((c->caps & CF_CODEC_SCALAR_ARRAYS) != 0u) {
        arrays = "arrays of values";
    } else {
        arrays = "no arrays";
    }
    if ((c->caps & CF_CODEC_READ) != 0u) {
        io = ((c->caps & CF_CODEC_WRITE) != 0u) ? "read and written" : "read";
    } else {
        io =
            ((c->caps & CF_CODEC_WRITE) != 0u) ? "written" : "neither read nor written";
    }
    kind_add(buf, cap, &len, ((c->caps & CF_CODEC_BINARY) != 0u) ? "binary" : "text");
    kind_add(buf, cap, &len,
             ((c->caps & CF_CODEC_SCHEMA) != 0u) ? ", schema-bound"
                                                 : ", self-describing");
    kind_add(buf, cap, &len,
             ((c->caps & CF_CODEC_TYPED) != 0u) ? ", typed" : ", untyped");
    kind_add(buf, cap, &len, ", ");
    kind_add(buf, cap, &len, arrays);
    kind_add(buf, cap, &len, ", ");
    kind_add(buf, cap, &len, io);
    if ((buf != NULL) && (cap > 0u)) {
        buf[(len < cap) ? len : (cap - 1u)] = '\0';
    }
    return len;
}

/* Whether the two names are one, ASCII letters of either case alike. Most differ in the
   first byte, and a program with small documents asks once for each. */
static cf_bool name_is(const char* a, const char* b) {
    while ((*a != '\0') &&
           (cf_to_lower((unsigned char)*a) == cf_to_lower((unsigned char)*b))) {
        ++a;
        ++b;
    }
    return ((*a == '\0') && (*b == '\0')) ? CF_TRUE : CF_FALSE;
}

const cf_codec* cf_codec_by_name(const char* name) {
    size_t i;

    if (name == NULL) {
        return NULL;
    }
    for (i = 0; cf_codecs[i] != NULL; ++i) {
        if (name_is(name, cf_codecs[i]->name) != CF_FALSE) {
            return cf_codecs[i];
        }
    }
    return NULL;
}

/* ------------------------------------------------------------------ *
 * Extensions
 *
 * The extension is the first thing that names a format, with an explicit
 * override available per source. The content decides only when the name
 * gives none, and then by reading, never by a guess at a few bytes (D-73,
 * detect.c): a guess fails in the most confusing possible way the first
 * time a file is renamed.
 * ------------------------------------------------------------------ */

static const char* path_ext(const char* path) {
    const char* dot = NULL;
    size_t      i;

    if (path == NULL) {
        return NULL;
    }
    for (i = 0; path[i] != '\0'; ++i) {
        if ((path[i] == '/') || (path[i] == '\\')) {
            dot = NULL;
        } else if (path[i] == '.') {
            dot = path + i;
        } else {
            /* every other case needs nothing */
        }
    }
    return dot;
}

static cf_bool ext_matches(const char* list, const char* ext) {
    const char* p    = list;
    size_t      elen = strlen(ext);

    while (*p != '\0') {
        const char* semi = strchr(p, ';');
        size_t      n    = (semi != NULL) ? (size_t)(semi - p) : strlen(p);
        if ((n == elen) && (cf_cmp_ascii_ci(p, n, ext, elen) == 0)) {
            return CF_TRUE;
        }
        if (semi == NULL) {
            break;
        }
        p = semi + 1;
    }
    return CF_FALSE;
}

const cf_codec* cf_codec_by_path(const char* path) {
    const char* ext = path_ext(path);
    size_t      i;

    if (ext == NULL) {
        return NULL;
    }
    for (i = 0; cf_codecs[i] != NULL; ++i) {
        if (ext_matches(cf_codecs[i]->extensions, ext) != CF_FALSE) {
            return cf_codecs[i];
        }
    }
    return NULL;
}

const cf_codec* cf_codec_among(const cf_codec* const* list, size_t n, const char* name,
                               const char* path) {
    const char* ext = (name == NULL) ? path_ext(path) : NULL;
    size_t      i;

    for (i = 0; (list != NULL) && (i < n); ++i) {
        const cf_codec* c = list[i];
        if (name != NULL) {
            if (name_is(name, c->name) != CF_FALSE) {
                return c;
            }
        } else if ((ext != NULL) && (c->extensions != NULL) &&
                   ext_matches(c->extensions, ext)) {
            return c;
        } else {
            /* every other case needs nothing */
        }
    }
    return NULL;
}

/* ------------------------------------------------------------------ *
 * Reading through a codec (D-92)
 * ------------------------------------------------------------------ */

#define CODEC_SIZE_1_0                                                                 \
    offsetof(cf_codec, decode_self) /* where 1.0's cf_codec ended (D-51) */

/* Whether the codec has decode_self: compiled with it, and set. A codec
   from before 1.5 is not read past its own size. */
static cf_bool codec_has_self(const cf_codec* c) {
    if (c->size < offsetof(cf_codec, data) + sizeof(c->data)) {
        return CF_FALSE;
    }
    return (c->decode_self != NULL) ? CF_TRUE : CF_FALSE;
}

cf_bool cfi_codec_has_tree(const cf_codec* c) {
    if (c->size < (offsetof(cf_codec, encode_tree) + sizeof(c->encode_tree))) {
        return CF_FALSE;
    }
    return (c->encode_tree != NULL) ? CF_TRUE : CF_FALSE;
}

cf_bool cf_codec_can_read(const cf_codec* c) {
    if ((c == NULL) || (c->size < CODEC_SIZE_1_0) ||
        ((c->caps & CF_CODEC_READ) == 0u)) {
        return CF_FALSE;
    }
    return ((c->decode != NULL) || codec_has_self(c)) ? CF_TRUE : CF_FALSE;
}

cf_bool cfi_codec_decode_raw(const cf_codec* c, const cf_blob* in,
                             const cf_doc_sink* out, cf_error* err) {
    if ((c != NULL) && (c->size >= CODEC_SIZE_1_0)) {
        if (codec_has_self(c) != CF_FALSE) {
            return c->decode_self(c, in, out, err);
        }
        if (c->decode != NULL) {
            return c->decode(in, out, err);
        }
    }
    return cf_error_set(err, CF_E_CAPABILITY, NULL, (c != NULL) ? c->name : NULL,
                        "format '%s' can be written but not read",
                        ((c != NULL) && (c->name != NULL)) ? c->name : "");
}

/* ------------------------------------------------------------------ *
 * A limit of depth a program says (D-330, D-331)
 *
 * The room of the readers and the writers is made for CF_MAX_DEPTH levels.
 * Where a number is said, one sink stands in front of another: the events
 * pass through and the levels are counted, so that no format has to know how
 * many are allowed. A number past the build's is also passed on, and the
 * readers that can, take room for it. A reader is held by it (cf_codec_decode)
 * and a writer (cf_dom_write_within).
 * ------------------------------------------------------------------ */

static cf_bool guard_opens(cfi_depth_guard* g) {
    if (g->depth >= g->most) {
        g->over = CF_TRUE;
        return CF_FALSE;
    }
    ++g->depth;
    return CF_TRUE;
}

static cf_bool guard_table(void* ctx, const char* name, size_t n) {
    cfi_depth_guard* const g = (cfi_depth_guard*)ctx;

    return guard_opens(g) && g->to->begin_table(g->to->ctx, name, n);
}

static cf_bool guard_array(void* ctx, const char* name, size_t n) {
    cfi_depth_guard* const g = (cfi_depth_guard*)ctx;

    return guard_opens(g) && g->to->begin_array(g->to->ctx, name, n);
}

/* The four below read the guard; their type is the sink's. */
/* cppcheck-suppress constParameterCallback */
static cf_bool guard_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                            cf_bool textual, const cf_loc* at) {
    const cfi_depth_guard* const g = (const cfi_depth_guard*)ctx;

    return g->to->scalar(g->to->ctx, name, n, v, textual, at);
}

static cf_bool guard_end(void* ctx) {
    cfi_depth_guard* const g = (cfi_depth_guard*)ctx;

    if (g->depth > 0u) {
        --g->depth;
    }
    return g->to->end(g->to->ctx);
}

/* cppcheck-suppress constParameterCallback */
static char* guard_text(void* ctx, size_t n) {
    const cfi_depth_guard* const g = (const cfi_depth_guard*)ctx;

    return g->to->reserve_text(g->to->ctx, n);
}

/* cppcheck-suppress constParameterCallback */
static void* guard_work(void* ctx, size_t n) {
    const cfi_depth_guard* const g = (const cfi_depth_guard*)ctx;

    return g->to->reserve_work(g->to->ctx, n);
}

/* cppcheck-suppress constParameterCallback */
static cf_bool guard_number(void* ctx, const char* name, size_t n, const cf_value* v,
                            const char* text, size_t len, const cf_loc* at) {
    const cfi_depth_guard* const g = (const cfi_depth_guard*)ctx;

    return g->to->number(g->to->ctx, name, n, v, text, len, at);
}

const cf_doc_sink* cfi_depth_guard_sink(cfi_depth_guard* g, const cf_doc_sink* out,
                                        size_t most) {
    g->over = CF_FALSE;
    if ((out == NULL) || (most == 0u)) {
        return out;
    }
    (void)memset(&g->sink, 0, sizeof g->sink);
    (void)memcpy(&g->sink, out,
                 (out->size < sizeof g->sink) ? out->size : sizeof g->sink);
    g->sink.size        = sizeof g->sink;
    g->sink.begin_table = guard_table;
    g->sink.begin_array = guard_array;
    g->sink.scalar      = guard_scalar;
    g->sink.end         = guard_end;
    g->sink.ctx         = g;
    if (g->sink.reserve_text != NULL) {
        g->sink.reserve_text = guard_text;
    }
    if (g->sink.reserve_work != NULL) {
        g->sink.reserve_work = guard_work;
    }
    if (g->sink.number != NULL) {
        g->sink.number = guard_number;
    }
    /* Past the build's number the reader takes room for two more than is asked,
       so that the count here is what refuses, in the same words as below it. */
    g->sink.max_depth = 0u;
    if (most > (size_t)CF_MAX_DEPTH) {
        g->sink.max_depth = (most < ((size_t)CF_DEPTH_CEILING - 2u))
                                ? (most + 2u)
                                : (size_t)CF_DEPTH_CEILING;
    }
    g->to    = out;
    g->most  = most;
    g->depth = 0u;
    return &g->sink;
}

cf_bool cfi_depth_guard_said(const cfi_depth_guard* g, cf_bool ok, const char* name,
                             cf_error* err) {
    if ((ok == CF_FALSE) && (g->over != CF_FALSE) && (err != NULL)) {
        const cf_bool  placed = (err->size >= sizeof *err) ? CF_TRUE : CF_FALSE;
        const unsigned line   = (placed != CF_FALSE) ? err->where.line : 0u;
        const unsigned column = (placed != CF_FALSE) ? err->where.col : 0u;
        const size_t   offset = (placed != CF_FALSE) ? err->offset : (size_t)-1;
        cf_loc         at;
        char           place[CF_SOURCE_MAX];

        at.file = (name != NULL) ? name : "";
        at.line = line;
        at.col  = column;
        (void)cf_loc_text(&at, place, sizeof place);
        (void)cf_error_set(err, CF_E_SOURCE, NULL, place,
                           "%s: the document nests deeper than %zu levels", place,
                           g->most);
        cf_error_place_at(err, CF_REASON_DEPTH, line, column, offset);
    }
    return ok;
}

/* The sink to read into: `out`, held to the levels it asks for; NULL, with the
   error, when they cannot be given (D-331). `out` itself may be NULL. */
static cf_bool guard_sink(cfi_depth_guard* g, const cf_doc_sink* out, const char* name,
                          cf_error* err, const cf_doc_sink** to) {
    const size_t most =
        ((out != NULL) &&
         (out->size >= (offsetof(cf_doc_sink, max_depth) + sizeof out->max_depth)))
            ? out->max_depth
            : 0u;

    if (most > (size_t)CF_DEPTH_CEILING) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, name,
                           "%s: %zu levels are asked for, and the most is %d",
                           (name != NULL) ? name : "", most, (int)CF_DEPTH_CEILING);
        cf_error_place_at(err, CF_REASON_DEPTH, 0, 0, (size_t)-1);
        return CF_FALSE;
    }
    if ((most > (size_t)CF_MAX_DEPTH) && !cfi_doc_sink_has_work(out)) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, name,
                           "%s: more than %d levels need a sink that lends "
                           "reserve_work",
                           (name != NULL) ? name : "", (int)CF_MAX_DEPTH);
        cf_error_place_at(err, CF_REASON_DEPTH, 0, 0, (size_t)-1);
        return CF_FALSE;
    }
    *to = cfi_depth_guard_sink(g, out, most);
    return CF_TRUE;
}

/* For a sink that asks for levels of its own, apart: the guard is not small, and most
   ask for none. */
static CF_NOINLINE cf_bool decode_guarded(const cf_codec* c, const cf_blob* in,
                                          const cf_doc_sink* out, cf_error* err) {
    cfi_depth_guard    g;
    const cf_doc_sink* to;

    if (!guard_sink(&g, out, (in != NULL) ? in->name : NULL, err, &to)) {
        return CF_FALSE;
    }
    return cfi_depth_guard_said(&g, cfi_codec_decode_raw(c, in, to, err),
                                (in != NULL) ? in->name : NULL, err);
}

cf_bool cf_codec_decode(const cf_codec* c, const cf_blob* in, const cf_doc_sink* out,
                        cf_error* err) {
    /* Every text codec reads UTF-8 and nothing else (D-108): XML declares
       its own encoding, and a binary format checks its text strings as it
       reads them. */
    if ((c != NULL) && (in != NULL) && (c->size >= CODEC_SIZE_1_0) &&
        ((c->caps & (CF_CODEC_BINARY | CF_CODEC_SELF_ENCODED)) == 0u) &&
        !cf_encoding_check(in->name, in->p, in->n, err)) {
        return CF_FALSE;
    }
    /* Most sinks ask for no levels of their own, and are given as they are. */
    if ((out == NULL) ||
        (out->size < (offsetof(cf_doc_sink, max_depth) + sizeof out->max_depth)) ||
        (out->max_depth == 0u)) {
        return cfi_codec_decode_raw(c, in, out, err);
    }
    return decode_guarded(c, in, out, err);
}

cf_bool cf_codec_decode_insitu(const cf_codec* c, char* buf, size_t n, const char* name,
                               const cf_doc_sink* out, cf_error* err) {
#if CF_WITH_INSITU && (CF_WITH_JSON || CF_WITH_CBOR)
    cfi_depth_guard    g;
    const cf_doc_sink* to;

    if ((c != NULL) && (buf != NULL)) {
#if CF_WITH_JSON
        if (c == &cf_codec_json) {
            /* The UTF-8 check of cf_codec_decode, before a byte is changed. */
            if (!cf_encoding_check(name, buf, n, err)) {
                return CF_FALSE;
            }
            if (!guard_sink(&g, out, name, err, &to)) {
                return CF_FALSE;
            }
            return cfi_depth_guard_said(
                &g, cfi_json_decode_insitu(buf, n, name, to, err), name, err);
        }
#endif
#if CF_WITH_CBOR
        if (c == &cf_codec_cbor) {
            if (!guard_sink(&g, out, name, err, &to)) {
                return CF_FALSE;
            }
            return cfi_depth_guard_said(
                &g, cfi_cbor_decode_insitu(buf, n, name, to, err), name, err);
        }
#endif
    }
    return cf_error_set(err, CF_E_CAPABILITY, NULL, name,
                        "in-situ reading is for JSON and CBOR; '%s' is read with "
                        "cf_codec_decode",
                        ((c != NULL) && (c->name != NULL)) ? c->name : "");
#else
    (void)c;
    (void)buf;
    (void)n;
    (void)out;
#if CF_WITH_INSITU
    return cf_error_set(err, CF_E_CAPABILITY, NULL, name,
                        "in-situ reading is for JSON and CBOR, and this build has "
                        "neither");
#else
    return cf_error_set(err, CF_E_CAPABILITY, NULL, name,
                        "in-situ reading, and this build was compiled without "
                        "CF_WITH_INSITU");
#endif
#endif
}

/* ------------------------------------------------------------------ *
 * Reading a feed (D-173)
 * ------------------------------------------------------------------ */

/* Whether the codec has decode_stream: compiled with it, and set. */
static cf_bool codec_has_stream(const cf_codec* c) {
    if (c->size < offsetof(cf_codec, decode_stream) + sizeof(c->decode_stream)) {
        return CF_FALSE;
    }
    return (c->decode_stream != NULL) ? CF_TRUE : CF_FALSE;
}

/* The piece the fallback asks a feed for: a window's worth, so that a
   feed written for a streaming reader is called as one would call it. */
#define FEED_PIECE ((size_t)CF_STREAM_WINDOW)

cf_bool cf_codec_decode_stream(const cf_codec* c, cf_feed* in, const cf_doc_sink* out,
                               cf_error* err) {
    const char* name;
    char*       buf = NULL;
    size_t      cap = 0;
    size_t      len = 0;
    cf_blob     whole;

    if ((in == NULL) || (in->size < offsetof(cf_feed, name) + sizeof in->name) ||
        (in->read == NULL)) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                            "a feed without its size or its read (cf_feed_mem, "
                            "cf_feed_file)");
    }
    name = (in->name != NULL) ? in->name : "<feed>";
    if ((c != NULL) && (c->size >= CODEC_SIZE_1_0) &&
        ((c->caps & CF_CODEC_READ) != 0u) && codec_has_stream(c)) {
        cfi_depth_guard    g;
        const cf_doc_sink* to;

        if (!guard_sink(&g, out, name, err, &to)) {
            return CF_FALSE;
        }
        return cfi_depth_guard_said(&g, c->decode_stream(c, in, to, err), name, err);
    }
    if (!cf_codec_can_read(c)) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, name,
                            "format '%s' can be written but not read",
                            ((c != NULL) && (c->name != NULL)) ? c->name : "");
    }
    if ((out == NULL) || !cfi_doc_sink_has_work(out)) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, name,
                            "this sink has no room for a whole input; give it "
                            "reserve_work");
    }
    /* Use the existing free tail before gathering another piece. Keep one
       byte past the input for the terminator a reader may want. */
    for (;;) {
        size_t got;

        if (((cap == 0u) || (len == (cap - 1u))) &&
            ((len > ((size_t)-1 - FEED_PIECE - 1u)) ||
             !cf_sink_grow(out, &buf, &cap, len, len + FEED_PIECE + 1u))) {
            return cf_error_set(err, CF_E_MEMORY, NULL, name,
                                "no room to gather '%s' whole (%zu bytes so far)", name,
                                len);
        }
        got = in->read(in->ctx, buf + len, cap - len - 1u, err);
        if (got == (size_t)-1) {
            return CF_FALSE;
        }
        if (got > (cap - len - 1u)) {
            return cf_error_set(err, CF_E_SOURCE, NULL, name,
                                "the feed '%s' returned more bytes than it was given "
                                "room for",
                                name);
        }
        if (got == 0u) {
            break;
        }
        len += got;
    }
    buf[len] = '\0';
    cf_blob_mem(&whole, buf, len, name);
    return cf_codec_decode(c, &whole, out, err);
}

/* ------------------------------------------------------------------ *
 * Formats this library knows about, compiled in or not
 *
 * A file the build cannot read has to produce an error that names the
 * option to turn on. Reporting "unknown format" for a .toml file would
 * send the reader looking for a typo that is not there.
 * ------------------------------------------------------------------ */

typedef struct cf_format_info {
    const char* format;
    const char* extensions;
    const char* option;
    unsigned    holds;     /* what the format's syntax can carry (D-109) */
    unsigned    reads;     /* the ways its reader is used (M-17) */
    size_t      max_path;  /* its reader's longest joined table path */
    size_t      max_depth; /* and deepest nesting below the document */
} cf_format_info;

#define NO_LIMIT ((size_t)-1)
/* A reader allows the document and CF_MAX_DEPTH - 1 levels inside it. */
#define DEPTH_MAX ((size_t)CF_MAX_DEPTH - 1u)

/* The values of `holds`, one line a format, from the encoders and the
   readers as they are (D-109); 0 for a format with no writer. */
#define HOLDS_SCALARS (CF_HOLDS_INT | CF_HOLDS_REAL | CF_HOLDS_BOOL)
#define HOLDS_ARRAYS                                                                   \
    (CF_HOLDS_ARRAYS | CF_HOLDS_EMPTY_ARRAY | CF_HOLDS_TABLE_ARRAYS |                  \
     CF_HOLDS_NESTED_ARRAYS)

#define HOLDS_TABLE                                                                    \
    (CF_HOLDS_ARRAYS | CF_HOLDS_TABLE_ARRAYS | CF_HOLDS_EMPTY_TABLE |                  \
     CF_HOLDS_ANY_NAME | CF_HOLDS_LINE_BREAK | CF_REFUSES_NULL)

/* Every reader gives events, and a tree is made of events. */
#define READS_WHOLE (CF_READS_EVENTS | CF_READS_DOM)
#define READS_STREAM (READS_WHOLE | CF_READS_STREAM)
#define READS_ALL (READS_STREAM | CF_READS_LAZY | CF_READS_IN_SITU)

static const cf_format_info cf_formats[] = {
    {"ini", ".ini;.cfg;.conf", "CF_WITH_INI", CF_HOLDS_ARRAYS | CF_HOLDS_NUL,
     READS_STREAM, (size_t)CF_KEY_MAX - 2u, DEPTH_MAX},
    {"json", ".json;.jsn", "CF_WITH_JSON", CF_HOLDS_ALL, READS_ALL, NO_LIMIT,
     DEPTH_MAX},
    {"json5", ".json5;.jsonc", "CF_WITH_JSON", CF_HOLDS_ALL,
     READS_STREAM | CF_READS_LAZY, NO_LIMIT, DEPTH_MAX},
    {"toml", ".toml", "CF_WITH_TOML",
     HOLDS_SCALARS | HOLDS_ARRAYS | CF_HOLDS_ANY_NAME | CF_HOLDS_EMPTY_NAME |
         CF_HOLDS_LINE_BREAK | CF_HOLDS_NUL | CF_REFUSES_NULL,
     READS_STREAM, (size_t)CF_KEY_MAX - 2u, (size_t)CF_MAX_DEPTH},
    /* XML: the leaf is an element too, so one table fewer than the others */
    {"xml", ".xml", "CF_WITH_XML",
     CF_HOLDS_ARRAYS | CF_HOLDS_TABLE_ARRAYS | CF_HOLDS_ANY_NAME | CF_HOLDS_LINE_BREAK,
     READS_WHOLE, NO_LIMIT, DEPTH_MAX - 1u},
    {"yaml", ".yaml;.yml", "CF_WITH_YAML",
     CF_HOLDS_NULL | HOLDS_ARRAYS | CF_HOLDS_EMPTY_TABLE | CF_HOLDS_ANY_NAME |
         CF_HOLDS_LINE_BREAK | CF_HOLDS_NUL,
     READS_STREAM, NO_LIMIT, DEPTH_MAX},
    {"properties", ".properties", "CF_WITH_PROPERTIES",
     CF_HOLDS_LINE_BREAK | CF_HOLDS_NUL, READS_STREAM, (size_t)CF_KEY_MAX - 2u,
     DEPTH_MAX},
    /* CSV and TSV: a list of tables, and only as "rows" at the top (csv_emit.c) */
    {"csv", ".csv", "CF_WITH_CSV", HOLDS_TABLE, READS_STREAM, NO_LIMIT, 2u},
    {"tsv", ".tsv;.tab", "CF_WITH_CSV", HOLDS_TABLE, READS_STREAM, NO_LIMIT, 2u},
    /* JSON Lines: the same list, its tables whatever JSON's are */
    {"jsonl", ".jsonl;.ndjson", "CF_WITH_JSONL", CF_HOLDS_ALL, READS_STREAM, NO_LIMIT,
     DEPTH_MAX},
    {"cbor", ".cbor", "CF_WITH_CBOR", CF_HOLDS_ALL, READS_ALL, NO_LIMIT, DEPTH_MAX},
    {"msgpack", ".msgpack;.mpk", "CF_WITH_MSGPACK", CF_HOLDS_ALL, READS_STREAM,
     NO_LIMIT, DEPTH_MAX},
    {"bson", ".bson", "CF_WITH_BSON", CF_HOLDS_ALL, READS_STREAM, NO_LIMIT, DEPTH_MAX},
    {"ubjson", ".ubj;.ubjson", "CF_WITH_UBJSON", CF_HOLDS_ALL, READS_STREAM, NO_LIMIT,
     DEPTH_MAX},
    {"smile", ".smile;.sml", "CF_WITH_SMILE", CF_HOLDS_ALL, READS_STREAM, NO_LIMIT,
     DEPTH_MAX},
    {"ion", ".ion;.10n", "CF_WITH_ION", CF_HOLDS_ALL, READS_STREAM, NO_LIMIT,
     DEPTH_MAX},
    {"bencode", ".torrent;.bencode", "CF_WITH_BENCODE",
     CF_HOLDS_INT | HOLDS_ARRAYS | CF_HOLDS_EMPTY_TABLE | CF_HOLDS_ANY_NAME |
         CF_HOLDS_EMPTY_NAME | CF_HOLDS_LINE_BREAK | CF_HOLDS_NUL,
     READS_STREAM, NO_LIMIT, DEPTH_MAX},
    {"avro", ".avro", "CF_WITH_AVRO", 0u, READS_STREAM, NO_LIMIT, DEPTH_MAX},
    {"hcl", ".hcl;.tfvars", "CF_WITH_HCL", CF_HOLDS_ALL, READS_WHOLE, NO_LIMIT,
     DEPTH_MAX},
    {"hocon", ".hocon", "CF_WITH_HOCON", CF_HOLDS_ALL, READS_WHOLE, NO_LIMIT,
     DEPTH_MAX},
    {"kdl", ".kdl", "CF_WITH_KDL",
     HOLDS_SCALARS | CF_HOLDS_NULL | CF_HOLDS_ARRAYS | CF_HOLDS_ANY_NAME |
         CF_HOLDS_EMPTY_NAME | CF_HOLDS_LINE_BREAK | CF_HOLDS_NUL,
     READS_WHOLE, NO_LIMIT, DEPTH_MAX},
    {"html", ".html;.htm", "CF_WITH_HTML", 0u, READS_WHOLE, NO_LIMIT, DEPTH_MAX},
    {"plist", ".plist", "CF_WITH_PLIST",
     HOLDS_SCALARS | HOLDS_ARRAYS | CF_HOLDS_EMPTY_TABLE | CF_HOLDS_ANY_NAME |
         CF_HOLDS_EMPTY_NAME | CF_HOLDS_LINE_BREAK | CF_REFUSES_NULL,
     READS_WHOLE, NO_LIMIT, DEPTH_MAX},
    {"bplist", ".bplist", "CF_WITH_PLIST", CF_HOLDS_ALL, READS_WHOLE, NO_LIMIT,
     DEPTH_MAX},
    {NULL, NULL, NULL, 0u, 0u, 0u, 0u}};

const char* cf_format_of_path(const char* path) {
    const char* ext = path_ext(path);
    size_t      i;

    if (ext == NULL) {
        return NULL;
    }
    for (i = 0; cf_formats[i].format != NULL; ++i) {
        if (ext_matches(cf_formats[i].extensions, ext) != CF_FALSE) {
            return cf_formats[i].format;
        }
    }
    return NULL;
}

const char* cf_format_at(size_t i) {
    size_t n = 0;

    while (cf_formats[n].format != NULL) {
        ++n;
    }
    return (i < n) ? cf_formats[i].format : NULL;
}

cf_bool cf_format_holds(const char* format, unsigned* holds) {
    size_t i;

    if ((format == NULL) || (holds == NULL)) {
        return CF_FALSE;
    }
    for (i = 0; cf_formats[i].format != NULL; ++i) {
        if (strcmp(cf_formats[i].format, format) == 0) {
            if (cf_formats[i].holds == 0u) {
                return CF_FALSE;
            }
            *holds = cf_formats[i].holds;
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

cf_bool cf_format_reads(const char* format, unsigned* reads) {
    size_t i;

    if ((format == NULL) || (reads == NULL)) {
        return CF_FALSE;
    }
    for (i = 0; cf_formats[i].format != NULL; ++i) {
        if (strcmp(cf_formats[i].format, format) == 0) {
            *reads = cf_formats[i].reads;
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

cf_bool cf_format_limits(const char* format, size_t* max_path, size_t* max_depth) {
    size_t i;

    if ((format == NULL) || (max_path == NULL) || (max_depth == NULL)) {
        return CF_FALSE;
    }
    for (i = 0; cf_formats[i].format != NULL; ++i) {
        if (strcmp(cf_formats[i].format, format) == 0) {
            *max_path  = cf_formats[i].max_path;
            *max_depth = cf_formats[i].max_depth;
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

const char* cf_format_option(const char* format) {
    size_t i;

    if (format == NULL) {
        return NULL;
    }
    for (i = 0; cf_formats[i].format != NULL; ++i) {
        if (strcmp(cf_formats[i].format, format) == 0) {
            return cf_formats[i].option;
        }
    }
    return NULL;
}

/* ------------------------------------------------------------------ *
 * Workspace for a long key (D-176)
 * ------------------------------------------------------------------ */

size_t cf_sink_key_limit(const cf_doc_sink* out) {
    if ((out != NULL) && cfi_doc_sink_has_work(out) &&
        (out->size >= offsetof(cf_doc_sink, key_limit) + sizeof out->key_limit) &&
        (out->key_limit > ((size_t)CF_KEY_MAX - 1u))) {
        return out->key_limit;
    }
    return (size_t)CF_KEY_MAX - 1u;
}

unsigned cfi_sink_numbers(const cf_doc_sink* out) {
    return ((out != NULL) &&
            (out->size >= offsetof(cf_doc_sink, numbers) + sizeof out->numbers))
               ? out->numbers
               : 0u;
}

cf_bool cf_sink_number(const cf_doc_sink* out, const char* name, size_t n,
                       const cf_value* v, const char* text, size_t len,
                       const cf_loc* at) {
    if ((out->size >= offsetof(cf_doc_sink, number) + sizeof out->number) &&
        (out->number != NULL)) {
        return out->number(out->ctx, name, n, v, text, len, at);
    }
    return out->scalar(out->ctx, name, n, v, CF_FALSE, at);
}

cf_bool cf_sink_grow(const cf_doc_sink* out, char** buf, size_t* cap, size_t keep,
                     size_t need) {
    size_t more;
    char*  block;

    if (need <= *cap) {
        return CF_TRUE;
    }
    if ((out == NULL) || !cfi_doc_sink_has_work(out)) {
        return CF_FALSE;
    }
    more = (*cap > ((size_t)-1 / 2u)) ? need : (*cap * 2u);
    if (more < need) {
        more = need;
    }
    block = (char*)out->reserve_work(out->ctx, more);
    if (block == NULL) {
        return CF_FALSE;
    }
    if (keep > 0u) {
        (void)memcpy(block, *buf, keep);
    }
    *buf = block;
    *cap = more;
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * An encoder given more levels than the build's (D-331)
 *
 * The state is the caller's and stays as large as it is: what is kept by level
 * moves into room the caller gets. Only the library's own encoders can.
 * ------------------------------------------------------------------ */

#if CF_WITH_EMIT
typedef struct deeper {
    cf_bool (*encoder)(cf_sink* out, void* state, cf_doc_sink* sink);
    size_t (*room)(size_t most); /* NULL: nothing by level, the build's limits hold */
    void (*deepen)(void* state, void* room, size_t most);
} deeper;

static const deeper* deeper_of(const cf_codec* c) {
    static const deeper list[] = {
#if CF_WITH_JSON
        {cfi_json_encoder, cfi_json_enc_room, cfi_json_enc_deepen},
#endif
#if CF_WITH_JSONL
        {cfi_jsonl_encoder, cfi_json_enc_room, cfi_jsonl_enc_deepen},
#endif
#if CF_WITH_YAML
        {cfi_yaml_encoder, cfi_yaml_enc_room, cfi_yaml_enc_deepen},
#endif
#if CF_WITH_TOML
        {cfi_toml_encoder, cfi_toml_enc_room, cfi_toml_enc_deepen},
#endif
#if CF_WITH_XML
        {cfi_xml_encoder, cfi_xml_enc_room, cfi_xml_enc_deepen},
#endif
#if CF_WITH_CBOR
        {cfi_cbor_encoder, cfi_cbor_enc_room, cfi_cbor_enc_deepen},
#endif
#if CF_WITH_MSGPACK
        {cfi_msgpack_encoder, cfi_msgpack_enc_room, cfi_msgpack_enc_deepen},
#endif
#if CF_WITH_BSON
        {cfi_bson_encoder, cfi_bson_enc_room, cfi_bson_enc_deepen},
#endif
#if CF_WITH_UBJSON
        {cfi_ubjson_encoder, cfi_ubjson_enc_room, cfi_ubjson_enc_deepen},
#endif
#if CF_WITH_SMILE
        {cfi_smile_encoder, cfi_smile_enc_room, cfi_smile_enc_deepen},
#endif
#if CF_WITH_ION
        {cfi_ion_encoder, cfi_ion_enc_room, cfi_ion_enc_deepen},
#endif
#if CF_WITH_BENCODE
        {cfi_bencode_encoder, cfi_bencode_enc_room, cfi_bencode_enc_deepen},
#endif
#if CF_WITH_INI
        {cfi_ini_encoder, NULL, NULL},
#endif
#if CF_WITH_PROPERTIES
        {cfi_properties_encoder, NULL, NULL},
#endif
#if CF_WITH_HCL
        {cfi_hcl_encoder, cfi_brace_enc_room, cfi_brace_enc_deepen},
#endif
#if CF_WITH_HOCON
        {cfi_hocon_encoder, cfi_brace_enc_room, cfi_brace_enc_deepen},
#endif
#if CF_WITH_PLIST
        {cfi_plist_encoder, cfi_plist_enc_room, cfi_plist_enc_deepen},
        {cfi_bplist_encoder, cfi_bplist_enc_room, cfi_bplist_enc_deepen},
#endif
#if CF_WITH_KDL
        {cfi_kdl_encoder, NULL, cfi_kdl_enc_deepen},
#endif
#if CF_WITH_CSV
        {cfi_csv_encoder, NULL, NULL},
        {cfi_tsv_encoder, NULL, NULL},
#endif
        {NULL, NULL, NULL}};
    size_t i;

    for (i = 0; list[i].encoder != NULL; ++i) {
        if ((c != NULL) && (c->encoder == list[i].encoder)) {
            return &list[i];
        }
    }
    return NULL;
}
#endif /* CF_WITH_EMIT */

cf_bool cf_encoder_room(const cf_codec* c, size_t depth, size_t* n) {
#if CF_WITH_EMIT
    const deeper* const d = deeper_of(c);

    /* An encoder that cannot be deepened keeps the levels it was built with. */
    if ((n != NULL) && (d != NULL) && (depth <= (size_t)CF_DEPTH_CEILING) &&
        ((depth <= (size_t)CF_MAX_DEPTH) || (d->deepen != NULL))) {
        *n =
            ((depth > (size_t)CF_MAX_DEPTH) && (d->room != NULL)) ? d->room(depth) : 0u;
        return CF_TRUE;
    }
#else
    (void)c;
    (void)depth;
#endif
    if (n != NULL) {
        *n = 0u;
    }
    return CF_FALSE;
}

cf_bool cf_encoder_deepen(const cf_codec* c, void* state, void* room, size_t n,
                          size_t depth) {
#if CF_WITH_EMIT
    const deeper* const d    = deeper_of(c);
    size_t              need = 0u;

    if (!cf_encoder_room(c, depth, &need) || (n < need) || (state == NULL) ||
        ((need != 0u) && (room == NULL))) {
        return CF_FALSE;
    }
    if ((depth > (size_t)CF_MAX_DEPTH) && (d->deepen != NULL)) {
        d->deepen(state, room, depth);
    }
    return CF_TRUE;
#else
    (void)c;
    (void)state;
    (void)room;
    (void)n;
    (void)depth;
    return CF_FALSE;
#endif
}
