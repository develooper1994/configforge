/*
 * cf_numeric.h - locale-independent numeric conversion, and units.
 *
 * INTERNAL (D-51), but for cf_text_to_u64, the dates and the units: the
 * other conversions are exported for the tests, and outside the 1.x
 * promise - a minor release may change them. Their functions are declared
 * only under CF_INTERNAL_API (D-51, D-88). A program reads a number with
 * cf_value_from_text, and one whose type it does not know with
 * cf_value_infer. The units ("30s", "512MiB"; D-113, D-222) are public, in
 * their first minor release (D-89).
 *
 * strtod, atoi and printf("%f") all follow the active locale's decimal
 * separator, so a configuration file written on one machine would not
 * parse identically on another. These conversions are therefore always
 * the library's own, at every standard level and on every toolchain.
 *
 * Floating point uses exact integer digit generation (Steele & White /
 * Burger & Dybvig), which produces the shortest decimal string that
 * round-trips, identically on every platform. Decision D-25.
 */

#ifndef CONFIGFORGE_CF_NUMERIC_H
#define CONFIGFORGE_CF_NUMERIC_H

#include "configforge/cf_port.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ *
 * Integers
 * ------------------------------------------------------------------ */

/* Parse an optionally signed decimal integer. Returns CF_TRUE on
   success. Rejects overflow, empty input, and surrounding space;
   callers trim deliberately. When end is NULL the whole input must be
   consumed; otherwise *end receives the number of bytes consumed. */
#if CF_INTERNAL_API
CF_NODISCARD CF_API cf_bool cf_text_to_i64(const char* s, size_t len, cf_i64* out,
                                           size_t* end);
#endif /* CF_INTERNAL_API */

/* The decimal digits at the start of s[0..len) as a number, up to 2^64 - 1, which
   no cf_value holds: an index, a count, a size. No sign, no space and no locale.
   With `end` NULL the whole text has to be digits; otherwise *end is how many there
   were. CF_FALSE for none of them, or a number past the largest. (2.18)
   Guarantee: strong. `out` and `end` are written only on success. */
CF_NODISCARD CF_API cf_bool cf_text_to_u64(const char* s, size_t len, cf_u64* out,
                                           size_t* end);

/* ------------------------------------------------------------------ *
 * Floating point
 *
 * Disable with CF_WITH_REAL=0 on targets where CF_REAL is not needed.
 * The exact digit generator uses about 1 KB of stack, which is the
 * only part of the library that a very small target might refuse.
 * ------------------------------------------------------------------ */

/* What a program asks of the numbers a document holds, the bits of
   cf_doc_sink.numbers (D-241). (2.2) */
#define CF_NUMBERS_NO_UNDERFLOW 1u /* refuse a real that would read as 0 */
#define CF_NUMBERS_NONFINITE 2u    /* inf and nan are reals */
#define CF_NUMBERS_TEXT 4u         /* a number past the range is its text */

#if CF_WITH_REAL

/* Worst case: sign, 17 digits, point, 'e', exponent sign, 3 exponent
   digits, terminator. */
#define CF_F64_DIGITS 32

/* Write the shortest decimal string that reads back as exactly v, the sign
   of a zero included; of two shortest strings as near to v, the one whose
   last digit is even. Output is identical on every platform. Returns the
   length written, or 0 when cap is too small or v is not finite.

   NaN and infinity are deliberately not representable: a configuration
   value cannot be either, and rejecting them here keeps every codec
   from having to invent a spelling. */
#if CF_INTERNAL_API
CF_API size_t cf_f64_to_text(double v, char* buf, size_t cap);
#endif /* CF_INTERNAL_API */

/* Parse a C-locale floating point number. The decimal separator is
   always '.', never the locale's. Accepts the forms produced by
   cf_f64_to_text and the usual hand-written ones.

   Range: a number from 10^309 up, or one that would round to infinity,
   is refused. Below the smallest subnormal the result is zero, down to
   10^-400; a number under that is refused as well. The result is the
   nearest double, the even one of two as near, however many digits the
   text has. */
#if CF_INTERNAL_API
CF_NODISCARD CF_API cf_bool cf_text_to_f64(const char* s, size_t len, double* out,
                                           size_t* end);

/* cf_text_to_f64, and why the number is not what the text says: in *flags
   (NULL to ask nothing) CF_F64_UNDERFLOW when digits that are not all zero
   are too small for a double, read as zero or, under 10^-400, refused, and
   CF_F64_OVERFLOW when the number is refused as past the largest; 0 for
   any other text. (2.2, D-241) */
#define CF_F64_UNDERFLOW 1u
#define CF_F64_OVERFLOW 2u
CF_NODISCARD CF_API cf_bool cf_text_to_f64_flags(const char* s, size_t len, double* out,
                                                 size_t* end, unsigned* flags);

/* digits x 10^exp10 for a reader that has the digits already, 19 at most: the
   double that cf_text_to_f64 gives for their text, or CF_FALSE where one step
   does not settle it, and the text has to be read. (2.10) */
CF_NODISCARD CF_API cf_bool cf_f64_from_decimal(cf_u64 digits, int exp10, double* out);
#endif /* CF_INTERNAL_API */

/* A double as its IEEE 754 bit pattern, and back, by memcpy. (1.5) */
#if CF_INTERNAL_API
CF_API cf_u64 cf_f64_bits(double d);
CF_API double cf_f64_from_bits(cf_u64 bits);
#endif /* CF_INTERNAL_API */

/* A half- and a single-precision pattern (in the low 16 and 32 bits) as
   a double, exactly, the non-finite ones included. (1.5) */
#if CF_INTERNAL_API
CF_API double cf_f64_from_f16_bits(cf_u32 bits);
CF_API double cf_f64_from_f32_bits(cf_u32 bits);
#endif /* CF_INTERNAL_API */

#endif /* CF_WITH_REAL */

/* ------------------------------------------------------------------ *
 * Tier 0 type inference
 *
 * Used only when no definition exists. Deliberately timid: see the
 * Type Inference section of the specification and decision D-24.
 * ------------------------------------------------------------------ */

typedef enum cf_scalar_kind {
    CF_SCALAR_TEXT = 0,
    CF_SCALAR_BOOL,
    CF_SCALAR_INT,
    CF_SCALAR_REAL
} cf_scalar_kind;

#if CF_INTERNAL_API
CF_API cf_scalar_kind cf_infer_scalar(const char* s, size_t len);
#endif /* CF_INTERNAL_API */

/* ------------------------------------------------------------------ *
 * Dates and times (D-326)
 *
 * A configuration has no type for a date: its value is the text, which every reader
 * gives in one form. These read such a text, and write one. The grammar is RFC 3339's
 * (`2026-12-27T10:00:00.5+03:00`) and what TOML takes beside it: a space for the `T`,
 * a time without seconds, a date alone, a time alone, and both without an offset. No
 * locale, no table of time zones and no call of the platform, so the answer is the
 * same everywhere. (2.14)
 * ------------------------------------------------------------------ */

#define CF_DATETIME_DATE 1u   /* year, month and day */
#define CF_DATETIME_TIME 2u   /* hour, minute, second and nanosecond */
#define CF_DATETIME_OFFSET 4u /* `offset`: with both others an instant */
#define CF_DATETIME_NO_ZONE                                                            \
    8u /* the offset is `-00:00`: UTC, from nobody knows where */

/* Room for any text that cf_datetime_format writes, its end included. */
#define CF_DATETIME_TEXT_MAX 40

/* What a text says, not moved to another zone. A part that `has` does not name is 0.
   The parts are all there are, so no `size` stands in front: it does not grow. */
typedef struct cf_datetime {
    unsigned has;
    int      year; /* 0 to 9999 */
    int      month;
    int      day;
    int      hour;
    int      minute;
    int      second; /* 60 in a leap second */
    cf_u32   nanosecond;
    int      offset; /* minutes east of UTC */
} cf_datetime;

/* All of a text as a date, a time or both. What is finer than a nanosecond is cut. On a
   refusal `out` is as it was and `reason`, which may be NULL, is a sentence of the
   library's own, or NULL for a missing argument.
   Guarantee: strong. */
CF_NODISCARD CF_API cf_bool cf_datetime_parse(const char* s, size_t n, cf_datetime* out,
                                              const char** reason);

/* As RFC 3339 has it: `T`, seconds always, a fraction where there is one without zeros
   at its end, `Z` for UTC. Returns the length written (the text is terminated), or 0
   with an empty string when `cap` is too small or a part is out of its range.
   Guarantee: nothrow. */
CF_API size_t cf_datetime_format(const cf_datetime* d, char* buf, size_t cap);

/* The seconds from 1970-01-01T00:00:00Z to a date and time with its offset, as POSIX
   counts them: a leap second is the one after it. Without an offset no one can say, and
   the answer is CF_FALSE. The fraction is `nanosecond`, before 1970 too.
   Guarantee: strong. */
CF_NODISCARD CF_API cf_bool cf_datetime_to_unix(const cf_datetime* d, cf_i64* seconds);

/* The way back, in UTC, for the years 0 to 9999; CF_FALSE outside them.
   Guarantee: strong. */
CF_NODISCARD CF_API cf_bool cf_datetime_from_unix(cf_i64 seconds, cf_u32 nanosecond,
                                                  cf_datetime* out);

#if CF_INTERNAL_API
/* The date, the time or both that `p` begins with: its bytes, or 0 with the reason. */
CF_NODISCARD CF_API size_t cfi_datetime_read(const char* p, size_t n, cf_datetime* out,
                                             const char** why);
#endif /* CF_INTERNAL_API */

/* ------------------------------------------------------------------ *
 * Units: durations and sizes (D-113, D-222)
 *
 * `"1h30m"` and `"512MiB"` read as the whole number of the unit's base
 * (5400000 ms, 536870912 B). A unit is an open value: the two built-in
 * ones are reached through cf_unit_duration_get and cf_unit_size_get
 * (functions, not data, so that a shared library on every platform
 * exports them), and a program writes a cf_unit of its own with its own
 * parser. The parsers know no configuration: cf_def.unit (cf_define.h)
 * is what binds a key to one. Every abbreviation the two read is a row
 * of the table in docs/Guide.md, "Durations and sizes".
 *
 * Notation: case-sensitive, no whitespace, no locale. A fraction ("1.5h")
 * is read when the result is a whole number of base units, and refused
 * otherwise, never rounded. A bare number is the base unit. A suffixed
 * form has no sign. Every product and sum is checked against the
 * largest cf_i64 before it is made; an overflow is a refusal.
 * ------------------------------------------------------------------ */

/* The base of a duration: CF_UNIT_BASE_DEFAULT is the unit's own (ms for a
   duration, B for a size); a duration also takes seconds or microseconds. */
#define CF_UNIT_BASE_DEFAULT 0
#define CF_UNIT_BASE_S 1
#define CF_UNIT_BASE_US 2

typedef struct cf_unit_options {
    size_t  size;       /* sizeof(cf_unit_options): set by cf_unit_options_init */
    int     base;       /* CF_UNIT_BASE_DEFAULT, or a duration's CF_UNIT_BASE_S/_US */
    cf_bool allow_bare; /* CF_TRUE (default): "30" is 30 base units; else refused */
    cf_bool calendar;   /* CF_FALSE (default): a month or a year is refused as
                           "is ambiguous: use days"; CF_TRUE: month 30 d, year 365 d */
    cf_bool bare_si;    /* CF_FALSE (default): a size's bare K, M, G, T are IEC
                           (1024^n), as Kubernetes and the JVM read them; CF_TRUE: SI */
} cf_unit_options;

/* The defaults above. A NULL pointer is accepted and left alone.
   Guarantee: nothrow. */
CF_API void cf_unit_options_init(cf_unit_options* o);

typedef struct cf_unit {
    size_t      size; /* sizeof(cf_unit) */
    const char* name; /* "duration", "size": what a refusal and the schema call it */
    /* Text to number. CF_TRUE with *out, or CF_FALSE with *reason a static
       sentence ("is ambiguous: use days", "is not a whole number of ms",
       "overflows") or NULL. */
    cf_bool (*parse)(const struct cf_unit* u, const char* s, size_t n, cf_i64* out,
                     const char** reason);
    /* Number to text, the text `explain` shows: the length written, 0 and an
       empty string when `cap` is too small. */
    size_t (*format)(const struct cf_unit* u, cf_i64 v, char* buf, size_t cap);
    cf_unit_options options; /* the unit's own defaults; a program copies the unit and
                                changes them */
} cf_unit;

/* The two built-in units, valid for the life of the program.
   Guarantee: nothrow. */
CF_API const cf_unit* cf_unit_duration_get(void);
CF_API const cf_unit* cf_unit_size_get(void);

/* `u->parse`, usable alone: NULL arguments (no unit, no text, no place for the
   number) are refused. `reason` may be NULL, and is NULL on a refusal that has
   no sentence of its own (the text is not in the unit's notation).
   Guarantee: strong. */
CF_NODISCARD CF_API cf_bool cf_unit_parse(const cf_unit* u, const char* s, size_t n,
                                          cf_i64* out, const char** reason);

/* `u->format`: a duration as "1h30m", a size as "512MiB" (the largest exact
   suffix), a negative number as the bare number. Returns the length written
   (the text is terminated), or 0 with an empty string when `cap` is too small
   or the unit has no formatter.
   Guarantee: nothrow. */
CF_API size_t cf_unit_format(const cf_unit* u, cf_i64 v, char* buf, size_t cap);

/* The helper for a unit of a program's own: a table of abbreviations, so that the
   program writes only the table. A term is an abbreviation and its factor in
   the table's finest unit; a factor of 0 names a spelling that is recognised and
   refused with the table's `refused` sentence (a month, say). */
typedef struct cf_unit_term {
    const char* name;
    cf_i64      factor;
} cf_unit_term;

typedef struct cf_unit_table {
    size_t size; /* sizeof(cf_unit_table): a member is read only where
                    it reaches (D-252) */
    const cf_unit_term* terms;
    size_t              count;
    cf_i64              per_base; /* finest units in one base unit: 1..4294967295 */
    cf_bool             sum;      /* CF_TRUE: "1h30m", terms strictly decreasing;
                                     CF_FALSE: one term */
    cf_bool     allow_bare;       /* a bare number is the base unit */
    const char* not_whole;        /* the reason for a result that is no whole number of
                                     base units (NULL: "is not a whole number") */
    const char* refused;          /* the reason for a term whose factor is 0 */
} cf_unit_table;

/* One term, or a sum of terms, `number` and an abbreviation, read exactly (no
   floating point): the notation above, over this table. A bare number
   (optionally signed) is the base unit when `allow_bare`. A table whose
   `size` does not reach `refused` is refused, as any other wrong table is.
   2.1's experimental `cf_unit_table_parse` read the table without `size`; it
   is gone rather than kept under its old name, so a program built against
   2.1 fails to load instead of having its table read at the wrong offsets
   (D-252).
   Guarantee: strong. */
CF_NODISCARD CF_API cf_bool cf_unit_table_read(const cf_unit_table* t, const char* s,
                                               size_t n, cf_i64* out,
                                               const char** reason);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_NUMERIC_H */
