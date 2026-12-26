/*
 * html_internal.h - what json.c lends html.c (D-313). Private to lib/serialize/src: not
 * CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_HTML_INTERNAL_H
#define CONFIGFORGE_HTML_INTERNAL_H

#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"

#include "window_internal.h"

#if CF_WITH_HTML

/* Whether a member of this name may stand at `at`; CF_FALSE with the error set. */
typedef cf_bool (*cfi_json_member_ok)(void* ctx, const char* name, size_t n,
                                      const cfi_text* t, const char* at);

/* A part of a page that is JSON, all of `t`, whose places are the page's: one value
   under `name`; or, with `ok`, an object whose members belong to the table that is
   open, each asked for first. json.c. */
CF_NODISCARD cf_bool cfi_json_part(const cfi_text* t, const char* file,
                                   const cf_doc_sink* out, const char* name, size_t n,
                                   cfi_json_member_ok ok, void* ctx, cf_error* err);

#endif /* CF_WITH_HTML */

#endif /* CONFIGFORGE_HTML_INTERNAL_H */
