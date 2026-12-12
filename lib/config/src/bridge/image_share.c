/*
 * image_share.c - a configuration's image shared with a child process
 * (Y-13-m, D-195): the image written into an arena, handed to the
 * platform's sealed object, mapped back in the child and read as an image
 * source. The platform part is cf_platform_share_* (cf_platform.h). C89.
 */

#include "configforge/cf_image_share.h"
#include "configforge/configforge.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_edit.h"
#include "configforge/cf_error.h"
#include "configforge/cf_image.h"
#include "configforge/cf_platform.h"
#include "configforge/cf_port.h"

#include <string.h>

#if CF_WITH_IMAGE_SHARE && CF_WITH_IMAGE

cf_bool cf_image_share_create(const struct cf_config* c, unsigned flags,
                              cf_image_share* out, cf_error* err) {
    cf_arena* ar;
    char*     buf;
    size_t    n;
    long      handle = -1;
    cf_bool   ok;

    if (flags != 0u) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                            "cannot share the image: unknown flags 0x%x", flags);
    }
    if (c == NULL || out == NULL || out->size < sizeof(cf_image_share)) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "cannot share the image: no configuration, or no "
                            "cf_image_share started from CF_IMAGE_SHARE_INIT");
    }
    n = cf_image_write(cf_keys(c), cf_sources(c), 0u, NULL, 0);
    if (n == 0) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "cannot share the image: the configuration has no image");
    }
    /* The configuration's own allocator: a program that gave one gets
       every block from it (K-9b). */
    ar  = cf_arena_new(cfi_config_allocator(c), n);
    buf = (ar != NULL) ? (char*)cf_arena_alloc(ar, n) : NULL;
    if (buf == NULL) {
        cf_arena_free(ar);
        return cf_error_set(err, CF_E_MEMORY, NULL, NULL,
                            "cannot share the image: no room for its %zu bytes", n);
    }
    ok = (cf_image_write(cf_keys(c), cf_sources(c), 0u, buf, n) == n)
             ? cf_platform_share_create(buf, n, &handle, err)
             : cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "cannot share the image: it changed while written");
    cf_arena_free(ar); /* zeroed: the image holds the values */
    if (!ok) {
        return CF_FALSE;
    }
    out->handle = handle;
    out->base   = NULL;
    out->n      = n;
    return CF_TRUE;
}

cf_bool cf_image_share_map(cf_image_share* s, long handle, cf_error* err) {
    const char* base = NULL;
    size_t      n    = 0;
    cf_image    img;

    if (s == NULL || s->size < sizeof(cf_image_share)) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "cannot map image handle %I: no cf_image_share started "
                            "from CF_IMAGE_SHARE_INIT",
                            (cf_i64)handle);
    }
    if (!cf_platform_share_map(handle, &base, &n, err)) {
        return CF_FALSE;
    }
    if (!cf_image_open(&img, base, n, err)) {
        cf_platform_share_unmap(base, n);
        return CF_FALSE;
    }
    s->handle = handle;
    s->base   = base;
    s->n      = n;
    return CF_TRUE;
}

void cf_image_share_close(cf_image_share* s) {
    if (s == NULL) {
        return;
    }
    if (s->base != NULL) {
        cf_platform_share_unmap(s->base, s->n);
    }
    if (s->handle != -1L) {
        cf_platform_share_close(s->handle);
    }
    s->handle = -1L;
    s->base   = NULL;
    s->n      = 0;
}

cf_bool cf_image_share_source(cf_source* src, const char* name, int rank,
                              const cf_image_share* s, void* state, size_t state_size) {
    if (s == NULL || s->base == NULL) {
        return CF_FALSE;
    }
    return cf_source_image_mem(src, name, rank, s->base, s->n, state, state_size);
}

#else /* !(CF_WITH_IMAGE_SHARE && CF_WITH_IMAGE) */

/* Compiled out: the functions stay, so a program links, and each says
   which option it needs (cmake/ConfigForgeOptions.cmake). */
#if CF_WITH_IMAGE_SHARE
static const char share_off[] =
    "an image shared with a child process needs CF_WITH_IMAGE, "
    "and this build was compiled without it";
#else
static const char share_off[] =
    "an image shared with a child process, and this build was compiled without "
    "CF_WITH_IMAGE_SHARE";
#endif

cf_bool cf_image_share_create(const struct cf_config* c, unsigned flags,
                              cf_image_share* out, cf_error* err) {
    (void)c;
    (void)flags;
    (void)out;
    return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL, "%s", share_off);
}

cf_bool cf_image_share_map(cf_image_share* s, long handle, cf_error* err) {
    (void)s;
    (void)handle;
    return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL, "%s", share_off);
}

void cf_image_share_close(cf_image_share* s) {
    (void)s;
}

cf_bool cf_image_share_source(cf_source* src, const char* name, int rank,
                              const cf_image_share* s, void* state, size_t state_size) {
    (void)src;
    (void)name;
    (void)rank;
    (void)s;
    (void)state;
    (void)state_size;
    return CF_FALSE;
}

#endif /* CF_WITH_IMAGE_SHARE && CF_WITH_IMAGE */
