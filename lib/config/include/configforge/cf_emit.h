/*
 * cf_emit.h - writing a configuration out.
 *
 * Restricted, on purpose, to a file ConfigForge owns and rewrites in
 * full. Editing a hand-written file in place means preserving its
 * comments, its ordering and its whitespace: the parser would have to
 * keep a concrete syntax tree that every codec then maintains, and
 * getting it slightly wrong silently destroys something a person wrote.
 *
 * What "save settings" actually needs is an overrides file, which is
 * what git config, systemd drop-ins and sudoers.d all are.
 */

#ifndef CONFIGFORGE_CF_EMIT_H
#define CONFIGFORGE_CF_EMIT_H

#include "configforge/cf_file.h"
#include "configforge/cf_flatten.h"
#include "configforge/cf_serialize.h"

#ifdef __cplusplus
extern "C" {
#endif

struct cf_config;

typedef enum cf_emit_what {
    /* Every resolved key, defaults included. A complete snapshot. */
    CF_EMIT_ALL = 0,

    /* Only what a source configured, which is what an overrides file
       should contain: small, readable, and it lets a later release move
       a default the user never touched. */
    CF_EMIT_CONFIGURED,

    /* Only what one rank supplied. */
    CF_EMIT_FROM_RANK
} cf_emit_what;

/* Measure-or-write, like everything else that renders: with a NULL
   buffer nothing is stored and the length still accumulates.
   `rank` is read only for CF_EMIT_FROM_RANK.
   Refuses rather than truncates: a format with no array syntax meeting
   an array it would have to write is an error before anything is
   written, not a surprise halfway through a file. An array that `what`
   leaves out is not one it would have to write.
   A configuration nested deeper than CF_MAX_DEPTH (cf_build_options.h), or than
   the number its builder was given (cf_builder_document_write_depth),
   or the builder's larger depth (cf_builder_document_write_depth), is
   refused as CF_E_KEY: it is as deep as is asked, and a file past that
   could not be read back.
   A selected key that is both a value and a container is also CF_E_KEY.
   Literal ${ in a text value is written as $${ so construction from
   the emitted file preserves it, rather than expanding it again.
   The lower-level cf_doc_emit does not interpret or escape references.
   Whatever the reason, a refusal returns 0 with `err` set, and a buffer
   that was given holds an empty string - not the front of a document
   that the walk had written before it came to the reason.
   Guarantee: strong. The configuration is untouched; a refusal returns 0 with
   `err` set and an empty `buf`, and the size needed is returned otherwise. */
CF_API size_t cf_emit(const struct cf_config* c, const char* format, cf_emit_what what,
                      int rank, char* buf, size_t cap, cf_error* err);

/* cf_emit, then cf_file_replace: `path` holds the whole document or keeps its
   old bytes. `format` NULL: cf_format_of_path(path), and a name it cannot tell
   is CF_E_CAPABILITY. `o` NULL: the defaults of cf_file_replace (CF_SYNC_COMMIT,
   one sync a save). A refusal of cf_emit keeps its own message and writes
   nothing; a failed write is cf_file_replace's `cannot write '%s': <reason>`.
   With CF_WITH_COMPRESS a path whose last extension is gzip's or zstd's
   (`app.toml.gz`) is written packed, its format told by the name without it
   (D-201); a method this build left out is refused.
   A document with the value of a CF_SENSITIVE key makes a new file with mode 0600,
   whatever the umask; one that is there keeps its mode (POSIX).
   Returns CF_TRUE when the file holds the document.
   Guarantee: strong. A failure leaves `path` as it was and `c` untouched; it
   returns CF_FALSE with `err` set. */
CF_NODISCARD CF_API cf_bool cf_emit_file(const struct cf_config* c, const char* path,
                                         const char* format, cf_emit_what what,
                                         int rank, const cf_file_options* o,
                                         cf_error* err);

/* Export configured values to a file, using the extension if format is NULL.
   This is a snapshot export, not a write back to a managed source. */
CF_INLINE cf_bool cf_write_file(const struct cf_config* c, const char* path,
                                const char* format, cf_error* err) {
    return cf_emit_file(c, path, format, CF_EMIT_CONFIGURED, 0, NULL, err);
}

/* As cf_write_file, but atomically refuses to replace any existing entry.
   When the filesystem cannot publish without replacement, fail rather
   than fall back to an overwriting save.
   Guarantee: basic. An existing entry is never replaced; a post-publication
   sync failure may leave the new file in place. */
CF_NODISCARD CF_API cf_bool cf_write_new_file(const struct cf_config* c,
                                              const char* path, const char* format,
                                              cf_error* err);

#if CF_INTERNAL_API
/* cf_emit over a key space of one's own: every key it selects (CF_EMIT_ALL),
   no definitions, and the `ndrop` keys of `drop`, which are in strcmp order,
   left out, through `codec`. What an overrides file writes (F-2a): the
   file's document with the change applied. The texts are written as the key
   space holds them, a document's own: a reference is kept and nothing is
   doubled, so a caller adding a value of its own writes each "${" in it as
   "$${" first. The same refusals as cf_emit, `codec`'s name in them.
   Guarantee: strong, as cf_emit's. */
CF_API size_t cfi_emit_keyspace(const cf_keyspace* ks, const cf_codec* codec,
                                const char* const* drop, size_t ndrop, char* buf,
                                size_t cap, cf_error* err);
#endif /* CF_INTERNAL_API */

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_EMIT_H */
