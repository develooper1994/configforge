/*
 * cf_port.h - ConfigForge portability layer.
 *
 * This is the ONLY header in the project permitted to test __STDC_VERSION__,
 * _MSC_VER, __GNUC__ or any comparable macro. Enforced by CI.
 *
 * Baseline is C89. Where the toolchain offers more, it is used - but only for
 * capability and performance, never for anything whose output is part of a
 * contract. See the Portability Layer section of the specification.
 *
 * Define CF_FORCE_PORTABLE to disable every opportunistic upgrade. CI builds
 * the whole suite both ways and compares the output byte for byte.
 */

#ifndef CONFIGFORGE_CF_PORT_H
#define CONFIGFORGE_CF_PORT_H

#include <stddef.h>
#include <stdarg.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ *
 * Standard level detection
 * ------------------------------------------------------------------ */

#if defined(CF_FORCE_PORTABLE)
#define CF_HAVE_C99 0
#define CF_HAVE_C11 0
#define CF_HAVE_C23 0
#else
#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 202311L
#define CF_HAVE_C23 1
#else
#define CF_HAVE_C23 0
#endif
#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L
#define CF_HAVE_C99 1
#else
#define CF_HAVE_C99 0
#endif
#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
#define CF_HAVE_C11 1
#else
#define CF_HAVE_C11 0
#endif
#endif

/* MSVC warns of the unnamed struct CF_C11_CHECKED_ measures (C4116, an
   error in this build); the pragma lets it pass for that one expression
   and changes no setting. Other compilers need nothing. */
#if defined(_MSC_VER)
#define CF_C11_WARN_OFF_ __pragma(warning(suppress : 4116))
#else
#define CF_C11_WARN_OFF_
#endif

/* ------------------------------------------------------------------ *
 * Build features
 *
 * In a header of their own, because there are two versions of it: the
 * source tree's holds defaults, and the one generated at configure time
 * holds the values a compiled library actually used. An installed
 * library ships the generated one, so a consumer cannot disagree with
 * it by accident - and disagreeing is not a small thing, because
 * CF_WITH_REAL decides whether cf_value's union has a double in it.
 *
 * Included here rather than where each option is used, so that every
 * translation unit agrees whether or not it includes that header. A
 * feature macro visible in one file and absent in another is how two
 * objects end up with different struct layouts.
 * ------------------------------------------------------------------ */

#include "configforge/cf_build_options.h"

/* The limits, checked where every translation unit sees them. The lower
   bounds are what the library's own messages and keys need; the upper
   ones are what its offsets can count (TOML keeps 16-bit ones). */
#if CF_KEY_MAX < 32 || CF_KEY_MAX > 65535
#error "CF_KEY_MAX must be between 32 and 65535"
#endif
#if CF_MESSAGE_MAX < 64 || CF_MESSAGE_MAX > 65535
#error "CF_MESSAGE_MAX must be between 64 and 65535"
#endif
#if CF_PATH_MAX < 64 || CF_PATH_MAX > 65535
#error "CF_PATH_MAX must be between 64 and 65535"
#endif
#if CF_MAX_DEPTH < 4 || CF_MAX_DEPTH > 1024
#error "CF_MAX_DEPTH must be between 4 and 1024"
#endif
#if CF_STREAM_WINDOW < 256 || CF_STREAM_WINDOW > 1048576
#error "CF_STREAM_WINDOW must be between 256 and 1048576"
#endif

/* ------------------------------------------------------------------ *
 * 64-bit integer
 *
 * Required. A build without one fails here rather than silently
 * narrowing CF_INT, because a value model that varies per platform
 * makes cross-platform determinism impossible.
 * ------------------------------------------------------------------ */

/* C++11 guarantees <stdint.h> even though it defines no
   __STDC_VERSION__, so it takes the same branch. */
#if CF_HAVE_C99 || (defined(__cplusplus) && __cplusplus >= 201103L)
#include <stdint.h>
typedef int64_t       cf_i64;
typedef uint64_t      cf_u64;
typedef int32_t       cf_i32;
typedef uint32_t      cf_u32;
typedef uint16_t      cf_u16;
typedef unsigned char cf_u8;
#elif defined(_MSC_VER)
typedef __int64          cf_i64;
typedef unsigned __int64 cf_u64;
typedef int              cf_i32;
typedef unsigned int     cf_u32;
typedef unsigned short   cf_u16;
typedef unsigned char    cf_u8;
#elif defined(__GNUC__) || defined(__clang__) || defined(__TINYC__)
/* long long is a compiler extension here, and the library knows it.
   __extension__ marks the declaration but does not suppress
   -Wlong-long in C++98, so the diagnostic is turned off for exactly
   these two lines rather than pushed onto every consumer as a
   -Wno-long-long they would have to discover. */
#if defined(__cplusplus) && __cplusplus < 201103L && defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wlong-long"
#endif
__extension__ typedef long long          cf_i64;
__extension__ typedef unsigned long long cf_u64;
#if defined(__cplusplus) && __cplusplus < 201103L && defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
typedef int            cf_i32;
typedef unsigned int   cf_u32;
typedef unsigned short cf_u16;
typedef unsigned char  cf_u8;
#else
#error "ConfigForge requires a 64-bit integer type. See the support matrix."
#endif

/* Computed rather than written as literals: a 64-bit literal needs the
   LL suffix, which is C99 and is rejected by -std=c89 -pedantic. This
   form is exact and needs no suffix on any toolchain. */
#define CF_U64_MAX ((cf_u64) ~(cf_u64)0)
#define CF_I64_MAX ((cf_i64)(CF_U64_MAX >> 1))
#define CF_I64_MIN (-CF_I64_MAX - 1)

/* ------------------------------------------------------------------ *
 * Boolean
 *
 * Deliberately not _Bool even where available: an ABI type must not
 * change size with the consumer's language standard.
 * ------------------------------------------------------------------ */

typedef int cf_bool;
#define CF_TRUE 1
#define CF_FALSE 0

/* ------------------------------------------------------------------ *
 * GCC's extensions
 *
 * CF_GNUC is GCC's version where GCC's extensions are really there, and
 * 0 where they are not. __GNUC__ alone cannot say: the Portable C
 * Compiler defines it as 4 to get past system headers that test for it,
 * and has neither the atomic builtins nor all of the attributes, so a
 * test of __GNUC__ chose __sync_add_and_fetch and pcc stopped at the
 * first file. Everything below asks CF_GNUC.
 * ------------------------------------------------------------------ */

#if defined(__GNUC__) && !defined(__PCC__)
#define CF_GNUC __GNUC__
#define CF_GNUC_MINOR __GNUC_MINOR__
#else
#define CF_GNUC 0
#define CF_GNUC_MINOR 0
#endif

/* ------------------------------------------------------------------ *
 * inline
 * ------------------------------------------------------------------ */

/* clang says that one in a .c file is not used; in the single file every one is. */
#if CF_HAVE_C99 && (CF_GNUC != 0)
#define CF_INLINE static inline __attribute__((unused))
#elif CF_HAVE_C99
#define CF_INLINE static inline
#elif defined(_MSC_VER)
#define CF_INLINE static __inline
#elif (CF_GNUC != 0)
#define CF_INLINE static __inline__ __attribute__((unused))
#else
#define CF_INLINE static
#endif

/* ------------------------------------------------------------------ *
 * What a later standard can say (D-53)
 *
 * The library is C89 so that it builds everywhere; a program compiled
 * as a later standard gets what that standard adds to the same
 * declarations, as the C++ header does for C++.
 *
 * CF_NODISCARD marks a call whose result is the only way to know it
 * failed - a create, a try, an open, a write. C23's and C++17's
 * [[nodiscard]], which a (void) cast silences where ignoring is meant.
 * Not GCC's warn_unused_result, which a cast does not silence, so code
 * that ignores a result on purpose would have no way to say so.
 * ------------------------------------------------------------------ */

#if CF_HAVE_C23 || (defined(__cplusplus) && __cplusplus >= 201703L) ||                 \
    (defined(_MSVC_LANG) && _MSVC_LANG >= 201703L)
#define CF_NODISCARD [[nodiscard]]
#else
#define CF_NODISCARD
#endif

/* ------------------------------------------------------------------ *
 * Export control
 *
 * CF_API marks every function a program may call. In a static build it
 * is nothing. In a shared one it is what makes the library usable at
 * all on Windows - a DLL exports only what is marked, so without it the
 * DLL exported nothing - and on ELF and Mach-O it pairs with
 * -fvisibility=hidden, so the library's internals stay internal and the
 * dynamic symbol table holds the interface and nothing else.
 *
 * CF_SHARED comes from cf_build_options.h, which states the build's
 * facts: a consumer of an installed DLL gets dllimport without being
 * told, unless it links configforge_baked, which is always static and
 * whose target defines CF_LINKS_STATIC. CF_BUILDING_LIBRARY is defined
 * only while the library's own sources compile.
 * ------------------------------------------------------------------ */

#if CF_SHARED && !defined(CF_LINKS_STATIC)
#if defined(_WIN32) || defined(__CYGWIN__)
#ifdef CF_BUILDING_LIBRARY
#define CF_API __declspec(dllexport)
#else
#define CF_API __declspec(dllimport)
#endif
#elif CF_GNUC >= 4
#define CF_API __attribute__((visibility("default")))
#else
#define CF_API
#endif
#else
#define CF_API
#endif

/* The internal tier (D-51, D-88): functions the library's own layers,
   ConfigForge Doctor and the tests call, exported from the library and
   outside the 1.x promise. They are declared only where CF_INTERNAL_API
   is 1 - the library's build, Doctor's and the tests' - so a program
   that calls one does not compile rather than break in a later minor
   release. */
#ifndef CF_INTERNAL_API
#define CF_INTERNAL_API 0
#endif

/* A function in its first minor release (D-89): exported as CF_API is,
   and outside the 1.x promise until the next minor release, which makes
   it CF_API or removes it. `major` and `minor` are the release it came
   in; gate.abi fails once the version has moved past it. */
#define CF_EXPERIMENTAL(major, minor) CF_API

/* ------------------------------------------------------------------ *
 * Compile-time assertion
 *
 * The C89 fallback is the negative-array-size idiom. The typedef name
 * carries the line number so two assertions can share a scope.
 * ------------------------------------------------------------------ */

#if CF_HAVE_C11
#define CF_STATIC_ASSERT(cond, tag) _Static_assert(cond, #tag)
#else
#define CF_SA_CAT2(a, b) a##b
#define CF_SA_CAT(a, b) CF_SA_CAT2(a, b)
#define CF_STATIC_ASSERT(cond, tag)                                                    \
    typedef char CF_SA_CAT(cf_static_assert_, __LINE__)[(cond) ? 1 : -1]
#endif

/* ------------------------------------------------------------------ *
 * Function attributes
 * ------------------------------------------------------------------ */

#if !defined(CF_FORCE_PORTABLE) && CF_GNUC
#define CF_PRINTFLIKE(fmt, first) __attribute__((format(printf, fmt, first)))
#define CF_UNUSED_RESULT __attribute__((warn_unused_result))
#define CF_LIKELY(x) __builtin_expect(!!(x), 1)
#define CF_UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
#define CF_PRINTFLIKE(fmt, first)
#define CF_UNUSED_RESULT
#define CF_LIKELY(x) (x)
#define CF_UNLIKELY(x) (x)
#endif

/* A helper kept out of its caller, so that its locals are not added to the
   caller's stack frame (gate.stack's budget): in a portable build of GCC too,
   whose frames have the same budget. */
#if CF_GNUC > 0
#define CF_NOINLINE __attribute__((noinline))
#else
#define CF_NOINLINE
#endif

/* A step of a loop put in each of its callers, where a compiler that counts them would
   call it: measured, and only where it was (D-307). */
#if CF_GNUC > 0
#define CF_IN_PLACE CF_INLINE __attribute__((always_inline))
#else
#define CF_IN_PLACE CF_INLINE
#endif

/* The one finding of MSVC's analyzer (/analyze) the library silences,
   on its own line before each statement it is wrong about, with the
   reason beside it: C6385, a read past an array, where the array was
   allocated with as many elements as the loop's bound and the analyzer
   cannot follow the count from the allocation to the index. And its
   companion: C28199, memory read as uninitialized when a library call
   it does not follow (fgets) filled it. Nothing in a build that is not
   being analyzed. */
#if defined(_PREFAST_)
#define CF_ANALYZER_COUNTED __pragma(warning(suppress : 6385))((void)0)
#define CF_ANALYZER_FILLED __pragma(warning(suppress : 28199))((void)0)
#else
#define CF_ANALYZER_COUNTED ((void)0)
#define CF_ANALYZER_FILLED ((void)0)
#endif

/* And of GCC's (-fanalyzer, which has the check since 13): -Wanalyzer-out-of-bounds, a
   read past an object, in a function that reads by a count its caller gives. The
   analyzer takes the branch of a longer count with an object that is shorter. The
   pragma stands around the function, with the reason. */
#if defined(__GNUC__) && !defined(__clang__) && (__GNUC__ >= 13)
#define CF_ANALYZER_BOUNDS 1
#endif

/* ------------------------------------------------------------------ *
 * Bits of a word
 *
 * CF_HAVE_CLZ64: the compiler counts the zeros at either end of 64 bits
 * itself, __builtin_clzll and __builtin_ctzll. CF_WORD_LITTLE: and the
 * first byte in memory is a word's lowest, so that a scan may ask a word
 * where it has to stop.
 * ------------------------------------------------------------------ */
#if defined(__GNUC__) && defined(__SIZEOF_LONG_LONG__) && (__SIZEOF_LONG_LONG__ == 8)
#define CF_HAVE_CLZ64 1
#else
#define CF_HAVE_CLZ64 0
#endif
#if CF_HAVE_CLZ64 && defined(__BYTE_ORDER__) &&                                        \
    (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
#define CF_WORD_LITTLE 1
/* The word's bytes the other way about, by one instruction. */
#define CF_WORD_SWAP(w) ((cf_u64)__builtin_bswap64(w))
#else
#define CF_WORD_LITTLE 0
#endif

/* ------------------------------------------------------------------ *
 * Registers wider than the target's
 *
 * CF_HAVE_AVX2_ASKED: a function may be compiled for AVX2 by itself, and
 * __builtin_cpu_supports asks the processor the program runs on whether
 * it has it. CF_HAVE_AVX512_ASKED: the same for AVX-512 with VBMI2. MSVC
 * has neither.
 * ------------------------------------------------------------------ */
#if (CF_GNUC > 0) && defined(__x86_64__) && !defined(_MSC_VER) &&                      \
    (defined(__clang__) || (CF_GNUC > 4) || ((CF_GNUC == 4) && (CF_GNUC_MINOR >= 9)))
#define CF_HAVE_AVX2_ASKED 1
#else
#define CF_HAVE_AVX2_ASKED 0
#endif
#if CF_HAVE_AVX2_ASKED && (defined(__clang__) || (CF_GNUC >= 8))
#define CF_HAVE_AVX512_ASKED 1
#else
#define CF_HAVE_AVX512_ASKED 0
#endif

/* ------------------------------------------------------------------ *
 * Atomic reference counting
 *
 * Snapshot acquire/release needs one atomic increment. Toolchains with
 * no atomic support get a single-threaded build, refused at compile
 * time if threads were requested. Stated in the support matrix rather
 * than hidden.
 * ------------------------------------------------------------------ */

#if defined(CF_SINGLE_THREADED)
#define CF_ATOMIC_KIND "single-threaded"
#elif !defined(CF_FORCE_PORTABLE) &&                                                   \
    (CF_GNUC > 4 || (CF_GNUC == 4 && CF_GNUC_MINOR >= 7))
#define CF_ATOMIC_GCC_ATOMIC 1
#define CF_ATOMIC_KIND "gcc __atomic"
#elif !defined(CF_FORCE_PORTABLE) &&                                                   \
    (CF_GNUC > 4 || (CF_GNUC == 4 && CF_GNUC_MINOR >= 1))
#define CF_ATOMIC_GCC_SYNC 1
#define CF_ATOMIC_KIND "gcc __sync"
#elif !defined(CF_FORCE_PORTABLE) && defined(_MSC_VER)
#define CF_ATOMIC_WIN32 1
#define CF_ATOMIC_KIND "Interlocked"
#elif !defined(CF_FORCE_PORTABLE) && CF_HAVE_C11 && !defined(__STDC_NO_ATOMICS__)
/* Any C11 compiler with the optional atomics: the portable way, for a
   toolchain that is neither GCC-like nor MSVC. */
#define CF_ATOMIC_C11 1
#define CF_ATOMIC_KIND "C11 stdatomic"
#else
#define CF_ATOMIC_NONE 1
#define CF_ATOMIC_KIND "none (single-threaded only)"
/* As the support matrix says: a toolchain with no atomics builds only
   single-threaded. Without this, TinyCC - which defines no __GNUC__ -
   built a library whose reference counts were plain additions while it
   claimed, by not saying "single-threaded", to be safe on any thread. */
#error                                                                                 \
    "no atomic operations for this compiler: build with CF_SINGLE_THREADED (-DCF_SINGLE_THREADED=ON)"
#endif

typedef struct cf_refcount {
    cf_i32 v;
} cf_refcount;

/* Returns the value after the operation. */
/* Sets the initial count. Not a plain assignment at the call site:
   the member is volatile on some builds and its spelling is this
   layer's business, not the caller's. */
#if CF_INTERNAL_API
CF_API void   cf_ref_init(cf_refcount* rc, cf_i32 n);
CF_API cf_i32 cf_ref_inc(cf_refcount* rc);
CF_API cf_i32 cf_ref_dec(cf_refcount* rc);
CF_API cf_i32 cf_ref_get(const cf_refcount* rc);
#endif /* CF_INTERNAL_API */

/* ------------------------------------------------------------------ *
 * ASCII-only character handling
 *
 * NEVER use <ctype.h>. tolower/toupper/isspace/isdigit are
 * locale-dependent: in a Turkish locale toupper('i') is 'I' with a dot
 * and tolower('I') loses it, so key normalisation through the C library
 * resolves different keys on a Turkish system than on an English one.
 * ------------------------------------------------------------------ */

CF_INLINE int cf_is_digit(int c) {
    return (c >= (int)'0') && (c <= (int)'9');
}
CF_INLINE int cf_is_upper(int c) {
    return (c >= (int)'A') && (c <= (int)'Z');
}
CF_INLINE int cf_is_lower(int c) {
    return (c >= (int)'a') && (c <= (int)'z');
}
CF_INLINE int cf_is_alpha(int c) {
    return cf_is_upper(c) || cf_is_lower(c);
}
CF_INLINE int cf_is_alnum(int c) {
    return cf_is_alpha(c) || cf_is_digit(c);
}
CF_INLINE int cf_is_space(int c) {
    return (c == (int)' ') || (c == (int)'\t') || (c == (int)'\n') ||
           (c == (int)'\r') || (c == (int)'\f') || (c == (int)'\v');
}
CF_INLINE int cf_to_lower(int c) {
    return cf_is_upper(c) ? c + ((int)'a' - (int)'A') : c;
}
CF_INLINE int cf_to_upper(int c) {
    return cf_is_lower(c) ? c - ((int)'a' - (int)'A') : c;
}

/* Byte-wise comparison. Never strcoll: ordering must be reproducible. */
#if CF_INTERNAL_API
CF_API int cf_cmp_bytes(const char* a, size_t alen, const char* b, size_t blen);
CF_API int cf_cmp_ascii_ci(const char* a, size_t alen, const char* b, size_t blen);
#endif /* CF_INTERNAL_API */

/* ------------------------------------------------------------------ *
 * Integers
 * ------------------------------------------------------------------ */

/* Worst case including sign and terminator. */
#define CF_I64_DIGITS 21

/* Write the decimal form of v. Returns the length written, or 0 when
   cap is too small. Always terminates when cap > 0. */
#if CF_INTERNAL_API
CF_API size_t cf_i64_to_text(cf_i64 v, char* buf, size_t cap);
CF_API size_t cf_u64_to_text(cf_u64 v, char* buf, size_t cap);
#endif /* CF_INTERNAL_API */

/* ------------------------------------------------------------------ *
 * Bounded formatting
 *
 * snprintf is C99. The C89 fallback is not "use sprintf" - an unbounded
 * formatter is a defect at any standard level - so a small bounded
 * formatter is implemented instead, and used unconditionally so that
 * output is identical in both portability modes.
 *
 * Supported conversions: %s %c %d %i %u %ld %li %lu %zu %x %% and the
 * ConfigForge extensions %I (cf_i64), %U (cf_u64) and %S (a const char* followed
 * by a size_t, for a slice that is not NUL-terminated). Width,
 * precision and flags are deliberately not supported; callers that
 * need alignment build it themselves. A conversion that is not one of
 * these is written as it stands, and so is the rest of the format: the
 * arguments after it cannot be told apart.
 *
 * Returns the number of characters that would have been written,
 * excluding the terminator, as snprintf does. Always NUL-terminates
 * when cap > 0.
 * ------------------------------------------------------------------ */

/* Guarantee: nothrow. The text is cut to `cap`, NUL-terminated; the return is the full
 * length. */
CF_API size_t cf_fmt(char* buf, size_t cap, const char* fmt, ...);
/* Guarantee: nothrow. As cf_fmt; an `at` past the end of `buf` writes nothing. */
CF_API size_t cf_fmt_append(char* buf, size_t cap, size_t at, const char* fmt, ...);
#if CF_INTERNAL_API
/* Guarantee: nothrow. As cf_fmt_append, of p[0, n) as a line of a terminal or a log may
 * have it: a control character, a NUL, DEL and one of C1 as "\\n", "\\x1b" and
 * "\\u0085", every other byte as it is. */
CF_API size_t cfi_fmt_shown(char* buf, size_t cap, size_t at, const char* p, size_t n);
/* Guarantee: nothrow. Whether s[0, n) has no such character. */
CF_NODISCARD CF_API cf_bool cfi_text_plain(const char* s, size_t n);
#endif
/* Guarantee: nothrow. As cf_fmt. */
CF_API size_t cf_vfmt(char* buf, size_t cap, const char* fmt, va_list ap);

/* ------------------------------------------------------------------ *
 * Build description, reported in explain() and in the provenance
 * report so that a restricted build is distinguishable from a full one.
 * ------------------------------------------------------------------ */

/* Guarantee: nothrow. */
CF_API const char* cf_port_description(void);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_PORT_H */
