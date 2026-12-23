/*
 * compress.c - the bound and the one-call entry points of the two
 * compression interfaces (Y-15a, D-196, D-197). Bytes in, bytes out: a
 * method fills cf_unpacker or cf_packer; this resolves its options member
 * by member, computes the bound, calls it and holds it to the bound, since
 * a method is not trusted to count.
 */

#include "configforge/cf_compress.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_COMPRESS

#define CF_SIZE_MAX ((size_t)-1)

/* The caller's member at `offset` where its struct (`caller_size` bytes)
   reaches the member and it is not CF_COMPRESS_DEFAULT; the method's
   otherwise. */
static size_t member(const void* caller, size_t caller_size, size_t offset,
                     size_t method) {
    size_t v;

    if (caller == NULL || caller_size < offset + sizeof(size_t)) {
        return method;
    }
    memcpy(&v, (const unsigned char*)caller + offset, sizeof v);
    return (v == CF_COMPRESS_DEFAULT) ? method : v;
}

/* Every member of the options settled: the caller's, else the method's. */
static void unpack_resolve(const cf_unpacker* u, const cf_unpack_options* o,
                           cf_unpack_options* r) {
    size_t n = (o != NULL) ? o->size : 0;

    r->size = sizeof *r;
    r->max_size =
        member(o, n, offsetof(cf_unpack_options, max_size), u->defaults.max_size);
    r->max_ratio =
        member(o, n, offsetof(cf_unpack_options, max_ratio), u->defaults.max_ratio);
    r->min_floor =
        member(o, n, offsetof(cf_unpack_options, min_floor), u->defaults.min_floor);
    r->window = member(o, n, offsetof(cf_unpack_options, window), u->defaults.window);
}

static void pack_resolve(const cf_packer* p, const cf_pack_options* o,
                         cf_pack_options* r) {
    size_t n = (o != NULL) ? o->size : 0;

    r->size  = sizeof *r;
    r->level = p->defaults.level;
    if (o != NULL && n >= offsetof(cf_pack_options, level) + sizeof(int) &&
        o->level != CF_COMPRESS_LEVEL_DEFAULT) {
        r->level = o->level;
    }
    r->window = member(o, n, offsetof(cf_pack_options, window), p->defaults.window);
    r->max_size =
        member(o, n, offsetof(cf_pack_options, max_size), p->defaults.max_size);
}

/* The bound of resolved options for `n` input bytes, saturated. */
static size_t limit_of(const cf_unpack_options* r, size_t n) {
    size_t ratio_bound;

    if (r->max_ratio == 0) {
        return (r->max_size == 0) ? CF_SIZE_MAX : r->max_size;
    }
    if (n > (CF_SIZE_MAX - r->min_floor) / r->max_ratio) {
        ratio_bound = CF_SIZE_MAX;
    } else {
        ratio_bound = r->max_ratio * n + r->min_floor;
    }
    if (r->max_size == 0) {
        return ratio_bound;
    }
    return (r->max_size < ratio_bound) ? r->max_size : ratio_bound;
}

void cf_unpack_options_init(cf_unpack_options* o) {
    if (o == NULL) {
        return;
    }
    o->size      = sizeof *o;
    o->max_size  = CF_COMPRESS_DEFAULT;
    o->max_ratio = CF_COMPRESS_DEFAULT;
    o->min_floor = CF_COMPRESS_DEFAULT;
    o->window    = CF_COMPRESS_DEFAULT;
}

void cf_pack_options_init(cf_pack_options* o) {
    if (o == NULL) {
        return;
    }
    o->size     = sizeof *o;
    o->level    = CF_COMPRESS_LEVEL_DEFAULT;
    o->window   = CF_COMPRESS_DEFAULT;
    o->max_size = CF_COMPRESS_DEFAULT;
}

size_t cf_unpack_limit(const cf_unpacker* u, const cf_unpack_options* o, size_t n) {
    cf_unpack_options r;

    if (u == NULL) {
        return 0;
    }
    unpack_resolve(u, o, &r);
    return limit_of(&r, n);
}

/* A method's name for a message. */
static const char* name_of(const char* name) {
    return (name != NULL) ? name : "?";
}

cf_bool cf_unpack(const cf_unpacker* u, const cf_unpack_options* o,
                  const unsigned char* in, size_t n, cf_arena* ar, unsigned char** out,
                  size_t* out_n, cf_error* err) {
    cf_unpack_options r;
    cf_error          inner  = CF_ERROR_INIT;
    unsigned char*    made   = NULL;
    size_t            made_n = 0;
    size_t            limit;

    if (u == NULL || u->unpack == NULL) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL, "'%s' cannot unpack",
                            name_of((u != NULL) ? u->name : NULL));
    }
    if (ar == NULL || out == NULL || out_n == NULL || (in == NULL && n != 0)) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                            "'%s' was given nothing to unpack into", name_of(u->name));
    }
    unpack_resolve(u, o, &r);
    limit = limit_of(&r, n);
    if (!u->unpack(u, &r, in, n, limit, ar, &made, &made_n, &inner)) {
        if (inner.code == CF_E_MEMORY) {
            (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room to unpack '%s'",
                               name_of(u->name));
            cf_error_clear(&inner);
            return CF_FALSE;
        }
        if (inner.code == CF_E_CAPABILITY) {
            (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                               "'%s' cannot unpack: %s", name_of(u->name),
                               inner.message);
            cf_error_clear(&inner);
            return CF_FALSE;
        }
        if (inner.reason == CF_REASON_UNPACK_BOMB) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL, "'%s' %s",
                               name_of(u->name), inner.message);
            cf_error_clear(&inner);
            cf_error_place(err, CF_REASON_UNPACK_BOMB, 0, 0);
            return CF_FALSE;
        }
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL, "'%s' is damaged: %s",
                           name_of(u->name), inner.message);
        cf_error_clear(&inner);
        cf_error_place(err, CF_REASON_UNPACK_CORRUPT, 0, 0);
        return CF_FALSE;
    }
    cf_error_clear(&inner);
    /* A method is not trusted to count. */
    if (made_n > limit || (made == NULL && made_n != 0)) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                           "'%s' would make more than %zu bytes (the bound for %zu "
                           "compressed bytes)",
                           name_of(u->name), limit, n);
        cf_error_place(err, CF_REASON_UNPACK_BOMB, 0, 0);
        return CF_FALSE;
    }
    *out   = made;
    *out_n = made_n;
    return CF_TRUE;
}

cf_bool cf_pack(const cf_packer* p, const cf_pack_options* o, const unsigned char* in,
                size_t n, cf_arena* ar, unsigned char** out, size_t* out_n,
                cf_error* err) {
    cf_pack_options r;
    cf_error        inner  = CF_ERROR_INIT;
    unsigned char*  made   = NULL;
    size_t          made_n = 0;

    if (p == NULL || p->pack == NULL) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL, "'%s' cannot pack",
                            name_of((p != NULL) ? p->name : NULL));
    }
    if (ar == NULL || out == NULL || out_n == NULL || (in == NULL && n != 0)) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                            "'%s' was given nothing to pack into", name_of(p->name));
    }
    pack_resolve(p, o, &r);
    if (!p->pack(p, &r, in, n, ar, &made, &made_n, &inner)) {
        if (inner.code == CF_E_MEMORY) {
            (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room to pack '%s'",
                               name_of(p->name));
            cf_error_clear(&inner);
            return CF_FALSE;
        }
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL, "'%s' cannot pack this: %s",
                           name_of(p->name), inner.message);
        cf_error_clear(&inner);
        return CF_FALSE;
    }
    cf_error_clear(&inner);
    if (r.max_size != 0 && made_n > r.max_size) {
        return cf_error_set(err, CF_E_VALIDATE, NULL, NULL,
                            "'%s' would write more than %zu bytes (%zu)",
                            name_of(p->name), r.max_size, made_n);
    }
    *out   = made;
    *out_n = made_n;
    return CF_TRUE;
}

/* Is `ext` (n bytes, from its '.') one of the ';'-separated `list`, ASCII
   case ignored? */
static cf_bool ext_among(const char* list, const char* ext, size_t n) {
    const char* p = list;

    while (p != NULL && *p != '\0') {
        const char* end = strchr(p, ';');
        size_t      len = (end != NULL) ? (size_t)(end - p) : strlen(p);
        size_t      i;

        if (len == n) {
            for (i = 0; i < n; ++i) {
                unsigned char a = (unsigned char)p[i];
                unsigned char b = (unsigned char)ext[i];
                if (a >= 'A' && a <= 'Z') {
                    a = (unsigned char)(a - 'A' + 'a');
                }
                if (b >= 'A' && b <= 'Z') {
                    b = (unsigned char)(b - 'A' + 'a');
                }
                if (a != b) {
                    break;
                }
            }
            if (i == n) {
                return CF_TRUE;
            }
        }
        p = (end != NULL) ? end + 1 : NULL;
    }
    return CF_FALSE;
}

const cf_unpacker* cf_unpack_detect(const cf_unpacker* const* list, size_t count,
                                    const unsigned char* in, size_t n,
                                    const char* path) {
    size_t i;

    if (list == NULL) {
        return NULL;
    }
    /* The outer extension: the last '.'-suffix of the name's last part. */
    if (path != NULL) {
        const char* dot  = strrchr(path, '.');
        const char* sep  = strrchr(path, '/');
        const char* sep2 = strrchr(path, '\\');

        if (sep2 != NULL && (sep == NULL || sep2 > sep)) {
            sep = sep2;
        }
        if (dot != NULL && (sep == NULL || dot > sep)) {
            for (i = 0; i < count; ++i) {
                if (list[i] != NULL && list[i]->extensions != NULL &&
                    ext_among(list[i]->extensions, dot, strlen(dot))) {
                    return list[i];
                }
            }
        }
    }
    for (i = 0; i < count; ++i) {
        const cf_unpacker* u = list[i];
        if (u != NULL && u->magic != NULL && u->magic_len != 0 && in != NULL &&
            n >= u->magic_len && memcmp(in, u->magic, u->magic_len) == 0) {
            return u;
        }
    }
    return NULL;
}

#endif /* CF_WITH_COMPRESS */
