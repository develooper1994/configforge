/*
 * cf_alloc.h - allocation interface and arena.
 *
 * Every allocation in the library passes through a cf_allocator, so a
 * caller can supply their own, and so the fixed-capacity profile can
 * refuse to allocate at all rather than growing silently.
 *
 * Snapshots are immutable and are freed whole, which is exactly what
 * an arena is for: allocation is a pointer bump and release is one
 * call, with no per-object bookkeeping anywhere.
 */

#ifndef CONFIGFORGE_CF_ALLOC_H
#define CONFIGFORGE_CF_ALLOC_H

#include "configforge/cf_port.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cf_allocator {
    void* (*alloc)(void* ctx, size_t n);
    void (*release)(void* ctx, void* p);
    void* ctx;
} cf_allocator;

/* malloc and free. NULL on targets built with CF_NO_STDLIB.
   Guarantee: nothrow. NULL on a target built with CF_NO_STDLIB. */
CF_API const cf_allocator* cf_default_allocator(void);

/* ------------------------------------------------------------------ *
 * Arena
 *
 * Two flavours. A growing arena takes blocks from an allocator; a
 * fixed arena works inside a buffer the caller supplies and fails
 * cleanly when it is exhausted, which is the freestanding profile.
 * ------------------------------------------------------------------ */

typedef struct cf_arena cf_arena;

/* `block_size` is a hint: anything below 1 KiB is replaced by a sensible
   default, because an arena that takes sixty-four bytes at a time is a
   malloc wrapper with extra steps. Said out loud because a silently
   ignored parameter is how a test ends up measuring the default three
   times and reporting it as three results.
   Guarantee: strong. Nothing exists to change; NULL when the allocator fails. */
CF_NODISCARD CF_API cf_arena* cf_arena_new(const cf_allocator* a, size_t block_size);

/* Guarantee: strong. Nothing exists to change; NULL when the buffer is NULL or too
 * small. */
CF_API cf_arena* cf_arena_fixed(void* buffer, size_t size);

/* Release the arena, zeroing every byte it handed out first. A
   configuration's arena holds its values - passwords and tokens among
   them - and the text of every file it read, and memory handed back to
   an allocator is memory the next allocation, a core dump or a swap
   file can show to someone else. A fixed arena is zeroed and not
   released: the buffer is the caller's.
   Guarantee: nothrow. */
CF_API void cf_arena_free(cf_arena* ar);

/* Zero every byte the arena has handed out, without releasing it. For a
   caller who owns the arena - cf_build_in - and is done with what lived
   in it: nothing allocated from it may be used afterwards.
   Guarantee: nothrow. */
CF_API void cf_arena_wipe(cf_arena* ar);

/* The allocator this arena takes blocks from, or NULL for a fixed one.
   Needed so that deriving a configuration keeps using the allocator the
   caller supplied rather than quietly falling back to malloc.
   Guarantee: nothrow. */
CF_API const cf_allocator* cf_arena_allocator(const cf_arena* ar);

/* Guarantee: strong. NULL when a fixed arena is exhausted or the allocator refuses; the
 * arena is as it was. */
CF_API void* cf_arena_alloc(cf_arena* ar, size_t n);
/* Guarantee: strong. As cf_arena_alloc; the bytes are zeroed only once the request is
 * served. */
CF_API void* cf_arena_calloc(cf_arena* ar, size_t n);

/* Copy len bytes and terminate. Stored text is NUL-terminated in
   addition to carrying a length, so the convenience accessors are
   free and an embedded NUL is detectable by the caller.
   Guarantee: strong. As cf_arena_alloc; NULL also for a NULL `s`. */
CF_NODISCARD CF_API char* cf_arena_dup(cf_arena* ar, const char* s, size_t len);

/* Internal: whether the arena ever refused an allocation (the allocator
   said no, a fixed arena was full, or the size is past what a block
   holds). A source that failed with no reason of its own was refused
   memory when this is true, and the error says so (K-9b). */
cf_bool cfi_arena_refused(const cf_arena* ar);

/* Internal: cf_arena_alloc for a run of bytes, typed as char*. */
char* cfi_arena_bytes(cf_arena* ar, size_t n);

/* Guarantee: nothrow. */
CF_API size_t cf_arena_used(const cf_arena* ar);
/* Guarantee: nothrow. */
CF_API size_t cf_arena_capacity(const cf_arena* ar);
/* Guarantee: strong. A query; it changes nothing, and a NULL arena is not fixed. */
CF_NODISCARD CF_API cf_bool cf_arena_is_fixed(const cf_arena* ar);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_ALLOC_H */
