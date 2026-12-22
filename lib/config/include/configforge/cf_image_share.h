/*
 * cf_image_share.h - a configuration's image shared with a child process
 * (Y-13-m, D-195).
 *
 * The parent writes its configuration's image (cf_image.h) into an
 * anonymous object nobody can change and hands the child its number; the
 * child maps it read-only and reads it in place as a source, with no copy
 * and no file. How the number reaches the child is the program's (an
 * environment variable, as LISTEN_FDS does; SCM_RIGHTS; on Windows
 * PROC_THREAD_ATTRIBUTE_HANDLE_LIST in its own CreateProcess): the
 * library starts no process. The child must be built with the same
 * definitions, as for any image: the image does not carry the contract.
 *
 * Linux and FreeBSD seal the object (write, shrink, grow, seal) and the
 * child refuses one without all four seals: a read-only descriptor alone
 * can be reopened for writing through /proc. macOS and the other BSDs
 * hand over a read-only descriptor of a shared memory object whose name
 * is already gone, and Windows a section handle duplicated with read
 * access only; the child refuses one that could write. The descriptor is
 * close-on-exec (D-190): a program that execs the child clears the flag
 * on that one descriptor first.
 *
 * Behind CF_WITH_IMAGE_SHARE, off by default (on in the server and full
 * profiles). Without it, and on a platform with none of these, the
 * functions stay and refuse with CF_E_CAPABILITY, saying what to do
 * instead: the Guide's recipe 4, the image in a private file.
 */

#ifndef CONFIGFORGE_CF_IMAGE_SHARE_H
#define CONFIGFORGE_CF_IMAGE_SHARE_H

#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_source.h"

#ifdef __cplusplus
extern "C" {
#endif

struct cf_config;

/* Start from CF_IMAGE_SHARE_INIT: `size` is the caller's sizeof (D-51),
   `handle` is -1 for none. */
typedef struct cf_image_share {
    size_t      size;   /* sizeof(cf_image_share)                      */
    long        handle; /* a descriptor, or a HANDLE's value; -1: none */
    const char* base;   /* the mapping, once mapped; NULL before       */
    size_t      n;      /* the image's bytes, or the mapping's         */
    void*       reserved[4];
} cf_image_share;

#define CF_IMAGE_SHARE_INIT                                                            \
    {                                                                                  \
        sizeof(cf_image_share), -1L, NULL, 0, {                                        \
            NULL, NULL, NULL, NULL                                                     \
        }                                                                              \
    }

/* Parent: the image of `c` in a sealed, read-only shared object; its
   number in out->handle, for the program to hand to the child and then
   close with cf_image_share_close. `flags` is 0 (CF_E_CAPABILITY,
   "unknown flags 0x..", otherwise).
   Guarantee: strong. `out` is written only on success; nothing is left
   open on failure. */
CF_NODISCARD CF_API cf_bool cf_image_share_create(const struct cf_config* c,
                                                  unsigned flags, cf_image_share* out,
                                                  cf_error* err);

/* Child: map `handle` read-only, refusing it unsealed or writable, and
   check the image as cf_image_open does. s->base and s->n then hold the
   mapping, until cf_image_share_close.
   Guarantee: strong. `s` is written only on success; nothing is left
   mapped on failure, and the handle stays the caller's. */
CF_NODISCARD CF_API cf_bool cf_image_share_map(cf_image_share* s, long handle,
                                               cf_error* err);

/* The mapping undone and the handle closed; `s` back to
   CF_IMAGE_SHARE_INIT's values. NULL does nothing.
   Guarantee: nothrow. */
CF_API void cf_image_share_close(cf_image_share* s);

/* A source over a mapped share, as cf_source_image_mem's over memory: the
   share must stay mapped while any configuration read from it lives.
   `state` holds cf_source_image_state_size() bytes.
   Guarantee: strong. The arguments are checked before `src` or `state` is
   touched; CF_FALSE leaves both as they were. */
CF_NODISCARD CF_API cf_bool cf_image_share_source(cf_source* src, const char* name,
                                                  int rank, const cf_image_share* s,
                                                  void* state, size_t state_size);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_IMAGE_SHARE_H */
