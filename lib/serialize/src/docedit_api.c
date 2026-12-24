/*
 * docedit_api.c - cf_docedit.h: the engine of docedit.c for a program (F-3j,
 * D-226). The bytes are cf_docedit_bytes; a file is read, given to it and
 * replaced, with no rule of its own. C89.
 */

#include "configforge/cf_value.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_docedit.h"
#include "configforge/cf_docedit_engine.h"
#include "configforge/cf_platform_file.h"

#include <string.h>

void cf_docedit_options_init(cf_docedit_options* o) {
    if (o != NULL) {
        (void)memset(o, 0, sizeof *o);
        o->size     = sizeof *o;
        o->comments = CF_COMMENTS_KEEP;
    }
}

#if CF_WITH_DOCEDIT

/* The least a cf_docedit_options may be: the members of its first release. */
#define DOCEDIT_OPTIONS_FLOOR sizeof(cf_docedit_options)

struct cf_docedit {
    cf_arena*          ar;
    const char*        path;
    const cf_codec*    codec;
    cf_docedit_options o;
    cf_blob            in;
    cf_doc_change*     ch;
    size_t             count;
    size_t             cap;
    cf_error           first; /* the first refused change, which commit reports */
    cf_bool            failed;
};

static cf_bool docedit_options(cf_docedit_options* to, const cf_docedit_options* o,
                               cf_error* err) {
    cf_docedit_options_init(to);
    if (o == NULL) {
        return CF_TRUE;
    }
    if (o->size < DOCEDIT_OPTIONS_FLOOR || (unsigned)o->comments > 1u) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "edit options that cf_docedit_options_init did not set");
    }
    to->comments  = o->comments;
    to->codec     = o->codec;
    to->allocator = o->allocator;
    return CF_TRUE;
}

/* The codec of `format`, or the options' own; NULL with `err` set. */
static const cf_codec* docedit_codec(const char* format, const cf_docedit_options* o,
                                     cf_error* err) {
    const cf_codec* c = o->codec;

    if (c == NULL && format != NULL) {
        c = cf_codec_by_name(format);
    }
    if (c == NULL) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, format,
                           "no format called '%s' in this build",
                           (format != NULL) ? format : "");
    }
    return c;
}

/* The changes made in `in`, and the comments cut when that is asked. */
static cf_bool docedit_make(const cf_codec* c, const cf_blob* in,
                            const cf_doc_change* ch, size_t count, char** out,
                            size_t* outn, const cf_docedit_options* o, cf_error* err) {
    const cf_doc_editor* ed = cfi_doc_editor_for(c);

    return (o->comments == CF_COMMENTS_DROP)
               ? cfi_docedit_bare(c, ed, in, ch, count, o->allocator, out, outn, err)
               : cfi_docedit(c, ed, in, ch, count, o->allocator, out, outn, err);
}

cf_bool cf_docedit_bytes(const char* format, const char* in, size_t n,
                         const cf_doc_change* ch, size_t count, char** out,
                         size_t* outn, const cf_docedit_options* o, cf_error* err) {
    cf_docedit_options with;
    const cf_codec*    c;
    cf_blob            blob;
    size_t             i;

    if (out != NULL) {
        *out = NULL;
    }
    if (outn != NULL) {
        *outn = 0u;
    }
    if (out == NULL || outn == NULL || (in == NULL && n > 0u) ||
        (ch == NULL && count > 0u)) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "an edit needs a document and a place for the new one");
    }
    for (i = 0u; i < count; ++i) {
        if (ch[i].key == NULL) {
            return cf_error_set(err, CF_E_KEY, NULL, NULL, "a change without a key");
        }
    }
    if (!docedit_options(&with, o, err)) {
        return CF_FALSE;
    }
    c = docedit_codec(format, &with, err);
    if (c == NULL) {
        return CF_FALSE;
    }
    cf_blob_mem(&blob, (in != NULL) ? in : "", n, NULL);
    return docedit_make(c, &blob, ch, count, out, outn, &with, err);
}

static void docedit_release(const cf_allocator* own, char* out) {
    const cf_allocator* a = (own != NULL) ? own : cf_default_allocator();

    if (out != NULL && a != NULL) {
        a->release(a->ctx, out);
    }
}

void cf_docedit_free(char* out) {
    docedit_release(NULL, out);
}

cf_docedit* cf_docedit_open(const char* path, const char* format,
                            const cf_docedit_options* o, cf_error* err) {
    cf_docedit_options with;
    cf_arena*          ar;
    cf_docedit*        e;
    char*              was;
    size_t             n;

    if (path == NULL) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL, "an edit needs a file");
        return NULL;
    }
    if (!docedit_options(&with, o, err)) {
        return NULL;
    }
    ar = cf_arena_new(with.allocator, 0);
    e  = (ar != NULL) ? (cf_docedit*)cf_arena_calloc(ar, sizeof *e) : NULL;
    if (e != NULL) {
        e->path = cf_arena_dup(ar, path, strlen(path));
    }
    if (e == NULL || e->path == NULL) {
        cf_arena_free(ar);
        (void)cf_error_set(err, CF_E_MEMORY, NULL, path, "no room for an edit");
        return NULL;
    }
    e->ar = ar;
    e->o  = with;
    cf_error_clear(&e->first);
    e->first.size = sizeof e->first;
    if (!cf_blob_file(&e->in, ar, e->path, err)) {
        cf_arena_free(ar);
        return NULL;
    }
    if (format != NULL || with.codec != NULL) {
        e->codec = docedit_codec(format, &with, err);
    } else {
        cf_detect how;

        (void)memset(&how, 0, sizeof how);
        e->codec = cf_codec_detect(NULL, 0u, &e->in, e->path, NULL, &how);
        if (e->codec == NULL) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, e->path,
                               "cannot tell the format of %s; name it", e->path);
        }
    }
    /* No change: the document reads and its format has an editor, or not. */
    if (e->codec == NULL || !cfi_docedit(e->codec, cfi_doc_editor_for(e->codec), &e->in,
                                         NULL, 0u, with.allocator, &was, &n, err)) {
        cf_arena_free(ar);
        return NULL;
    }
    docedit_release(with.allocator, was);
    return e;
}

static cf_bool docedit_refuse(cf_docedit* e, cf_code code, const char* key,
                              const char* why) {
    if (!e->failed) {
        (void)cf_error_set(&e->first, code, key, e->path, "%s", why);
        e->failed = CF_TRUE;
    }
    return CF_FALSE;
}

/* A change put after those before it; a text's bytes are copied. */
static cf_bool docedit_put(cf_docedit* e, const char* key, cf_doc_op op,
                           const cf_value* v) {
    cf_doc_change* ch;

    if (e == NULL) {
        return CF_FALSE;
    }
    if (key == NULL) {
        return docedit_refuse(e, CF_E_KEY, NULL, "a change without a key");
    }
    if (e->count == e->cap) {
        const size_t   cap = (e->cap == 0u) ? 8u : (e->cap * 2u);
        cf_doc_change* grown =
            (cap <= ((size_t)-1 / sizeof *grown))
                ? (cf_doc_change*)cf_arena_calloc(e->ar, cap * sizeof *grown)
                : NULL;

        if (grown == NULL) {
            return docedit_refuse(e, CF_E_MEMORY, key, "no room for the change");
        }
        if (e->count > 0u) {
            (void)memcpy(grown, e->ch, e->count * sizeof *grown);
        }
        e->ch  = grown;
        e->cap = cap;
    }
    ch      = &e->ch[e->count];
    ch->op  = op;
    ch->key = cf_arena_dup(e->ar, key, strlen(key));
    if (v != NULL) {
        ch->value = *v;
        if (v->type == CF_TYPE_TEXT) {
            const char* text = cf_arena_dup(e->ar, v->u.t.p, v->u.t.n);

            if (text == NULL) {
                return docedit_refuse(e, CF_E_MEMORY, key, "no room for the change");
            }
            cf_value_text(&ch->value, text, v->u.t.n);
        }
    }
    if (ch->key == NULL) {
        return docedit_refuse(e, CF_E_MEMORY, key, "no room for the change");
    }
    ++e->count;
    return CF_TRUE;
}

cf_bool cf_docedit_set_text(cf_docedit* e, const char* key, const char* value) {
    cf_value v;

    if (value == NULL) {
        return (e != NULL)
                   ? docedit_refuse(e, CF_E_VALIDATE, key, "a text that is NULL")
                   : CF_FALSE;
    }
    cf_value_text(&v, value, strlen(value));
    return docedit_put(e, key, CF_DOC_SET, &v);
}

cf_bool cf_docedit_set_int(cf_docedit* e, const char* key, cf_i64 value) {
    cf_value v;

    cf_value_int(&v, value);
    return docedit_put(e, key, CF_DOC_SET, &v);
}

cf_bool cf_docedit_set_bool(cf_docedit* e, const char* key, cf_bool value) {
    cf_value v;

    cf_value_bool(&v, value);
    return docedit_put(e, key, CF_DOC_SET, &v);
}

#if CF_WITH_REAL
cf_bool cf_docedit_set_real(cf_docedit* e, const char* key, double value) {
    cf_value v;

    cf_value_real(&v, value);
    return docedit_put(e, key, CF_DOC_SET, &v);
}
#endif

cf_bool cf_docedit_unset(cf_docedit* e, const char* key) {
    return docedit_put(e, key, CF_DOC_UNSET, NULL);
}

size_t cf_docedit_count(const cf_docedit* e) {
    return (e != NULL) ? e->count : 0u;
}

cf_bool cf_docedit_commit(cf_docedit* e, cf_error* err) {
    char*   out = NULL;
    size_t  n   = 0u;
    cf_bool ok;

    if (e == NULL) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "no edit to commit");
    }
    if (e->failed) {
        ok = cf_error_set(err, (cf_code)e->first.code,
                          (e->first.key[0] != '\0') ? e->first.key : NULL, e->path,
                          "%s", e->first.message);
    } else {
        ok = docedit_make(e->codec, &e->in, e->ch, e->count, &out, &n, &e->o, err);
    }
    if (ok && out != NULL && (n != e->in.n || memcmp(out, e->in.p, n) != 0)) {
        ok = (cf_platform_write_file_if(e->path, out, n, e->in.p, e->in.n, NULL, err) ==
              1)
                 ? CF_TRUE
                 : CF_FALSE;
    }
    docedit_release(e->o.allocator, out);
    cf_docedit_abort(e);
    return ok;
}

void cf_docedit_abort(cf_docedit* e) {
    if (e != NULL) {
        cf_error_clear(&e->first);
        cf_arena_free(e->ar);
    }
}

#else /* !CF_WITH_DOCEDIT */

/* No edit is ever open: every call but these two is given NULL. */
static cf_bool docedit_none(cf_error* err) {
    return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                        "a document's edit, and this build was compiled without "
                        "CF_WITH_DOCEDIT");
}

cf_bool cf_docedit_bytes(const char* format, const char* in, size_t n,
                         const cf_doc_change* ch, size_t count, char** out,
                         size_t* outn, const cf_docedit_options* o, cf_error* err) {
    (void)format;
    (void)in;
    (void)n;
    (void)ch;
    (void)count;
    (void)o;
    if (out != NULL) {
        *out = NULL;
    }
    if (outn != NULL) {
        *outn = 0u;
    }
    return docedit_none(err);
}

void cf_docedit_free(char* out) {
    (void)out;
}

cf_docedit* cf_docedit_open(const char* path, const char* format,
                            const cf_docedit_options* o, cf_error* err) {
    (void)path;
    (void)format;
    (void)o;
    (void)docedit_none(err);
    return NULL;
}

cf_bool cf_docedit_set_text(cf_docedit* e, const char* key, const char* value) {
    (void)e;
    (void)key;
    (void)value;
    return CF_FALSE;
}

cf_bool cf_docedit_set_int(cf_docedit* e, const char* key, cf_i64 value) {
    (void)e;
    (void)key;
    (void)value;
    return CF_FALSE;
}

cf_bool cf_docedit_set_bool(cf_docedit* e, const char* key, cf_bool value) {
    (void)e;
    (void)key;
    (void)value;
    return CF_FALSE;
}

#if CF_WITH_REAL
cf_bool cf_docedit_set_real(cf_docedit* e, const char* key, double value) {
    (void)e;
    (void)key;
    (void)value;
    return CF_FALSE;
}
#endif

cf_bool cf_docedit_unset(cf_docedit* e, const char* key) {
    (void)e;
    (void)key;
    return CF_FALSE;
}

size_t cf_docedit_count(const cf_docedit* e) {
    (void)e;
    return 0u;
}

cf_bool cf_docedit_commit(cf_docedit* e, cf_error* err) {
    (void)e;
    return docedit_none(err);
}

void cf_docedit_abort(cf_docedit* e) {
    (void)e;
}

#endif /* CF_WITH_DOCEDIT */
