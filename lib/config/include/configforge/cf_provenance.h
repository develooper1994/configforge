/*
 * cf_provenance.h - a provenance report of a configuration that somebody else
 * resolved.
 *
 * cf_report writes the report of a cf_config. An adapter has none: git, Spring or
 * systemd has decided, and says which file gave what. It records here what it was
 * told, and what comes out is a report that Doctor reads as any other.
 *
 *     cf_provenance* p    = cf_provenance_new(NULL);
 *     cf_report_info info = CF_REPORT_INFO_INIT;
 *
 *     cf_provenance_source(p, "global", "git", 10);
 *     cf_provenance_source(p, "local", "git", 0);
 *     cf_provenance_add(p, 10, "user.name", 9, &v, CF_FALSE, "/etc/gitconfig");
 *     cf_provenance_secret(p, NULL, 0);
 *     n = cf_provenance_report(p, &info, NULL, 0);
 *     ... cf_provenance_report(p, &info, buf, n + 1) ...
 *     cf_provenance_free(p);
 *
 * Nothing is read and nothing is decided but what wins: of a key's values, the one
 * of the lowest rank, and of two of one source the later.
 */

#ifndef CONFIGFORGE_CF_PROVENANCE_H
#define CONFIGFORGE_CF_PROVENANCE_H

#include "configforge/cf_alloc.h"
#include "configforge/cf_port.h"
#include "configforge/cf_report.h"
#include "configforge/cf_value.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cf_provenance cf_provenance;

/* An empty record, its memory from `a`, or from malloc for NULL. NULL for no
   memory. (2.18)
   Guarantee: strong. */
CF_NODISCARD CF_API cf_provenance* cf_provenance_new(const cf_allocator* a);

/* Guarantee: nothrow. NULL is nothing. */
CF_API void cf_provenance_free(cf_provenance* p);

/* A source, which the report lists in the order of these calls: its name, what kind it
   is ("file", "env", "git") and its rank, which no other source has; the lower wins.
   Both texts are copied. It may come before or after its values. (2.18)
   Guarantee: strong. CF_FALSE for a NULL argument, a rank that is taken, no room, and
   once a report was written. */
CF_NODISCARD CF_API cf_bool cf_provenance_source(cf_provenance* p, const char* name,
                                                 const char* kind, int rank);

/* A value that the source of `rank` gives key[0..n), and where: "app.ini:14:3", or
   NULL. `as_text` is CF_TRUE for a source without types, whose `8080` may be a number.
   All of it is copied. (2.18)
   Guarantee: strong. CF_FALSE for a key that is none (cf_key_valid), no room, and once
   a report was written. */
CF_NODISCARD CF_API cf_bool cf_provenance_add(cf_provenance* p, int rank,
                                              const char* key, size_t n,
                                              const cf_value* v, cf_bool as_text,
                                              const char* at);

/* The key is a secret: a blind report has the length and a digest of its values and
   not the values. A NULL `key` is every key, for a source that may hold credentials
   anywhere. (2.18)
   Guarantee: strong. CF_FALSE for a key that is none, no room, and once a report was
   written. */
CF_NODISCARD CF_API cf_bool cf_provenance_secret(cf_provenance* p, const char* key,
                                                 size_t n);

/* The report, as cf_report_write writes one: with a NULL `buf` only the length. The
   record is closed by the first call, and may be written again. 0 and an empty `buf`
   for no room, a value whose source was not given, what cf_report_write refuses, and a
   build without CF_WITH_REPORT. (2.18)
   Guarantee: basic. The record may be closed when it fails. */
CF_API size_t cf_provenance_report(cf_provenance* p, const cf_report_info* info,
                                   char* buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_PROVENANCE_H */
