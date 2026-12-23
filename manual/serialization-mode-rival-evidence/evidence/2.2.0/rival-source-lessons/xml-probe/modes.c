/* Optional, non-installed C89 comparison using the native codec contracts.
 * The entire input remains validated in every mode. */
#include "configforge/cf_serialize.h"
#if defined(CF_CBOR_PROJECTION_PILOT) && CF_WITH_CBOR
#include "cbor-projection-pilot.h"
#define HAS_CBOR_PROJECTION 1
#else
#define HAS_CBOR_PROJECTION 0
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#define INPUT_MAX (8UL * 1024UL * 1024UL)
#define STORE_MAX (32UL * 1024UL * 1024UL)

enum { TABLE, ARRAY, SCALAR, END };
enum { SAX, DOM, SAX_FIND, DOM_FIND, SELECT, INDEX, ENCODE, DOM_ENCODE, TLV_SLOT };

typedef struct event {
    int         kind;
    const char* name;
    size_t      n, depth, next;
    cf_value    value;
    cf_bool     textual, located;
    cf_loc      where;
} event;

typedef struct tlv_slot {
    cf_value value;
    size_t   depth;
    cf_loc   where;
    cf_bool  textual, located, filled;
    char     file[40];
} tlv_slot;

typedef struct reader {
    int         mode;
    size_t      depth, count, cap, stored, work_bytes, text_cap, index_bytes;
    event*      events;
    const char* field;
    size_t      field_n;
    size_t      scratch_limit;
    char*       text;
    cf_arena *  work, *owned;
    size_t      open[CF_MAX_DEPTH + 2];
    cf_doc_sink encoder;
    tlv_slot*   slot;
} reader;

static cf_bool matches(const reader* r, const event* e) {
    return e->kind == SCALAR && e->name != NULL && e->n == r->field_n &&
           memcmp(e->name, r->field, e->n) == 0;
}

static cf_bool print_bytes(const char* p, size_t n) {
    return n == 0 || fwrite(p, 1, n, stdout) == n;
}

static cf_bool print_event(const event* e) {
    char        value[CF_VALUE_TEXT_MAX + 1];
    const char* v   = value;
    size_t      n   = 0;
    const char* loc = e->where.file;
    if (e->kind == SCALAR) {
        if (e->value.type == CF_TYPE_TEXT) {
            v = e->value.u.t.p;
            n = e->value.u.t.n;
        } else {
            n = cf_value_to_text(&e->value, value, sizeof(value));
        }
    }
    if (printf("%d %lu %d %lu %d %d %d %u %u %lu %lu\n", e->kind,
               (unsigned long)e->depth, e->name != NULL, (unsigned long)e->n,
               e->kind == SCALAR ? (int)e->value.type : -1, (int)e->textual,
               (int)e->located, e->where.line, e->where.col,
               (unsigned long)(loc ? strlen(loc) : 0), (unsigned long)n) < 0)
        return CF_FALSE;
    return print_bytes(e->name, e->n) && print_bytes(loc, loc ? strlen(loc) : 0) &&
           print_bytes(v, n) && putchar('\n') != EOF;
}

static cf_bool encode_event(const cf_doc_sink* sink, const event* e) {
    switch (e->kind) {
    case TABLE:
        return sink->begin_table(sink->ctx, e->name, e->n);
    case ARRAY:
        return sink->begin_array(sink->ctx, e->name, e->n);
    case SCALAR:
        return sink->scalar(sink->ctx, e->name, e->n, &e->value, e->textual,
                            e->located ? &e->where : NULL);
    default:
        return sink->end(sink->ctx);
    }
}

/* Offsets and owned values are relative to this snapshot, not source bytes. */
static const char* duplicate(reader* r, const char* p, size_t n) {
    if (n >= STORE_MAX - r->stored)
        return NULL;
    r->stored += n + 1u;
    return cf_arena_dup(r->owned, p, n);
}

static cf_bool record_event(reader* r, event e) {
    event* p;
    size_t cap;
    if (r->count == r->cap) {
        cap = r->cap ? r->cap * 2u : 32u;
        if (cap > STORE_MAX / sizeof(e))
            return CF_FALSE;
        p = (event*)realloc(r->events, cap * sizeof(e));
        if (p == NULL)
            return CF_FALSE;
        r->events = p;
        r->cap    = cap;
    }
    if (e.name != NULL && (e.name = duplicate(r, e.name, e.n)) == NULL)
        return CF_FALSE;
    if (e.where.file != NULL &&
        (e.where.file = duplicate(r, e.where.file, strlen(e.where.file))) == NULL)
        return CF_FALSE;
    if (e.kind == SCALAR && e.value.type == CF_TYPE_TEXT) {
        e.value.u.t.p = duplicate(r, e.value.u.t.p, e.value.u.t.n);
        if (e.value.u.t.p == NULL)
            return CF_FALSE;
    }
    if (e.kind == END)
        r->events[r->open[e.depth]].next = r->count + 1u;
    else if (e.kind == TABLE || e.kind == ARRAY)
        r->open[e.depth] = r->count;
    e.next                = r->count + 1u;
    r->events[r->count++] = e;
    return CF_TRUE;
}

static event slot_event(const reader* r) {
    event e;
    memset(&e, 0, sizeof(e));
    e.kind    = SCALAR;
    e.name    = r->field;
    e.n       = r->field_n;
    e.depth   = r->slot->depth;
    e.value   = r->slot->value;
    e.textual = r->slot->textual;
    e.located = r->slot->located;
    e.where   = r->slot->where;
    return e;
}

static cf_bool record_slot(reader* r, const event* e) {
    tlv_slot* slot = r->slot;
    if (r->owned == NULL && !slot->filled && e->value.type != CF_TYPE_TEXT) {
        size_t len = e->where.file == NULL ? 0 : strlen(e->where.file);
        if (len < sizeof(slot->file)) {
            slot->value   = e->value;
            slot->depth   = e->depth;
            slot->where   = e->where;
            slot->textual = e->textual;
            slot->located = e->located;
            if (e->where.file != NULL) {
                memcpy(slot->file, e->where.file, len + 1u);
                slot->where.file = slot->file;
            }
            slot->filled = CF_TRUE;
            return CF_TRUE;
        }
    }
    if (r->owned == NULL) {
        r->owned = cf_arena_new(NULL, 4096);
        if (r->owned == NULL)
            return CF_FALSE;
    }
    if (slot->filled) {
        if (!record_event(r, slot_event(r)))
            return CF_FALSE;
        slot->filled = CF_FALSE;
    }
    return record_event(r, *e);
}

static cf_bool visit(reader* r, event e) {
    if (e.kind == END) {
        if (r->depth == 0)
            return CF_FALSE;
        --r->depth;
    }
    e.depth = r->depth;
    if (e.kind == TABLE || e.kind == ARRAY) {
        if (r->depth >= sizeof(r->open) / sizeof(r->open[0]))
            return CF_FALSE;
        ++r->depth;
    }
    switch (r->mode) {
    case SAX:
        return print_event(&e);
    case SAX_FIND:
        return !matches(r, &e) || print_event(&e);
    case SELECT:
        return !matches(r, &e) || record_event(r, e);
    case TLV_SLOT:
        return e.kind != SCALAR || record_slot(r, &e);
    case ENCODE:
        return encode_event(&r->encoder, &e);
    default:
        return record_event(r, e);
    }
}

static cf_bool begin(void* ctx, const char* name, size_t n, int kind) {
    event e;
    memset(&e, 0, sizeof(e));
    e.kind = kind;
    e.name = name;
    e.n    = n;
    return visit((reader*)ctx, e);
}

static cf_bool table(void* ctx, const char* name, size_t n) {
    return begin(ctx, name, n, TABLE);
}

static cf_bool array(void* ctx, const char* name, size_t n) {
    return begin(ctx, name, n, ARRAY);
}

static cf_bool end(void* ctx) {
    return begin(ctx, NULL, 0, END);
}

static cf_bool scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                      cf_bool textual, const cf_loc* at) {
    reader* r = (reader*)ctx;
    event   e;
    if (r->mode == TLV_SLOT &&
        (name == NULL || n != r->field_n || memcmp(name, r->field, n) != 0))
        return CF_TRUE;
    memset(&e, 0, sizeof(e));
    e.kind    = SCALAR;
    e.name    = name;
    e.n       = n;
    e.value   = *v;
    e.textual = textual;
    if (at != NULL) {
        e.located = CF_TRUE;
        e.where   = *at;
    }
    return visit(r, e);
}

static char* reserve_text(void* ctx, size_t n) {
    reader* r = (reader*)ctx;
    if (n > r->text_cap) {
        char* p;
        if (n > r->scratch_limit)
            return NULL;
        p = (char*)realloc(r->text, n);
        if (p == NULL)
            return NULL;
        r->text     = p;
        r->text_cap = n;
    }
    return r->text;
}

static void* reserve_work(void* ctx, size_t n) {
    const char* cap = getenv("CF_TEST_XML_WORK_LIMIT");
    if (cap != NULL && n > (size_t)strtoul(cap, NULL, 10))
        return NULL;

    reader* r = (reader*)ctx;
    if (n > STORE_MAX - r->work_bytes)
        return NULL;
    r->work_bytes += n;
    return cf_arena_alloc(r->work, n);
}

/* Build a typed occurrence index over the immutable tree. No raw slicing.
 * Preserve duplicates, source order, and locations instead of last-wins. */
static cf_bool replay(reader* r) {
    size_t  i, n = 0;
    size_t* offsets = NULL;
    cf_bool ok      = CF_TRUE;
    if (r->mode == TLV_SLOT && r->slot->filled) {
        event e = slot_event(r);
        return print_event(&e);
    }
    if (r->mode == INDEX && r->count != 0) {
        for (i = 0; i < r->count; ++i)
            if (matches(r, &r->events[i]))
                ++n;
        if (n != 0) {
            size_t j       = 0;
            r->index_bytes = n * sizeof(*offsets);
            offsets        = (size_t*)malloc(r->index_bytes);
            if (offsets == NULL)
                return CF_FALSE;
            for (i = 0; i < r->count; ++i)
                if (matches(r, &r->events[i]))
                    offsets[j++] = i;
        }
    }
    if (r->mode == INDEX) {
        for (i = 0; ok && i < n; ++i)
            ok = print_event(&r->events[offsets[i]]);
    } else {
        for (i = 0; ok && i < r->count; ++i) {
            const event* e = &r->events[i];
            if (r->mode == DOM_ENCODE)
                ok = encode_event(&r->encoder, e);
            else if (r->mode != DOM_FIND || matches(r, e))
                ok = print_event(e);
        }
    }
    free(offsets);
    return ok;
}

static unsigned char* load_input(const char* path, size_t* n) {
    FILE*          f = fopen(path, "rb");
    unsigned char* p = NULL;
    long           size;
    if (f == NULL)
        return NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (size = ftell(f)) >= 0 &&
        (unsigned long)size <= INPUT_MAX && fseek(f, 0, SEEK_SET) == 0) {
        *n = (size_t)size;
        p  = (unsigned char*)malloc(*n + 1u);
        if (p != NULL && fread(p, 1, *n, f) != *n) {
            free(p);
            p = NULL;
        }
        if (p != NULL)
            p[*n] = 0;
    }
    fclose(f);
    return p;
}

static const cf_codec* choose_codec(const char* name, cf_codec* local, cf_error* err) {
    static const cf_tlv_tag tags[] = {
        {1, "target", CF_TLV_UINT, 2, 0, 0, NULL, 0, NULL},
        {2, "noise", CF_TLV_TEXT, 0, 0, 0, NULL, 0, NULL},
        {3, "flag", CF_TLV_BOOL, 1, 0, 0, NULL, 0, NULL},
        {4, "other", CF_TLV_UINT, 2, CF_TLV_BIG, 0, NULL, 0, NULL}};
    static const cf_tlv_layout le = {
        sizeof(cf_tlv_layout), "tlv-le", NULL,
        CF_TLV_FIXED,          1,        2,
        CF_TLV_LITTLE,         0,        0,
        CF_TLV_UNKNOWN_REFUSE, tags,     sizeof(tags) / sizeof(tags[0])};
    static const cf_tlv_layout be = {sizeof(cf_tlv_layout),
                                     "tlv-be",
                                     NULL,
                                     CF_TLV_FIXED,
                                     1,
                                     2,
                                     CF_TLV_BIG,
                                     0,
                                     0,
                                     CF_TLV_UNKNOWN_REFUSE,
                                     tags,
                                     sizeof(tags) / sizeof(tags[0])};
    if (strcmp(name, "tlv-le") == 0 || strcmp(name, "tlv-be") == 0)
        return cf_tlv_codec(local, strcmp(name, "tlv-le") == 0 ? &le : &be, err) ? local
                                                                                 : NULL;
    return cf_codec_by_name(name);
}

static int mode_of(const char* name) {
    static const char* const names[] = {"sax",       "dom",        "sax-find",
                                        "dom-find",  "select",     "index",
                                        "encode",    "dom-encode", "auto-events",
                                        "auto-tree", "auto-field", "auto-occurrences",
                                        "tlv-slot"};
    static const int         mode[]  = {SAX,    DOM,    SAX_FIND,   DOM_FIND, SELECT,
                                        INDEX,  ENCODE, DOM_ENCODE, SAX,      DOM,
                                        SELECT, INDEX,  TLV_SLOT};
    size_t                   i;
    for (i = 0; i < sizeof(mode) / sizeof(mode[0]); ++i)
        if (strcmp(name, names[i]) == 0)
            return mode[i];
    return -1;
}

#if HAS_CBOR_PROJECTION
static cf_bool ignore_chunked(void* ctx, const char* name, size_t len) {
    const reader* r = (const reader*)ctx;
    return name == NULL || len != r->field_n || memcmp(name, r->field, len) != 0;
}
#endif

int main(int argc, char** argv) {
    cf_doc_sink     callbacks;
    cf_error        err = CF_ERROR_INIT;
    cf_blob         blob;
    cf_codec        local;
    const cf_codec* codec;
    unsigned char*  input;
    void*           state   = NULL;
    char*           encoded = NULL;
    cf_sink         byte_sink;
    size_t          n;
    reader          r;
    tlv_slot        slot;
    int             rc           = 1;
    cf_bool         cbor_project = CF_FALSE, ok;
#ifdef _WIN32
    if (_setmode(_fileno(stdout), _O_BINARY) < 0)
        return 2;
#endif
    if (argc != 5)
        return 2;
    memset(&r, 0, sizeof(r));
    r.scratch_limit = STORE_MAX;
#if HAS_CBOR_PROJECTION
    if (strcmp(argv[2], "cbor-chunks") == 0 ||
        strcmp(argv[2], "cbor-chunks-256") == 0) {
        if (strcmp(argv[1], "cbor") != 0)
            return 2;
        cbor_project = CF_TRUE;
    }
    if (strcmp(argv[2], "cbor-chunks-256") == 0 || strcmp(argv[2], "select-256") == 0)
        r.scratch_limit = 256u;
    if (cbor_project || strcmp(argv[2], "select-256") == 0)
        r.mode = SELECT;
    else
#endif
        r.mode = mode_of(argv[2]);
    r.field   = argv[4];
    r.field_n = strlen(r.field);
    codec     = choose_codec(argv[1], &local, &err);
    cf_error_clear(&err);
    if (codec == NULL || r.mode < 0)
        return 2;
    if (r.mode == TLV_SLOT) {
        if (codec != &local)
            return 2;
        memset(&slot, 0, sizeof(slot));
        r.slot = &slot;
    }
    if ((r.mode == ENCODE || r.mode == DOM_ENCODE) &&
        ((codec->caps & CF_CODEC_WRITE) == 0 || codec->encoder == NULL)) {
        fputs("no native encoder\n", stderr);
        return 3;
    }
    input = load_input(argv[3], &n);
    if (input == NULL)
        return 2;
    r.work = cf_arena_new(NULL, 4096);
    if (r.mode != TLV_SLOT)
        r.owned = cf_arena_new(NULL, 4096);
    if (r.work == NULL || (r.mode != TLV_SLOT && r.owned == NULL))
        goto done;
    if (r.mode == ENCODE || r.mode == DOM_ENCODE) {
        state   = malloc(codec->encoder_state_size);
        encoded = (char*)malloc(STORE_MAX);
        if (state == NULL || encoded == NULL)
            goto done;
        cf_sink_init(&byte_sink, encoded, STORE_MAX);
        if (!codec->encoder(&byte_sink, state, &r.encoder))
            goto done;
    }
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.size         = sizeof(callbacks);
    callbacks.ctx          = &r;
    callbacks.begin_table  = table;
    callbacks.begin_array  = array;
    callbacks.scalar       = scalar;
    callbacks.end          = end;
    callbacks.reserve_text = reserve_text;
    callbacks.reserve_work = reserve_work;
    cf_blob_mem(&blob, (const char*)input, n, "sample");
#if HAS_CBOR_PROJECTION
    if (cbor_project)
        ok = cfi_cbor_projection_pilot(&blob, &callbacks, &err, ignore_chunked,
                                       r.scratch_limit);
    else
#else
    (void)cbor_project;
#endif
        ok = cf_codec_decode(codec, &blob, &callbacks, &err);
    if (!ok) {
        fprintf(stderr, "%d:%d:%lu:%u:%u:%s\n", err.code, err.reason,
                (unsigned long)err.offset, err.where.line, err.where.col, err.message);
        goto done;
    }
    if (!replay(&r))
        goto done;
    if ((r.mode == ENCODE || r.mode == DOM_ENCODE) &&
        (cf_sink_overflowed(&byte_sink) || !print_bytes(encoded, byte_sink.len)))
        goto done;
    if (fflush(stdout) == 0) {
        if (getenv("CF_MODE_STATS") != NULL)
            fprintf(stderr, "%lu %lu %lu %lu %lu\n",
                    (unsigned long)cf_arena_capacity(r.work), (unsigned long)r.text_cap,
                    (unsigned long)cf_arena_capacity(r.owned),
                    (unsigned long)(r.cap * sizeof(event) +
                                    (r.slot != NULL ? sizeof(slot) : 0)),
                    (unsigned long)r.index_bytes);
        rc = 0;
    }
done:
    cf_error_clear(&err);
    cf_arena_free(r.work);
    cf_arena_free(r.owned);
    free(r.events);
    free(r.text);
    free(state);
    free(encoded);
    free(input);
    return rc;
}
