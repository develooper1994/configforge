/*
 * cf_edit.h - creating, changing and deleting settings, as one change.
 *
 * Reading is the snapshot's (cf_get_*, explain). Writing goes to a
 * source that can be written - a store (cf_builder_store) the program
 * granted with cf_builder_writable - and an edit gathers a change to it
 * before anything is written:
 *
 *     cf_edit* e = cf_edit_begin(cfg, "store", &err);
 *     cf_edit_set_int(e, "pool.size", 32);
 *     cf_edit_set_text(e, "log.level", "debug");
 *     cf_edit_unset(e, "feature.beta");            -- the next source down supplies it
 *     if (!cf_edit_commit(e, "admin, 2026-10-30: incident 42", &err)) { ... }
 *
 * Commit holds the whole change to the contract - the types, ranges and
 * spellings, and each key's policy (D-33) - and writes it in one
 * transaction, its note beside every value, or writes nothing and says
 * why. The snapshot does not change: rebuild, or under cf_live call
 * cf_live_commit, which commits and reloads in one step.
 *
 * An edit is used by one thread. Its strings are copied, so the caller's
 * may go as soon as each call returns.
 */

#ifndef CONFIGFORGE_CF_EDIT_H
#define CONFIGFORGE_CF_EDIT_H

#include "configforge/cf_alloc.h"
#include "configforge/cf_port.h"
#include "configforge/cf_error.h"

#ifdef __cplusplus
extern "C" {
#endif

struct cf_config;
typedef struct cf_edit cf_edit;

/* A change to `target`, a source of `c` by name. The edit keeps its own
   reference to `c`. NULL, with `err` saying why, when `c` or `target`
   is NULL or there is no memory - an edit allocates from the allocator the
   configuration was built with, and from the default one for a
   configuration built in a fixed buffer, which has none. Whether the
   source exists, can be written and may be, is asked at commit with the
   rest, so every refusal comes from one place.
   Guarantee: strong. The checks come before anything is made: on NULL, `c` is
   untouched and no edit exists; on success `c` gains one reference, which
   commit or abort gives back. */
CF_NODISCARD CF_API cf_edit* cf_edit_begin(struct cf_config* c, const char* target,
                                           cf_error* err);

/* Set a key: as text, which the contract types as it types a file's, or
   already typed. A key set twice keeps the second. False for no memory
   or a key that is not one, which commit then reports.
   Guarantee: basic. The edit stays valid: the first refusal is held for commit, the
   keys set before it stay set, and cf_edit_abort drops it. The target is not read
   or written until commit. */
CF_NODISCARD CF_API cf_bool cf_edit_set_text(cf_edit* e, const char* key,
                                             const char* value);
CF_NODISCARD CF_API cf_bool cf_edit_set_int(cf_edit* e, const char* key, cf_i64 value);
CF_NODISCARD CF_API cf_bool cf_edit_set_bool(cf_edit* e, const char* key,
                                             cf_bool value);
#if CF_WITH_REAL
CF_NODISCARD CF_API cf_bool cf_edit_set_real(cf_edit* e, const char* key, double value);
#endif

/* Delete a key from the target, so that the next source down - a file,
   the defaults - supplies it again.
   Guarantee: basic. As cf_edit_set_text. */
CF_NODISCARD CF_API cf_bool cf_edit_unset(cf_edit* e, const char* key);

/* Only what changes (2.9, D-297): of what was set and unset since the edit had `from`
   keys (cf_edit_count, 0 for all), whatever the configuration already says goes out
   of the edit again. A program can then set every key that it has - of a window with
   settings, of a struct - and write the few that the user touched; the others keep
   the source they have. With its length, "ports.count", set, the elements of a list
   are those that were set, and the ones it had beyond them are unset: in the source
   that has the list, with each element at its place, only what changed is written, and
   else the whole list, what a file has as "${...}" as that and not as its value.
   A member of an element that was not set is one that the program does not know: it
   stays, and goes with its element. A key that the edit had already counts too when it
   was set again, and what the edit had under a table unset or behind a list's length
   goes as the configuration's does: the struct written last is what is written.
   CF_E_CAPABILITY where nothing says with which. A
   key unset stands for all that is under it, but for what was set there: "site" unset
   and "site.blog.root" set leaves the site "blog".
   Guarantee: basic. As cf_edit_set_text. */
CF_NODISCARD CF_EXPERIMENTAL(2, 9) cf_bool cf_edit_changes(cf_edit* e, size_t from);

/* How many keys the edit changes.
   Guarantee: nothrow. 0 for a NULL edit. */
CF_API size_t cf_edit_count(const cf_edit* e);

/* Check and write the whole change, `note` (who, when, why) beside each
   value. Consumes the edit either way.
   Guarantee: strong. Nothing is written until the whole document is made; a
   failure leaves the target as it was and the error is the first refusal, or
   the check's. A NULL edit fails with `err` set. */
CF_NODISCARD CF_API cf_bool cf_edit_commit(cf_edit* e, const char* note, cf_error* err);

/* Internal: the allocator `c` takes its memory from, NULL for a
   configuration built in a fixed buffer. The edit's own arena comes from
   it (K-9b). */
const cf_allocator* cfi_config_allocator(const struct cf_config* c);

#if CF_INTERNAL_API
/* What a change carries beside its value: the text that a file had for it, "${...}"
   and all, which is what is written in place of the value; whether the key is the
   length of an array that no definition knows. Of cf_edit_changes: whether the edit had
   the key when it was set, since it last looked, and whether the item is its own, for
   what it found to unset or to move. */
typedef struct cfi_as_written {
    const char* text; /* NULL: the value itself */
    cf_bool     length;
    cf_bool     again;
    cf_bool     made;
} cfi_as_written;

/* cf_write, with what each item carries, or NULL.
   Guarantee: strong. As cf_write. */
struct cf_write_item;
CF_NODISCARD cf_bool cfi_write(const struct cf_config* c, const char* target,
                               const struct cf_write_item* items,
                               const cfi_as_written* raws, size_t count,
                               const char* meta, cf_error* err);

/* The configuration's keys. */
struct cf_keyspace;
const struct cf_keyspace* cfi_config_keys(const struct cf_config* c);

/* The source of that name, and the one that gave a candidate; NULL for none, and for a
   default. */
struct cf_candidate;
struct cf_source;
struct cf_value;
const struct cf_source* cfi_config_named(const struct cf_config* c, const char* name);
const struct cf_source* cfi_config_gave(const struct cf_config*    c,
                                        const struct cf_candidate* k);

/* What is written to the source `to` for the candidate `k` of `key`, so that it is read
   there as it is here: its text as it was written into `*text`, or NULL for its value,
   which a path of another place replaces in `*value`. CF_FALSE without the memory. */
CF_NODISCARD cf_bool cfi_config_rewrite(const struct cf_config* c, cf_arena* ar,
                                        const char* key, const struct cf_candidate* k,
                                        const struct cf_source* to, const char** text,
                                        struct cf_value* value);

/* The configuration that the edit was begun from.
   Guarantee: nothrow. */
CF_API const struct cf_config* cfi_edit_config(const cf_edit* e);

/* The edit refused with `err`, which commit then reports; CF_FALSE. One that was
   refused before keeps its error, and `err` is that one.
   Guarantee: nothrow. */
CF_NODISCARD CF_API cf_bool cfi_edit_refuse(cf_edit* e, cf_error* err);
#endif

/* Drop the edit; nothing is written.
   Guarantee: nothrow. A NULL edit is accepted; the edit is consumed. */
CF_API void cf_edit_abort(cf_edit* e);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_EDIT_H */
