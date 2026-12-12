/*
 * yamldiff.c - the same bytes to the YAML codec read through the built-in
 * parser and to the one read through libyaml, in one process (N-12).
 *
 * yamldiff_builtin.c and yamldiff_libyaml.c each include yaml.c, under
 * another name for its codec, so both are the real codec and the shared
 * UTF-8 check of cf_codec_decode runs before either. Each side's events
 * are written as lines, without a place (two parsers mark one differently,
 * which is not a difference of reading) and compared. Both refusing is
 * agreement. A difference that no rule of yamldiff.known covers aborts, so
 * libFuzzer keeps the input. A fourth side, anchor-name (key `-`), covers any
 * difference, whatever its side, on an input in which an anchor or alias name
 * holds a byte other than a letter, a digit, `_` or `-` (YAML 1.2 reads any
 * ns-anchor-char as part of the name, libyaml ends the name at the first
 * other byte); yd_anchor_name is its scan. A fifth, flow-question (key `-`),
 * covers any difference on an input in which a `?` or `:` starts a node inside
 * a flow collection with no white space after it (YAML 1.2 reads `?x` and `:x`
 * there as plain scalars, libyaml as an explicit key or a value indicator);
 * yd_flow_question is its scan.
 * A sixth, last-spaces (key `-`), covers a difference of events on an input
 * that holds a `|` or `>` and ends in a line of spaces with no break after
 * it (YAML 1.2 reads that line as an empty line of a keep block scalar,
 * libyaml drops it); yd_last_spaces is its scan. A seventh, unicode-break
 * (key `-`), covers any difference on an input that holds U+0085, U+2028 or
 * U+2029 (line breaks in YAML 1.1 and libyaml, content in YAML 1.2). An
 * eighth, inner-bom (key `-`), covers any difference on an input that holds
 * a byte order mark after its first byte (libyaml skips one at a line's
 * start, the built-in parser keeps it as content; YAML 1.2 allows one only
 * before a document).
 * The rule file and the line buffer are diff_known.c's, shared with the
 * other differential targets (K-4a); the scan sides are this file's.
 * C89, public headers only.
 */

#undef CF_INTERNAL_API
#define CF_INTERNAL_API 0

#include "configforge/cf_alloc.h"
#include "configforge/cf_error.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"

#include "yamldiff_verdict.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diff_known.h"

#ifndef YD_KNOWN
#error "YD_KNOWN names the file of documented differences"
#endif

extern const cf_codec cf_codec_yaml_builtin;
extern const cf_codec cf_codec_yaml_libyaml;

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size);

enum { YD_INPUT_MAX = 8192 };

static const char* const g_sides[YD_SIDES] = {"lib-refuses", "bi-refuses", "events"};

/* The rule file (diff_known.c) and the scan sides it names. */
static dk_known g_known;
static cf_bool  g_anchor_name;
static cf_bool  g_flow_question;
static cf_bool  g_last_spaces;
static cf_bool  g_unicode_break;
static cf_bool  g_inner_bom;

/* One side: the lines of its events, and the room its reader asked for. */
typedef dk_out yd_out;

/* A scan side's line of the rule file, which dk_load leaves to this file:
   its key is `-`. */
static cf_bool yd_scan_side(const char* side, const char* key, unsigned line) {
    static const char* const names[5] = {"anchor-name", "unicode-break", "last-spaces",
                                         "flow-question", "inner-bom"};
    static cf_bool* const flags[5] = {&g_anchor_name, &g_unicode_break, &g_last_spaces,
                                      &g_flow_question, &g_inner_bom};
    size_t                i;

    for (i = 0; i < 5u; ++i) {
        if (strcmp(side, names[i]) == 0) {
            if (strcmp(key, "-") != 0) {
                char what[64];

                sprintf(what, "the key of %s is -", names[i]);
                dk_die(&g_known, what, line);
            }
            *flags[i] = CF_TRUE;
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* Whether an anchor or alias name of the input holds a byte libyaml's name
   set lacks (a letter, a digit, `_` or `-`): a `&` or `*` at the start, or
   after white space, `[`, `{` or `,`, then its run of ns-anchor-char bytes
   (not white space, not a flow indicator). */
static cf_bool yd_is_space(unsigned char c) {
    return (cf_bool)(c == ' ' || c == '\t' || c == '\n' || c == '\r');
}

static cf_bool yd_anchor_name(const unsigned char* d, size_t n) {
    size_t i;

    for (i = 0; i < n; ++i) {
        unsigned char p;

        if (d[i] != '&' && d[i] != '*') {
            continue;
        }
        p = (i == 0) ? (unsigned char)' ' : d[i - 1];
        if (!yd_is_space(p) && p != '[' && p != '{' && p != ',') {
            continue;
        }
        for (++i; i < n; ++i) {
            if (yd_is_space(d[i]) || d[i] == ',' || d[i] == '[' || d[i] == ']' ||
                d[i] == '{' || d[i] == '}') {
                break;
            }
            if (!((d[i] >= 'a' && d[i] <= 'z') || (d[i] >= 'A' && d[i] <= 'Z') ||
                  (d[i] >= '0' && d[i] <= '9') || d[i] == '_' || d[i] == '-')) {
                return CF_TRUE;
            }
        }
    }
    return CF_FALSE;
}

/* Whether a `?` or `:` starts a node inside a flow collection with a byte after
   it that is neither white space nor a flow indicator: a `?` or `:` after `[`,
   `{`, `,` or white space while more `[` and `{` than `]` and `}` have come before it
   (a comment is skipped; quotes are not told apart, so the scan may find
   more). */
static cf_bool yd_flow_question(const unsigned char* d, size_t n) {
    size_t i;
    size_t depth = 0;

    for (i = 0; i < n; ++i) {
        unsigned char p;
        unsigned char c;

        if (d[i] == '#' && (i == 0 || yd_is_space(d[i - 1]))) {
            /* A comment's `}` or `]` closes nothing: skip to its line's end. */
            while (i + 1 < n && d[i + 1] != '\n' && d[i + 1] != '\r') {
                ++i;
            }
            continue;
        }
        if (d[i] == '[' || d[i] == '{') {
            ++depth;
            continue;
        }
        if (d[i] == ']' || d[i] == '}') {
            depth -= (depth > 0) ? 1u : 0u;
            continue;
        }
        if ((d[i] != '?' && d[i] != ':') || depth == 0 || i + 1 >= n) {
            continue;
        }
        p = (i == 0) ? (unsigned char)' ' : d[i - 1];
        c = d[i + 1];
        if ((yd_is_space(p) || p == '[' || p == '{' || p == ',') && !yd_is_space(c) &&
            c != ',' && c != '[' && c != ']' && c != '{' && c != '}') {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* Whether the input holds a `|` or `>` and its last line is one space or
   more, with no line break after it. */
static cf_bool yd_last_spaces(const unsigned char* d, size_t n) {
    size_t i = n;

    while (i > 0 && d[i - 1] == ' ') {
        --i;
    }
    if (i == n || i == 0 || (d[i - 1] != '\n' && d[i - 1] != '\r')) {
        return CF_FALSE;
    }
    return (cf_bool)(memchr(d, '|', i) != NULL || memchr(d, '>', i) != NULL);
}

/* The scan sides cover a difference only where the input without their
   feature compares the same: the feature is taken out of a copy (an anchor
   name's other bytes become `_`, the `?` a `q`, the last spaces go, a
   Unicode break becomes `x`s, an inner byte order mark goes) and the copy
   compared again, with that side off. A difference left on the copy has another cause,
   and aborts. */
enum {
    YD_SCAN_ANCHOR = 1,
    YD_SCAN_FLOWQ  = 2,
    YD_SCAN_LAST   = 4,
    YD_SCAN_UBREAK = 8,
    YD_SCAN_BOM    = 16
};
enum { YD_DEPTH = 6 }; /* the input and one copy for each scan side */

static cf_bool yd_differs(const unsigned char* d, size_t n, unsigned off, int depth);

static cf_bool yd_name_byte(unsigned char c) {
    return (cf_bool)((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                     (c >= '0' && c <= '9') || c == '_' || c == '-');
}

static cf_bool yd_flow_byte(unsigned char c) {
    return (cf_bool)(c == ',' || c == '[' || c == ']' || c == '{' || c == '}');
}

static size_t yd_strip_anchor(unsigned char* d, size_t n) {
    size_t i;

    for (i = 0; i < n; ++i) {
        if ((d[i] == '&' || d[i] == '*') &&
            (i == 0 || yd_is_space(d[i - 1]) || d[i - 1] == '[' || d[i - 1] == '{' ||
             d[i - 1] == ',')) {
            for (++i; i < n && !yd_is_space(d[i]) && !yd_flow_byte(d[i]); ++i) {
                if (!yd_name_byte(d[i])) {
                    d[i] = '_';
                }
            }
        }
    }
    return n;
}

static size_t yd_strip_flowq(unsigned char* d, size_t n) {
    size_t i;
    size_t depth = 0;

    for (i = 0; i + 1 < n; ++i) {
        unsigned char p = (i == 0) ? (unsigned char)' ' : d[i - 1];
        if (d[i] == '#' && yd_is_space(p)) {
            /* As yd_flow_question: a comment closes nothing. */
            while (i + 2 < n && d[i + 1] != '\n' && d[i + 1] != '\r') {
                ++i;
            }
        } else if (d[i] == '[' || d[i] == '{') {
            ++depth;
        } else if (d[i] == ']' || d[i] == '}') {
            depth -= (depth > 0) ? 1u : 0u;
        } else if ((d[i] == '?' || d[i] == ':') && depth > 0 &&
                   (yd_is_space(p) || p == '[' || p == '{' || p == ',') &&
                   !yd_is_space(d[i + 1]) && !yd_flow_byte(d[i + 1])) {
            d[i] = 'q';
        }
    }
    return n;
}

static size_t yd_strip_last(unsigned char* d, size_t n) {
    while (n > 0 && d[n - 1] == ' ') {
        --n;
    }
    return n;
}

static size_t yd_strip_ubreak(unsigned char* d, size_t n) {
    size_t i;

    for (i = 0; i + 1 < n; ++i) {
        if (d[i] == 0xc2 && d[i + 1] == 0x85) {
            d[i]     = 'x';
            d[i + 1] = 'x';
        } else if (i + 2 < n && d[i] == 0xe2 && d[i + 1] == 0x80 &&
                   (d[i + 2] == 0xa8 || d[i + 2] == 0xa9)) {
            d[i]     = 'x';
            d[i + 1] = 'x';
            d[i + 2] = 'x';
        }
    }
    return n;
}

/* Whether the input holds a byte order mark after its first byte: the one
   at the start is the stream's, which both readers skip. */
static cf_bool yd_inner_bom(const unsigned char* d, size_t n) {
    return (cf_bool)(n > 1u && dk_has(d + 1, n - 1u, "\357\273\277", 3));
}

/* The input without its byte order marks after the first byte, so that the
   rest of a line that started with one starts the line. */
static size_t yd_strip_bom(unsigned char* d, size_t n) {
    size_t i = 1;
    size_t k = 1;

    if (n == 0) {
        return 0;
    }
    while (i < n) {
        if (n - i >= 3u && d[i] == 0xef && d[i + 1] == 0xbb && d[i + 2] == 0xbf) {
            i += 3;
        } else {
            d[k] = d[i];
            ++k;
            ++i;
        }
    }
    return k;
}

/* Whether the scan side `scan` covers the difference on `d`: the copy of
   `d` without its feature shows no difference that the other sides leave. */
static cf_bool yd_scan_covers(unsigned scan, const unsigned char* d, size_t n,
                              unsigned off, int depth) {
    static unsigned char copy[YD_DEPTH][YD_INPUT_MAX];
    unsigned char*       c;
    size_t               m;

    if (depth + 1 >= YD_DEPTH || n > YD_INPUT_MAX) {
        return CF_FALSE;
    }
    c = copy[depth + 1];
    if (n > 0) {
        memcpy(c, d, n);
    }
    if (scan == YD_SCAN_ANCHOR) {
        m = yd_strip_anchor(c, n);
    } else if (scan == YD_SCAN_FLOWQ) {
        m = yd_strip_flowq(c, n);
    } else if (scan == YD_SCAN_LAST) {
        m = yd_strip_last(c, n);
    } else if (scan == YD_SCAN_BOM) {
        m = yd_strip_bom(c, n);
    } else {
        m = yd_strip_ubreak(c, n);
    }
    return (cf_bool)!yd_differs(c, m, off | scan, depth + 1);
}

/* Whether a rule covers the difference: for a refusal its key is in the
   message of the side that refuses, for events it is in the input. A scan
   side looks for its feature in the input whatever the difference, then
   compares the input without it (above). */
static cf_bool yd_covered(int side, const unsigned char* d, size_t n, const char* msg,
                          unsigned off, int depth) {
    if (g_anchor_name && (off & YD_SCAN_ANCHOR) == 0u && yd_anchor_name(d, n) &&
        yd_scan_covers(YD_SCAN_ANCHOR, d, n, off, depth)) {
        return CF_TRUE;
    }
    if (g_flow_question && (off & YD_SCAN_FLOWQ) == 0u && yd_flow_question(d, n) &&
        yd_scan_covers(YD_SCAN_FLOWQ, d, n, off, depth)) {
        return CF_TRUE;
    }
    if (g_last_spaces && (off & YD_SCAN_LAST) == 0u && side == YD_EVENTS &&
        yd_last_spaces(d, n) && yd_scan_covers(YD_SCAN_LAST, d, n, off, depth)) {
        return CF_TRUE;
    }
    if (g_unicode_break && (off & YD_SCAN_UBREAK) == 0u &&
        (dk_has(d, n, "\302\205", 2) || dk_has(d, n, "\342\200\250", 3) ||
         dk_has(d, n, "\342\200\251", 3)) &&
        yd_scan_covers(YD_SCAN_UBREAK, d, n, off, depth)) {
        return CF_TRUE;
    }
    if (g_inner_bom && (off & YD_SCAN_BOM) == 0u && yd_inner_bom(d, n) &&
        yd_scan_covers(YD_SCAN_BOM, d, n, off, depth)) {
        return CF_TRUE;
    }
    return dk_covered(&g_known, side, d, n, msg);
}

static cf_bool yd_table(void* ctx, const char* name, size_t n) {
    dk_puts((yd_out*)ctx, "T ");
    dk_quoted((yd_out*)ctx, name, n);
    dk_puts((yd_out*)ctx, "\n");
    return CF_TRUE;
}

static cf_bool yd_array(void* ctx, const char* name, size_t n) {
    dk_puts((yd_out*)ctx, "A ");
    dk_quoted((yd_out*)ctx, name, n);
    dk_puts((yd_out*)ctx, "\n");
    return CF_TRUE;
}

static cf_bool yd_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* at) {
    yd_out* o = (yd_out*)ctx;

    (void)at;
    dk_puts(o, "S ");
    dk_quoted(o, name, n);
    dk_puts(o, " ");
    dk_puts(o, cf_type_name(v->type));
    dk_puts(o, " ");
    if (v->type == CF_TYPE_TEXT) {
        dk_quoted(o, v->u.t.p, v->u.t.n);
    } else {
        char text[CF_VALUE_TEXT_MAX + 1];

        text[cf_value_to_text(v, text, sizeof text)] = '\0';
        dk_puts(o, text);
    }
    if (textual) {
        dk_puts(o, " (textual)");
    }
    dk_puts(o, "\n");
    return CF_TRUE;
}

static cf_bool yd_end(void* ctx) {
    dk_puts((yd_out*)ctx, "E\n");
    return CF_TRUE;
}

static char* yd_text(void* ctx, size_t n) {
    return (char*)cf_arena_alloc(((yd_out*)ctx)->ar, n);
}

static void* yd_work(void* ctx, size_t n) {
    return cf_arena_alloc(((yd_out*)ctx)->ar, n);
}

/* Reads `in` through `c` into `o`: the decode's result. */
static cf_bool yd_run(const cf_codec* c, const cf_blob* in, yd_out* o, cf_error* err) {
    cf_doc_sink sink;
    cf_bool     ok;

    o->n    = 0;
    o->over = CF_FALSE;
    o->ar   = cf_arena_new(NULL, 0);
    if (o->ar == NULL) {
        o->over = CF_TRUE;
        return CF_FALSE;
    }
    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = yd_table;
    sink.begin_array  = yd_array;
    sink.scalar       = yd_scalar;
    sink.end          = yd_end;
    sink.ctx          = o;
    sink.reserve_text = yd_text;
    sink.reserve_work = yd_work;
    ok                = cf_codec_decode(c, in, &sink, err);
    cf_arena_free(o->ar);
    o->ar = NULL;
    return ok;
}

static void yd_tail(const char* who, const yd_out* o, size_t from) {
    size_t left = o->n - from;

    fprintf(stderr, "  %s events from the first difference:\n%.*s", who,
            (int)((left < 400u) ? left : 400u), o->b + from);
}

static void yd_report(const char* side, const unsigned char* d, size_t n, cf_bool a_ok,
                      const yd_out* a, const cf_error* ae, cf_bool b_ok,
                      const yd_out* b, const cf_error* be) {
    size_t i = 0;

    fprintf(stderr, "yamldiff: undocumented difference, side %s\n", side);
    fprintf(stderr, "  built-in: %s%s\n",
            a_ok ? "accepts" : "refuses: ", a_ok ? "" : ae->message);
    fprintf(stderr, "  libyaml:  %s%s\n",
            b_ok ? "accepts" : "refuses: ", b_ok ? "" : be->message);
    if (a_ok && b_ok) {
        while (i < a->n && i < b->n && a->b[i] == b->b[i]) {
            ++i;
        }
        while (i > 0 && a->b[i - 1] != '\n') {
            --i;
        }
        yd_tail("built-in", a, i);
        yd_tail("libyaml", b, i);
    }
    fprintf(stderr, "  input (%lu bytes, hex):", (unsigned long)n);
    for (i = 0; i < n; ++i) {
        fprintf(stderr, "%s%02x", (i % 32u == 0) ? "\n   " : " ", (unsigned)d[i]);
    }
    fprintf(stderr, "\n");
}

/* The two readers on `d`: the side of their difference, YD_AGREE for none,
   or YD_NOT_COMPARABLE when an output is too large to compare. */
static int yd_compare(const unsigned char* d, size_t n, yd_out* a, yd_out* b,
                      cf_error* ae, cf_error* be, cf_bool* a_ok, cf_bool* b_ok) {
    cf_blob blob;

    blob.p    = (const char*)d;
    blob.n    = n;
    blob.name = "fuzz.yaml";
    *a_ok     = yd_run(&cf_codec_yaml_builtin, &blob, a, ae);
    *b_ok     = yd_run(&cf_codec_yaml_libyaml, &blob, b, be);
    if (a->over || b->over) {
        return YD_NOT_COMPARABLE;
    }
    if (*a_ok && !*b_ok) {
        return YD_LIB_REFUSES;
    }
    if (!*a_ok && *b_ok) {
        return YD_BI_REFUSES;
    }
    if (*a_ok && (a->n != b->n || memcmp(a->b, b->b, a->n) != 0)) {
        return YD_EVENTS;
    }
    return YD_AGREE;
}

/* Whether `d` shows a difference that no rule covers, the scan sides in `off`
   left out; `depth` picks this level's buffers. */
static cf_bool yd_differs(const unsigned char* d, size_t n, unsigned off, int depth) {
    static yd_out a[YD_DEPTH];
    static yd_out b[YD_DEPTH];
    cf_error      ae = CF_ERROR_INIT;
    cf_error      be = CF_ERROR_INIT;
    cf_bool       a_ok;
    cf_bool       b_ok;
    int           side = yd_compare(d, n, &a[depth], &b[depth], &ae, &be, &a_ok, &b_ok);
    int           covered = 0;

    if (side >= 0) {
        covered = (int)yd_covered(
            side, d, n, (side == YD_LIB_REFUSES) ? be.message : ae.message, off, depth);
    }
    return (cf_bool)yd_uncovered(side, covered);
}

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size) {
    static yd_out        a;
    static yd_out        b;
    static unsigned char in[YD_INPUT_MAX];
    cf_error             ae = CF_ERROR_INIT;
    cf_error             be = CF_ERROR_INIT;
    cf_bool              a_ok;
    cf_bool              b_ok;
    int                  side;

    if (!g_known.loaded) {
        dk_load(&g_known, "yamldiff", YD_KNOWN, g_sides, YD_SIDES, YD_EVENTS,
                yd_scan_side);
    }
    if (size > sizeof in) {
        size = sizeof in;
    }
    if (size > 0) {
        memcpy(in, data, size);
    }
    side = yd_compare(in, size, &a, &b, &ae, &be, &a_ok, &b_ok);
    if (side >= 0 &&
        !yd_covered(side, in, size, (side == YD_LIB_REFUSES) ? be.message : ae.message,
                    0u, 0)) {
        yd_report(g_sides[side], in, size, a_ok, &a, &ae, b_ok, &b, &be);
        abort();
    }
    return 0;
}
