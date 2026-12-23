/*
 * cf_report.h - the provenance report.
 *
 * The artifact D-16 specifies. It is the interface between the library
 * and Doctor, between ConfigForge and any foreign-ecosystem adapter,
 * and - through Report Replay - a source format the library itself has
 * to read. Changing it later breaks all three, which is why the schema
 * is versioned from v1 and why the blind and full forms are
 * distinguishable at the top rather than by inspection.
 */

#ifndef CONFIGFORGE_CF_REPORT_H
#define CONFIGFORGE_CF_REPORT_H

#include "configforge/cf_flatten.h"
#include "configforge/cf_define.h"
#include "configforge/cf_source.h"
#include "configforge/cf_explain.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CF_REPORT_SCHEMA 1

typedef enum cf_report_mode {
    /* Values omitted for sensitive keys, replaced by presence, length
       and a digest. Sensitive defaults are omitted from definition
       metadata too, whether selected or shadowed. Every Doctor rule
       but the type and range checks works on this, so an audit never
       needs the secrets. Text length and digest cover all bytes,
       including embedded NUL, without a numeric formatting limit. */
    CF_REPORT_BLIND = 0,
    /* Every value present. Needed for Report Replay, and therefore a
       credential-bearing artifact: produced deliberately, used
       immediately, deleted. */
    CF_REPORT_FULL
} cf_report_mode;

/* What a report says about itself and how much it shows. A struct the
   caller fills and cf_report_write reads, so it begins with `size` and
   1.x can append a member (D-51): start from CF_REPORT_INFO_INIT, which
   sets `size` and leaves a blind report that names nothing, then set
   what is known. */
typedef struct cf_report_info {
    size_t         size;
    cf_report_mode mode;
    const char*    profile; /* "production"; may be NULL          */
    const char*    application;
    const char*    app_version;
    const char*    generated; /* ISO 8601; the caller supplies it   */
    cf_bool        predicted; /* made from files, not a running program */
} cf_report_info;

/* clang-format off */
#define CF_REPORT_INFO_INIT {sizeof(cf_report_info), CF_REPORT_BLIND, NULL, NULL, NULL, NULL, CF_FALSE}
/* clang-format on */

/* Render the report. Measure-or-write: with a NULL buffer nothing is
   stored and the length still accumulates. `info` may be NULL, for a
   blind report that names nothing. 0, and an empty `buf`, when there is
   no key space or `info` did not start from CF_REPORT_INFO_INIT - its
   size is below 1.0's - or its mode is neither CF_REPORT_BLIND nor
   CF_REPORT_FULL. A call with no error to give refuses by writing
   nothing.
   Guarantee: strong. Key space, definitions and sources are read, never
   written; `buf` is the caller's and holds an empty string on a refusal. */
CF_API size_t cf_report_write(const cf_keyspace* ks, const cf_defset* ds,
                              const cf_source_view* sv, const cf_report_info* info,
                              char* buf, size_t cap);

/* ------------------------------------------------------------------ *
 * Misreads (D-121), internal, not exported
 * ------------------------------------------------------------------ */

#define CF_MISREAD_SLOTS 16

typedef struct cf_misread_slot {
    cf_refcount   ready; /* 0 until the slot is whole */
    unsigned char kind;
    unsigned char wanted;
    unsigned char found;
    char          key[CF_KEY_MAX]; /* cut at CF_KEY_MAX - 1 bytes */
} cf_misread_slot;

typedef struct cf_misread_log {
    cf_refcount     next; /* slots claimed */
    cf_misread_slot slot[CF_MISREAD_SLOTS];
} cf_misread_log;

/* Record one misread without a lock: a slot is claimed, written, then
   published. A repeat of one already recorded, or a seventeenth distinct
   one, is dropped. */
void cfi_misread_record(cf_misread_log* log, const char* key, size_t keylen,
                        unsigned kind, cf_type wanted, cf_type found);
/* The distinct recorded, and the i-th of them in the order first
   recorded (NULL past the end). */
size_t                 cfi_misread_count(const cf_misread_log* log);
const cf_misread_slot* cfi_misread_at(const cf_misread_log* log, size_t i);

/* Internal to cf_report, not exported: the same, with each key's
   "read" from one flag per key index, or none when `reads` is NULL, and
   a "misreads" array when `misreads` is not NULL. */
size_t cfi_report_reads(const cf_keyspace* ks, const cf_defset* ds,
                        const cf_source_view* sv, const cf_report_info* info,
                        const cf_refcount* reads, const cf_misread_log* misreads,
                        char* buf, size_t cap);

/* One key as the report writes it, alone - explain() for a machine:

     { "configforge_key": 1, "key": "server.port",
       "value": { "definition": ..., "candidates": [...], "selected": ... } }

   The object under "value" is exactly what the report holds under
   "keys.<key>", so whatever reads one reads the other. A key nobody
   supplied has no candidates and a null selection. `mode` redacts as
   the report does. Unsupported modes return 0 and an empty buffer.
   Measure-or-write; 0 without CF_WITH_REPORT.
   Guarantee: strong. As cf_report_write. */
CF_API size_t cf_report_key_write(const cf_keyspace* ks, const cf_defset* ds,
                                  const cf_source_view* sv, const char* key,
                                  size_t keylen, cf_report_mode mode, char* buf,
                                  size_t cap);

/* The definitions as a JSON Schema (draft 2020-12), for editors: a file
   that names it gets completion, documentation and validation as it is
   typed, from the contract the program declared. Design.md, section 41.

   `closed` puts "additionalProperties": false on every object, and true
   on a prefix opened with cf_defset_open, so an editor flags a misspelt
   key the way CF_UNKNOWN_REJECT does and cf_defset_schema reads the
   schema back as the same definitions. "required" is never
   written - a required key may come from the environment, so a file
   without it is not wrong - and neither is a sensitive key's default, nor
   a CF_REL_IF_EQUALS relation on one, which would show its value.
   Measure-or-write; 0 with `err` set when the keys nest deeper than
   CF_MAX_DEPTH, or in a build without CF_WITH_REPORT.
   Guarantee: strong. The definitions are read, never written; a refusal sets `err`
   and leaves an empty `buf`. */
CF_API size_t cf_schema_write(const cf_defset* ds, const char* title, cf_bool closed,
                              char* buf, size_t cap, cf_error* err);

#if CF_INTERNAL_API
/* INTERNAL (D-51, D-219): cf_schema_write with a "markdownDescription"
   beside each definition's description, for `configforge gen hover`.
   md[i] is the text for cf_defset_at(ds, i), or NULL for none; `md`
   NULL writes what cf_schema_write writes. An item of a list gets none:
   the list carries it. The texts are copied out, never kept.
   Guarantee: strong, as cf_schema_write. */
CF_API size_t cf_schema_write_hover(const cf_defset* ds, const char* title,
                                    cf_bool closed, const char* const* md, char* buf,
                                    size_t cap, cf_error* err);
#endif /* CF_INTERNAL_API */

/* ------------------------------------------------------------------ *
 * Report Replay
 *
 * A full report loaded as a source reproduces, on a developer's
 * machine, exactly the configuration a production process was running.
 * Not an approximation, and not a reconstruction from files that may
 * have changed since.
 *
 * A blind report cannot be replayed, because it has no values. That is
 * refused rather than half-applied.
 * ------------------------------------------------------------------ */

/* Guarantee: nothrow. A size. */
CF_API size_t cf_source_replay_state_size(void);

/* Guarantee: strong. The arguments are checked before `s` or `state` is touched;
   CF_FALSE leaves both as they were. The file is read at load, not here. */
CF_NODISCARD CF_API cf_bool cf_source_replay(cf_source* s, const char* name, int rank,
                                             const char* path, unsigned flags,
                                             void* state, size_t state_size);

/* Guarantee: nothrow. The load's error, or NULL when it did not fail (or `s` is not
   a replay source). */
CF_API const cf_error* cf_source_replay_error(const cf_source* s);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_REPORT_H */
