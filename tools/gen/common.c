/*
 * common.c - what `gen check` and `gen build` share (gen.h): a contract
 * and the files, made into a builder.
 */

#include "gen.h"

#include <configforge/configforge.h>

#include <stdlib.h>
#include <string.h>

typedef struct title_walk {
    cf_arena*   arena;
    const char* title;
    char*       scratch;
    size_t      scratch_cap;
    size_t      depth;
    cf_bool     seen;
} title_walk;

static cf_bool title_member(title_walk* title, const char* name, size_t n) {
    if (title->depth == 1 && !title->seen && name != NULL && n == 5 &&
        memcmp(name, "title", 5) == 0) {
        title->seen = CF_TRUE;
        return CF_TRUE;
    }
    return CF_FALSE;
}

static cf_bool title_open(void* ctx, const char* name, size_t n) {
    title_walk* title = (title_walk*)ctx;

    (void)title_member(title, name, n);
    ++title->depth;
    return CF_TRUE;
}

static cf_bool title_close(void* ctx) {
    title_walk* title = (title_walk*)ctx;

    --title->depth;
    return CF_TRUE;
}

static cf_bool title_scalar(void* ctx, const char* name, size_t n,
                            const cf_value* value, cf_bool textual, const cf_loc* at) {
    title_walk* title = (title_walk*)ctx;

    (void)textual;
    (void)at;
    /* application is a C string. Do not give an embedded NUL a new meaning. */
    if (title_member(title, name, n) && value->type == CF_TYPE_TEXT &&
        memchr(value->u.t.p, '\0', value->u.t.n) == NULL) {
        title->title = cf_arena_dup(title->arena, value->u.t.p, value->u.t.n);
        return title->title != NULL;
    }
    return CF_TRUE;
}

static char* title_scratch(void* ctx, size_t n) {
    title_walk* title = (title_walk*)ctx;

    if (n > title->scratch_cap) {
        char* p = (char*)realloc(title->scratch, n);

        if (p == NULL) {
            return NULL;
        }
        title->scratch     = p;
        title->scratch_cap = n;
    }
    return title->scratch;
}

cf_bool gen_schema_title(const cf_blob* blob, cf_arena* arena, const char** title_out,
                         cf_error* err) {
    title_walk      title;
    cf_doc_sink     sink;
    const cf_codec* json = cf_codec_by_name("json");
    cf_bool         ok;

    memset(&title, 0, sizeof title);
    title.arena = arena;
    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = title_open;
    sink.begin_array  = title_open;
    sink.scalar       = title_scalar;
    sink.end          = title_close;
    sink.ctx          = &title;
    sink.reserve_text = title_scratch;
    ok                = cf_codec_decode(json, blob, &sink, err);
    *title_out        = title.title;
    free(title.scratch);
    return ok;
}

static cf_bool schema_and_title(cf_builder* b, const char* path, cf_arena* arena,
                                const char** application, cf_error* err) {
    cf_blob blob;

    if (!cf_blob_file(&blob, arena, path, err)) {
        cf_builder_abort(b);
        return CF_FALSE;
    }
    if (!cf_builder_schema(b, blob.p, blob.n, path)) {
        (void)cf_builder_create(b, err);
        return CF_FALSE;
    }
    /* Resolve the contract and read its annotation from the same file bytes. */
    if (!gen_schema_title(&blob, arena, application, err)) {
        cf_builder_abort(b);
        return CF_FALSE;
    }
    return CF_TRUE;
}

cf_builder* gen_builder(const char* schema, cf_arena* arena, const char** title,
                        cf_unknown_policy unknown, cf_error* err) {
    cf_builder* b = cf_build(NULL);

    if (b == NULL) {
        cf_error_set(err, CF_E_MEMORY, NULL, NULL, "cannot start");
        return NULL;
    }
    if (title != NULL) {
        if (!schema_and_title(b, schema, arena, title, err)) {
            return NULL;
        }
    } else if (!cf_builder_schema_file(b, schema)) {
        (void)cf_builder_create(b, err);
        return NULL;
    }
    cf_builder_unknown(b, unknown);
    return b;
}

cf_bool gen_has(const cf_contract* ct, cf_contract_part part) {
    cf_contract_fact f = CF_CONTRACT_FACT_INIT;

    return cf_contract_next(ct, part, &f);
}

cf_bool gen_same(const char* a, const char* b) {
    return (a != NULL && b != NULL && strcmp(a, b) == 0) ? CF_TRUE : CF_FALSE;
}

const cf_def* gen_command_of(const cf_contract* ct, const char* name) {
    const char*   dot = strrchr(name, '.');
    const size_t  at  = (dot != NULL) ? (size_t)(dot - name) + 1u : 0u;
    char          scope[CF_KEY_MAX];
    const cf_def* d;
    size_t        i;

    if (at >= sizeof scope) {
        return NULL;
    }
    memcpy(scope, name, at);
    scope[at] = '\0';
    d         = cf_contract_command(ct, scope);
    for (i = 0; d != NULL && d->allowed[i] != NULL; ++i) {
        if (strcmp(d->allowed[i], name + at) == 0) {
            return d;
        }
    }
    return NULL;
}
