/*
 * json.c - the built-in JSON codec. C89.
 *
 * Written here rather than vendored, for a reason worth recording.
 * The popular C JSON libraries - cJSON, parson, jansson, yyjson - all
 * build a DOM and allocate as they go. This design needs a producer of
 * document events with exact locations and no allocation, and the one
 * streaming option, jsmn, is a tokeniser that does not unescape
 * strings. None of them fits, and the grammar is small enough that not
 * fitting is the whole argument.
 *
 * JSON is also not optional in practice: the provenance report and
 * Report Replay both speak it, so this codec is a Phase 1 item even
 * though it is listed among the formats.
 *
 * JSON5 (json5.org, 1.0.0) is a mode of the same scanner, not a second
 * reader: comments, trailing commas, identifier and single-quoted names
 * and strings, more escapes and line continuations, hexadecimal,
 * signed, Infinity and NaN numbers, and Unicode white space. A JSONC
 * file - JSON with comments and trailing commas - is JSON5, so
 * `.jsonc` chooses it too. Writing is JSON's, which is valid JSON5.
 *
 * Read as a stream (M-7), the text is a window over the feed. White space
 * and comments go by in pieces; a name, a string and a number are had whole
 * first (js_hold), in the window or gathered when they are longer, and are
 * then read as the whole document's are.
 */

#include "codecs_internal.h"
#include "doc_sink_internal.h"
#include "html_internal.h"
#include "json_internal.h"
#include "csv_internal.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#ifdef CF_PROJECTION_PILOT
#include "configforge/cf_encoding.h"
#include "projection-pilot.h"
#endif
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"
#include "lazy_internal.h"
#include "digits_internal.h"
#include "escapes_internal.h"
#include "../../text/src/vector_internal.h"
#include "number_internal.h"
#include "window_internal.h"

#include <string.h>
#include <stddef.h>

#if CF_WITH_JSON

/* ================================================================== *
 * Decoding
 * ================================================================== */

/* Where a hot function begins: a processor keeps decoded instructions by blocks of 32
   bytes, and a function that another change moved off them was 10% slower with the same
   instructions (D-307). */
#if (CF_GNUC > 0) && defined(__x86_64__)
#define JS_ALIGNED __attribute__((aligned(64)))
#else
#define JS_ALIGNED
#endif

typedef struct js_scan {
    cfi_text           t;
    const char*        file;
    const cf_doc_sink* out;
    cf_error*          err;
    char               scratch[CF_KEY_MAX];
    char*              kbuf; /* the member name: scratch, or a block the sink lent */
    size_t             kcap;
    char*              tbuf; /* a long string with escapes: NULL, or a block lent */
    size_t             tcap;
    size_t             klimit;  /* the longest a name may be (cf_sink_key_limit) */
    unsigned           numbers; /* CF_NUMBERS_* the sink asked for */
    int                depth;
    int                most; /* the levels it allows, the document the first */
    cf_bool            json5;
    cf_bool     near16;  /* a name of 15 bytes or less may be taken where it lies */
    const char* counted; /* behind the last member with a whole number */
    unsigned    run;     /* those one behind the other, up to JS_NUMBERS_RUN */
    char*       wbase;   /* in situ: the caller's writable `begin`, else NULL */
#ifdef CF_PROJECTION_PILOT
    const cf_projection_probe* probe;
#endif
} js_scan;

static const cf_text_syntax js_syntax  = {CF_BLANK_INI, CF_NL_LF, 0};
static const cf_text_syntax js5_syntax = {CF_BLANK_SPTAB, CF_NL_JSON5, CF_SYN_SLASH};

static void js_loc(const js_scan* s, const char* at, cf_loc* out) {
    out->file = s->file;
    out->line = s->t.tr.line;
    out->col  = cfi_text_col(&s->t, at);
}

static cf_bool js_fail(js_scan* s, const char* at, int reason, const char* what) {
    if (cfi_text_failed(&s->t) != CF_FALSE) {
        return CF_FALSE; /* the feed's own error is why */
    }
    return cf_text_fail_at(s->err, CF_E_SOURCE, s->file, s->t.tr.line,
                           cfi_text_col(&s->t, at), cfi_text_offset(&s->t, at), reason,
                           "%s", what);
}

/* White space and, in JSON5, comments: where there is any. */
static CF_NOINLINE cf_bool js_space_more(js_scan* s) {
    /* Or one space or one line feed. */
    if (((s->t.p + 1) < s->t.soft) && ((*s->t.p == ' ') || (*s->t.p == '\n')) &&
        ((unsigned char)(s->t.p[1] - '!') < (unsigned char)('~' - '!')) &&
        (s->t.p[1] != '/')) {
        ++s->t.p;
        if (s->t.p[-1] == '\n') {
            s->t.tr.line_start = s->t.p;
            ++s->t.tr.line;
        }
        return CF_TRUE;
    }
    /* Or the line feed that a whole document ends with, or its end. */
    if (!cfi_streamed(s->t.w) && ((s->t.end - s->t.p) <= 1) &&
        ((s->t.p == s->t.end) || (*s->t.p == '\n'))) {
        if (s->t.p != s->t.end) {
            ++s->t.p;
            s->t.tr.line_start = s->t.p;
            ++s->t.tr.line;
        }
        return CF_TRUE;
    }
    if (cfi_text_skip(&s->t, s->json5 ? &js5_syntax : &js_syntax) == CF_SKIP_UNCLOSED) {
        return js_fail(s, s->t.p, CF_REASON_TRUNCATED, "a comment is not closed");
    }
    return (!cfi_text_failed(&s->t)) ? CF_TRUE : CF_FALSE;
}

/* Most often there is nothing to skip: white space and comments begin with a
   control byte, a space, a slash or a byte past ASCII. */
CF_INLINE cf_bool js_space(js_scan* s) {
    if ((s->t.p < s->t.soft) &&
        ((unsigned char)(*s->t.p - '!') < (unsigned char)('~' - '!')) &&
        (*s->t.p != '/')) {
        return CF_TRUE;
    }
    return js_space_more(s);
}

/* k bytes onto a string being decoded, or measured with a NULL
   destination, always leaving room for its terminator. */
/* The refusal of js_put, apart from it so that js_put stays small enough
   to be inlined in js_string's loop (bench-gate: a call and a memcpy a
   byte cost JSON's plain strings 78% more instructions). */
static cf_bool js_too_long(js_scan* s) {
    return js_fail(s, s->t.p, CF_REASON_TOO_LONG, "string is too long");
}

static cf_bool js_put(js_scan* s, char* dst, size_t room, size_t cap, size_t* n,
                      const char* b, size_t k) {
    if (k >= (cap - *n)) {
        return js_too_long(s);
    }
    if ((dst != NULL) && ((*n + k) < room)) {
        (void)memcpy(dst + *n, b, k);
    }
    *n += k;
    return CF_TRUE;
}

static cf_bool js_put_cp(js_scan* s, char* dst, size_t room, size_t cap, size_t* n,
                         cf_u32 cp) {
    char   enc[4];
    size_t len = cf_text_utf8_encode(cp, enc);

    return js_put(s, dst, room, cap, n, enc, len);
}

/* The escapes of JSON and of JSON5, as data (D-102): the decoder is
   cf_text_esc_decode's, and the messages and the place of each refusal are
   this reader's. JSON5 adds \v, \0 not before a digit, \xHH, an escaped
   line break, and any other character standing for itself - but a
   digit, which is an octal escape in ECMAScript and none in JSON5. */
static const cf_text_esc_simple js_simple[]  = {{'"', 34}, {'\\', 92}, {'/', 47},
                                                {'b', 8},  {'f', 12},  {'n', 10},
                                                {'r', 13}, {'t', 9},   {0, 0}};
static const cf_text_esc_simple js5_simple[] = {
    {'"', 34}, {'\\', 92}, {'/', 47}, {'b', 8}, {'f', 12}, {'n', 10},
    {'r', 13}, {'t', 9},   {'v', 11}, {'0', 0}, {0, 0}};
static const cf_text_esc_family js_family = {
    js_simple, "", "u", "", CF_ESC_PAIRS, CF_ESC_AT_LETTER, CF_NL_NONE};
static const cf_text_esc_family js5_family = {
    js5_simple,       "x",        "u", "", CF_ESC_PAIRS | CF_ESC_NO_OCTAL,
    CF_ESC_AT_LETTER, CF_NL_JSON5};

/* What JSON's one letter after a backslash stands for, from the space on, or NUL for
   none. */
static const char js_letters[ESCAPES_LETTERS] = {
    0,    0, '"',  0, 0,    0, 0,    0, 0, 0, 0,    0, 0, 0, 0, '/', 0, 0, 0,    0,
    0,    0, 0,    0, 0,    0, 0,    0, 0, 0, 0,    0, 0, 0, 0, 0,   0, 0, 0,    0,
    0,    0, 0,    0, 0,    0, 0,    0, 0, 0, 0,    0, 0, 0, 0, 0,   0, 0, 0,    0,
    '\\', 0, 0,    0, 0,    0, '\b', 0, 0, 0, '\f', 0, 0, 0, 0, 0,   0, 0, '\n', 0,
    0,    0, '\r', 0, '\t', 0, 0,    0, 0, 0, 0,    0, 0, 0, 0, 0};

/* With s->t.p on the letter after the backslash. */
static cf_bool js_escape(js_scan* s, char* dst, size_t room, size_t cap, size_t* n) {
    cf_text_esc r;
    char        e;

    cf_text_esc_decode(s->json5 ? &js5_family : &js_family, s->t.p, s->t.end, &r);
    switch (r.kind) {
    case CF_ESC_CP:
        s->t.p += r.used;
        return js_put_cp(s, dst, room, cap, n, r.cp);
    case CF_ESC_BREAK:
        s->t.p += r.used;
        cf_text_track_line(&s->t.tr, s->t.p);
        return CF_TRUE;
    case CF_ESC_E_DIGITS:
        /* Split after the backslash, as toml.c explains. */
        if (r.letter == 'u') {
            return js_fail(s, s->t.p + r.at, CF_REASON_ESCAPE,
                           "\\"
                           "u needs four hexadecimal digits");
        }
        return js_fail(s, s->t.p + r.at, CF_REASON_ESCAPE,
                       "\\"
                       "x needs two hexadecimal digits");
    case CF_ESC_E_HIGH:
        return js_fail(s, s->t.p + r.at, CF_REASON_ESCAPE,
                       "high surrogate without a low one");
    case CF_ESC_E_LOW:
        return js_fail(s, s->t.p + r.at, CF_REASON_ESCAPE, "unpaired low surrogate");
    case CF_ESC_E_NUL_DIGIT:
        return js_fail(s, s->t.p + r.at, CF_REASON_ESCAPE,
                       "\\0 may not be followed by a digit");
    case CF_ESC_E_DIGIT:
        return js_fail(s, s->t.p + r.at, CF_REASON_ESCAPE,
                       "a digit may not be escaped");
    default:
        break;
    }
    if (!s->json5) {
        return js_fail(s, s->t.p, CF_REASON_ESCAPE, "unknown escape");
    }
    /* Any other byte, the first of a longer character included: the
       rest of it follows as ordinary string bytes. */
    e = *s->t.p;
    ++s->t.p;
    return js_put(s, dst, room, cap, n, &e, 1);
}

/* Decode, or measure with a NULL destination, using the same grammar.
   JSON5 adds single quotes, and allows a raw control character but a
   line terminator, which only a line continuation may hold. A string of `cap` bytes or
   more is refused; one of `room` or more is measured to its end, and what is at dst is
   then worth nothing. */
static size_t js_string_in(js_scan* s, char* dst, size_t room, size_t cap) {
    size_t n = 0;
    char   quote;

    if ((s->t.p >= s->t.end) ||
        !((*s->t.p == '"') || (s->json5 && (*s->t.p == '\'')))) {
        (void)js_fail(s, s->t.p, CF_REASON_SYNTAX, "expected a string");
        return (size_t)-1;
    }
    quote = *s->t.p++;
    while (s->t.p < s->t.end) {
        const size_t run =
            ((*s->t.p == '\\') || (*s->t.p == quote))
                ? 0u
                : cf_text_plain(s->t.p, (size_t)(s->t.end - s->t.p), quote);
        unsigned char c;

        if (run != 0u) {
            if (run >= (cap - n)) {
                s->t.p += cap - n - 1u;
                (void)js_too_long(s);
                return (size_t)-1;
            }
            /* In situ the two may overlap. */
            if ((dst != NULL) && (n < room) && (run < (room - n))) {
                (void)memmove(dst + n, s->t.p, run);
            }
            n += run;
            s->t.p += run;
            if (s->t.p >= s->t.end) {
                break;
            }
        }
        c = (unsigned char)*s->t.p;
        if (c == (unsigned char)quote) {
            ++s->t.p;
            if ((dst != NULL) && (n < room)) {
                dst[n] = '\0';
            }
            return n;
        }
        if ((c == '\n') || (s->json5 && (c == '\r'))) {
            (void)js_fail(s, s->t.p, CF_REASON_CONTROL,
                          "a string may not contain a raw newline");
            return (size_t)-1;
        }
        if ((c < 0x20u) && !s->json5) {
            (void)js_fail(s, s->t.p, CF_REASON_CONTROL,
                          "a string may not contain a raw control "
                          "character");
            return (size_t)-1;
        }
        if (c != '\\') {
            /* DEL, or another control byte in JSON5. */
            if (1u >= (cap - n)) {
                (void)js_too_long(s);
                return (size_t)-1;
            }
            if ((dst != NULL) && (n < room)) {
                dst[n] = (char)c;
            }
            ++n;
            ++s->t.p;
            continue;
        }
        if (s->json5 == CF_FALSE) {
            const char* const was = s->t.p;

            n = escapes_run(js_letters, CF_TRUE, &s->t.p, s->t.end, dst, room, cap, n);
            if (s->t.p != was) {
                continue;
            }
        }
        ++s->t.p;
        if (s->t.p >= s->t.end) {
            (void)js_fail(s, s->t.p, CF_REASON_TRUNCATED, "escape at end of input");
            return (size_t)-1;
        }
        if (!js_escape(s, dst, room, cap, &n)) {
            return (size_t)-1;
        }
    }
    (void)js_fail(s, s->t.p, CF_REASON_TRUNCATED, "string is not closed");
    return (size_t)-1;
}

static size_t js_string(js_scan* s, char* dst, size_t cap) {
    return js_string_in(s, dst, cap, cap);
}

/* JSON5's identifier characters: ECMAScript 5.1's IdentifierName. ASCII
   exactly; past it, any character that is not white space, since the
   letter and mark categories would need Unicode's tables. */
static cf_bool js5_is_id(cf_u32 cp, cf_bool first) {
    if (((cp >= 'a') && (cp <= 'z')) || ((cp >= 'A') && (cp <= 'Z')) || (cp == '$') ||
        (cp == '_')) {
        return CF_TRUE;
    }
    if (((cp >= '0') && (cp <= '9')) || (cp == 0x200Cu) || (cp == 0x200Du)) {
        return first ? CF_FALSE : CF_TRUE;
    }
    return ((cp >= 0x80u) && !cf_text_is_ecma_space(cp)) ? CF_TRUE : CF_FALSE;
}

/* The one escape a name may hold: a code unit, never one of a pair. */
static const cf_text_esc_simple js5_no_simple   = {'\0', 0};
static const cf_text_esc_family js5_name_family = {
    &js5_no_simple, "", "u", "", 0, CF_ESC_AT_LETTER, CF_NL_NONE};

/* An unquoted member name, decoded as js_string decodes a string. */
static size_t js5_name(js_scan* s, char* dst, size_t cap) {
    size_t  n     = 0;
    cf_bool first = CF_TRUE;

    for (;;) {
        cf_u32      cp = 0;
        const char* at = s->t.p;

        if ((s->t.p < s->t.end) && (*s->t.p == '\\')) {
            cf_text_esc r;

            cf_text_esc_decode(&js5_name_family, s->t.p + 1, s->t.end, &r);
            if ((r.kind != CF_ESC_CP) && (r.kind != CF_ESC_E_SCALAR)) {
                (void)js_fail(s, at, CF_REASON_ESCAPE,
                              "an escape in a name is \\"
                              "u and four hexadecimal digits");
                return (size_t)-1;
            }
            s->t.p += 1u + r.used;
            cp = r.cp;
            if ((r.kind != CF_ESC_CP) || !js5_is_id(cp, first)) {
                (void)js_fail(s, at, CF_REASON_ESCAPE,
                              "the escape is not a character a name may hold");
                return (size_t)-1;
            }
        } else {
            size_t k = cf_text_utf8_decode(s->t.p, s->t.end, &cp);
            if ((k == 0u) || !js5_is_id(cp, first)) {
                break;
            }
            s->t.p += k;
        }
        if (!js_put_cp(s, dst, cap, cap, &n, cp)) {
            return (size_t)-1;
        }
        first = CF_FALSE;
    }
    if (first != CF_FALSE) {
        (void)js_fail(s, s->t.p, CF_REASON_SYNTAX, "expected a member name");
        return (size_t)-1;
    }
    if ((dst != NULL) && (n < cap)) {
        dst[n] = '\0';
    }
    return n;
}

#if CF_WITH_REAL
/* The value of an integer's text, start to s->t.p, of as many digits as the least i64
   has, or one more: that one, and the real of one past it or past the largest, as an
   unsigned one may be. One of 20 digits is a u64 where it begins with 1 and has not
   wrapped, as what is left of a wrapped one has a digit less. CF_FALSE for any other.
 */
static cf_bool js_large(const js_scan* s, const char* start, cf_value* v) {
    const cf_bool     neg   = (*start == '-') ? CF_TRUE : CF_FALSE;
    const char* const from  = &start[(neg != CF_FALSE) ? 1 : 0];
    const size_t      n     = (size_t)(s->t.p - from);
    const cf_u64      least = (cf_u64)CF_I64_MAX + 1u;
    const char*       p     = from;
    cf_u64            w     = 0u;
    double            d     = 0.0;

    if ((n < DIGITS_U64) || (n > (DIGITS_U64 + 1u)) ||
        ((n > DIGITS_U64) && (*from != '1')) ||
        (digits_read_long(&p, s->t.p, &w) != n)) {
        return CF_FALSE;
    }
    if ((w == least) && (neg != CF_FALSE)) {
        cf_value_int(v, CF_I64_MIN);
        return CF_TRUE;
    }
    if ((w <= least) || ((s->numbers & CF_NUMBERS_TEXT) != 0u) ||
        ((n > DIGITS_U64) && (w < ((cf_u64)1000000000u * (cf_u64)1000000000u * 10u))) ||
        !cf_f64_from_decimal(w, 0, &d)) {
        return CF_FALSE;
    }
    cf_value_real(v, (neg != CF_FALSE) ? -d : d);
    return CF_TRUE;
}
#endif

/* A decimal number's text, start to s->t.p, as a value. JSON has one
   numeric type; ConfigForge has two. The rule is mechanical rather than
   a guess: a fractional part or an exponent makes it real, and an
   integer that does not fit becomes real with the loss recorded rather
   than silently wrapping. */
static cf_bool js_number_value(js_scan* s, const char* start, cf_bool is_real,
                               cf_value* v) {
    size_t len = (size_t)(s->t.p - start);

    if (!is_real) {
        cf_i64 i;
#if CF_WITH_REAL
        if (js_large(s, start, v) != CF_FALSE) {
            return CF_TRUE;
        }
#endif
        if (cf_text_to_i64(start, len, &i, NULL) != CF_FALSE) {
            cf_value_int(v, i);
            return CF_TRUE;
        }
        /* Too large for an integer: its text when the program asked for
           that (D-241), else it falls through to the real path. */
        if ((s->numbers & CF_NUMBERS_TEXT) != 0u) {
            cf_value_text(v, start, len);
            return CF_TRUE;
        }
    }
#if CF_WITH_REAL
    {
        double   d;
        unsigned flags = 0u;
        cf_bool  ok    = cf_text_to_f64_flags(start, len, &d, NULL, &flags);
        if ((flags & CF_F64_UNDERFLOW) != 0u &&
            (s->numbers & CF_NUMBERS_NO_UNDERFLOW) != 0u) {
            return js_fail(s, start, CF_REASON_NUMBER_RANGE, CFI_UNDERFLOW_TEXT);
        }
        if ((flags & CF_F64_OVERFLOW) != 0u && (s->numbers & CF_NUMBERS_TEXT) != 0u) {
            cf_value_text(v, start, len);
            return CF_TRUE;
        }
        if (!ok) {
            return js_fail(s, start, CF_REASON_NUMBER_RANGE,
                           "the number is out of a real's range");
        }
        cf_value_real(v, d);
        return CF_TRUE;
    }
#else
    return js_fail(s, start, CF_REASON_UNSUPPORTED,
                   "this build has no floating point support");
#endif
}

/* cf_value_int, without the call: once a number. */
CF_INLINE void js_int(cf_value* v, cf_i64 i) {
    v->type = CF_TYPE_INT;
    v->u.i  = i;
}

/* In both of its callers, which a compiler that counts them would not do: a call a
   number is 7 to 12% of a document of numbers in tables.
   A number is worth what its digits came to while they were read, as yyjson's
   read_num has it; one of more digits than a word holds is read again, as text. */
CF_IN_PLACE cf_bool js_number(js_scan* s, cf_value* v) {
    const char* const start   = s->t.p;
    const char* const end     = s->t.end;
    const char*       p       = start;
    cf_u64            w       = 0;
    cf_u64            e       = 0;
    cf_bool           is_real = CF_FALSE;
    cf_bool           less    = CF_FALSE; /* the exponent is under zero */
    const cf_bool     neg     = ((p < end) && (*p == '-')) ? CF_TRUE : CF_FALSE;
    size_t            n;
    size_t            frac = 0u;
    size_t            en   = 0u;

    /* RFC 8259, section 6, and nothing looser - the JSON Test Suite
       found 01, 2. and .5 accepted:
           number = [ "-" ] int [ frac ] [ exp ]
           int    = "0" / digit1-9 *DIGIT
           frac   = "." 1*DIGIT
           exp    = ("e" / "E") [ "-" / "+" ] 1*DIGIT */
    p += (neg != CF_FALSE) ? 1 : 0;
    n = digits_read(&p, end, &w);
    if (n == 0u) {
        s->t.p = p;
        return js_fail(s, start,
                       (neg == CF_FALSE) ? CF_REASON_SYNTAX : CF_REASON_NUMBER,
                       (neg == CF_FALSE) ? "expected a value" : "malformed number");
    }
    if ((n > 1u) && (p[-(ptrdiff_t)n] == '0')) {
        return js_fail(s, start, CF_REASON_NUMBER, "malformed number: a leading zero");
    }
    if ((p < end) && (*p == '.')) {
        is_real = CF_TRUE;
        ++p;
        frac = digits_read_long(&p, end, &w);
        if (frac == 0u) {
            return js_fail(s, start, CF_REASON_NUMBER,
                           "malformed number: no digit after the point");
        }
    }
    if ((p < end) && ((*p == 'e') || (*p == 'E'))) {
        is_real = CF_TRUE;
        ++p;
        if ((p < end) && ((*p == '+') || (*p == '-'))) {
            less = (*p == '-') ? CF_TRUE : CF_FALSE;
            ++p;
        }
        en = digits_read(&p, end, &e);
        if (en == 0u) {
            return js_fail(s, start, CF_REASON_NUMBER,
                           "malformed number: no digit in the exponent");
        }
    }
    s->t.p = p;
    if (is_real == CF_FALSE) {
        cf_i64 i = 0;

        if (digits_i64(n, w, neg, &i)) {
            js_int(v, i);
            return CF_TRUE;
        }
    }
#if CF_WITH_REAL
    if (is_real != CF_FALSE) {
        double d = 0.0;

        if (digits_f64(n + frac, w, frac, en, e, less, neg, &d)) {
            cf_value_real(v, d);
            return CF_TRUE;
        }
    }
#else
    (void)less; /* only a real has an exponent */
#endif
    return js_number_value(s, start, is_real, v);
}

/* A hexadecimal integer, s->t.p on its first digit: an integer where it
   fits, else real, as a decimal one is. */
static cf_bool js5_hex(js_scan* s, const char* start, cf_bool neg, cf_value* v) {
    const char* digits = s->t.p;
    cf_u64      mag    = 0;
    cf_bool     over   = CF_FALSE;

    if (digits_read_base(&s->t.p, s->t.end, 16u, &mag, &over) == 0u) {
        return js_fail(s, start, CF_REASON_NUMBER,
                       "malformed number: no hexadecimal digit");
    }
    if (!over && (mag <= (cf_u64)CF_I64_MAX)) {
        cf_value_int(v, neg ? -(cf_i64)mag : (cf_i64)mag);
        return CF_TRUE;
    }
    if (!over && neg && (mag == ((cf_u64)CF_I64_MAX + 1u))) {
        cf_value_int(v, CF_I64_MIN);
        return CF_TRUE;
    }
    if ((s->numbers & CF_NUMBERS_TEXT) != 0u) {
        cf_value_text(v, start, (size_t)(s->t.p - start));
        return CF_TRUE;
    }
#if CF_WITH_REAL
    {
        double      d = 0.0;
        const char* p;
        for (p = digits; p < s->t.p; ++p) {
            int digit = cf_text_hex_value((unsigned char)*p);
            d         = d * 16.0 + (double)digit;
        }
        cf_value_real(v, neg ? -d : d);
        return CF_TRUE;
    }
#else
    (void)digits; /* only a real is read from them again */
    return js_fail(s, start, CF_REASON_UNSUPPORTED,
                   "this build has no floating point support");
#endif
}

/* JSON5's numbers: ECMAScript 5.1's NumericLiteral with a sign - so
   +1, .5, 5., 0x1F, Infinity and NaN - and no octal. Infinity and NaN
   are their text, as TOML's inf and nan are: the library holds no value
   that is not finite, so a key defined as real refuses one by name. */
static cf_bool js5_number(js_scan* s, cf_value* v, cf_bool* textual) {
    const char* start   = s->t.p;
    cf_bool     neg     = CF_FALSE;
    cf_bool     is_real = CF_FALSE;
    cf_bool     any     = CF_FALSE;
    size_t      left;

    if ((*s->t.p == '+') || (*s->t.p == '-')) {
        neg = (*s->t.p == '-') ? CF_TRUE : CF_FALSE;
        ++s->t.p;
    }
    left = (size_t)(s->t.end - s->t.p);
    if (((left >= 8u) && (memcmp(s->t.p, "Infinity", 8) == 0)) ||
        ((left >= 3u) && (memcmp(s->t.p, "NaN", 3) == 0))) {
        s->t.p += (*s->t.p == 'I') ? 8 : 3;
        *textual = CF_TRUE;
        cf_value_text(v, start, (size_t)(s->t.p - start));
        return CF_TRUE;
    }
    if ((left >= 2u) && (s->t.p[0] == '0') &&
        ((s->t.p[1] == 'x') || (s->t.p[1] == 'X'))) {
        s->t.p += 2;
        return js5_hex(s, start, neg, v);
    }
    if ((s->t.p < s->t.end) && (*s->t.p == '0')) {
        ++s->t.p;
        any = CF_TRUE;
        if ((s->t.p < s->t.end) && cf_is_digit((unsigned char)*s->t.p)) {
            return js_fail(s, start, CF_REASON_NUMBER,
                           "malformed number: a leading zero");
        }
    } else {
        while ((s->t.p < s->t.end) && cf_is_digit((unsigned char)*s->t.p)) {
            ++s->t.p;
            any = CF_TRUE;
        }
    }
    if ((s->t.p < s->t.end) && (*s->t.p == '.')) {
        is_real = CF_TRUE;
        ++s->t.p;
        while ((s->t.p < s->t.end) && cf_is_digit((unsigned char)*s->t.p)) {
            ++s->t.p;
            any = CF_TRUE;
        }
    }
    if (!any) {
        return js_fail(s, start,
                       (s->t.p == start) ? CF_REASON_SYNTAX : CF_REASON_NUMBER,
                       (s->t.p == start) ? "expected a value" : "malformed number");
    }
    if ((s->t.p < s->t.end) && ((*s->t.p == 'e') || (*s->t.p == 'E'))) {
        is_real = CF_TRUE;
        ++s->t.p;
        if ((s->t.p < s->t.end) && ((*s->t.p == '+') || (*s->t.p == '-'))) {
            ++s->t.p;
        }
        if ((s->t.p >= s->t.end) || !cf_is_digit((unsigned char)*s->t.p)) {
            return js_fail(s, start, CF_REASON_NUMBER,
                           "malformed number: no digit in the exponent");
        }
        while ((s->t.p < s->t.end) && cf_is_digit((unsigned char)*s->t.p)) {
            ++s->t.p;
        }
    }
    return js_number_value(s, start, is_real, v);
}

static cf_bool js_object(js_scan* s, const char* name, size_t nlen);
static cf_bool js_array(js_scan* s, const char* name, size_t nlen);
static cf_bool js_scalar_at(js_scan* s, const char* name, size_t nlen);
static cf_bool js_text(js_scan* s, const char* name, size_t nlen);

/* The value at the cursor, which is past the white space before it and before the
   end. A container goes straight to its own reader: it needs no place and nothing
   held. '[' and '{' differ in one bit, so any other value asks once. */
CF_INLINE cf_bool js_value_at(js_scan* s, const char* name, size_t nlen) {
    if (((unsigned char)*s->t.p | 0x20u) == (unsigned char)'{') {
        return (*s->t.p == '{') ? js_object(s, name, nlen) : js_array(s, name, nlen);
    }
    return (*s->t.p == '"') ? js_text(s, name, nlen) : js_scalar_at(s, name, nlen);
}

CF_INLINE cf_bool js_value(js_scan* s, const char* name, size_t nlen) {
    if (!js_space(s)) {
        return CF_FALSE;
    }
    if (s->t.p >= s->t.end) {
        return js_fail(s, s->t.p, CF_REASON_SYNTAX, "expected a value");
    }
    return js_value_at(s, name, nlen);
}

enum {
    JS_IN_ESC    = 1u,
    JS_IN_CR     = 2u,
    JS_IN_BODY   = 4u, /* past the opening quote */
    JS_IN_JSON5  = 8u,
    JS_IN_SINGLE = 16u
};

/* A quoted string ends after its quote, or after the byte that may not be in it:
   what a missing quote makes of the rest of the document is not gathered. */
static cf_bool js_string_ends(const char* p, size_t n, size_t* i, unsigned* state) {
    const char quote = ((*state & JS_IN_SINGLE) != 0u) ? '\'' : '"';
    size_t     k     = *i;

    if ((n != 0u) && ((*state & JS_IN_BODY) == 0u)) {
        *state |= (unsigned)JS_IN_BODY;
        ++k;
    }
    while (k < n) {
        const char c = p[k];

        if ((*state & (JS_IN_ESC | JS_IN_CR)) != 0u) {
            /* A continuation's break may be two bytes. */
            if ((*state & JS_IN_CR) == 0u) {
                *state = (*state & ~(unsigned)JS_IN_ESC) |
                         ((c == '\r') ? (unsigned)JS_IN_CR : 0u);
                ++k;
                continue;
            }
            *state &= ~(unsigned)JS_IN_CR;
            if (c == '\n') {
                ++k;
                continue;
            }
        }
        if (c == '\\') {
            *state |= (unsigned)JS_IN_ESC;
        } else if ((c == quote) || (c == '\n') ||
                   (((*state & JS_IN_JSON5) != 0u) ? (c == '\r')
                                                   : ((unsigned char)c < 0x20u))) {
            *i = k + 1u;
            return CF_TRUE;
        } else {
            k += cf_text_plain(p + k, n - k, quote);
            if ((k < n) && (p[k] == c)) {
                ++k;
            }
            continue;
        }
        ++k;
    }
    *i = k;
    return CF_FALSE;
}

/* A number, a word or an unquoted name ends before a byte that none of them
   holds. Past ASCII it is a character that is looked at, whole.
   NOLINTNEXTLINE(readability-non-const-parameter): `state` as js_string_ends has it */
static cf_bool js_word_ends(const char* p, size_t n, size_t* i, unsigned* state) {
    (void)state;
    for (; *i < n; ++*i) {
        const unsigned char c = (unsigned char)p[*i];

        if (c >= 0x80u) {
            cf_u32       cp = 0;
            const size_t k  = cf_text_utf8_decode(p + *i, p + n, &cp);

            if (k == 0u) {
                return CF_FALSE;
            }
            if (cf_text_is_ecma_space(cp) != CF_FALSE) {
                return CF_TRUE;
            }
            *i += k - 1u;
        } else if (!(cf_is_digit(c) || ((c >= 'a') && (c <= 'z')) ||
                     ((c >= 'A') && (c <= 'Z')) || (c == '+') || (c == '-') ||
                     (c == '.') || (c == '_') || (c == '$') || (c == '\\'))) {
            return CF_TRUE;
        } else {
            /* every other case needs nothing */
        }
    }
    return CF_FALSE;
}

/* A stream's name or value at s->t.p, whole in hand but for a container. */
static cf_bool js_hold(js_scan* s) {
    const unsigned mode = s->json5 ? (unsigned)JS_IN_JSON5 : 0u;

    if ((*s->t.p == '{') || (*s->t.p == '[')) {
        return CF_TRUE;
    }
    if (*s->t.p == '"') {
        return cfi_text_hold(&s->t, s->out, js_string_ends, mode, s->err);
    }
    if (s->json5 && (*s->t.p == '\'')) {
        return cfi_text_hold(&s->t, s->out, js_string_ends, mode | JS_IN_SINGLE,
                             s->err);
    }
    return cfi_text_hold(&s->t, s->out, js_word_ends, 0u, s->err);
}

/* Whether c begins neither white space nor a comment, in JSON or in JSON5. */
CF_INLINE cf_bool js_solid(char c) {
    return (((unsigned char)(c - '!') < (unsigned char)('~' - '!')) && (c != '/'))
               ? CF_TRUE
               : CF_FALSE;
}

/* What stands between two members most often, a comma and then nothing, a space, or a
   line feed and its indentation, in the order yyjson tries it: CF_FALSE, and the
   cursor where it was, for anything else. */
CF_INLINE cf_bool js_comma(js_scan* s, char close) {
    const char* const soft = s->t.soft;
    const char*       p    = s->t.p;
    const char*       line = NULL;

    if (((p + 2) >= soft) || (*p != ',')) {
        return CF_FALSE;
    }
    ++p;
    if (*p == '\n') {
        ++p;
        line = p;
    }
    while ((p < soft) && (*p == ' ')) {
        ++p;
    }
    if ((p >= soft) || (js_solid(*p) == CF_FALSE) || (*p == close)) {
        return CF_FALSE;
    }
    if (line != NULL) {
        s->t.tr.line_start = line;
        ++s->t.tr.line;
    }
    s->t.p = p;
    return CF_TRUE;
}

/* What stands before a member or an element. */
enum { JS_FAILED, JS_MEMBER, JS_CLOSED };

/* So much of an indentation is stepped over a byte at a time; more is for the scan. */
#define JS_INDENT 8

/* Before a member or an element: past white space and the comma that
   separates them, or the close of the container. JSON5 allows a comma before
   the close. */
static CF_NOINLINE int js_between_more(js_scan* s, cf_bool first, char close,
                                       const char* unclosed, const char* expected) {
    /* One line feed, and then the close or the first. */
    if (((s->t.p + 1) < s->t.soft) && (*s->t.p == '\n') &&
        ((s->t.p[1] == close) || ((first != CF_FALSE) && js_solid(s->t.p[1])))) {
        const cf_bool ends = (s->t.p[1] == close) ? CF_TRUE : CF_FALSE;

        ++s->t.p;
        s->t.tr.line_start = s->t.p;
        ++s->t.tr.line;
        s->t.p += (ends != CF_FALSE) ? 1 : 0;
        return (ends != CF_FALSE) ? JS_CLOSED : JS_MEMBER;
    }
    /* A line feed and its indentation, or a space, here too, but for a run that is long
       by its look. */
    if (((s->t.soft - s->t.p) <= JS_INDENT) ||
        ((unsigned char)s->t.p[JS_INDENT] > 0x20u)) {
        const char* const soft = s->t.soft;
        const char*       p    = s->t.p;

        if ((p < soft) && (*p == '\n')) {
            ++p;
            s->t.tr.line_start = p;
            ++s->t.tr.line;
        }
        while ((p < soft) && (*p == ' ') && ((p - s->t.p) < JS_INDENT)) {
            ++p;
        }
        s->t.p = p;
        if ((p < soft) && (*p == close)) {
            ++s->t.p;
            return JS_CLOSED;
        }
        if ((p < soft) && (first != CF_FALSE) && js_solid(*p)) {
            return JS_MEMBER;
        }
    }
    if (!js_space(s)) {
        return JS_FAILED;
    }
    if (s->t.p >= s->t.end) {
        (void)js_fail(s, s->t.p, CF_REASON_TRUNCATED, unclosed);
        return JS_FAILED;
    }
    if (*s->t.p == close) {
        ++s->t.p;
        return JS_CLOSED;
    }
    if (first == CF_FALSE) {
        if (*s->t.p != ',') {
            (void)js_fail(s, s->t.p, CF_REASON_SYNTAX, expected);
            return JS_FAILED;
        }
        ++s->t.p;
        if (!js_space(s)) {
            return JS_FAILED;
        }
        if (s->t.p >= s->t.end) {
            (void)js_fail(s, s->t.p, CF_REASON_TRUNCATED, unclosed);
            return JS_FAILED;
        }
        if (*s->t.p == close) {
            if (!s->json5) {
                (void)js_fail(s, s->t.p, CF_REASON_SYNTAX, "trailing comma");
                return JS_FAILED;
            }
            ++s->t.p;
            return JS_CLOSED;
        }
    }
    return JS_MEMBER;
}

/* The same, where the comma, the close or the first member is at hand. */
CF_INLINE int js_between(js_scan* s, cf_bool first, char close, const char* unclosed,
                         const char* expected) {
    if ((first == CF_FALSE) && js_comma(s, close)) {
        return JS_MEMBER;
    }
    if (s->t.p < s->t.soft) {
        if (*s->t.p == close) {
            ++s->t.p;
            return JS_CLOSED;
        }
        if ((first != CF_FALSE) && js_solid(*s->t.p)) {
            return JS_MEMBER;
        }
    }
    return js_between_more(s, first, close, unclosed, expected);
}

/* A member name, decoded into s->kbuf. Where the sizing mode lets a key
   outgrow scratch (s->klimit), the name is measured first and the buffer
   grown to fit: each growth one reserve_work call, the block reused for the
   next name. A name past the limit is refused as a budget. */
static size_t js_member_name(js_scan* s) {
    const char*   start;
    cf_text_track saved;
    cf_bool       quoted = ((*s->t.p == '"') || (*s->t.p == '\'')) ? CF_TRUE : CF_FALSE;
    size_t        n;

    if (cfi_streamed(s->t.w) && !js_hold(s)) {
        return (size_t)-1;
    }

    if (s->klimit <= ((size_t)CF_KEY_MAX - 1u)) {
        return (s->json5 && !quoted) ? js5_name(s, s->kbuf, s->kcap)
                                     : js_string(s, s->kbuf, s->kcap);
    }
    start = s->t.p;
    saved = s->t.tr;
    n     = (s->json5 && !quoted) ? js5_name(s, NULL, (size_t)-1)
                                  : js_string(s, NULL, (size_t)-1);
    if (n == (size_t)-1) {
        return n;
    }
    if (n > s->klimit) {
        (void)js_fail(s, start, CF_REASON_BUDGET,
                      "a key is longer than the sizing cap");
        return (size_t)-1;
    }
    if (!cf_sink_grow(s->out, &s->kbuf, &s->kcap, 0, n + 1u)) {
        (void)cf_error_set(s->err, CF_E_MEMORY, NULL, s->file,
                           "no room to decode a JSON member name");
        return (size_t)-1;
    }
    s->t.p  = start;
    s->t.tr = saved;
    return (s->json5 && !quoted) ? js5_name(s, s->kbuf, s->kcap)
                                 : js_string(s, s->kbuf, s->kcap);
}

/* A member name of a whole document that has no escape, where it lies, the cursor past
   it, for a sink that takes it so (D-149); NULL, and the cursor where it was, for any
   other. A stream's window may move on to the value before the name is used. */
static const char* js_name_lies(js_scan* s, size_t* n) {
    const char* const text  = &s->t.p[1];
    const char        quote = *s->t.p;
    size_t            left;
    size_t            k;

    if (((s->numbers & CF_SINK_TEXT_LENT) == 0u) || cfi_streamed(s->t.w) ||
        ((quote != '"') && (quote != '\''))) {
        return NULL;
    }
    left = (size_t)(s->t.end - text);
    k    = cf_text_plain(text, left, quote);
    if ((k >= left) || (text[k] != quote) ||
        ((quote == '\'') && (s->json5 == CF_FALSE)) ||
        (k > ((s->klimit < s->kcap) ? s->klimit : (s->kcap - 1u)))) {
        return NULL;
    }
    s->t.p = &text[k + 1u];
    *n     = k;
    if ((k < 16u) && (s->klimit >= 16u)) {
        s->near16 = CF_TRUE;
    }
    return text;
}

#ifdef VECTOR_BYTES
/* A bit for each of the sixteen bytes at p that a string does not take as it is. */
CF_INLINE unsigned js_stops(const char* p) {
    const vector v = vector_load(p);

    return vector_mask(
        vector_or(vector_or(vector_is(v, 0x22u), vector_is(v, 0x5Cu)),
                  vector_or(vector_is(v, 0x7Fu), vector_upto(v, 0x1Fu))));
}

/* js_name_lies for a name below sixteen bytes with the colon right behind it, the
   cursor past that, where the value begins at once: what most members are. */
CF_IN_PLACE const char* js_name_near(js_scan* s, size_t* n) {
    const char* const text = &s->t.p[1];
    unsigned          stop;
    const char*       p;

    if ((s->near16 == CF_FALSE) || ((s->t.soft - text) < 24) || (*s->t.p != '"')) {
        return NULL;
    }
    stop = js_stops(text);
    if (stop == 0u) {
        s->near16 = CF_FALSE; /* the next name is as long, most often */
        return NULL;
    }
    *n = vector_first(stop);
    p  = &text[*n];
    if ((p[0] != '"') || (p[1] != ':') || (js_solid(p[2]) == CF_FALSE)) {
        return NULL;
    }
    s->t.p = &p[2];
    return text;
}
#endif

/* The value of the member whose name is in the buffer that the next name goes into. */
static cf_bool js_kept(js_scan* s, size_t klen) {
    char keep[CF_KEY_MAX];

    (void)memcpy(keep, s->kbuf, klen + 1u);
    return js_value(s, keep, klen);
}

/* Into the object at the cursor. */
CF_INLINE cf_bool js_open(js_scan* s, const char* name, size_t nlen) {
    if (++s->depth > s->most) {
        return js_fail(s, s->t.p, CF_REASON_DEPTH, "nesting is too deep");
    }
    if (!s->out->begin_table(s->out->ctx, name, nlen)) {
        return js_fail(s, s->t.p, CF_REASON_KEY, "key is not valid");
    }
    ++s->t.p; /* '{' */
    return CF_TRUE;
}

/* An object, and the objects that are members of it, of those and so on, in the one
   loop: a processor knows where the last sixteen calls return to, and guesses wrong for
   each level that is deeper. Their names are the sink's once they are begun, so that
   nothing is kept of a level but that it is there. */
static JS_ALIGNED cf_bool js_object(js_scan* s, const char* name, size_t nlen) {
    cf_bool  first = CF_TRUE;
    unsigned inner = 0u; /* the objects open in the one this was called for */

    if (js_open(s, name, nlen) == CF_FALSE) {
        return CF_FALSE;
    }
    for (;;) {
        const char* lies;
        size_t      klen = 0;
        const int   got =
            js_between(s, first, '}', "object is not closed", "expected ',' or '}'");

        if (got != JS_MEMBER) {
            if (got == JS_FAILED) {
                return CF_FALSE;
            }
            --s->depth;
            if (!s->out->end(s->out->ctx)) {
                return js_fail(s, s->t.p, CF_REASON_STORAGE, "sink refused");
            }
            if (inner == 0u) {
                return CF_TRUE;
            }
            --inner;
            first = CF_FALSE;
            continue;
        }
        first = CF_FALSE;
#ifdef VECTOR_BYTES
        lies = js_name_near(s, &klen);
        if (lies == NULL)
#endif
        {
            lies = js_name_lies(s, &klen);
            if (lies == NULL) {
                klen = js_member_name(s);
            }
            if ((klen == (size_t)-1) || !js_space(s)) {
                return CF_FALSE;
            }
            if ((s->t.p >= s->t.end) || (*s->t.p != ':')) {
                return js_fail(s, s->t.p, CF_REASON_SYNTAX, "expected ':'");
            }
            ++s->t.p;
            if (lies == NULL) {
                /* Only where the sizing mode lets a name outgrow scratch: the
                   name is consumed (begin_table, begin_array, scalar) before
                   anything reads another name into the buffer. */
                if (((klen + 1u) > sizeof(s->scratch)) ? !js_value(s, s->kbuf, klen)
                                                       : !js_kept(s, klen)) {
                    return CF_FALSE;
                }
                continue;
            }
            if (!js_space(s)) {
                return CF_FALSE;
            }
            if (s->t.p >= s->t.end) {
                return js_fail(s, s->t.p, CF_REASON_SYNTAX, "expected a value");
            }
        }
        if (*s->t.p == '{') {
            if (js_open(s, lies, klen) == CF_FALSE) {
                return CF_FALSE;
            }
            ++inner;
            first = CF_TRUE;
        } else if (!js_value_at(s, lies, klen)) {
            return CF_FALSE;
        } else {
            /* the member is read */
        }
    }
}

#ifndef CF_PROJECTION_PILOT
/* Whether a number of JSON may begin with c. */
CF_INLINE cf_bool js_numeric(char c) {
    return (cf_is_digit((unsigned char)c) || (c == '-')) ? CF_TRUE : CF_FALSE;
}

/* The number at the cursor and those that follow it in the array of a whole document,
   each as js_scalar_at reads and gives it: a list of them needs no more of what the
   other values do. JS_MEMBER where a value of another kind is at the cursor, JS_CLOSED
   where what stands behind the last number is still to be looked at. */
static JS_ALIGNED CF_NOINLINE int js_numbers(js_scan* s) {
    const cf_doc_sink* const out = s->out;
    const cf_bool            own =
        ((out->size >= (offsetof(cf_doc_sink, number) + sizeof out->number)) &&
         (out->number != NULL))
            ? CF_TRUE
            : CF_FALSE;
    cf_value v;
    cf_loc   at;

    do {
        const char* const start = s->t.p;
        cf_bool           ok;

        js_loc(s, start, &at);
        v.type = CF_TYPE_NULL; /* an analyzer cannot see that a refusal ends here */
        v.u.i  = 0;
        if (!js_number(s, &v)) {
            return JS_FAILED;
        }
        if (own != CF_FALSE) {
            ok = out->number(out->ctx, NULL, 0, &v, start, (size_t)(s->t.p - start),
                             &at);
        } else {
            ok = out->scalar(out->ctx, NULL, 0, &v, CF_FALSE, &at);
        }
        if (!ok) {
            (void)js_fail(s, start, CF_REASON_KEY, "key is not valid");
            return JS_FAILED;
        }
        if (!js_comma(s, ']')) {
            return JS_CLOSED;
        }
    } while (js_numeric(*s->t.p));
    return JS_MEMBER;
}
#endif

static JS_ALIGNED cf_bool js_array(js_scan* s, const char* name, size_t nlen) {
    cf_bool first = CF_TRUE;
    int     got;

    if (++s->depth > s->most) {
        return js_fail(s, s->t.p, CF_REASON_DEPTH, "nesting is too deep");
    }
    if (!s->out->begin_array(s->out->ctx, name, nlen)) {
        return js_fail(s, s->t.p, CF_REASON_KEY, "key is not valid");
    }
    ++s->t.p; /* '[' */
    for (;;) {
        got = js_between(s, first, ']', "array is not closed", "expected ',' or ']'");
        if (got != JS_MEMBER) {
            break;
        }
#ifndef CF_PROJECTION_PILOT
        /* From the second on: a list of one is read as any value. */
        if ((first == CF_FALSE) && js_numeric(*s->t.p) && (s->json5 == CF_FALSE) &&
            !cfi_streamed(s->t.w)) {
            cf_bool refused = CF_FALSE;

            (void)cfi_text_numbers(&s->t, s->file, s->out, &refused);
            if (refused != CF_FALSE) {
                return js_fail(s, s->t.p, CF_REASON_KEY, "key is not valid");
            }
            got = js_numbers(s);
            if (got == JS_FAILED) {
                return CF_FALSE;
            }
            if (got == JS_CLOSED) {
                continue;
            }
        }
#endif
        first = CF_FALSE;
        if (!js_value_at(s, NULL, 0)) {
            return CF_FALSE;
        }
    }
    if (got == JS_FAILED) {
        return CF_FALSE;
    }
    --s->depth;
    return s->out->end(s->out->ctx)
               ? CF_TRUE
               : js_fail(s, s->t.p, CF_REASON_STORAGE, "sink refused");
}

static cf_bool js_text_scalar(js_scan* s, const char* name, size_t nlen,
                              const cf_loc* at, const char* start, const char* text,
                              size_t n) {
    cf_value v;

    cf_value_text(&v, text, n);
    /* Typed: JSON said this is a string, so a definition that declared
       an integer has a mismatch rather than something to coerce. */
    return s->out->scalar(s->out->ctx, name, nlen, &v, CF_FALSE, at)
               ? CF_TRUE
               : cf_text_fail_at(s->err, CF_E_SOURCE, s->file, at->line, at->col,
                                 cfi_text_offset(&s->t, start), CF_REASON_KEY,
                                 "key is not valid");
}

#if CF_WITH_INSITU
/* In situ (D-181): the string is decoded over its own bytes in one pass.
   The write never passes the read: an escape only shrinks, so js_string's
   capacity, the bytes up to the input's end, is never reached, and the
   NUL lands where the closing quote was. */
static cf_bool js_text_insitu(js_scan* s, const char* name, size_t nlen,
                              const cf_loc* at) {
    const char* start = s->t.p;
    char*       text  = s->wbase + (start + 1 - s->t.base);
    size_t      n     = js_string(s, text, (size_t)(s->t.end - start));

    if (n == (size_t)-1) {
        return CF_FALSE;
    }
    return js_text_scalar(s, name, nlen, at, start, text, n);
}
#endif

/* A string value that is not handed over where it lies: decoded into the stack while it
   is measured, and again into the sink's storage where it is longer. The first such
   string has a block lent, and the next ones are decoded into that and copied. `n` is
   its length where it has no escape, and the cursor is then behind it, or -1. */
static cf_bool js_text_kept(js_scan* s, const char* name, size_t nlen, const cf_loc* at,
                            const char* start, size_t plain) {
    const cf_text_track saved = s->t.tr;
    char                local[256];
    char* const         into = (s->tbuf != NULL) ? s->tbuf : local;
    const size_t        room = (s->tbuf != NULL) ? s->tcap : sizeof local;
    char*               text = into;
    size_t              n    = plain;

    if (plain == (size_t)-1) {
        n = js_string_in(s, into, room, (size_t)-1);
        if (n == (size_t)-1) {
            return CF_FALSE;
        }
    }
#ifdef CF_PROJECTION_PILOT
    if (s->probe != NULL && s->probe->ignore_text(s->out->ctx, name, nlen)) {
        return CF_TRUE;
    }
#endif
    /* Every escape is longer than what it stands for: a string as long as its bytes has
       none, only a DEL, or in JSON5 a control character. */
    if (((s->numbers & CF_SINK_TEXT_LENT) != 0u) &&
        ((size_t)(s->t.p - start) == (n + 2u))) {
        return js_text_scalar(s, name, nlen, at, start, &start[1], n);
    }
    if (n >= sizeof local) {
        if (!cfi_doc_sink_has_text(s->out)) {
            return cf_text_fail_at(s->err, CF_E_SOURCE, s->file, at->line, at->col,
                                   cfi_text_offset(&s->t, start), CF_REASON_STORAGE,
                                   "a long string needs sink text storage");
        }
        text = s->out->reserve_text(s->out->ctx, n + 1u);
        if (text == NULL) {
            return cf_error_set(s->err, CF_E_MEMORY, NULL, s->file,
                                "no room to decode a JSON string");
        }
    }
    if (plain != (size_t)-1) {
        (void)memcpy(text, &start[1], n);
        text[n] = '\0';
    } else if (text == into) {
        /* it is there already */
    } else if (n < room) {
        (void)memcpy(text, into, n + 1u);
    } else {
        /* Measuring counted the lines a continuation holds: count again. */
        s->t.p  = start;
        s->t.tr = saved;
        if (js_string(s, text, n + 1u) == (size_t)-1) {
            return CF_FALSE;
        }
        if (n < ESCAPES_BLOCK) {
            /* Without the block the next one is decoded twice too. */
            (void)cf_sink_grow(s->out, &s->tbuf, &s->tcap, 0u, n + 1u);
        }
    }
    return js_text_scalar(s, name, nlen, at, start, text, n);
}

/* A string value. One without an escape, as most are, may be handed over where it lies
   (D-149), and has no need of the storage that js_text_kept takes. */
static JS_ALIGNED cf_bool js_text(js_scan* s, const char* name, size_t nlen) {
    const char* start;
    cf_value    v;
    cf_loc      at;
    size_t      left;
    size_t      n;

    if (cfi_streamed(s->t.w) && !js_hold(s)) {
        return CF_FALSE;
    }
    start = s->t.p;
    js_loc(s, start, &at);

#if CF_WITH_INSITU
    if (s->wbase != NULL) {
        return js_text_insitu(s, name, nlen, &at);
    }
#endif
    left = (size_t)(s->t.end - start) - 1u;
#ifdef VECTOR_BYTES
    {
        const unsigned stop =
            ((left >= VECTOR_BYTES) && (*start == '"')) ? js_stops(&start[1]) : 0u;

        n = (stop != 0u) ? vector_first(stop) : cf_text_plain(&start[1], left, *start);
    }
#else
    n = cf_text_plain(&start[1], left, *start);
#endif
    if ((n >= left) || (start[n + 1u] != *start)) {
        return js_text_kept(s, name, nlen, &at, start, (size_t)-1);
    }
    s->t.p = &start[n + 2u];
    if ((s->numbers & CF_SINK_TEXT_LENT) == 0u) {
        return js_text_kept(s, name, nlen, &at, start, n);
    }
#ifdef CF_PROJECTION_PILOT
    if (s->probe != NULL && s->probe->ignore_text(s->out->ctx, name, nlen)) {
        return CF_TRUE;
    }
#endif
    v.type  = CF_TYPE_TEXT;
    v.u.t.p = &start[1];
    v.u.t.n = n;
    return s->out->scalar(s->out->ctx, name, nlen, &v, CF_FALSE, &at)
               ? CF_TRUE
               : js_fail(s, start, CF_REASON_KEY, "key is not valid");
}

#if defined(VECTOR_BYTES) && !defined(CF_PROJECTION_PILOT)
#define JS_MEMBERS 1

/* The members with a whole number close behind each other after which js_members is
   asked: an object of a few pays nothing for it. */
#define JS_NUMBERS_RUN 2u

/* The bytes ahead that a turn of js_members reads without asking again: a quote, the
   sixteen that a name is looked for in, its colon, a space and a sign. */
#define JS_AHEAD 24

/* The members behind the value that the cursor is behind that are a comma, a name below
   sixteen bytes with no escape and a whole number, each read and given as js_scalar_at
   does: a table of numbers has no need of the way back to js_object between them. The
   cursor is left behind the last such value, for js_object to go on from there. */
static JS_ALIGNED CF_NOINLINE cf_bool js_members(js_scan* s) {
    const cf_doc_sink* const out  = s->out;
    const char* const        soft = s->t.soft;
    const cf_bool            own =
        ((out->size >= (offsetof(cf_doc_sink, number) + sizeof out->number)) &&
         (out->number != NULL))
            ? CF_TRUE
            : CF_FALSE;
    const char* p = s->t.p;
    cf_value    v;
    cf_loc      at;

    while (((soft - p) > 2) && (*p == ',')) {
        const char* line = NULL;
        const char* name;
        const char* start;
        cf_u64      w = 0;
        cf_i64      i = 0;
        unsigned    stop;
        size_t      nlen;
        size_t      n;
        cf_bool     neg;
        cf_bool     ok;

        ++p;
        if (*p == '\n') {
            ++p;
            line = p;
        }
        while ((p < soft) && (*p == ' ')) {
            ++p;
        }
        if (((soft - p) < JS_AHEAD) || (*p != '"')) {
            break;
        }
        name = &p[1];
        stop = js_stops(name);
        if (stop == 0u) {
            break;
        }
        nlen = vector_first(stop);
        p    = &name[nlen];
        if ((p[0] != '"') || (p[1] != ':')) {
            break;
        }
        p += (p[2] == ' ') ? 3 : 2;
        start = p;
        neg   = (*p == '-') ? CF_TRUE : CF_FALSE;
        p += (neg != CF_FALSE) ? 1 : 0;
        n = digits_read(&p, soft, &w);
        if ((n == 0u) || ((n > 1u) && (p[-(ptrdiff_t)n] == '0')) || (p >= soft) ||
            (*p == '.') || (((unsigned char)*p | 0x20u) == (unsigned char)'e') ||
            !digits_i64(n, w, neg, &i)) {
            break; /* another value, or one to refuse: from its comma on */
        }
        if (line != NULL) {
            s->t.tr.line_start = line;
            ++s->t.tr.line;
        }
        js_loc(s, start, &at);
        js_int(&v, i);
        s->t.p = p;
        ok = (own != CF_FALSE) ? out->number(out->ctx, name, nlen, &v, start,
                                             (size_t)(p - start), &at)
                               : out->scalar(out->ctx, name, nlen, &v, CF_FALSE, &at);
        if (!ok) {
            return js_fail(s, start, CF_REASON_KEY, "key is not valid");
        }
    }
    s->counted = s->t.p;
    return CF_TRUE;
}

/* Behind the whole number at `start` that a member had: whether js_members is asked. */
CF_INLINE cf_bool js_counted(js_scan* s, const char* start) {
    const cf_bool close = ((start - s->counted) < 24) ? CF_TRUE : CF_FALSE;

    s->counted = s->t.p;
    s->run     = (close != CF_FALSE) ? (s->run + 1u) : 0u;
    if ((s->run < JS_NUMBERS_RUN) || (s->near16 == CF_FALSE) ||
        (s->json5 != CF_FALSE)) {
        return CF_TRUE;
    }
    s->run = 0u;
    return js_members(s);
}
#endif

/* Any other value, or none. */
static JS_ALIGNED cf_bool js_scalar_at(js_scan* s, const char* name, size_t nlen) {
    cf_value    v;
    cf_loc      at;
    const char* start;
    cf_bool     textual = CF_FALSE;

    if (cfi_streamed(s->t.w) && !js_hold(s)) {
        return CF_FALSE;
    }
    start = s->t.p;
    js_loc(s, start, &at);

    switch (*s->t.p) {
    case '"':
        return js_text(s, name, nlen);

    case 't':
        if (((size_t)(s->t.end - s->t.p) < 4u) || (memcmp(s->t.p, "true", 4) != 0)) {
            return js_fail(s, start, CF_REASON_SYNTAX, "expected a value");
        }
        s->t.p += 4;
        cf_value_bool(&v, CF_TRUE);
        break;

    case 'f':
        if (((size_t)(s->t.end - s->t.p) < 5u) || (memcmp(s->t.p, "false", 5) != 0)) {
            return js_fail(s, start, CF_REASON_SYNTAX, "expected a value");
        }
        s->t.p += 5;
        cf_value_bool(&v, CF_FALSE);
        break;

    case 'n':
        if (((size_t)(s->t.end - s->t.p) < 4u) || (memcmp(s->t.p, "null", 4) != 0)) {
            return js_fail(s, start, CF_REASON_SYNTAX, "expected a value");
        }
        s->t.p += 4;
        cf_value_null(&v);
        break;

    default:
        if (s->json5 && (*s->t.p == '\'')) {
            return js_text(s, name, nlen);
        }
        v.type = CF_TYPE_NULL; /* an analyzer cannot see that a refusal ends here */
        v.u.i  = 0;
        if (s->json5 ? !js5_number(s, &v, &textual) : !js_number(s, &v)) {
            return CF_FALSE;
        }
        break;
    }
#ifdef CF_PROJECTION_PILOT
    if (s->probe != NULL && s->probe->note_int != NULL && v.type == CF_TYPE_INT) {
        s->probe->note_int(s->out->ctx, name, nlen, cfi_text_offset(&s->t, start),
                           (size_t)(s->t.p - start));
    }
#endif
    if (!textual && ((v.type == CF_TYPE_INT) || (v.type == CF_TYPE_REAL) ||
                     (v.type == CF_TYPE_TEXT))) {
        /* The literal goes with the value, or is it (D-241). */
        /* A sink with no `number` of its own is called without cf_sink_number
           between. */
        if ((s->out->size >= offsetof(cf_doc_sink, number) + sizeof s->out->number) &&
            (s->out->number != NULL)) {
            if (!s->out->number(s->out->ctx, name, nlen, &v, start,
                                (size_t)(s->t.p - start), &at)) {
                return js_fail(s, start, CF_REASON_KEY, "key is not valid");
            }
#ifdef JS_MEMBERS
            if ((name != NULL) && (v.type == CF_TYPE_INT) && !cfi_streamed(s->t.w)) {
                return js_counted(s, start);
            }
#endif
            return CF_TRUE;
        }
    }
    if (!s->out->scalar(s->out->ctx, name, nlen, &v, textual, &at)) {
        return js_fail(s, start, CF_REASON_KEY, "key is not valid");
    }
#ifdef JS_MEMBERS
    if ((name != NULL) && (v.type == CF_TYPE_INT) && !cfi_streamed(s->t.w)) {
        return js_counted(s, start);
    }
#endif
    return CF_TRUE;
}

CF_INLINE void js_start(js_scan* s, const cf_doc_sink* out, cf_error* err,
                        cf_bool json5) {
    s->out     = out;
    s->err     = err;
    s->depth   = 0;
    s->most    = (int)cfi_doc_sink_depth(out);
    s->json5   = json5;
    s->kbuf    = s->scratch;
    s->kcap    = sizeof s->scratch;
    s->tbuf    = NULL;
    s->tcap    = 0u;
    s->klimit  = cf_sink_key_limit(out);
    s->numbers = cfi_sink_numbers(out);
    s->counted = s->t.p;
    s->run     = 0u;
    s->near16  = (((s->numbers & CF_SINK_TEXT_LENT) != 0u) && !cfi_streamed(s->t.w) &&
                  (s->klimit >= 16u))
                     ? CF_TRUE
                     : CF_FALSE;
}

/* To the document's '{'. */
CF_INLINE cf_bool js_top(js_scan* s) {
    if (!js_space(s)) {
        return CF_FALSE;
    }
    if (s->t.p >= s->t.end) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->file,
                           "%s: the document is empty", s->file);
        cf_error_place_at(s->err, CF_REASON_EMPTY, 0, 0,
                          cfi_text_offset(&s->t, s->t.p));
        return CF_FALSE;
    }
    if (*s->t.p != '{') {
        return js_fail(s, s->t.p, CF_REASON_TOP_LEVEL,
                       "a configuration document must be an object");
    }
    return CF_TRUE;
}

/* Nothing but white space after it. */
CF_INLINE cf_bool js_bottom(js_scan* s) {
    /* A whole document most often ends here, or with one line feed. */
    if (((s->t.end - s->t.p) <= 1) && ((s->t.p == s->t.end) || (*s->t.p == '\n')) &&
        !cfi_streamed(s->t.w)) {
        return CF_TRUE;
    }
    if (!js_space(s)) {
        return CF_FALSE;
    }
    return (s->t.p == s->t.end) ? CF_TRUE
                                : js_fail(s, s->t.p, CF_REASON_TRAILING,
                                          "trailing text after the document");
}

/* The document, its text at s->t. */
CF_INLINE cf_bool js_document(js_scan* s, const cf_doc_sink* out, cf_error* err,
                              cf_bool json5) {
    js_start(s, out, err, json5);
    return (js_top(s) && js_object(s, NULL, 0) && js_bottom(s)) ? CF_TRUE : CF_FALSE;
}

#if CF_WITH_HTML
/* The members of the object at the cursor, into the table that is open already. */
static cf_bool js_part_members(js_scan* s, cfi_json_member_ok ok, void* ctx) {
    cf_bool first = CF_TRUE;
    int     got;

    ++s->t.p; /* '{' */
    for (;;) {
        const char* at;
        size_t      klen;

        got = js_between(s, first, '}', "object is not closed", "expected ',' or '}'");
        if (got != JS_MEMBER) {
            break;
        }
        first = CF_FALSE;
        at    = s->t.p;
        klen  = js_member_name(s);
        if ((klen == (size_t)-1) || !ok(ctx, s->kbuf, klen, &s->t, at) ||
            !js_space(s)) {
            return CF_FALSE;
        }
        if ((s->t.p >= s->t.end) || (*s->t.p != ':')) {
            return js_fail(s, s->t.p, CF_REASON_SYNTAX, "expected ':'");
        }
        ++s->t.p;
#ifdef JS_MEMBERS
        /* No run of numbers here: js_members would read the names behind this one by
           itself, and `ok` is asked about each. */
        s->run = 0u;
#endif
        if (((klen + 1u) > sizeof(s->scratch)) ? !js_value(s, s->kbuf, klen)
                                               : !js_kept(s, klen)) {
            return CF_FALSE;
        }
    }
    return (got != JS_FAILED) ? CF_TRUE : CF_FALSE;
}

cf_bool cfi_json_part(const cfi_text* t, const char* file, const cf_doc_sink* out,
                      const char* name, size_t n, cfi_json_member_ok ok, void* ctx,
                      cf_error* err) {
    js_scan s;
    cf_bool read;
#ifdef CF_PROJECTION_PILOT
    s.probe = NULL;
#endif

    s.t     = *t;
    s.file  = file;
    s.wbase = NULL;
    js_start(&s, out, err, CF_FALSE);
    s.depth = 1; /* in the page's own table */
    if (ok != NULL) {
        read = (js_top(&s) && js_part_members(&s, ok, ctx)) ? CF_TRUE : CF_FALSE;
    } else {
        read = js_value(&s, name, n);
    }
    return (read && js_bottom(&s)) ? CF_TRUE : CF_FALSE;
}
#endif /* CF_WITH_HTML */

#if CF_WITH_JSONL
/* JSON Lines (D-322): the list "rows" of the objects, one a line. The depth is the
   whole document's, so the first object is in two already. */
static cf_bool js_lines(js_scan* s, const cf_doc_sink* out, cf_error* err) {
    unsigned line  = s->t.tr.line; /* the last object's */
    cf_bool  first = CF_TRUE;

    js_start(s, out, err, CF_FALSE);
    s->depth = 2;
    if (!out->begin_table(out->ctx, NULL, 0) ||
        !out->begin_array(out->ctx, CSV_ROWS, (sizeof CSV_ROWS) - 1u)) {
        return js_fail(s, s->t.p, CF_REASON_STORAGE, "sink refused");
    }
    for (;;) {
        unsigned col;
        size_t   off;
        cf_bool  read;

        if (!js_space(s)) {
            return CF_FALSE;
        }
        if (s->t.p == s->t.end) {
            break;
        }
        if (!first && (s->t.tr.line == line)) {
            return js_fail(s, s->t.p, CF_REASON_TRAILING,
                           "trailing text after the object of this line");
        }
        if ((s->t.tr.line - line) > (first ? 0u : 1u)) {
            return js_fail(s, s->t.p, CF_REASON_STRUCTURE,
                           "an empty line before this one");
        }
        if (*s->t.p != '{') {
            return js_fail(s, s->t.p, CF_REASON_TOP_LEVEL, "a line must be an object");
        }
        first = CF_FALSE;
        line  = s->t.tr.line;
        col   = cfi_text_col(&s->t, s->t.p);
        off   = cfi_text_offset(&s->t, s->t.p);
        read  = js_object(s, NULL, 0);
        if ((s->t.tr.line != line) && !cfi_text_failed(&s->t)) {
            return cf_text_fail_at(err, CF_E_SOURCE, s->file, line, col, off,
                                   CF_REASON_STRUCTURE, "%s",
                                   "an object must end on its line");
        }
        if (!read) {
            return CF_FALSE;
        }
    }
    if (!out->end(out->ctx)) { /* the list, */
        return js_fail(s, s->t.p, CF_REASON_STORAGE, "sink refused");
    }
    return out->end(out->ctx) /* and the document */
               ? CF_TRUE
               : js_fail(s, s->t.p, CF_REASON_STORAGE, "sink refused");
}

static cf_bool jsonl_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    js_scan s;
#ifdef CF_PROJECTION_PILOT
    s.probe = NULL;
#endif

    cfi_text_open(&s.t, in);
    s.file  = (in->name != NULL) ? in->name : "<jsonl>";
    s.wbase = NULL;
    return js_lines(&s, out, err);
}
#endif /* CF_WITH_JSONL */

static cf_bool js_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err,
                         cf_bool json5, char* wbase
#ifdef CF_PROJECTION_PILOT
                         ,
                         const cf_projection_probe* probe
#endif
) {
    js_scan s;
#ifdef CF_PROJECTION_PILOT
    s.probe = probe;
#endif

    cfi_text_open(&s.t, in);
    s.file  = (in->name != NULL) ? in->name : json5 ? "<json5>" : "<json>";
    s.wbase = wbase;
    return js_document(&s, out, err, json5);
}

#if CF_WITH_STREAM
/* The scan of a feed, through the window `w`. */
static cf_bool js_open_feed(js_scan* s, cfi_window* w, cf_feed* in,
                            const cf_doc_sink* out, cf_error* err) {
#ifdef CF_PROJECTION_PILOT
    s->probe = NULL;
#endif
    if (!cfi_window_sink(w, in, out, err)) {
        return CF_FALSE;
    }
    cfi_window_utf8(w);
    if (!cfi_text_stream(&s->t, w)) {
        return CF_FALSE;
    }
    s->file  = (in->name != NULL) ? in->name : "<feed>";
    s->wbase = NULL;
    return CF_TRUE;
}

/* The same document from a feed. */
static cf_bool js_decode_feed(cf_feed* in, const cf_doc_sink* out, cf_error* err,
                              cf_bool json5) {
    cfi_window w;
    js_scan    s;

    return (js_open_feed(&s, &w, in, out, err) && js_document(&s, out, err, json5))
               ? CF_TRUE
               : CF_FALSE;
}

#if CF_WITH_JSONL
static cf_bool jsonl_decode_stream(const cf_codec* self, cf_feed* in,
                                   const cf_doc_sink* out, cf_error* err) {
    cfi_window w;
    js_scan    s;

    (void)self;
    return (js_open_feed(&s, &w, in, out, err) && js_lines(&s, out, err)) ? CF_TRUE
                                                                          : CF_FALSE;
}
#define JSONL_STREAM jsonl_decode_stream
#endif

static cf_bool json_decode_stream(const cf_codec* self, cf_feed* in,
                                  const cf_doc_sink* out, cf_error* err) {
    (void)self;
    return js_decode_feed(in, out, err, CF_FALSE);
}

static cf_bool json5_decode_stream(const cf_codec* self, cf_feed* in,
                                   const cf_doc_sink* out, cf_error* err) {
    (void)self;
    return js_decode_feed(in, out, err, CF_TRUE);
}
#define JSON_STREAM json_decode_stream
#define JSON5_STREAM json5_decode_stream
#else
#define JSON_STREAM NULL
#define JSON5_STREAM NULL
#define JSONL_STREAM NULL
#endif

static cf_bool json_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    return js_decode(in, out, err, CF_FALSE, NULL
#ifdef CF_PROJECTION_PILOT
                     ,
                     NULL
#endif
    );
}

#ifdef CF_PROJECTION_PILOT
cf_bool cfi_json_projection_probe(const cf_blob* in, const cf_doc_sink* out,
                                  cf_error* err, const cf_projection_probe* probe) {
    if (!cf_encoding_check(in->name, in->p, in->n, err)) {
        return CF_FALSE;
    }
    return js_decode(in, out, err, CF_FALSE, NULL, probe);
}
#endif

static cf_bool json5_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    return js_decode(in, out, err, CF_TRUE, NULL
#ifdef CF_PROJECTION_PILOT
                     ,
                     NULL
#endif
    );
}

#if CF_WITH_INSITU
cf_bool cfi_json_decode_insitu(char* buf, size_t n, const char* name,
                               const cf_doc_sink* out, cf_error* err) {
    cf_blob b;

    cf_blob_mem(&b, buf, n, name);
    return js_decode(&b, out, err, CF_FALSE, buf
#ifdef CF_PROJECTION_PILOT
                     ,
                     NULL
#endif
    );
}
#endif

#if CF_WITH_LAZY
/* ------------------------------------------------------------------ *
 * A lazy read (D-180): the structure by the same steps as above, with a
 * value stepped over where js_value reads it.
 * ------------------------------------------------------------------ */

static void js_lazy_scan(js_scan* s, const cf_blob* in, cf_bool json5, cf_error* err) {
#ifdef CF_PROJECTION_PILOT
    s->probe = NULL;
#endif
    cfi_text_open(&s->t, in);
    s->file  = (in->name != NULL) ? in->name : json5 ? "<json5>" : "<json>";
    s->wbase = NULL;
    js_start(s, NULL, err, json5);
}

/* Past a string. Where it ends is structure: what ends it wrongly is refused
   here, and an escape is looked at when the string is asked for. */
static cf_bool js_lazy_string(js_scan* s) {
    const char quote = *s->t.p++;

    while (s->t.p < s->t.end) {
        unsigned char c;

        s->t.p += cf_text_plain(s->t.p, (size_t)(s->t.end - s->t.p), quote);
        if (s->t.p >= s->t.end) {
            break;
        }
        c = (unsigned char)*s->t.p;
        if (c == (unsigned char)quote) {
            ++s->t.p;
            return CF_TRUE;
        }
        if ((c == '\n') || (s->json5 && (c == '\r'))) {
            return js_fail(s, s->t.p, CF_REASON_CONTROL,
                           "a string may not contain a raw newline");
        }
        if ((c < 0x20u) && !s->json5) {
            return js_fail(s, s->t.p, CF_REASON_CONTROL,
                           "a string may not contain a raw control "
                           "character");
        }
        ++s->t.p; /* a backslash, DEL, or a control byte in JSON5 */
        if (c != '\\') {
            continue;
        }
        if (s->t.p >= s->t.end) {
            return js_fail(s, s->t.p, CF_REASON_TRUNCATED, "escape at end of input");
        }
        if (s->json5 != CF_FALSE) {
            cf_text_esc r;

            cf_text_esc_decode(&js5_family, s->t.p, s->t.end, &r);
            if (r.kind == CF_ESC_BREAK) {
                s->t.p += r.used;
                cf_text_track_line(&s->t.tr, s->t.p);
                continue;
            }
        } else if ((unsigned char)*s->t.p < 0x20u) {
            return js_fail(s, s->t.p, CF_REASON_ESCAPE, "unknown escape");
        } else {
            /* the byte may be a quote, and is stepped over */
        }
        ++s->t.p;
    }
    return js_fail(s, s->t.p, CF_REASON_TRUNCATED, "string is not closed");
}

/* Past a number or a word, malformed or not, that begins at `at`. */
static size_t js_lazy_word(const js_scan* s, const char* at) {
    unsigned state = 0u;
    size_t   n     = 0;

    (void)js_word_ends(at, (size_t)(s->t.end - at), &n, &state);
    return n;
}

/* A member's name and its colon, to its value. */
static cf_bool js_lazy_name(js_scan* s, cfi_lazy_index* ix) {
    const cf_bool quoted = ((*s->t.p == '"') || (*s->t.p == '\'')) ? CF_TRUE : CF_FALSE;
    size_t        n;

    if (!cfi_lazy_add(ix, (unsigned)CFI_LAZY_NAME, cfi_text_offset(&s->t, s->t.p))) {
        return CF_FALSE;
    }
    n = (s->json5 && !quoted) ? js5_name(s, NULL, (size_t)-1)
                              : js_string(s, NULL, (size_t)-1);
    if ((n == (size_t)-1) || !js_space(s)) {
        return CF_FALSE;
    }
    if ((s->t.p >= s->t.end) || (*s->t.p != ':')) {
        return js_fail(s, s->t.p, CF_REASON_SYNTAX, "expected ':'");
    }
    ++s->t.p;
    if (!js_space(s)) {
        return CF_FALSE;
    }
    return (s->t.p < s->t.end)
               ? CF_TRUE
               : js_fail(s, s->t.p, CF_REASON_SYNTAX, "expected a value");
}

/* The whole structure into `ix`; or, without one, to the value at `stop`, which
   leaves s->t.tr at its line. */
static cf_bool js_lazy_walk(js_scan* s, cfi_lazy_index* ix, const char* stop) {
    char    close[JS_MAX_DEPTH + 1] = {0};
    int     depth                   = 0;
    cf_bool first                   = CF_TRUE;
    cf_bool done                    = CF_FALSE;

    if (!js_top(s)) {
        return CF_FALSE;
    }
    do {
        const char*  start = s->t.p;
        const char   c     = *start;
        const size_t at    = cfi_text_offset(&s->t, start);

        if ((c == '{') || (c == '[')) {
            if (depth >= JS_MAX_DEPTH) {
                return js_fail(s, start, CF_REASON_DEPTH, "nesting is too deep");
            }
            ++depth;
            close[depth] = (c == '{') ? '}' : ']';
            if (!cfi_lazy_add(
                    ix, (unsigned)((c == '{') ? CFI_LAZY_TABLE : CFI_LAZY_ARRAY), at)) {
                return CF_FALSE;
            }
            ++s->t.p;
            first = CF_TRUE;
        } else if (start == stop) {
            return CF_TRUE;
        } else {
            if (!cfi_lazy_add(ix, (unsigned)CFI_LAZY_SCALAR, at)) {
                return CF_FALSE;
            }
            if ((c == '"') || (s->json5 && (c == '\''))) {
                if (!js_lazy_string(s)) {
                    return CF_FALSE;
                }
            } else {
                s->t.p += js_lazy_word(s, start);
                if (s->t.p == start) {
                    return js_fail(s, start, CF_REASON_SYNTAX, "expected a value");
                }
            }
        }
        /* To the next value, past every bracket that closes. */
        do {
            const cf_bool table = (close[depth] == '}') ? CF_TRUE : CF_FALSE;

            const int got =
                js_between(s, first, close[depth],
                           table ? "object is not closed" : "array is not closed",
                           table ? "expected ',' or '}'" : "expected ',' or ']'");

            if (got == JS_FAILED) {
                return CF_FALSE;
            }
            done  = (got == JS_CLOSED) ? CF_TRUE : CF_FALSE;
            first = CF_FALSE;
            if (done != CF_FALSE) {
                cfi_lazy_close(ix);
                --depth;
            } else if (table && !js_lazy_name(s, ix)) {
                return CF_FALSE;
            } else {
                /* an element, or the member's value */
            }
        } while (done && (depth > 0));
    } while (depth > 0);
    return js_bottom(s);
}

cf_bool cfi_json_lazy_index(const cf_blob* in, cf_bool json5, cfi_lazy_index* ix,
                            cf_error* err) {
    js_scan s;

    js_lazy_scan(&s, in, json5, err);
    return js_lazy_walk(&s, ix, NULL);
}

size_t cfi_json_lazy_name(const cf_blob* in, cf_bool json5, size_t at, char* buf,
                          size_t cap) {
    const char*   start  = in->p + at;
    const cf_bool quoted = ((*start == '"') || (*start == '\'')) ? CF_TRUE : CF_FALSE;
    js_scan       s;
    size_t        n;

    js_lazy_scan(&s, in, json5, NULL);
    s.t.p = start;
    n     = quoted ? js_string(&s, NULL, (size_t)-1) : js5_name(&s, NULL, (size_t)-1);
    if (n < cap) {
        s.t.p = start;
        (void)(quoted ? js_string(&s, buf, cap) : js5_name(&s, buf, cap));
    }
    return n;
}

/* The next `k` bytes of a name are `p`: the rest of what is looked for, or NULL. */
static const char* js_lazy_same(const char* name, size_t* n, const char* p, size_t k) {
    if ((k > *n) || (memcmp(name, p, k) != 0)) {
        return NULL;
    }
    *n -= k;
    return name + k;
}

cf_bool cfi_json_lazy_named(const cf_blob* in, cf_bool json5, size_t at,
                            const char* name, size_t n) {
    js_scan     s;
    const char* p      = in->p + at;
    const char* want   = name;
    size_t      left   = n;
    cf_bool     quoted = ((*p == '"') || (*p == '\'')) ? CF_TRUE : CF_FALSE;
    const char  quote  = *p;

    if (quoted != CF_FALSE) {
        ++p;
        if ((n != 0u) && (*p != *name) && (*p != '\\')) {
            return CF_FALSE; /* most names */
        }
    }
    js_lazy_scan(&s, in, json5, NULL);
    s.t.p = p;
    /* The name was read when the document was opened: every escape is good. */
    while (want != NULL) {
        char   e[8];
        size_t k = 0;

        if (quoted != CF_FALSE) {
            if (*s.t.p == quote) {
                break;
            }
            k = (*s.t.p == '\\')
                    ? 0u
                    : cf_text_plain(s.t.p, (size_t)(s.t.end - s.t.p), quote);
            if ((k == 0u) && (*s.t.p != '\\')) {
                k = 1u; /* DEL, or a control byte in JSON5 */
            }
        } else if (*s.t.p != '\\') {
            cf_u32 cp = 0;

            k = cf_text_utf8_decode(s.t.p, s.t.end, &cp);
            if ((k == 0u) || !js5_is_id(cp, CF_FALSE)) {
                break;
            }
        } else {
            /* an escape */
        }
        if (k != 0u) {
            want = js_lazy_same(want, &left, s.t.p, k);
            s.t.p += k;
        } else {
            ++s.t.p;
            if (!js_escape(&s, e, sizeof e, sizeof e, &k)) {
                return CF_FALSE;
            }
            want = js_lazy_same(want, &left, e, k);
        }
    }
    return ((want != NULL) && (left == 0u)) ? CF_TRUE : CF_FALSE;
}

/* The value at s->t.p. */
static cf_bool js_lazy_read(js_scan* s, cf_bool in_table, cf_arena* ar, cf_value* v,
                            cf_doc_sink* sink) {
    const char*  start = s->t.p;
    cfi_lazy_got got;

    if ((*start == '"') || (s->json5 && (*start == '\''))) {
        const cf_text_track saved = s->t.tr;
        const size_t        n     = js_string(s, NULL, (size_t)-1);
        char*               text;

        if (n == (size_t)-1) {
            return CF_FALSE;
        }
        if ((n + 2u) == (size_t)(s->t.p - start)) {
            cf_value_text(v, &start[1], n); /* no escape: each is longer */
            return CF_TRUE;
        }
        text = (char*)cf_arena_alloc(ar, n + 1u);
        if (text == NULL) {
            return cf_error_set(s->err, CF_E_MEMORY, NULL, s->file,
                                "no room to decode a JSON string");
        }
        s->t.p  = start;
        s->t.tr = saved;
        if (js_string(s, text, n + 1u) == (size_t)-1) {
            return CF_FALSE;
        }
        cf_value_text(v, text, n);
        return CF_TRUE;
    }
    cfi_lazy_sink(&got, ar, sink);
    got.slice = CF_TRUE; /* JSON5's Infinity and NaN */
    s->out    = sink;
    if (!js_value(s, NULL, 0)) {
        return CF_FALSE;
    }
    if (s->t.p != (start + js_lazy_word(s, start))) {
        return js_fail(s, s->t.p, CF_REASON_SYNTAX,
                       in_table ? "expected ',' or '}'" : "expected ',' or ']'");
    }
    *v = got.v;
    return CF_TRUE;
}

cf_bool cfi_json_lazy_value(const cf_blob* in, cf_bool json5, size_t at,
                            cf_bool in_table, cf_arena* ar, cf_value* v,
                            cf_error* err) {
    js_scan     s;
    cf_doc_sink sink;

    js_lazy_scan(&s, in, json5, NULL);
    s.t.p = in->p + at;
    if (js_lazy_read(&s, in_table, ar, v, &sink) != CF_FALSE) {
        return CF_TRUE;
    }
    /* Again, from the document's start, for the line. */
    js_lazy_scan(&s, in, json5, err);
    return (js_lazy_walk(&s, NULL, in->p + at) &&
            js_lazy_read(&s, in_table, ar, v, &sink))
               ? CF_TRUE
               : CF_FALSE;
}
#endif /* CF_WITH_LAZY */

#if CF_WITH_EMIT

const cf_codec cf_codec_json = {sizeof(cf_codec),
                                "json",
                                ".json;.jsn",
                                CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_TYPED |
                                    CF_CODEC_ARRAYS | CF_CODEC_COMPACT,
                                json_decode,
                                cfi_json_encoder,
                                sizeof(js_enc),
                                NULL,
                                NULL,
                                JSON_STREAM,
                                NULL};

/* Written as JSON, which every JSON5 reader reads. */
const cf_codec cf_codec_json5 = {sizeof(cf_codec),
                                 "json5",
                                 ".json5;.jsonc",
                                 CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_TYPED |
                                     CF_CODEC_ARRAYS | CF_CODEC_COMPACT,
                                 json5_decode,
                                 cfi_json_encoder,
                                 sizeof(js_enc),
                                 NULL,
                                 NULL,
                                 JSON5_STREAM,
                                 NULL};

#else /* !CF_WITH_EMIT: read only */

const cf_codec cf_codec_json = {sizeof(cf_codec),
                                "json",
                                ".json;.jsn",
                                CF_CODEC_READ | CF_CODEC_TYPED | CF_CODEC_ARRAYS,
                                json_decode,
                                NULL,
                                0,
                                NULL,
                                NULL,
                                JSON_STREAM,
                                NULL};

const cf_codec cf_codec_json5 = {sizeof(cf_codec),
                                 "json5",
                                 ".json5;.jsonc",
                                 CF_CODEC_READ | CF_CODEC_TYPED | CF_CODEC_ARRAYS,
                                 json5_decode,
                                 NULL,
                                 0,
                                 NULL,
                                 NULL,
                                 JSON5_STREAM,
                                 NULL};

#endif /* CF_WITH_EMIT */

#if CF_WITH_JSONL
#if CF_WITH_EMIT
#define JSONL_CAPS                                                                     \
    (CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_TYPED | CF_CODEC_ARRAYS |               \
     CF_CODEC_COMPACT)
#define JSONL_ENCODER cfi_jsonl_encoder
#define JSONL_STATE sizeof(jsl_enc)
#else
#define JSONL_CAPS (CF_CODEC_READ | CF_CODEC_TYPED | CF_CODEC_ARRAYS)
#define JSONL_ENCODER NULL
#define JSONL_STATE 0u
#endif

const cf_codec cf_codec_jsonl = {sizeof(cf_codec), "jsonl",      ".jsonl;.ndjson",
                                 JSONL_CAPS,       jsonl_decode, JSONL_ENCODER,
                                 JSONL_STATE,      NULL,         NULL,
                                 JSONL_STREAM,     NULL};
#endif /* CF_WITH_JSONL */

#endif /* CF_WITH_JSON */
