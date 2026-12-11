/*
 * cf_value.h - the value model.
 *
 * Five types. Structure is a naming convention on the key, never a
 * shape in the data: see the Value Model section of the design. That
 * decision is what keeps a C implementation reasonable, because there
 * is no recursive value and therefore no ownership graph.
 */

#ifndef CONFIGFORGE_CF_VALUE_H
#define CONFIGFORGE_CF_VALUE_H

#include "configforge/cf_numeric.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The list lives in cf_type.def and is expanded here and in the two
   name functions. An enum beside a hand-written switch drifts: adding a
   type and forgetting its name gives a "?" at runtime and no diagnostic
   at all. */
typedef enum cf_type {
#define CF_TYPE_X(sym, name, json) sym,
#define CF_TYPE_LAST_X(sym, name, json) sym
#include "configforge/cf_type.def"
#undef CF_TYPE_X
#undef CF_TYPE_LAST_X
} cf_type;

typedef struct cf_text {
    const char* p; /* NUL-terminated as well as length-carrying */
    size_t      n;
} cf_text;

typedef struct cf_value {
    cf_type type;
    union {
        cf_bool b;
        cf_i64  i;
#if CF_WITH_REAL
        double r;
#endif
        cf_text t;
    } u;
} cf_value;

/* Guarantee: nothrow. */
CF_API const char* cf_type_name(cf_type t);

/* JSON Schema spells the same types differently; the report and the
   schema generator both need that spelling. Two names, one list.
   Guarantee: nothrow. */
CF_API const char* cf_type_json_name(cf_type t);

/* Guarantee: nothrow. */
CF_API void cf_value_null(cf_value* v);
/* Guarantee: nothrow. */
CF_API void cf_value_bool(cf_value* v, cf_bool b);
/* Guarantee: nothrow. */
CF_API void cf_value_int(cf_value* v, cf_i64 i);
#if CF_WITH_REAL
/* Guarantee: nothrow. */
CF_API void cf_value_real(cf_value* v, double r);
#endif
/* Guarantee: nothrow. The text is referenced, not copied. */
CF_API void cf_value_text(cf_value* v, const char* p, size_t n);

/* Convert text to the requested type. Returns CF_FALSE when the text
   does not denote a value of that type; the caller then reports a
   conversion failure naming the parameter and the source, which is
   the only place conversion errors are allowed to appear.
   Guarantee: strong. `out` is written only when the text denotes the type. */
CF_NODISCARD CF_API cf_bool cf_value_from_text(cf_type t, const char* s, size_t n,
                                               cf_value* out);

/* Infer a type from text. Used only where no definition exists, and
   deliberately timid: see decision D-24.
   Guarantee: strong. `out` is written only on success. */
CF_NODISCARD CF_API cf_bool cf_value_infer(const char* s, size_t n, cf_value* out);

/* Canonical text form. Identical on every platform, which is what
   makes the determinism hash and the golden fixtures meaningful.
   Returns the length written, or 0 when cap is too small.
   Guarantee: nothrow. When `cap` is too small, `buf` is left an empty string and the
   length is 0. */
CF_API size_t cf_value_to_text(const cf_value* v, char* buf, size_t cap);

/* Longest output cf_value_to_text can produce for a non-text value. */
#if CF_WITH_REAL
#define CF_VALUE_TEXT_MAX CF_F64_DIGITS
#else
#define CF_VALUE_TEXT_MAX CF_I64_DIGITS
#endif

/* Guarantee: nothrow. */
CF_API int cf_value_cmp(const cf_value* a, const cf_value* b);
/* Guarantee: strong. A pure comparison; it changes nothing. */
CF_NODISCARD CF_API cf_bool cf_value_equal(const cf_value* a, const cf_value* b);

/* SHA-256 (FIPS 180-4), what a fingerprint that decides is made with
   (D-184). INTERNAL: cf_sha256 is exported for the tests' vectors; the
   context and its three steps are shared by the library's components. */
typedef struct cfi_sha256 {
    cf_u32        h[8];
    cf_u64        len; /* bytes given so far */
    size_t        fill;
    unsigned char buf[64];
} cfi_sha256;

void cfi_sha256_init(cfi_sha256* s);
void cfi_sha256_update(cfi_sha256* s, const void* data, size_t n);
void cfi_sha256_final(cfi_sha256* s, unsigned char out[32]);

#if CF_INTERNAL_API
CF_API void cf_sha256(const void* p, size_t n, unsigned char out[32]);
#endif /* CF_INTERNAL_API */

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_VALUE_H */
