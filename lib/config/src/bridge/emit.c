/*
 * emit.c - writing a configuration out. C89.
 *
 * The specification restricts write support to a file ConfigForge owns
 * and rewrites in full, and that restriction is the whole design here.
 * Editing a hand-written file in place means preserving its comments,
 * its ordering and its whitespace, which is a separate problem: the
 * parser would have to keep a concrete syntax tree that every codec
 * then has to maintain, and getting it slightly wrong silently destroys
 * something a person wrote.
 *
 * What people actually need from "save settings" is an overrides file,
 * which is what git config, systemd drop-ins and sudoers.d all are.
 */

#include "format_choice.h"
#include "unpack.h"

#include "configforge/configforge.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_define.h"
#include "configforge/cf_emit.h"
#include "configforge/cf_error.h"
#include "configforge/cf_file.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_platform_file.h"
#include "configforge/cf_port.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include <stdlib.h>
#include <string.h>

#if CF_WITH_EMIT

typedef struct emit_filter {
    cf_emit_what       what;
    int                rank;
    size_t*            walk; /* where `defs` was last asked (cfi_near) */
    const cf_defset*   defs; /* NULL: no definitions, nothing is transient */
    const char* const* drop; /* keys left out, in strcmp order (F-2a)      */
    size_t             ndrop;
    /* The texts are a document's own, read and not resolved: a "${" in
       them is a reference or already "$${", and is written as it is. */
    cf_bool raw;
} emit_filter;

static int drop_order(const void* key, const void* at) {
    return strcmp((const char*)key, *(const char* const*)at);
}

static cf_bool keep(const void* ctx, const cf_entry* e) {
    const emit_filter* f = (const emit_filter*)ctx;

    if (e->selected == NULL) {
        return CF_FALSE;
    }
    if (f->ndrop != 0 && bsearch(e->key, (const void*)f->drop, f->ndrop,
                                 sizeof *f->drop, drop_order) != NULL) {
        return CF_FALSE;
    }
    /* A command is never written out. --cf.explain asks a question; a
       file that records it would ask the question again on every run
       that reads the file. */
    if (f->defs != NULL) {
        const cf_def* d = cfi_defset_near(f->defs, e->key, e->keylen, f->walk);
        if (d != NULL && (d->flags & CF_TRANSIENT) != 0) {
            return CF_FALSE;
        }
    }
    switch (f->what) {
    case CF_EMIT_ALL:
        return CF_TRUE;
    case CF_EMIT_CONFIGURED:
        /* Not "differs from the default value" but "did not come from
           the defaults source". The distinction shows up when someone
           sets a value that happens to equal the default: comparing
           values would drop it and let a later release move it, while
           provenance keeps the intent that was expressed. This library
           is about provenance, so it keeps the intent. */
        return (e->selected->source != CF_RANK_DEFAULT) ? CF_TRUE : CF_FALSE;
    case CF_EMIT_FROM_RANK:
        return (e->selected->source == f->rank) ? CF_TRUE : CF_FALSE;
    }
    return CF_FALSE;
}

/* A sink that writes nothing and notes whether it was given an array.
   Asked before encoding rather than discovered during it, because a
   codec that meets an array it cannot write has already emitted half a
   document.

   It is the same walk with the same filter as the real one, so "has an
   array" means exactly "would write one". Looking for a key called
   `count` took a table with a retry count for an array, and an array
   that was not going to be written for one that was. */
typedef struct emit_probe {
    cf_bool array; /* an array would be written                       */
    /* and one of them is more than a list of values - it holds a table
       or an array, or nothing - which CF_CODEC_SCALAR_ARRAYS cannot
       write: INI's name[] lines have no form for any of the three */
    cf_bool        beyond_values;
    int            depth;
    int            arrays; /* arrays open around the current place */
    int            cap;    /* the levels kind and items hold */
    unsigned char* kind;   /* own_kind, or a block for the deeper levels */
    unsigned char* items;  /* an array's elements so far, 0 or 1 */
    unsigned char  own_kind[CF_MAX_DEPTH + 2];
    unsigned char  own_items[CF_MAX_DEPTH + 2];
} emit_probe;

static cf_bool probe_open(emit_probe* p, unsigned char kind) {
    if (p->depth >= p->cap) {
        return CF_FALSE;
    }
    if (p->arrays > 0) {
        p->beyond_values = CF_TRUE; /* a table or an array in an array */
    }
    p->items[p->depth]  = 0;
    p->kind[p->depth++] = kind;
    if (kind == 'a') {
        p->array = CF_TRUE;
        ++p->arrays;
    }
    return CF_TRUE;
}

static cf_bool probe_table(void* ctx, const char* name, size_t n) {
    (void)name;
    (void)n;
    return probe_open((emit_probe*)ctx, 't');
}

static cf_bool probe_array(void* ctx, const char* name, size_t n) {
    (void)name;
    (void)n;
    return probe_open((emit_probe*)ctx, 'a');
}

static cf_bool probe_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                            cf_bool textual, const cf_loc* at) {
    emit_probe* p = (emit_probe*)ctx;
    (void)name;
    (void)n;
    (void)v;
    (void)textual;
    (void)at;
    if (p->depth > 0) {
        p->items[p->depth - 1] = 1;
    }
    return CF_TRUE;
}

static cf_bool probe_end(void* ctx) {
    emit_probe* p = (emit_probe*)ctx;
    if (p->depth <= 0) {
        return CF_TRUE;
    }
    --p->depth;
    if (p->kind[p->depth] == 'a') {
        --p->arrays;
        if (p->items[p->depth] == 0) {
            p->beyond_values = CF_TRUE; /* an empty array */
        }
    }
    return CF_TRUE;
}

/* Both the probe and the encoding pass use the same document shape. */
static cf_bool emit_document(const cf_keyspace* ks, const cf_doc_sink* sink,
                             const emit_filter* f, cf_bool xml, cf_error* err) {
    return cfi_doc_emit_how(
        ks, sink, keep, f,
        (f->raw ? CFI_EMIT_OVERRIDES : 0u) | (xml ? CFI_EMIT_XML : 0u), err);
}

/* Room for what is kept past the build's levels (D-331), from the allocator of
   the key space's arena; NULL when it gives none. *room is freed by the caller. */
static void* emit_room(const cf_keyspace* ks, cf_arena** room, size_t n) {
    if (*room == NULL) {
        *room = cf_arena_new(cf_arena_allocator(ks->arena), 0);
    }
    return (*room != NULL) ? cf_arena_calloc(*room, n) : NULL;
}

/* The encoder behind `state`, given room for the levels past the build's that are
   to be written. */
static cf_bool emit_deepen(const cf_keyspace* ks, const cf_codec* codec, void* state,
                           cf_arena** room, const char* format, cf_error* err) {
    const size_t most  = (size_t)cfi_doc_write_depth(ks);
    size_t       bytes = 0u;
    void*        block = NULL;

    if (most <= (size_t)CF_MAX_DEPTH) {
        return CF_TRUE;
    }
    if (!cfi_encoder_room(codec, most, &bytes)) {
        return CF_TRUE; /* it keeps its own levels, and refuses what is past them */
    }
    if (bytes != 0u) {
        block = emit_room(ks, room, bytes);
        if (block == NULL) {
            return cf_error_set(err, CF_E_MEMORY, NULL, format,
                                "no memory for the '%s' encoder's levels", format);
        }
    }
    return cfi_encoder_deepen(codec, state, block, bytes, most)
               ? CF_TRUE
               : cf_error_set(err, CF_E_CAPABILITY, NULL, format,
                              "the '%s' encoder cannot write %zu levels", format, most);
}

/* CF_FALSE when the walk itself failed; `err` says why. */
static cf_bool find_array(const cf_keyspace* ks, const emit_filter* f,
                          emit_probe* found, cf_arena** room, cf_error* err) {
    cf_doc_sink probe;
    const int   most = cfi_doc_write_depth(ks);

    memset(found, 0, sizeof *found);
    found->cap   = (int)sizeof found->own_kind;
    found->kind  = found->own_kind;
    found->items = found->own_items;
    if (most > CF_MAX_DEPTH) {
        found->cap   = most + 2;
        found->kind  = (unsigned char*)emit_room(ks, room, (size_t)found->cap);
        found->items = (unsigned char*)emit_room(ks, room, (size_t)found->cap);
        if ((found->kind == NULL) || (found->items == NULL)) {
            return cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no memory for %d levels",
                                most);
        }
    }
    memset(&probe, 0, sizeof probe);
    probe.size        = sizeof probe;
    probe.begin_table = probe_table;
    probe.begin_array = probe_array;
    probe.scalar      = probe_scalar;
    probe.end         = probe_end;
    probe.ctx         = found;
    return emit_document(ks, &probe, f, CF_FALSE, err);
}

typedef struct emit_literals {
    cf_doc_sink* encoded;
    cf_sink*     out;
    /* A binary encoder (CF_CODEC_BINARY) doubles each ${ itself, as it writes the
       text's length, and XML's does, whose attributes go before what is written,
       and HCL's, where a ${ has an escape of its own: nothing is done after them. */
    cf_bool doubles;
    cf_bool raw; /* emit_filter's: nothing is doubled */
} emit_literals;

static cf_bool literal_table(void* ctx, const char* name, size_t n) {
    cf_doc_sink* encoded = ((emit_literals*)ctx)->encoded;
    return encoded->begin_table(encoded->ctx, name, n);
}

static cf_bool literal_array(void* ctx, const char* name, size_t n) {
    cf_doc_sink* encoded = ((emit_literals*)ctx)->encoded;
    return encoded->begin_array(encoded->ctx, name, n);
}

static cf_bool literal_end(void* ctx) {
    cf_doc_sink* encoded = ((emit_literals*)ctx)->encoded;
    return encoded->end(encoded->ctx);
}

/* Each of the other writers leaves ${ intact. Keys cannot contain $, so
   only the scalar's text needs escaping. Work backwards over stored
   bytes, not the measured length: even a truncated output must be the
   prefix of the full escaped document, without allocating a copy. */
static void escape_written(cf_sink* out, size_t from) {
    size_t limit, end;

    if (out->buf == NULL || out->cap == 0) {
        return;
    }
    limit = out->cap - 1;
    end   = out->len < limit ? out->len : limit;
    if (from >= end) {
        return;
    }
    cf_text_ref_widen(out->buf, from, end, limit);
}

static cf_bool literal_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                              cf_bool textual, const cf_loc* at) {
    emit_literals* literals = (emit_literals*)ctx;
    cf_doc_sink*   encoded  = literals->encoded;
    cf_sink*       out      = literals->out;
    size_t         from     = out->len;
    size_t         extra    = 0;

    if (!encoded->scalar(encoded->ctx, name, n, v, textual, at)) {
        return CF_FALSE;
    }
    if (literals->doubles || literals->raw) {
        return CF_TRUE;
    }
    if (v->type == CF_TYPE_TEXT) {
        extra = cf_text_ref_count(v->u.t.p, v->u.t.n);
    }
    if (extra > (size_t)-1 - out->len) {
        return CF_FALSE;
    }
    if (extra != 0) {
        escape_written(out, from);
        out->len += extra;
    }
    return CF_TRUE;
}

/* The keys of `ks` that `f` keeps, through `codec`, into `buf`: what
   cf_emit does once it has the codec, and what an overrides file writes
   (cfi_emit_keyspace). `format` names the codec in a refusal. */
static size_t emit_run_in(const cf_keyspace* ks, const cf_codec* codec,
                          const char* format, const emit_filter* f, char* buf,
                          size_t cap, cf_arena** room, cf_error* err) {
    cf_doc_sink   sink;
    cf_doc_sink   literal_sink;
    emit_literals literals;
    cf_sink       out;
    cf_bool       xml;
    /* The encoder's state, on the stack: CF_ENCODER_STATE_MAX, which
       follows the limits as the encoders' state does, and which each
       built-in encoder is asserted at compile time to fit. The check
       below is for a codec that does not. Aligned through the union
       because a char array is not aligned for a struct; a binary
       encoder's state begins with the head, which is named here so that
       its flags are set without a cast. */
    union {
        cf_i64          align;
        cf_encoder_head head;
        char            b[CF_ENCODER_STATE_MAX];
    } state;

    if ((codec->caps & CF_CODEC_WRITE) == 0) {
        cf_error_set(err, CF_E_CAPABILITY, NULL, format,
                     "format '%s' can be read but not written", format);
        return 0;
    }
    if (codec->encoder == NULL) {
        cf_error_set(err, CF_E_CAPABILITY, NULL, format,
                     "format '%s' is written from a whole document, by cf_dom_write, "
                     "and not from a configuration",
                     format);
        return 0;
    }
    if (codec == cf_codec_by_name("csv") || codec == cf_codec_by_name("tsv") ||
        codec == cf_codec_by_name("jsonl")) {
        cf_error_set(err, CF_E_CAPABILITY, NULL, format,
                     "'%s' holds one list of tables and no configuration; write "
                     "another format, or a document tree with cf_dom_write",
                     format);
        return 0;
    }
    if ((codec->caps & CF_CODEC_ARRAYS) == 0) {
        emit_probe probe;

        if (!find_array(ks, f, &probe, room, err)) {
            return 0;
        }
        /* The promise the encoders make: the caller checks before
           encoding. Discovering it halfway through would leave a
           truncated file that looks like a complete one. */
        if (probe.array && (codec->caps & CF_CODEC_SCALAR_ARRAYS) == 0) {
            cf_error_set(err, CF_E_CAPABILITY, NULL, format,
                         "this configuration has an array and '%s' has no syntax "
                         "for one; use a format that does",
                         format);
            return 0;
        }
        if (probe.beyond_values) {
            cf_error_set(err, CF_E_CAPABILITY, NULL, format,
                         "this configuration has an array of tables or of arrays, "
                         "or an empty one, and '%s' writes arrays of values only; "
                         "use a format that does",
                         format);
            return 0;
        }
    }
    if (codec->encoder_state_size > sizeof state.b) {
        cf_error_set(err, CF_E_MEMORY, NULL, format, "no room for the '%s' encoder",
                     format);
        return 0;
    }

    cf_sink_init(&out, buf, cap);
    if (!codec->encoder(&out, state.b, &sink)) {
        cf_error_set(err, CF_E_MEMORY, NULL, format, "encoder refused");
        return 0;
    }
    if (!emit_deepen(ks, codec, state.b, room, format, err)) {
        return 0;
    }
    xml              = (codec == cf_codec_by_name("xml")) ? CF_TRUE : CF_FALSE;
    literals.doubles = (xml || codec == cf_codec_by_name("hcl") ||
                        (codec->caps & CF_CODEC_BINARY) != 0)
                           ? CF_TRUE
                           : CF_FALSE;
    literals.raw     = f->raw;
    if (f->raw &&
        (codec == cf_codec_by_name("yaml") || codec == cf_codec_by_name("toml") ||
         codec == cf_codec_by_name("json5"))) {
        state.head.flags |= CFI_ENCODE_TEXT_WRITEBACK;
    } else if (literals.doubles && !f->raw) {
        state.head.flags |= CF_ENCODE_ESCAPE_REFS;
    }
    if (codec == cf_codec_by_name("toml") &&
        cfi_ks_key_limit(ks) > (size_t)CF_KEY_MAX - 1u) {
        state.head.flags |= CFI_ENCODE_LONG_KEYS;
    }
    literals.encoded = &sink;
    literals.out     = &out;
    memset(&literal_sink, 0, sizeof literal_sink);
    literal_sink.size        = sizeof literal_sink;
    literal_sink.begin_table = literal_table;
    literal_sink.begin_array = literal_array;
    literal_sink.scalar      = literal_scalar;
    literal_sink.end         = literal_end;
    literal_sink.ctx         = &literals;
    if (!emit_document(ks, &literal_sink, f, xml, err)) {
        /* The walk may have written part of the document before it failed,
           and half a file reads as a whole one to anything that looks no
           further than the buffer. */
        if (buf != NULL && cap > 0) {
            buf[0] = '\0';
        }
        return 0;
    }
    cf_sink_terminate(&out);
    return out.len;
}

static size_t emit_run(const cf_keyspace* ks, const cf_codec* codec, const char* format,
                       const emit_filter* f, char* buf, size_t cap, cf_error* err) {
    cf_arena*    room = NULL;
    const size_t n    = emit_run_in(ks, codec, format, f, buf, cap, &room, err);

    cf_arena_free(room);
    return n;
}

size_t cf_emit(const cf_config* c, const char* format, cf_emit_what what, int rank,
               char* buf, size_t cap, cf_error* err) {
    const cf_codec* codec;
    emit_filter     f;
    size_t          walk = 0;

    if (buf != NULL && cap > 0) {
        buf[0] = '\0';
    }
    if (c == NULL) {
        cf_error_set(err, CF_E_SOURCE, NULL, NULL, "nothing to write");
        return 0;
    }

    codec = cf_config_codec(c, format);
    if (codec == NULL) {
        const char* option = cf_format_option(format);
        if (option != NULL) {
            cf_error_set(err, CF_E_CAPABILITY, NULL, format,
                         "format '%s' is not compiled into this build; turn "
                         "on %s",
                         format, option);
        } else {
            cf_error_set(err, CF_E_CAPABILITY, NULL, format, "no format called '%s'",
                         format);
        }
        return 0;
    }
    f.walk  = &walk;
    f.what  = what;
    f.rank  = rank;
    f.defs  = cf_defs(c);
    f.drop  = NULL;
    f.ndrop = 0;
    f.raw   = CF_FALSE;
    return emit_run(cf_keys(c), codec, format, &f, buf, cap, err);
}

#if CF_WITH_WRITEBACK
size_t cfi_emit_keyspace(const cf_keyspace* ks, const cf_codec* codec,
                         const char* const* drop, size_t ndrop, char* buf, size_t cap,
                         cf_error* err) {
    emit_filter f;
    size_t      walk = 0;

    if (buf != NULL && cap > 0) {
        buf[0] = '\0';
    }
    if (ks == NULL || codec == NULL || (drop == NULL && ndrop > 0)) {
        cf_error_set(err, CF_E_SOURCE, NULL, NULL, "nothing to write");
        return 0;
    }
    f.walk  = &walk;
    f.what  = CF_EMIT_ALL;
    f.rank  = 0;
    f.defs  = NULL;
    f.drop  = drop;
    f.ndrop = ndrop;
    f.raw   = CF_TRUE;
    return emit_run(ks, codec, codec->name, &f, buf, cap, err);
}
#endif

/* The document as the file holds it, in `ar`: emitted, and packed when the
   name's last extension is a method's (D-201). NULL with `err` set. */
static const char* emit_packed(const cf_config* c, const char* path, const char* format,
                               cf_emit_what what, int rank, cf_arena* ar, size_t* size,
                               cf_error* err) {
    static const cfi_unpackers none  = {NULL, 0};
    const char*                shown = (path != NULL) ? path : "";
    const char*                bytes;
    char*                      buf;
    cf_bool                    packed;
    size_t                     n;

    if (format == NULL && path != NULL) {
        const char* inner =
            cfi_unpack_inner(CF_COMPRESSED_AUTO, &none, path, &packed, ar);

        if (inner == NULL) {
            (void)cf_error_set(err, CF_E_MEMORY, NULL, path, "out of memory");
            return NULL;
        }
        format = cfi_bridge_format(NULL, inner);
    }
    if (format == NULL) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, path,
                           "cannot tell the format of '%s' from its name; name it",
                           shown);
        return NULL;
    }
    n = cf_emit(c, format, what, rank, NULL, 0, err);
    if (n == 0) {
        if (err != NULL && err->code == CF_OK) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, path, "nothing to write to '%s'",
                               shown);
        }
        return NULL;
    }
    buf = (char*)cf_arena_alloc(ar, n + 1);
    if (buf == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, path, "out of memory");
        return NULL;
    }
    if (cf_emit(c, format, what, rank, buf, n + 1, err) != n) {
        return NULL;
    }
    bytes = buf;
    *size = n;
    return cfi_pack_for(path, &bytes, size, ar, err) ? bytes : NULL;
}

/* Whether a secret is among what cf_emit writes. */
static cf_bool emit_has_secret(const cf_config* c, cf_emit_what what, int rank) {
    const cf_keyspace* ks   = cf_keys(c);
    const size_t       n    = cf_ks_count(ks);
    size_t             walk = 0u;
    size_t             i;
    emit_filter        f;

    f.walk  = &walk;
    f.what  = what;
    f.rank  = rank;
    f.defs  = cf_defs(c);
    f.drop  = NULL;
    f.ndrop = 0u;
    f.raw   = CF_FALSE;
    for (i = 0u; i < n; ++i) {
        const cf_entry* e = cf_ks_at(ks, i);

        if ((e != NULL) && keep(&f, e) && cfi_entry_secret(f.defs, e)) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

static cf_bool emit_file_mode(const cf_config* c, const char* path, const char* format,
                              cf_emit_what what, int rank, const cf_file_options* o,
                              cf_bool new_only, cf_error* err) {
    cf_arena*   ar;
    const char* buf;
    size_t      n  = 0;
    cf_bool     ok = CF_FALSE;

    if (err != NULL) {
        cf_error_clear(err);
    }
    if (cf_default_allocator() == NULL) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, path,
                            "this build has no allocator to write a file with");
    }
    /* An arena, which is wiped before its release: the document holds what the
       configuration does, its secrets too when they are asked for. */
    ar = cf_arena_new(NULL, 0);
    if (ar == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, path, "out of memory");
    }
    buf = emit_packed(c, path, format, what, rank, ar, &n, err);
    if ((buf != NULL) && emit_has_secret(c, what, rank)) {
        ok = (cfi_file_write_private(path, buf, n, o, new_only, err) == 1) ? CF_TRUE
                                                                           : CF_FALSE;
    } else if (buf != NULL) {
        ok = new_only ? (cf_platform_write_file_new(path, buf, n, o, 0u, err) == 1)
                      : cf_file_replace(path, buf, n, o, err);
    }
    cf_arena_free(ar);
    return ok;
}

cf_bool cf_emit_file(const cf_config* c, const char* path, const char* format,
                     cf_emit_what what, int rank, const cf_file_options* o,
                     cf_error* err) {
    return emit_file_mode(c, path, format, what, rank, o, CF_FALSE, err);
}

cf_bool cf_write_new_file(const cf_config* c, const char* path, const char* format,
                          cf_error* err) {
    return emit_file_mode(c, path, format, CF_EMIT_CONFIGURED, 0, NULL, CF_TRUE, err);
}

#else /* !CF_WITH_EMIT */

size_t cf_emit(const cf_config* c, const char* format, cf_emit_what what, int rank,
               char* buf, size_t cap, cf_error* err) {
    (void)c;
    (void)what;
    (void)rank;
    if ((buf != NULL) && (cap > 0u)) {
        buf[0] = '\0';
    }
    (void)cf_error_set(err, CF_E_CAPABILITY, NULL, format,
                       "writing a configuration out needs CF_WITH_EMIT, and this build "
                       "was compiled without it");
    return 0;
}

cf_bool cf_emit_file(const cf_config* c, const char* path, const char* format,
                     cf_emit_what what, int rank, const cf_file_options* o,
                     cf_error* err) {
    (void)path;
    (void)o;
    return (cf_emit(c, format, what, rank, NULL, 0, err) != 0u) ? CF_TRUE : CF_FALSE;
}

cf_bool cf_write_new_file(const cf_config* c, const char* path, const char* format,
                          cf_error* err) {
    return cf_write_file(c, path, format, err);
}

#endif /* CF_WITH_EMIT */

#if !CF_WITH_WRITEBACK
size_t cfi_emit_keyspace(const cf_keyspace* ks, const cf_codec* codec,
                         const char* const* drop, size_t ndrop, char* buf, size_t cap,
                         cf_error* err) {
    (void)ks;
    (void)codec;
    (void)drop;
    (void)ndrop;
    if ((buf != NULL) && (cap > 0u)) {
        buf[0] = '\0';
    }
#if CF_WITH_EMIT
    (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                       "writing a document back needs CF_WITH_WRITEBACK");
#else
    (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                       "writing a document needs CF_WITH_EMIT, and this build was "
                       "compiled without it");
#endif
    return 0u;
}

#endif /* !CF_WITH_WRITEBACK */
