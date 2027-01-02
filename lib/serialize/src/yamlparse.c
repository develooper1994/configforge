/*
 * yamlparse.c - the built-in YAML parser (D-69). C89.
 *
 * YAML 1.2 (yaml.org/spec/1.2.2) read by recursive descent, the way the
 * specification is written: block structure by indentation, flow
 * structure by brackets, and a plain, quoted, alias or flow node taken
 * as a key when ": " follows it on its line. It allocates nothing: a
 * scalar is decoded into one buffer the length of the document, which
 * the sink lends, and the recursion is bounded by the nesting limit.
 * Every event carries its line and column, so explain() names the place
 * a value was written.
 *
 * Read as a stream (M-9), what is in hand ends where a line does: a pointer
 * is good until the next line is asked for (yp_line), and what is kept for
 * longer is a place. The window over the feed grows to hold a longer line,
 * and the empty lines after a plain scalar, which may go on past them. What
 * a configuration makes of the events - and
 * anchors, which are replayed - is yaml.c's.
 */

#include "configforge/cf_text.h"
#include "configforge/cf_yamlparse.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "escapes_internal.h"
#include "window_internal.h"
#include "yaml_internal.h"

#include <limits.h>
#include <string.h>

#if CF_WITH_YAML && !CF_YAML_LIBFYAML && !CF_YAML_LIBYAML

#define YP_TAGS 8       /* %TAG directives in one document */
#define YP_KEY_MAX 1024 /* an implicit key's length (spec 7.4.2) */
/* Its nodes at most, for a document of `most` levels. */
#define YP_DEPTH(most) (((most) * 2) + 8)
#define YP_CORE "tag:yaml.org,2002:"

/* Where a node's block context began: in a document, a mapping value, or
   a sequence entry or an explicit key or value, where a collection may
   start on the same line ("- a: 1", "- - a", "? - a"). */
enum { YP_DOC, YP_VALUE, YP_ENTRY, YP_EXPLICIT };

typedef struct yp_tagdef {
    const char* h;
    size_t      hn;
    const char* pre;
    size_t      pn;
} yp_tagdef;

/* A byte of the document, good whatever is in hand. */
typedef struct yp_place {
    size_t   off;
    size_t   ls; /* where its line starts */
    unsigned line;
} yp_place;

typedef struct yp {
    const char*         p;
    const char*         end;
    const char*         base; /* the first byte in hand, */
    size_t              off;  /* and where it is in the document */
    cf_text_track       tr;
    const char*         file;
    cf_error*           err;
    const cf_yp_events* ev;
    char*               buf; /* a scalar, decoded */
    size_t              cap;
    char                tag[256];
    yp_tagdef           tags[YP_TAGS];
    int                 ntags;
    int                 depth;
    int                 most; /* what depth may reach */
    int                 flow;
    int                 style;       /* the next node's, for the event */
    size_t              empty_at;    /* where the last empty node was emitted */
    int                 empty_depth; /* and at which depth */
    size_t              gap;         /* and where one with content would be */
    cfi_window*         w;           /* a stream's, or NULL */
    size_t              keep;        /* a stream keeps the text from here, if set */
    cfi_gather          name;        /* an anchor's, copied */
    size_t*             read;        /* told how far the document is read */
} yp;

/* A node's properties: an anchor in the document, and a tag resolved
   into y->tag until the node is handed over. */
typedef struct yp_props {
    const char* anchor;
    size_t      alen;
    cf_bool     has_tag;
    yp_place    at; /* where the first property was; line 0 for none */
} yp_props;

/* ------------------------------------------------------------------ *
 * Characters and places
 * ------------------------------------------------------------------ */

static int yp_c(const yp* y, size_t k) {
    return ((y->p + k) < y->end) ? (unsigned char)y->p[k] : -1;
}
static int yp_blank(int c) {
    return (c == ' ') || (c == '\t');
}
static int yp_brk(int c) {
    return (c == '\n') || (c == '\r');
}
static int yp_blankz(int c) {
    return (c < 0) || yp_blank(c) || yp_brk(c);
}
static int yp_flowind(int c) {
    return (c == ',') || (c == '[') || (c == ']') || (c == '{') || (c == '}');
}

static unsigned yp_col(const yp* y, const char* q) {
    return cf_text_track_col(&y->tr, q);
}

static size_t yp_off(const yp* y, const char* q) {
    return y->off + (size_t)(q - y->base);
}

static yp_place yp_here(const yp* y, const char* q) {
    yp_place at;

    at.off  = yp_off(y, q);
    at.ls   = yp_off(y, y->tr.line_start);
    at.line = y->tr.line;
    return at;
}

/* Whether the feed failed: its own error is then the read's. */
static cf_bool yp_lost(const yp* y) {
    return (cfi_streamed(y->w) && cfi_window_failed(y->w)) ? CF_TRUE : CF_FALSE;
}

static cf_bool yp_fail_at(yp* y, const char* q, int reason, const char* what) {
    if (yp_lost(y) != CF_FALSE) {
        return CF_FALSE;
    }
    if ((q < y->tr.line_start) || (q > y->end)) {
        q = y->p;
    }
    return cf_text_fail_at(y->err, CF_E_SOURCE, y->file, y->tr.line, yp_col(y, q),
                           yp_off(y, q), reason, "%s", what);
}

static cf_bool yp_fail(yp* y, int reason, const char* what) {
    return yp_fail_at(y, y->p, reason, what);
}

static cf_bool yp_no_room(yp* y) {
    if (yp_lost(y) != CF_FALSE) {
        return CF_FALSE;
    }
    return cf_error_set(y->err, CF_E_MEMORY, NULL, y->file,
                        "%s: no room to read YAML: the reader needs its "
                        "workspace (cf_doc_sink.reserve_work)",
                        y->file);
}

/* A larger block for a buffer, its first `used` bytes copied. What was outgrown
   stays where the sink put it until the read is over. */
static cf_bool yp_grow(yp* y, char** buf, size_t* cap, size_t used, size_t need) {
    size_t c = (*cap < 128u) ? 128u : *cap;
    char*  b;

    while ((c < need) || (c == *cap)) {
        if (c > ((size_t)-1 / 2u)) {
            return yp_no_room(y);
        }
        c *= 2u;
    }
    b = (char*)y->ev->work(y->ev->ctx, c);
    if (b == NULL) {
        return yp_no_room(y);
    }
    if (used != 0u) {
        (void)memcpy(b, *buf, used);
    }
    *buf = b;
    *cap = c;
    return CF_TRUE;
}

/* The end of the last whole line of p[from..n), or `from` when none ends there. A
   CR is a line's end when what follows it is known. */
static size_t yp_lines(const char* p, size_t from, size_t n) {
    size_t i = n;

    while ((i > from) && !((p[i - 1u] == '\n') || ((p[i - 1u] == '\r') && (i < n)))) {
        --i;
    }
    return i;
}

/* One line more of a stream, at least, after what is in hand; at the end of the
   input, what there is. The text before y->keep, or before y->p, is let go, but not
   the start of the line at y->p, which has text before y->p only at the input's end. */
static void yp_more(yp* y) {
    const size_t line = yp_off(y, y->tr.line_start);
    const size_t at   = yp_off(y, y->p);
    const size_t from = (y->keep < line) ? y->keep : line;
    const size_t had  = yp_off(y, y->end) - from; /* whole lines */
    size_t       seen = had;                      /* and what holds no more */
    size_t       whole;
    const char*  p = NULL;

    cfi_window_take(y->w, from - cfi_window_mark(y->w));
    for (;;) {
        /* A CR that ended what was seen is looked at again. */
        const size_t lo  = (seen > had) ? (seen - 1u) : had;
        const size_t got = cfi_window_peek(y->w, &p, seen + 1u);

        whole = yp_lines(p, lo, got);
        if (whole > lo) {
            break;
        }
        if (got > seen) {
            seen = got;
            continue;
        }
        if (y->w->eof || cfi_window_failed(y->w) ||
            !yp_grow(y, &y->w->buf, &y->w->cap, y->w->end, y->w->cap * 2u)) {
            /* Nothing is made of a line the feed failed in. */
            y->w->failed = (y->w->failed || !y->w->eof) ? CF_TRUE : CF_FALSE;
            whole        = y->w->failed ? had : got;
            break;
        }
    }
    y->base          = p;
    y->off           = from;
    y->end           = p + whole;
    y->p             = p + (at - from);
    y->tr.line_start = p + (line - from);
}

/* The next line begins at y->p. */
static void yp_line(yp* y) {
    cf_text_track_line(&y->tr, y->p);
    if ((y->p >= y->end) && cfi_streamed(y->w)) {
        yp_more(y);
    }
}

static void yp_eat_break(yp* y) {
    y->p += cf_text_break(CF_NL_ANY, y->p, y->end);
    yp_line(y);
}

static void yp_blanks(yp* y) {
    y->p = cf_text_blanks(CF_BLANK_SPTAB, y->p, y->end);
}

/* A comment starts at '#' after white space or at a line's start. */
static int yp_comment_here(const yp* y) {
    return (y->p < y->end) && (*y->p == '#') &&
           ((y->p == y->tr.line_start) || yp_blank(y->p[-1]));
}

/* A byte a scalar may hold: YAML's printable set, by its single bytes
   (a multi-byte character's bytes are all 0x80 and up). */
/* Past the bytes that mean nothing to a plain scalar wherever they stand in
   it: ASCII letters and digits and - . / _, which most of one is. */
static int yp_wordly(int ch) {
    const unsigned c     = (unsigned char)ch;
    const unsigned lower = c | 0x20u;

    return (((lower >= 'a') && (lower <= 'z')) || ((c >= '-') && (c <= '9')) ||
            (c == '_'))
               ? 1
               : 0;
}

static const char* yp_word(const char* p, const char* end) {
    while ((p < end) && yp_wordly(*p)) {
        ++p;
    }
    return p;
}

static int yp_printable(int c) {
    return (c == '\t') || ((c >= 0x20) && (c != 0x7F));
}

/* A byte order mark (U+FEFF, EF BB BF) at q. YAML 1.2.2 allows one before
   a document (5.2; c-byte-order-mark in l-document-prefix and before an
   explicit document, 9.2 [211]) and, for JSON's sake, inside a quoted
   scalar (5.2: nb-json holds it), which keeps it. nb-char leaves it out, so
   a plain or block scalar, a comment and an anchor's or alias's name
   hold none (D-248). The writer
   escapes it (\uFEFF), as 5.2 recommends. */
static int yp_bom_at(const yp* y, const char* q) {
    return ((y->end - q) >= 3) && ((unsigned char)q[0] == 0xEFu) &&
           ((unsigned char)q[1] == 0xBBu) && ((unsigned char)q[2] == 0xBFu);
}

static const char yp_bom_inside[] =
    "a byte order mark may stand only before a document or inside a quoted scalar";

/* Whether a word of bytes may hold one a comment refuses: a byte whose low
   seven bits are below 0x20 (a tab and the line breaks too) or 0x7F. A byte
   from 0x80 up (UTF-8) counts by its low bits, so it may be flagged and is
   then judged by the byte loop; no byte that is refused is ever missed. */
static unsigned long yp_word_odd(unsigned long w) {
    const unsigned long ones = ~0UL / 255UL;
    const unsigned long low  = w & (ones * 0x7FUL);

    return (~(low + (ones * 0x60UL)) | (low + ones)) & (ones * 0x80UL);
}

/* The comment at y->p, a '#', up to its line break, which it leaves. A
   comment may hold what a scalar may (YAML 1.2, c-printable), so the same
   pass that finds its end refuses a NUL or another control byte. It runs a
   word at a time while the text holds nothing odd and by bytes where it does
   (a tab, UTF-8, the line break), because a comment is most of the bytes of
   a commented file and the library's per-byte line search costs far more. */
static cf_bool yp_comment_end(yp* y, const char* from, const char* q) {
    /* A comment is nb-char (YAML 1.2.2 6.6 [75]), which holds no byte order
       mark. The word loop does not stop at its first byte, so the comment's
       bytes are searched once more, as a block, after its end is found. */
    const char* e = (const char*)memchr(from, 0xEF, (size_t)(q - from));

    while (e != NULL) {
        if (yp_bom_at(y, e) != 0) {
            y->p = e;
            return yp_fail(y, CF_REASON_SYNTAX, yp_bom_inside);
        }
        ++e;
        e = (const char*)memchr(e, 0xEF, (size_t)(q - e));
    }
    y->p = q;
    return CF_TRUE;
}

static cf_bool yp_comment(yp* y) {
    const char*   from = y->p;
    const char*   q    = y->p;
    unsigned long w;
    size_t        k;

    for (;;) {
        while ((size_t)(y->end - q) >= sizeof w) {
            (void)memcpy(&w, q, sizeof w);
            if (yp_word_odd(w) != 0UL) {
                break;
            }
            q += sizeof w;
        }
        for (k = 0; (k < sizeof w) && (q < y->end); ++k, ++q) {
            if ((*q == '\n') || (*q == '\r')) {
                return yp_comment_end(y, from, q);
            }
            if (!yp_printable((unsigned char)*q)) {
                y->p = q;
                return yp_fail(y, CF_REASON_CONTROL,
                               "a comment holds a character YAML does not print");
            }
        }
        if (q >= y->end) {
            return yp_comment_end(y, from, q);
        }
    }
}

/* White space, breaks and comments, as cf_text_skip skips them for YAML (blanks
   are spaces and tabs, breaks are LF, CR LF and CR, a '#' after a blank or at a
   line's start begins a comment), except that a comment goes through
   yp_comment. */
static cf_bool yp_skip(yp* y) {
    while (y->p < y->end) {
        size_t      n;
        const char* next;

        /* Where two bytes in a row are white space, more are likely. */
        if (((y->end - y->p) >= 2) && ((unsigned char)y->p[0] <= 0x20u) &&
            ((unsigned char)y->p[1] <= 0x20u)) {
            y->p = cfi_text_blank_run(&y->tr, y->p, y->end);
            if (y->p >= y->end) {
                if (cfi_streamed(y->w)) {
                    yp_more(y);
                }
                continue;
            }
        }
        n = cf_text_break(CF_NL_ANY, y->p, y->end);
        if (n != 0u) {
            y->p += n;
            yp_line(y);
            continue;
        }
        next = cf_text_blanks(CF_BLANK_SPTAB, y->p, y->end);
        if (next != y->p) {
            y->p = next;
            continue;
        }
        if (yp_comment_here(y)) {
            if (!yp_comment(y)) {
                return CF_FALSE;
            }
            continue;
        }
        break;
    }
    return CF_TRUE;
}

/* The rest of a line after a node: white space and a comment, nothing
   else. */
static cf_bool yp_line_rest(yp* y) {
    yp_blanks(y);
    if (yp_comment_here(y)) {
        if (!yp_comment(y)) {
            return CF_FALSE;
        }
    }
    if (cf_text_eol(CF_NL_ANY, y->p, y->end) != y->p) {
        return yp_fail(y, CF_REASON_SYNTAX, "unexpected text after the value");
    }
    return CF_TRUE;
}

/* The most columns that an indentation may have; one more is refused, since a
   column is an int and a line may be longer. */
#define YP_COL_MAX (INT_MAX - 2)

/* The column of q in the current line, and YP_COL_MAX + 1 for each one past it. */
static int yp_in(const yp* y, const char* q) {
    const size_t col = (size_t)(q - y->tr.line_start);

    return (col > (size_t)YP_COL_MAX) ? (YP_COL_MAX + 1) : (int)col;
}

static cf_bool yp_col_fits(yp* y, int col) {
    return (col > YP_COL_MAX)
               ? yp_fail(y, CF_REASON_TOO_LONG, "the indentation is too long")
               : CF_TRUE;
}

/* The leading spaces of the current line: its indentation. */
static int yp_indent(const yp* y) {
    const char* q = y->tr.line_start;
    while ((q < y->end) && (*q == ' ')) {
        ++q;
    }
    return yp_in(y, q);
}

/* Only white space between the line's start and here. */
static int yp_fresh(const yp* y) {
    const char* q;
    for (q = y->tr.line_start; q < y->p; ++q) {
        if (!yp_blank(*q)) {
            return 0;
        }
    }
    return 1;
}

/* "---" at q, then white space or the end. */
static int yp_dashes_at(const yp* y, const char* q) {
    return ((y->end - q) >= 3) && (q[0] == '-') && (q[1] == '-') && (q[2] == '-') &&
           (((y->end - q) == 3) || (yp_blankz((unsigned char)q[3]) != 0));
}

/* Whether a byte order mark at q, a line's start, begins the next
   document: YAML 1.2.2 9.2 [211] lets one, then comment lines, stand before
   an explicit document ("---") with no "..." before them. The lines after
   it are looked at as far as the first that is neither blank nor a
   comment, which is a "---" when it begins a document, or the stream's
   end, where the explicit document is optional. */
static int yp_bom_document(yp* y) {
    size_t i = 3; /* from the mark, at y->p */

    for (;;) {
        const char* q;

        if (((y->p + i) >= y->end) && cfi_streamed(y->w)) {
            yp_more(y);
        }
        q = y->p + i;
        if (yp_dashes_at(y, q) != 0) {
            return 1;
        }
        while ((q < y->end) && (yp_blank(*q) != 0)) {
            ++q;
        }
        if ((q < y->end) && (*q == '#')) {
            while ((q < y->end) && (yp_brk(*q) == 0)) {
                ++q;
            }
        }
        if ((q >= y->end) || (yp_brk(*q) == 0)) {
            /* content: no document begins. The stream's end: [211] lets the
               explicit document after the mark and its comments be left out,
               so the mark ends this document and nothing follows. */
            return (q >= y->end) ? 1 : 0;
        }
        q += ((*q == '\r') && ((y->end - q) > 1) && (q[1] == '\n')) ? 2 : 1;
        i = (size_t)(q - y->p);
    }
}

/* "---" or "..." at a line's start, then white space or the end: the
   c-forbidden of 9.1.4, the only marker a quoted value cannot hold. */
static int yp_dashes(const yp* y) {
    return (y->p == y->tr.line_start) && ((y->end - y->p) >= 3) &&
           (((y->p[0] == '-') && (y->p[1] == '-') && (y->p[2] == '-')) ||
            ((y->p[0] == '.') && (y->p[1] == '.') && (y->p[2] == '.'))) &&
           yp_blankz(yp_c(y, 3));
}

/* yp_dashes, or a byte order mark at a line's start that begins the next
   document (yp_bom_document), which ends this one as a marker does: the
   document loop skips the mark. Inside a quoted value the mark is text
   (D-248), so yp_quoted_fold asks yp_dashes alone. */
static int yp_marker(yp* y) {
    if (y->p != y->tr.line_start) {
        return 0;
    }
    if ((y->p < y->end) && ((unsigned char)*y->p == 0xEFu) &&
        (yp_bom_at(y, y->p) != 0)) {
        return yp_bom_document(y);
    }
    return yp_dashes(y);
}

/* ------------------------------------------------------------------ *
 * Events
 * ------------------------------------------------------------------ */

static cf_bool yp_emit(yp* y, int kind, const yp_props* pr, const char* text, size_t n,
                       cf_bool plain, const yp_place* at) {
    const yp_place here = yp_here(y, y->p);
    cf_yp_node     node;

    if (yp_lost(y) != CF_FALSE) {
        return CF_FALSE;
    }
    node.kind   = kind;
    node.text   = text;
    node.n      = n;
    node.tag    = ((pr != NULL) && pr->has_tag) ? y->tag : NULL;
    node.plain  = plain;
    node.style  = ((kind == CF_YP_SCALAR) && plain) ? ':' : y->style;
    y->style    = 0;
    node.anchor = (pr != NULL) ? pr->anchor : NULL;
    node.alen   = (pr != NULL) ? pr->alen : 0;
    if (at != NULL) {
        node.tok = at->off;
        node.to  = here.off;
    } else { /* an empty one */
        node.tok = y->gap;
        node.to  = node.tok;
        at       = &here;
    }
    /* A node is where its properties begin, when they are on its line. */
    if ((pr != NULL) && (pr->at.line == at->line) && (kind != CF_YP_END)) {
        at = &pr->at;
    }
    node.line = at->line;
    node.col  = (unsigned)(at->off - at->ls) + 1u;
    node.off  = at->off;
    return y->ev->node(y->ev->ctx, &node);
}

/* A collection opens here, or ends. */
static cf_bool yp_emit_here(yp* y, int kind, const yp_props* pr) {
    const yp_place here = yp_here(y, y->p);

    return yp_emit(y, kind, pr, NULL, 0, CF_FALSE, &here);
}

/* A node with no content: an empty plain scalar, null to the reader. One
   written would be at `gap`, CF_YP_NOWHERE when no ':' or '-' is there for it. */
static cf_bool yp_empty(yp* y, const yp_props* pr, size_t gap) {
    y->empty_at    = yp_off(y, y->p);
    y->empty_depth = y->depth;
    y->gap         = gap;
    return yp_emit(y, CF_YP_SCALAR, pr, "", 0, CF_TRUE, NULL);
}

static cf_bool yp_end(yp* y) {
    return yp_emit_here(y, CF_YP_END, NULL);
}

/* ------------------------------------------------------------------ *
 * Properties: anchors and tags
 * ------------------------------------------------------------------ */

static int yp_anchor_char(int c) {
    return (c >= 0) && !yp_blankz(c) && !yp_flowind(c);
}

/* An anchor's or an alias's name, after its '&' or '*'. */
static size_t yp_name(yp* y) {
    const char* q = y->p;
    while ((y->p < y->end) && (yp_anchor_char((unsigned char)*y->p) != 0) &&
           (yp_bom_at(y, y->p) == 0)) {
        ++y->p;
    }
    return (size_t)(y->p - q);
}

static cf_bool yp_tag_put(yp* y, size_t* n, const char* p, size_t k) {
    size_t i;
    for (i = 0; i < k; ++i) {
        int c = (unsigned char)p[i];
        /* %XX in a tag stands for the byte it names. */
        if (c == '%') {
            int hi;
            int lo;
            /* a '%' at the tag's end, or one byte before it, escapes nothing
               (ns-uri-char, YAML 1.2.2 5.6): refused, not kept as text */
            if ((k - i) < 3u) {
                return yp_fail(y, CF_REASON_ESCAPE,
                               "an escape in a tag is two hexadecimal digits");
            }
            hi = cf_text_hex_value((unsigned char)p[i + 1u]);
            lo = cf_text_hex_value((unsigned char)p[i + 2u]);
            if ((hi < 0) || (lo < 0)) {
                return yp_fail(y, CF_REASON_ESCAPE,
                               "an escape in a tag is two hexadecimal digits");
            }
            c = (hi * 16) + lo;
            i += 2u;
        }
        if ((*n + 1u) >= sizeof y->tag) {
            return yp_fail(y, CF_REASON_TOO_LONG, "the tag is too long");
        }
        y->tag[(*n)++] = (char)c;
    }
    y->tag[*n] = '\0';
    return CF_TRUE;
}

/* A tag at '!', resolved into y->tag: verbatim, the secondary handle's
   core schema, a named handle a %TAG declared, or the primary "!". */
static cf_bool yp_tag(yp* y) {
    const char* start = y->p;
    const char* bang2 = NULL;
    size_t      n     = 0;
    const char* tok;
    size_t      tn;
    const char* h;
    size_t      hn;
    int         i;

    ++y->p;
    if ((y->p < y->end) && (*y->p == '<')) {
        const char* q = ++y->p;
        while ((y->p < y->end) && (*y->p != '>') && !yp_blankz((unsigned char)*y->p)) {
            ++y->p;
        }
        if ((y->p >= y->end) || (*y->p != '>') || (y->p == q)) {
            return yp_fail_at(y, start, CF_REASON_SYNTAX,
                              "a verbatim tag is !<...> with something inside");
        }
        ++y->p;
        return yp_tag_put(y, &n, q, (size_t)(y->p - 1 - q));
    }
    while ((y->p < y->end) && !yp_blankz((unsigned char)*y->p) &&
           !((y->flow > 0) && yp_flowind((unsigned char)*y->p))) {
        if ((*y->p == '!') && (bang2 == NULL)) {
            bang2 = y->p;
        }
        ++y->p;
    }
    tok = start;
    tn  = (size_t)(y->p - start);
    for (i = 1; (size_t)i < tn; ++i) {
        if (yp_flowind((unsigned char)tok[i]) ||
            ((tok[i] == '!') && ((tok + i) != bang2))) {
            return yp_fail_at(y, start, CF_REASON_SYNTAX,
                              "a tag cannot hold ',', '[', ']', '{', '}' or '!'");
        }
    }
    if (tn == 1u) {
        return yp_tag_put(y, &n, "!", 1); /* the non-specific tag */
    }
    if (bang2 != NULL) {
        h  = tok;
        hn = (size_t)(bang2 - tok) + 1u;
        /* a named handle is '!', letters, digits and '-', and '!'
           (c-named-tag-handle, ns-word-char, YAML 1.2.2 6.8.2.2); the
           suffix holds no '!' (ns-tag-char), so `!a%b!` is no tag */
        for (i = 1; (size_t)i < (hn - 1u); ++i) {
            int w = (unsigned char)tok[i];
            if (!(((w >= 'a') && (w <= 'z')) || ((w >= 'A') && (w <= 'Z')) ||
                  ((w >= '0') && (w <= '9')) || (w == '-'))) {
                return yp_fail_at(y, start, CF_REASON_SYNTAX,
                                  "a tag's handle between two '!' holds only "
                                  "letters, digits and '-'");
            }
        }
    } else {
        h  = "!";
        hn = 1;
    }
    for (i = 0; i < y->ntags; ++i) {
        if ((y->tags[i].hn == hn) && (memcmp(y->tags[i].h, h, hn) == 0)) {
            return yp_tag_put(y, &n, y->tags[i].pre, y->tags[i].pn) &&
                   yp_tag_put(y, &n, tok + hn, tn - hn);
        }
    }
    if ((hn == 2u) && (h[1] == '!')) {
        if (tn == 2u) {
            return yp_fail_at(y, start, CF_REASON_SYNTAX, "!! names no tag");
        }
        return yp_tag_put(y, &n, YP_CORE, sizeof YP_CORE - 1u) &&
               yp_tag_put(y, &n, tok + 2, tn - 2u);
    }
    if (hn == 1u) {
        return yp_tag_put(y, &n, tok, tn);
    }
    return yp_fail_at(y, start, CF_REASON_SYNTAX,
                      "the tag's handle is not declared by a TAG directive");
}

/* Properties on this line, in either order, each at most once. */
static cf_bool yp_props_read(yp* y, yp_props* pr) {
    for (;;) {
        int c = yp_c(y, 0);
        if (c == '&') {
            if (pr->anchor != NULL) {
                return yp_fail(y, CF_REASON_SYNTAX, "a node has one anchor");
            }
            if (pr->at.line == 0u) {
                pr->at = yp_here(y, y->p);
            }
            ++y->p;
            pr->anchor = y->p;
            pr->alen   = yp_name(y);
            if ((pr->alen == 0u) || (yp_bom_at(y, y->p) != 0)) {
                return yp_fail(y, CF_REASON_SYNTAX,
                               (yp_bom_at(y, y->p) != 0) ? yp_bom_inside
                                                         : "an anchor has a name");
            }
            if (cfi_streamed(y->w) != CF_FALSE) {
                /* Its line may be gone when the node is handed over, which is
                   before the next anchor is read. */
                if (((y->name.p == NULL) || (pr->alen > y->name.cap)) &&
                    !yp_grow(y, &y->name.p, &y->name.cap, 0u, pr->alen)) {
                    return CF_FALSE;
                }
                (void)memcpy(y->name.p, pr->anchor, pr->alen);
                pr->anchor = y->name.p;
            }
        } else if (c == '!') {
            if (pr->has_tag != CF_FALSE) {
                return yp_fail(y, CF_REASON_SYNTAX, "a node has one tag");
            }
            if (pr->at.line == 0u) {
                pr->at = yp_here(y, y->p);
            }
            if (!yp_tag(y)) {
                return CF_FALSE;
            }
            pr->has_tag = CF_TRUE;
        } else {
            return CF_TRUE;
        }
        /* A property is separated from its node by white space (YAML
           1.2.2 6.9.3); in flow, a flow indicator may end it. An anchor's
           name stops at a flow indicator (6.9.2), so outside flow `&a]`
           leaves a `]` that is not a node. */
        if ((y->p < y->end) && !yp_blankz((unsigned char)*y->p) &&
            !((y->flow > 0) && yp_flowind((unsigned char)*y->p))) {
            return yp_fail(y, CF_REASON_SYNTAX,
                           "a property is not followed by white space");
        }
        yp_blanks(y);
    }
}

/* ------------------------------------------------------------------ *
 * Scalars
 * ------------------------------------------------------------------ */

static cf_bool yp_put(yp* y, size_t* n, int c) {
    if (((*n + 1u) >= y->cap) && cfi_streamed(y->w)) {
        if (!yp_grow(y, &y->buf, &y->cap, *n, *n + 2u)) {
            return CF_FALSE;
        }
    }
    if ((*n + 1u) >= y->cap) {
        return yp_fail(y, CF_REASON_BUDGET, "a value is longer than the document");
    }
    y->buf[(*n)++] = (char)c;
    return CF_TRUE;
}

static cf_bool yp_put_cp(yp* y, size_t* n, cf_u32 cp) {
    char   enc[4];
    size_t k = cf_text_utf8_encode(cp, enc);
    size_t i;

    for (i = 0; i < k; ++i) {
        if (!yp_put(y, n, (unsigned char)enc[i])) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* ':' as the value indicator: before white space, or a flow indicator
   in flow - not the first character of ":foo". */
static int yp_colon(const yp* y) {
    int d = yp_c(y, 1);
    return (yp_c(y, 0) == ':') && (yp_blankz(d) || ((y->flow > 0) && yp_flowind(d)));
}

/* A plain scalar may not start with an indicator, but for '-', '?' and
   ':' before a character that could follow in a plain scalar. */
static int yp_plain_start(const yp* y) {
    int c = yp_c(y, 0);
    int d = yp_c(y, 1);

    if ((c < 0) || yp_blankz(c)) {
        return 0;
    }
    if ((c == '-') || (c == '?') || (c == ':')) {
        return !yp_blankz(d) && !((y->flow > 0) && yp_flowind(d));
    }
    return strchr(",[]{}#&*!|>'\"%@`", c) == NULL;
}

/* Where a plain scalar's line stops: ": " (": " or ':' before a flow
   indicator in flow), " #", a flow indicator in flow, or the line end. */
static int yp_plain_stop(const yp* y) {
    int c = yp_c(y, 0);
    int d = yp_c(y, 1);

    if ((c < 0) || yp_brk(c)) {
        return 1;
    }
    if ((c == ':') && (yp_blankz(d) || ((y->flow > 0) && yp_flowind(d)))) {
        return 1;
    }
    if ((y->flow > 0) && yp_flowind(c)) {
        return 1;
    }
    return 0;
}

/* Room for k bytes more of the value, where it grows with the document: else a run
   that does not fit would be looked through again at each of its bytes. */
static cf_bool yp_room(yp* y, size_t n, size_t k) {
    return ((k < (y->cap - n)) || !cfi_streamed(y->w))
               ? CF_TRUE
               : yp_grow(y, &y->buf, &y->cap, n, n + k + 1u);
}

/* k bytes that stand for themselves, moved to the value in one piece. False
   where they do not fit: the reader then takes them one at a time and refuses
   the first that does not. */
static int yp_take(yp* y, size_t* n, size_t k) {
    if ((k == 0u) || (k >= (y->cap - *n))) {
        return 0;
    }
    (void)memcpy(y->buf + *n, y->p, k);
    *n += k;
    y->p += k;
    return 1;
}

/* One line of a plain scalar, decoded; white space at its end dropped. */
static cf_bool yp_plain_line(yp* y, size_t* n) {
    for (;;) {
        /* Most of it, without asking of each byte where the line stops. */
        const size_t left = (size_t)(y->end - y->p);
        const size_t room = ((*n + 1u) < y->cap) ? (y->cap - *n - 1u) : 0u;
        const size_t word =
            (size_t)(yp_word(y->p, y->p + ((left < room) ? left : room)) - y->p);
        int c;

        if (word != 0u) {
            (void)memcpy(y->buf + *n, y->p, word);
            *n += word;
            y->p += word;
        }
        if (yp_plain_stop(y)) {
            break;
        }
        c = yp_c(y, 0);
        if (yp_blank(c)) {
            const char* q = y->p;
            while ((q < y->end) && yp_blank(*q)) {
                ++q;
            }
            {
                const char* here = y->p;
                int         stop;
                y->p = q;
                stop = yp_plain_stop(y);
                y->p = here;
                if ((q >= y->end) || yp_brk(*q) || (*q == '#') || stop) {
                    y->p = q; /* trailing white space, before a comment or a stop */
                    return CF_TRUE;
                }
            }
            while (y->p < q) {
                if (!yp_put(y, n, *y->p++)) {
                    return CF_FALSE;
                }
            }
            continue;
        }
        if (!yp_printable(c)) {
            return yp_fail(y, CF_REASON_CONTROL,
                           "a value holds a character YAML does not print");
        }
        if ((c == 0xEF) && (yp_bom_at(y, y->p) != 0)) {
            return yp_fail(y, CF_REASON_SYNTAX, yp_bom_inside);
        }
        if (!yp_put(y, n, c)) {
            return CF_FALSE;
        }
        ++y->p;
    }
    return CF_TRUE;
}

/* Whether the line after the break here plainly ends a plain scalar of a block
   inside n: its text begins no further right. An empty line, or one a tab
   begins, is yp_plain's own to read. */
static int yp_plain_ends(const yp* y, int n) {
    const char* q = y->p + cf_text_break(CF_NL_ANY, y->p, y->end);
    int         k = 0;

    if (y->flow != 0) {
        return 0;
    }
    while ((q < y->end) && (*q == ' ') && (k <= n)) {
        ++q;
        ++k;
    }
    return (q < y->end) && (k <= n) && !yp_blankz((unsigned char)*q);
}

/* A plain scalar, perhaps over several lines more indented than n, each
   line break folded to a space and each empty line kept as one. */
static cf_bool yp_plain(yp* y, int n, cf_bool key, const yp_props* pr) {
    const yp_place at = yp_here(y, y->p);
    size_t         k  = 0;

    if (!yp_plain_start(y)) {
        return yp_fail(y, CF_REASON_SYNTAX, "a value cannot start with this character");
    }
    if (!yp_plain_line(y, &k)) {
        return CF_FALSE;
    }
    while (!key && (y->p < y->end) && yp_brk(*y->p) && !yp_plain_ends(y, n)) {
        const yp_place save  = yp_here(y, y->p);
        int            empty = 0;

        y->keep = save.ls;
        yp_eat_break(y);
        for (;;) {
            yp_blanks(y);
            if ((y->p < y->end) && yp_brk(*y->p)) {
                ++empty;
                yp_eat_break(y);
                continue;
            }
            break;
        }
        y->p = y->tr.line_start;
        while ((y->p < y->end) && (*y->p == ' ')) {
            ++y->p;
        }
        if ((y->p >= y->end) || yp_marker(y) ||
            ((y->flow == 0) && (yp_indent(y) <= n)) || (yp_blanks(y), y->p >= y->end) ||
            (*y->p == '#') || yp_plain_stop(y)) {
            y->p             = y->base + (save.off - y->off);
            y->tr.line_start = y->base + (save.ls - y->off);
            y->tr.line       = save.line;
            break;
        }
        y->keep = CF_YP_NOWHERE;
        if (empty == 0) {
            if (!yp_put(y, &k, ' ')) {
                return CF_FALSE;
            }
        }
        while (empty-- > 0) {
            if (!yp_put(y, &k, '\n')) {
                return CF_FALSE;
            }
        }
        if (!yp_plain_line(y, &k)) {
            return CF_FALSE;
        }
    }
    y->keep   = CF_YP_NOWHERE;
    y->buf[k] = '\0';
    return yp_emit(y, CF_YP_SCALAR, pr, y->buf, k, CF_TRUE, &at);
}

/* Folding inside a quoted scalar, at a line break: the break is a space,
   or each empty line after it one line feed; the next line's leading
   white space goes. Its indentation must be more than n's, outside flow. */
static cf_bool yp_quoted_fold(yp* y, size_t* k, int n, cf_bool escaped) {
    int empty = 0;

    yp_eat_break(y);
    for (;;) {
        yp_blanks(y);
        if ((y->p < y->end) && yp_brk(*y->p)) {
            ++empty;
            yp_eat_break(y);
            continue;
        }
        break;
    }
    if (y->p >= y->end) {
        return yp_fail(y, CF_REASON_TRUNCATED, "a quoted value is not closed");
    }
    {
        const char* q = y->p;
        y->p          = y->tr.line_start;
        if (yp_dashes(y) != 0) {
            return yp_fail(y, CF_REASON_SYNTAX,
                           "a document marker inside a quoted value");
        }
        y->p = q;
    }
    if ((y->flow == 0) && (yp_indent(y) <= n)) {
        return yp_fail(y, CF_REASON_SYNTAX,
                       "a quoted value's next line is not indented enough");
    }
    if (!escaped && (empty == 0)) {
        return yp_put(y, k, ' ');
    }
    while (empty-- > 0) {
        if (!yp_put(y, k, '\n')) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The double-quoted escapes (spec 5.7), as data (D-102). */
static const cf_text_esc_simple yp_simple[] = {
    {'0', 0},    {'a', 7},      {'b', 8},      {'t', 9},   {'\t', 9},
    {'n', 10},   {'v', 11},     {'f', 12},     {'r', 13},  {'e', 27},
    {' ', 32},   {'"', 34},     {'/', 47},     {'\\', 92}, {'N', 0x85},
    {'_', 0xA0}, {'L', 0x2028}, {'P', 0x2029}, {0, 0}};
static const cf_text_esc_family yp_family = {yp_simple, "x",           "u",      "U",
                                             0u,        CF_ESC_AT_BAD, CF_NL_ANY};

/* Those of one byte, for escapes_run. */
static const char yp_letters[ESCAPES_LETTERS] = {
    ' ', 0,    '"',  0, 0,    0,      0,    0, 0, 0, 0, 0, 0,    0, 0,    '/',
    0,   0,    0,    0, 0,    0,      0,    0, 0, 0, 0, 0, 0,    0, 0,    0,
    0,   0,    0,    0, 0,    0,      0,    0, 0, 0, 0, 0, 0,    0, 0,    0,
    0,   0,    0,    0, 0,    0,      0,    0, 0, 0, 0, 0, '\\', 0, 0,    0,
    0,   '\a', '\b', 0, 0,    '\033', '\f', 0, 0, 0, 0, 0, 0,    0, '\n', 0,
    0,   0,    '\r', 0, '\t', 0,      '\v', 0, 0, 0, 0, 0, 0,    0, 0,    0};

/* With y->p on the letter after the backslash. */
static cf_bool yp_escape(yp* y, size_t* k, int n) {
    cf_text_esc r;

    cf_text_esc_decode(&yp_family, y->p, y->end, &r);
    switch (r.kind) {
    case CF_ESC_BREAK:
        /* An escaped line break: the lines join with nothing between. */
        return yp_quoted_fold(y, k, n, CF_TRUE);
    case CF_ESC_E_DIGITS:
        return yp_fail_at(y, y->p + r.at, CF_REASON_ESCAPE,
                          "an escape needs its hexadecimal digits");
    case CF_ESC_E_SCALAR:
        return yp_fail_at(y, y->p + r.at, CF_REASON_ESCAPE,
                          "an escape names no character");
    case CF_ESC_CP:
        y->p += r.used;
        return yp_put_cp(y, k, r.cp);
    default:
        return yp_fail(y, CF_REASON_ESCAPE, "an unknown escape");
    }
}

/* A single- or double-quoted scalar. */
/* The bytes of a quoted scalar that stand for themselves. The spaces at their
   end are left where a break may follow, which would drop them. */
static size_t yp_quoted_run(const yp* y, int quote) {
    const size_t left = (size_t)(y->end - y->p);
    size_t       k;

    k = cf_text_plain(y->p, left, (char)quote);
    if ((k == left) || ((unsigned char)y->p[k] < 0x20u)) {
        while ((k > 0u) && (y->p[k - 1u] == ' ')) {
            --k;
        }
    }
    return k;
}

static cf_bool yp_quoted(yp* y, int n, cf_bool key, const yp_props* pr) {
    const yp_place at    = yp_here(y, y->p);
    int            quote = (unsigned char)*y->p;
    size_t         k     = 0;

    ++y->p;
    for (;;) {
        int c;

        c = yp_c(y, 0);
        if ((c != quote) && (c != '\\')) {
            const size_t run = yp_quoted_run(y, quote);

            if (!yp_room(y, k, run)) {
                return CF_FALSE;
            }
            if (yp_take(y, &k, run) != 0) {
                continue;
            }
        }
        if (c < 0) {
            return yp_fail(y, CF_REASON_TRUNCATED, "a quoted value is not closed");
        }
        if (c == quote) {
            if ((quote == '\'') && (yp_c(y, 1) == '\'')) {
                if (!yp_put(y, &k, '\'')) {
                    return CF_FALSE;
                }
                y->p += 2;
                continue;
            }
            ++y->p;
            break;
        }
        if ((quote == '"') && (c == '\\')) {
            const char* const was = y->p;

            k = escapes_run(yp_letters, CF_FALSE, &y->p, y->end, y->buf, y->cap, y->cap,
                            k);
            if (y->p != was) {
                continue;
            }
            ++y->p;
            if (!yp_escape(y, &k, n)) {
                return CF_FALSE;
            }
            continue;
        }
        if (yp_blank(c)) {
            const char* q = y->p;
            while ((q < y->end) && yp_blank(*q)) {
                ++q;
            }
            if ((q < y->end) && yp_brk(*q)) {
                y->p = q; /* white space before a break goes */
                continue;
            }
            while (y->p < q) {
                if (!yp_put(y, &k, *y->p++)) {
                    return CF_FALSE;
                }
            }
            continue;
        }
        if (yp_brk(c)) {
            if (key != CF_FALSE) {
                return yp_fail(y, CF_REASON_SYNTAX, "a key is on one line");
            }
            if (!yp_quoted_fold(y, &k, n, CF_FALSE)) {
                return CF_FALSE;
            }
            continue;
        }
        if (!yp_printable(c)) {
            return yp_fail(y, CF_REASON_CONTROL,
                           "a value holds a character YAML does not print");
        }
        if (!yp_put(y, &k, c)) {
            return CF_FALSE;
        }
        ++y->p;
    }
    y->buf[k] = '\0';
    y->style  = quote;
    return yp_emit(y, CF_YP_SCALAR, pr, y->buf, k, CF_FALSE, &at);
}

/* Line ends and the indentation before a block scalar's next content
   line, the breaks kept in *breaks; the indentation found when it was
   not given. */
static cf_bool yp_block_breaks(yp* y, int least, int* indent, int* breaks,
                               int* max_empty) {
    int max = 0;

    *breaks = 0;
    for (;;) {
        int col;
        while ((y->p < y->end) && (*y->p == ' ') &&
               ((*indent < 0) || (yp_in(y, y->p) < *indent))) {
            ++y->p;
        }
        col = yp_in(y, y->p);
        if (!yp_col_fits(y, col)) {
            return CF_FALSE;
        }
        if (col > max) {
            max = col;
        }
        /* A tab short of a known indentation; after it, a tab is content. */
        if ((y->p < y->end) && (*y->p == '\t') && (*indent < 0) && (col < least)) {
            return yp_fail(y, CF_REASON_SYNTAX,
                           "a tab where the block's indentation is");
        }
        if ((y->p < y->end) && (*y->p == '\t') && (*indent >= 0) && (col < *indent)) {
            const char* q = y->p;
            while ((q < y->end) && yp_blank(*q)) {
                ++q;
            }
            if ((q < y->end) && !yp_brk(*q)) {
                return yp_fail(y, CF_REASON_SYNTAX,
                               "a tab where the block's indentation is");
            }
        }
        if (y->p >= y->end) {
            /* The last line, spaces without a break: an empty line. */
            if ((col > 0) && ((*indent < 0) || (col <= *indent))) {
                if ((*indent < 0) && (col > *max_empty)) {
                    *max_empty = col;
                }
                ++*breaks;
            }
            break;
        }
        if (!yp_brk(*y->p)) {
            break;
        }
        /* An empty line: only white space. */
        if ((*indent < 0) && (col > *max_empty)) {
            *max_empty = col;
        }
        ++*breaks;
        yp_eat_break(y);
    }
    if (*indent < 0) {
        *indent = max;
    }
    return CF_TRUE;
}

/* A literal (|) or folded (>) block scalar, with its chomping and
   indentation indicators, in a block indented n. */
static cf_bool yp_block_scalar(yp* y, int n, const yp_props* pr) {
    const yp_place at            = yp_here(y, y->p);
    cf_bool        folded        = (*y->p == '>') ? CF_TRUE : CF_FALSE;
    int            chomp         = 0; /* -1 strip, 0 clip, +1 keep */
    int            inc           = 0;
    int            indent        = -1; /* not known yet */
    int            breaks        = 0;
    int            max_empty     = 0;
    int            leading_break = 0;
    int            leading_blank = 0;
    size_t         k             = 0;
    int            i;

    ++y->p;
    for (i = 0; i < 2; ++i) {
        int c = yp_c(y, 0);
        if (((c == '+') || (c == '-')) && (chomp == 0)) {
            chomp = (c == '+') ? 1 : -1;
            ++y->p;
        } else if ((c >= '1') && (c <= '9') && (inc == 0)) {
            inc = c - '0';
            ++y->p;
        } else if (c == '0') {
            return yp_fail(y, CF_REASON_SYNTAX,
                           "a block scalar's indentation is 1 to 9");
        } else {
            /* every other case needs nothing */
        }
    }
    if ((y->p < y->end) && !yp_blankz((unsigned char)*y->p)) {
        return yp_fail(y, CF_REASON_SYNTAX,
                       "a block scalar's header is its indicators and a comment");
    }
    if (!yp_line_rest(y)) {
        return CF_FALSE;
    }
    if (y->p < y->end) {
        yp_eat_break(y);
    }
    if (inc > 0) {
        indent = (n >= 0) ? (n + inc) : inc;
    }
    {
        int given = indent;
        /* A header that ends the input has no line after it, so no empty
           line for keep to hold (yaml-test-suite 2G84). */
        if ((y->p < y->end) &&
            !yp_block_breaks(y, n + 1, &indent, &breaks, &max_empty)) {
            return CF_FALSE;
        }
        if (given < 0) {
            if (indent < (n + 1)) {
                indent = n + 1; /* at the top, n is -1: column 0 is content */
            }
            /* A line at the key's own column, or left of it, is no content. */
            if ((y->p < y->end) && !yp_brk(*y->p) && (yp_in(y, y->p) > n) &&
                (max_empty > yp_in(y, y->p))) {
                return yp_fail(y, CF_REASON_SYNTAX,
                               "an empty line before the content is indented more "
                               "than the content");
            }
        }
    }
    while ((yp_in(y, y->p) == indent) && (y->p < y->end) && !yp_marker(y)) {
        int trailing_blank = yp_blank((unsigned char)*y->p);
        if (folded && leading_break && !leading_blank && !trailing_blank) {
            if ((breaks == 0) && !yp_put(y, &k, ' ')) {
                return CF_FALSE;
            }
        } else if (leading_break && !yp_put(y, &k, '\n')) {
            return CF_FALSE;
        } else {
            /* every other case needs nothing */
        }
        for (; breaks > 0; --breaks) {
            if (!yp_put(y, &k, '\n')) {
                return CF_FALSE;
            }
        }
        leading_blank = yp_blank((unsigned char)*y->p);
        while ((y->p < y->end) && !yp_brk(*y->p)) {
            /* A backslash means nothing here and goes one at a time. */
            if ((unsigned char)*y->p < 0x80u) {
                const size_t run =
                    cf_text_plain_ascii(y->p, (size_t)(y->end - y->p), '\\');

                if (!yp_room(y, k, run)) {
                    return CF_FALSE;
                }
                if (yp_take(y, &k, run) != 0) {
                    continue;
                }
            }
            if (!yp_printable((unsigned char)*y->p)) {
                return yp_fail(y, CF_REASON_CONTROL,
                               "a value holds a character YAML does not print");
            }
            if (yp_bom_at(y, y->p) != 0) {
                return yp_fail(y, CF_REASON_SYNTAX, yp_bom_inside);
            }
            if (!yp_put(y, &k, *y->p++)) {
                return CF_FALSE;
            }
        }
        /* EOF terminates the line but supplies no line feed to chomp. */
        leading_break = (y->p < y->end) ? 1 : 0;
        if (!leading_break) {
            break;
        }
        yp_eat_break(y);
        if (!yp_block_breaks(y, n + 1, &indent, &breaks, &max_empty)) {
            return CF_FALSE;
        }
    }
    if ((chomp != -1) && leading_break && !yp_put(y, &k, '\n')) {
        return CF_FALSE;
    }
    if (chomp == 1) {
        for (; breaks > 0; --breaks) {
            if (!yp_put(y, &k, '\n')) {
                return CF_FALSE;
            }
        }
    }
    y->buf[k] = '\0';
    y->style  = folded ? '>' : '|';
    return yp_emit(y, CF_YP_SCALAR, pr, y->buf, k, CF_FALSE, &at);
}

/* ------------------------------------------------------------------ *
 * Whether a key is here
 * ------------------------------------------------------------------ */

/* Past a single-line node without reading it: an alias, a quoted
   scalar, a flow collection or a plain scalar. Returns its end on this
   line, or NULL when it does not end on it. *json says it was quoted or
   a flow collection, after which ':' needs no space in flow. */
static const char* yp_peek_node(const yp* y, const char* q, int* json) {
    const char* e = y->end;
    int         c;

    *json = 0;
    /* properties */
    while ((q < e) && ((*q == '&') || (*q == '!'))) {
        while ((q < e) && !yp_blankz((unsigned char)*q) &&
               !((y->flow > 0) && yp_flowind((unsigned char)*q))) {
            ++q;
        }
        while ((q < e) && yp_blank(*q)) {
            ++q;
        }
    }
    if (q >= e) {
        return q;
    }
    c = (unsigned char)*q;
    if (c == '*') {
        ++q;
        while ((q < e) && (yp_anchor_char((unsigned char)*q) != 0) &&
               (yp_bom_at(y, q) == 0)) {
            ++q;
        }
        return q;
    }
    if ((c == '"') || (c == '\'')) {
        ++q;
        while ((q < e) && !yp_brk(*q)) {
            if ((*q != '\\') && (*q != c)) {
                q += cf_text_plain(q, (size_t)(e - q), (char)c);
                if ((q >= e) || yp_brk(*q)) {
                    break;
                }
            }
            if ((c == '"') && (*q == '\\') && ((q + 1) < e) && !yp_brk(q[1])) {
                /* an escaped line break ends the line all the same: an
                   implicit key is on one line (YAML 1.2.2 7.4.2) */
                q = yp_word(q + 2, e);
                continue;
            }
            if (*q == c) {
                if ((c == '\'') && ((q + 1) < e) && (q[1] == '\'')) {
                    q += 2;
                    continue;
                }
                *json = 1;
                return q + 1;
            }
            ++q;
        }
        return NULL;
    }
    if ((c == '[') || (c == '{')) {
        int depth = 0;
        int start = 0; /* at the start of a node: a quote opens a scalar */
        while ((q < e) && !yp_brk(*q)) {
            if ((*q == '#') && (start || yp_blank(q[-1]))) {
                /* A comment ends the line, so the flow goes on past it; a
                   '#' that starts a node is the reader's to refuse. */
                return NULL;
            }
            if ((*q == '[') || (*q == '{')) {
                ++depth;
                start = 1;
            } else if ((*q == ']') || (*q == '}')) {
                if (--depth == 0) {
                    *json = 1;
                    return q + 1;
                }
                start = 0;
            } else if ((*q == ',') ||
                       ((*q == ':') &&
                        (((q + 1) >= e) || yp_blankz((unsigned char)q[1])))) {
                start = 1;
            } else if (((*q == '"') || (*q == '\'')) && start) {
                /* A quote inside a plain scalar is part of it (7.3.3). */
                int qc = (unsigned char)*q++;
                for (;;) {
                    while ((q < e) && !yp_brk(*q) && ((unsigned char)*q != qc)) {
                        q += ((qc == '"') && (*q == '\\') && ((q + 1) < e)) ? 2 : 1;
                    }
                    if ((q >= e) || yp_brk(*q)) {
                        return NULL;
                    }
                    if ((qc != '\'') || ((q + 1) >= e) || (q[1] != '\'')) {
                        break;
                    }
                    q += 2; /* '' is a quote inside single quotes */
                }
                start = 0;
            } else if (!yp_blank(*q)) {
                start = 0;
            } else {
                /* every other case needs nothing */
            }
            ++q;
        }
        return NULL;
    }
    /* plain: up to ": ", " #" or the line end */
    while ((q < e) && !yp_brk(*q)) {
        if ((*q == ':') && (((q + 1) >= e) || yp_blankz((unsigned char)q[1]) ||
                            ((y->flow > 0) && yp_flowind((unsigned char)q[1])))) {
            break;
        }
        if ((y->flow > 0) && yp_flowind((unsigned char)*q)) {
            break;
        }
        if ((*q == '#') && yp_blank(q[-1])) {
            break;
        }
        q = yp_word(q + 1, e);
    }
    while ((q > y->p) && yp_blank(q[-1])) {
        --q;
    }
    return q;
}

/* Whether the node here is an implicit key: ':' after it on its line,
   then white space (or, in flow, after a quoted or flow key, anything). */
static int yp_is_key(const yp* y) {
    int         json;
    const char* q;

    if ((y->p < y->end) && (*y->p == ':') && yp_blankz(yp_c(y, 1))) {
        return 1; /* an empty key */
    }
    q = yp_word(y->p, y->end);
    if ((q > y->p) && ((q + 1) < y->end) && (q[0] == ':') && yp_blank(q[1]) &&
        ((q - y->p) <= YP_KEY_MAX)) {
        return 1; /* a word, as most are */
    }
    q = yp_peek_node(y, y->p, &json);
    if ((q == NULL) || ((q - y->p) > YP_KEY_MAX)) {
        return 0;
    }
    while ((q < y->end) && yp_blank(*q)) {
        ++q;
    }
    if ((q >= y->end) || (*q != ':')) {
        return 0;
    }
    ++q;
    if ((q >= y->end) || yp_blankz((unsigned char)*q)) {
        return 1;
    }
    return (y->flow > 0) && (json || yp_flowind((unsigned char)*q));
}

/* ------------------------------------------------------------------ *
 * Nodes
 * ------------------------------------------------------------------ */

static cf_bool yp_block_node(yp* y, int n, int ctx);
static cf_bool yp_flow_node(yp* y, int n);

static cf_bool yp_deeper(yp* y) {
    if (++y->depth > y->most) {
        return yp_fail(y, CF_REASON_DEPTH, "nesting is too deep");
    }
    return CF_TRUE;
}

/* An alias, where a node would be. */
static cf_bool yp_alias(yp* y, const yp_props* pr) {
    const char* at = y->p;
    const char* name;
    size_t      nlen;

    if (pr->at.line != 0u) {
        return yp_fail_at(
            y, (pr->at.line == y->tr.line) ? (y->base + (pr->at.off - y->off)) : at,
            CF_REASON_SYNTAX, "an alias has no properties of its own");
    }
    ++y->p;
    name = y->p;
    nlen = yp_name(y);
    if ((nlen == 0u) || (yp_bom_at(y, y->p) != 0)) {
        /* A mark ends no name (ns-anchor-char, 6.9.2): refused at the mark. */
        return (yp_bom_at(y, y->p) != 0)
                   ? yp_fail(y, CF_REASON_SYNTAX, yp_bom_inside)
                   : yp_fail_at(y, at, CF_REASON_SYNTAX, "an alias has a name");
    }
    if (yp_lost(y) != CF_FALSE) {
        return CF_FALSE;
    }
    if (y->read != NULL) {
        *y->read = yp_off(y, y->p);
    }
    return y->ev->alias(y->ev->ctx, name, nlen, y->tr.line, yp_col(y, at));
}

/* In flow: white space, comments and line breaks, each new line more
   indented than the block around the collection. */
static cf_bool yp_flow_skip(yp* y, int n) {
    for (;;) {
        yp_blanks(y);
        if (yp_comment_here(y)) {
            if (!yp_comment(y)) {
                return CF_FALSE;
            }
        }
        if ((y->p < y->end) && yp_brk(*y->p)) {
            yp_eat_break(y);
            if (yp_marker(y)) {
                return yp_fail(y, CF_REASON_SYNTAX,
                               "a document marker inside a flow collection");
            }
            {
                const char* q = y->p;
                while ((q < y->end) && yp_blank(*q)) {
                    ++q;
                }
                if ((q < y->end) && !yp_brk(*q) && (*q != '#') && (yp_indent(y) <= n) &&
                    (n >= 0)) {
                    return yp_fail(y, CF_REASON_SYNTAX,
                                   "a flow collection's line is not indented enough");
                }
            }
            continue;
        }
        return CF_TRUE;
    }
}

/* A key and its value inside flow, after an explicit '?' or before an
   implicit ':': the value empty when ',' or the close follows. */
static cf_bool yp_flow_pair_value(yp* y, int n, int close) {
    if (!yp_flow_skip(y, n)) {
        return CF_FALSE;
    }
    if ((y->p < y->end) && (*y->p == ':')) {
        const size_t gap = yp_off(y, ++y->p);

        if (!yp_flow_skip(y, n)) {
            return CF_FALSE;
        }
        if ((y->p >= y->end) || (*y->p == ',') || (*y->p == close)) {
            return yp_empty(y, NULL, gap);
        }
        return yp_flow_node(y, n);
    }
    return yp_empty(y, NULL, CF_YP_NOWHERE);
}

static cf_bool yp_flow_key(yp* y, int n, int close) {
    if ((y->p < y->end) && (*y->p == '?') && yp_blankz(yp_c(y, 1))) {
        ++y->p;
        if (!yp_flow_skip(y, n)) {
            return CF_FALSE;
        }
        if ((y->p >= y->end) || yp_colon(y) || (*y->p == ',') || (*y->p == close)) {
            return yp_empty(y, NULL, CF_YP_NOWHERE);
        }
        return yp_flow_node(y, n);
    }
    if (yp_colon(y)) {
        return yp_empty(y, NULL, CF_YP_NOWHERE); /* an empty key */
    }
    return yp_flow_node(y, n);
}

static cf_bool yp_flow_collection(yp* y, int n, const yp_props* pr) {
    const int close = (*y->p == '[') ? (int)']' : (int)'}';
    cf_bool   map   = (close == '}') ? CF_TRUE : CF_FALSE;

    y->style = map ? '{' : '[';
    if (!yp_deeper(y) || !yp_emit_here(y, map ? CF_YP_MAP : CF_YP_SEQ, pr)) {
        return CF_FALSE;
    }
    ++y->p;
    ++y->flow;
    for (;;) {
        if (!yp_flow_skip(y, n)) {
            return CF_FALSE;
        }
        if (y->p >= y->end) {
            return yp_fail(y, CF_REASON_TRUNCATED,
                           map ? "a flow mapping is not closed"
                               : "a flow sequence is not closed");
        }
        if (*y->p == close) {
            ++y->p;
            break;
        }
        if (*y->p == ',') {
            return yp_fail(y, CF_REASON_SYNTAX, "an entry is missing before ','");
        }
        if (map != CF_FALSE) {
            if (!yp_flow_key(y, n, close) || !yp_flow_pair_value(y, n, close)) {
                return CF_FALSE;
            }
        } else if (((*y->p == '?') && yp_blankz(yp_c(y, 1))) || yp_is_key(y)) {
            /* a single pair: a mapping of one key, inside the sequence */
            y->style = '{';
            if (!yp_emit_here(y, CF_YP_MAP, NULL) || !yp_flow_key(y, n, close) ||
                !yp_flow_pair_value(y, n, close) || !yp_end(y)) {
                return CF_FALSE;
            }
        } else if (!yp_flow_node(y, n)) {
            return CF_FALSE;
        } else {
            /* every other case needs nothing */
        }
        if (!yp_flow_skip(y, n)) {
            return CF_FALSE;
        }
        if ((y->p < y->end) && (*y->p == ',')) {
            ++y->p;
            continue;
        }
        if ((y->p < y->end) && (*y->p == close)) {
            ++y->p;
            break;
        }
        if ((y->p < y->end) && (*y->p == '#')) {
            /* yp_flow_skip reads a comment only after white space (YAML
               1.2.2 6.6), so a '#' here is glued to the node before it */
            return yp_fail(y, CF_REASON_SYNTAX,
                           "a comment needs white space before it");
        }
        return yp_fail(y, CF_REASON_SYNTAX,
                       map ? "expected ',' or '}'" : "expected ',' or ']'");
    }
    --y->flow;
    --y->depth;
    return yp_end(y);
}

/* A node inside flow. */
static cf_bool yp_flow_node(yp* y, int n) {
    yp_props pr;
    size_t   gap;
    int      c;

    (void)memset(&pr, 0, sizeof pr);
    if (!yp_props_read(y, &pr)) {
        return CF_FALSE;
    }
    gap = yp_off(y, y->p);
    if (!yp_flow_skip(y, n)) {
        return CF_FALSE;
    }
    c = yp_c(y, 0);
    if ((c < 0) || (c == ',') || (c == ']') || (c == '}') || yp_colon(y)) {
        return yp_empty(y, &pr, gap);
    }
    if (c == '*') {
        return yp_alias(y, &pr);
    }
    if ((c == '[') || (c == '{')) {
        return yp_flow_collection(y, n, &pr);
    }
    if ((c == '"') || (c == '\'')) {
        return yp_quoted(y, n, CF_FALSE, &pr);
    }
    return yp_plain(y, n, CF_FALSE, &pr);
}

/* A key in a block mapping: properties, then one node on the line. */
static cf_bool yp_block_key(yp* y) {
    yp_props pr;
    int      c;

    (void)memset(&pr, 0, sizeof pr);
    if (!yp_props_read(y, &pr)) {
        return CF_FALSE;
    }
    c = yp_c(y, 0);
    if (yp_colon(y)) {
        return yp_empty(y, &pr, CF_YP_NOWHERE);
    }
    if (c == '*') {
        return yp_alias(y, &pr);
    }
    if ((c == '[') || (c == '{')) {
        return yp_flow_collection(y, -1, &pr);
    }
    if ((c == '"') || (c == '\'')) {
        return yp_quoted(y, -1, CF_TRUE, &pr);
    }
    return yp_plain(y, -1, CF_TRUE, &pr);
}

/* A tab in the current line's indentation, before the content here. */
static int yp_tabbed(const yp* y) {
    const char* q;
    for (q = y->tr.line_start; q < y->p; ++q) {
        if (*q == '\t') {
            return 1;
        }
    }
    return 0;
}

/* Behind the quoted text at val, when it is closed on its line and the line ends there;
   else NULL. */
static const char* yp_one_line(const yp* y, const char* val) {
    const char* const e = y->end;
    const char*       q = val + 1;

    q += ((q < e) && (*q != *val)) ? cf_text_plain(q, (size_t)(e - q), *val) : 0u;
    if ((q >= e) || (*q != *val)) {
        return NULL;
    }
    ++q;
    return ((q >= e) || (*q == '\n')) ? q : NULL;
}

/* Whether a plain word of a mapping at column m is over with its line, as the line at
   next shows: its text begins no further right. An empty line does not show it. */
static cf_bool yp_word_over(const yp* y, const char* next, int m) {
    int k = 0;

    if (next >= y->end) {
        return CF_TRUE;
    }
    while ((next < y->end) && (*next == ' ') && (k <= m)) {
        ++next;
        ++k;
    }
    return ((next < y->end) && (k <= m) && !yp_blankz((unsigned char)*next)) ? CF_TRUE
                                                                             : CF_FALSE;
}

/* The entries from the key at the cursor on that are a short word and a value of one
   line, as "port: 80" and "name: \"a b\"". The cursor is left behind the last of them,
   which *ended says, where the line after it does not begin a word at the mapping's
   column m; or at the first entry that is anything else, on its line. A whole document
   only. */
static CF_NOINLINE cf_bool yp_pairs(yp* y, int m, cf_bool* ended) {
    const size_t in = (size_t)m;

    *ended = CF_FALSE;
    while (*ended == CF_FALSE) {
        const char* const key  = y->p;
        const char* const kend = yp_word(key, y->end);
        const size_t      klen = (size_t)(kend - key);
        const char*       val;
        const char*       stop;
        const char*       next;
        size_t            vlen;
        size_t            k = 0u;
        cf_bool           word;
        cf_bool           more = CF_FALSE;
        yp_place          at;
        cf_yp_pair        pair;

        if ((klen == 0u) || (klen > (size_t)YP_KEY_MAX) || ((klen + 1u) >= y->cap) ||
            ((y->end - kend) < 3) || (kend[0] != ':') || (kend[1] != ' ')) {
            return CF_TRUE;
        }
        val  = kend + 2;
        stop = yp_word(val, y->end);
        word = (stop != val) ? CF_TRUE : CF_FALSE;
        if (word == CF_FALSE) {
            stop = ((*val == '"') || (*val == '\'')) ? yp_one_line(y, val) : NULL;
            if (stop == NULL) {
                return CF_TRUE;
            }
        }
        vlen = (size_t)(stop - val);
        next = (stop < y->end) ? (stop + 1) : stop;
        /* Whether the line after it is one more, as most are. */
        if ((size_t)(y->end - next) > in) {
            while ((k < in) && (next[k] == ' ')) {
                ++k;
            }
            more = ((k == in) && yp_wordly(next[in]) && (next[in] != '-') &&
                    (next[in] != '.'))
                       ? CF_TRUE
                       : CF_FALSE;
        }
        if ((word != CF_FALSE) &&
            (((stop < y->end) && (*stop != '\n')) || ((vlen + 1u) >= y->cap) ||
             ((vlen == 1u) && (*val == '-')) ||
             ((more == CF_FALSE) && !yp_word_over(y, next, m)))) {
            return CF_TRUE;
        }
        at = yp_here(y, key);
        if ((y->ev->pair != NULL) && (word != CF_FALSE)) {
            pair.key  = key;
            pair.nkey = klen;
            pair.val  = y->buf;
            pair.nval = vlen;
            pair.line = at.line;
            pair.ckey = (unsigned)(at.off - at.ls) + 1u;
            pair.cval = pair.ckey + (unsigned)klen + 2u;
            pair.okey = at.off;
            pair.oval = at.off + klen + 2u;
            (void)memcpy(y->buf, val, vlen);
            y->buf[vlen] = '\0';
            y->style     = 0;
            y->p         = stop;
            if (!y->ev->pair(y->ev->ctx, &pair)) {
                return CF_FALSE;
            }
        } else {
            (void)memcpy(y->buf, key, klen);
            y->buf[klen] = '\0';
            y->p         = kend;
            if (!yp_emit(y, CF_YP_SCALAR, NULL, y->buf, klen, CF_TRUE, &at)) {
                return CF_FALSE;
            }
            y->p = val;
            if (word != CF_FALSE) {
                at = yp_here(y, val);
                (void)memcpy(y->buf, val, vlen);
                y->buf[vlen] = '\0';
                y->p         = stop;
                if (!yp_emit(y, CF_YP_SCALAR, NULL, y->buf, vlen, CF_TRUE, &at)) {
                    return CF_FALSE;
                }
            } else if (!yp_quoted(y, m, CF_FALSE, NULL)) {
                return CF_FALSE;
            } else {
                /* read as any other, to the same end */
            }
        }
        if (more != CF_FALSE) {
            y->p = next;
            yp_line(y);
            y->p = next + in;
        } else {
            *ended = CF_TRUE;
        }
    }
    return CF_TRUE;
}

/* The entries of a block mapping at column m. */
static cf_bool yp_block_map(yp* y, int m, const yp_props* pr) {
    int     empty_value = 0; /* the last entry's value was empty */
    cf_bool quick = (cfi_streamed(y->w) != CF_FALSE) ? CF_FALSE : CF_TRUE; /* likely */

    if (!yp_col_fits(y, m) || !yp_deeper(y) || !yp_emit_here(y, CF_YP_MAP, pr)) {
        return CF_FALSE;
    }
    for (;;) {
        unsigned line;
        cf_bool  ended = CF_FALSE;

        if (quick != CF_FALSE) {
            const char* const was = y->p;

            if (!yp_pairs(y, m, &ended)) {
                return CF_FALSE;
            }
            empty_value = (y->p == was) ? empty_value : 0;
        }
        line = y->tr.line;
        if (ended != CF_FALSE) {
            /* the line's end is at the cursor */
        } else if ((*y->p == '?') && yp_blankz(yp_c(y, 1))) {
            empty_value = 0;
            ++y->p;
            if (!yp_block_node(y, m, YP_EXPLICIT)) {
                return CF_FALSE;
            }
            if (!yp_skip(y)) {
                return CF_FALSE;
            }
            if ((y->p < y->end) && !yp_marker(y) && (yp_in(y, y->p) == m) &&
                (*y->p == ':') && yp_blankz(yp_c(y, 1))) {
                ++y->p;
                if (!yp_block_node(y, m, YP_EXPLICIT)) {
                    return CF_FALSE;
                }
                empty_value =
                    ((y->empty_at == yp_off(y, y->p)) && (y->empty_depth == y->depth))
                        ? 1
                        : 0;
            } else if (!yp_empty(y, NULL, CF_YP_NOWHERE)) {
                return CF_FALSE;
            } else {
                /* every other case needs nothing */
            }
        } else {
            if (!yp_is_key(y)) {
                /* A block scalar's header on the line after a key with no
                   value, at the key's column: a header on a line of its own
                   is indented more than its key (s-l+block-scalar, YAML
                   1.2.2 8.2.3), so the key's value was empty and this line
                   is neither a key nor a value. */
                if (empty_value && ((*y->p == '|') || (*y->p == '>'))) {
                    return yp_fail(y, CF_REASON_SYNTAX,
                                   "a block scalar's header is not indented more "
                                   "than its key");
                }
                return yp_fail(y, CF_REASON_SYNTAX, "expected a key and ':'");
            }
            if (!yp_block_key(y)) {
                return CF_FALSE;
            }
            yp_blanks(y);
            if ((y->p >= y->end) || (*y->p != ':')) {
                return yp_fail(y, CF_REASON_SYNTAX, "expected ':' after the key");
            }
            ++y->p;
            if (!yp_block_node(y, m, YP_VALUE)) {
                return CF_FALSE;
            }
            empty_value =
                ((y->empty_at == yp_off(y, y->p)) && (y->empty_depth == y->depth)) ? 1
                                                                                   : 0;
        }
        if (!yp_skip(y)) {
            return CF_FALSE;
        }
        if ((y->p >= y->end) || yp_marker(y)) {
            break;
        }
        if (yp_indent(y) < m) {
            break;
        }
        if ((yp_indent(y) > m) || (yp_in(y, y->p) != m)) {
            return yp_fail(y, CF_REASON_SYNTAX,
                           yp_tabbed(y) ? "a tab cannot indent"
                                        : "this line is indented more than its "
                                          "mapping's keys");
        }
        /* Where the entry before was one line: empty lines between them are likely
           again. */
        quick = (!cfi_streamed(y->w) &&
                 ((ended != CF_FALSE) || (y->tr.line == (line + 1u))))
                    ? CF_TRUE
                    : CF_FALSE;
    }
    --y->depth;
    return yp_end(y);
}

/* The entries from the '-' at the cursor on that are one short word each, as "- 12",
   where the line after it is an entry of the same sequence, at column s: such a line
   ends the word, which is then no key and has no second line. The cursor is left at the
   '-' of the first entry that is anything else, on its line. A whole document only. */
static CF_NOINLINE cf_bool yp_words(yp* y, int s) {
    const size_t in = (size_t)s;

    for (;;) {
        const char* const from = y->p + 2;
        const char*       q;
        const char*       next;
        size_t            n;
        size_t            k = 0u;
        yp_place          at;

        if (((y->end - y->p) < 4) || (y->p[1] != ' ')) {
            return CF_TRUE;
        }
        q = yp_word(from, y->end);
        n = (size_t)(q - from);
        if ((n == 0u) || ((n == 1u) && (*from == '-')) || ((n + 1u) >= y->cap) ||
            (q >= y->end) || (*q != '\n')) {
            return CF_TRUE;
        }
        next = q + 1;
        if ((size_t)(y->end - next) < (in + 2u)) {
            return CF_TRUE;
        }
        while ((k < in) && (next[k] == ' ')) {
            ++k;
        }
        if ((k != in) || (next[in] != '-') || (next[in + 1u] != ' ')) {
            return CF_TRUE;
        }
        at = yp_here(y, from);
        (void)memcpy(y->buf, from, n);
        y->buf[n] = '\0';
        y->p      = q;
        if (!yp_emit(y, CF_YP_SCALAR, NULL, y->buf, n, CF_TRUE, &at)) {
            return CF_FALSE;
        }
        y->p = next;
        yp_line(y);
        y->p = next + in;
    }
}

/* The entries of a block sequence at column s. */
static cf_bool yp_block_seq(yp* y, int s, const yp_props* pr) {
    if (!yp_col_fits(y, s) || !yp_deeper(y) || !yp_emit_here(y, CF_YP_SEQ, pr)) {
        return CF_FALSE;
    }
    for (;;) {
        ++y->p; /* '-' */
        if (!yp_block_node(y, s, YP_ENTRY)) {
            return CF_FALSE;
        }
        if (!yp_skip(y)) {
            return CF_FALSE;
        }
        if ((y->p >= y->end) || yp_marker(y) || (yp_indent(y) < s)) {
            break;
        }
        if ((yp_indent(y) > s) || (yp_in(y, y->p) != s)) {
            return yp_fail(y, CF_REASON_SYNTAX,
                           yp_tabbed(y) ? "a tab cannot indent"
                                        : "this line is indented more than its "
                                          "sequence's entries");
        }
        if (!((*y->p == '-') && yp_blankz(yp_c(y, 1)))) {
            break; /* the mapping this sequence is the value of goes on */
        }
        /* From the second on: a sequence of one is read as any node. */
        if (!cfi_streamed(y->w) && !yp_words(y, s)) {
            return CF_FALSE;
        }
    }
    --y->depth;
    return yp_end(y);
}

/* A node in block context, below a block indented n. */
/* A block sequence at the indentation of the key or the '?' whose value
   it is, which YAML allows: "key:\n- a". */
static int yp_same_seq(const yp* y, int n, int ctx) {
    return ((ctx == YP_VALUE) || (ctx == YP_EXPLICIT)) && (yp_indent(y) == n) &&
           (yp_c(y, 0) == '-') && yp_blankz(yp_c(y, 1));
}

/* Whether no node is here, below a block indented n: the end, a
   document marker, or a line not indented enough. */
static int yp_none_here(yp* y, int n, int ctx) {
    return (y->p >= y->end) || yp_marker(y) ||
           (yp_fresh(y) && (yp_indent(y) <= n) && !yp_same_seq(y, n, ctx));
}

/* A tab between an indicator and a collection on its line. */
static int yp_tab_before(const yp* y) {
    const char* q = y->p;
    while ((q > y->tr.line_start) && yp_blank(q[-1])) {
        if (q[-1] == '\t') {
            return 1;
        }
        --q;
    }
    return 0;
}

static cf_bool yp_block_node(yp* y, int n, int ctx) {
    yp_props    pr;
    int         fresh;
    int         props_inline = 0; /* 1: a key follows; 2: the node does */
    int         compact      = ((ctx == YP_ENTRY) || (ctx == YP_EXPLICIT)) ? 1 : 0;
    const char* entry;
    size_t      gap = yp_off(y, y->p);
    int         c;

    (void)memset(&pr, 0, sizeof pr);
    yp_blanks(y);
    if ((y->p >= y->end) || yp_brk(*y->p) || yp_comment_here(y)) {
        if (!yp_skip(y)) {
            return CF_FALSE;
        }
    }
    if (yp_none_here(y, n, ctx)) {
        return yp_empty(y, &pr, gap);
    }
    fresh = yp_fresh(y);
    entry = y->p;
    /* Properties on lines of their own belong to the node below them; on
       the line of a key, to the key. */
    while ((*y->p == '&') || (*y->p == '!')) {
        if (yp_is_key(y)) {
            props_inline = 1;
            break;
        }
        if (!yp_props_read(y, &pr)) {
            return CF_FALSE;
        }
        gap = yp_off(y, y->p);
        if ((y->p < y->end) && !yp_brk(*y->p) && !yp_comment_here(y)) {
            props_inline = 2;
            break;
        }
        if (!yp_skip(y)) {
            return CF_FALSE;
        }
        if (yp_none_here(y, n, ctx)) {
            return yp_empty(y, &pr, gap);
        }
        fresh = 1;
        entry = y->p;
    }
    c = yp_c(y, 0);
    if ((c == '-') && yp_blankz(yp_c(y, 1)) && (props_inline != 1)) {
        if ((props_inline == 2) || (!fresh && !compact)) {
            return yp_fail(y, CF_REASON_SYNTAX,
                           "a block sequence cannot start on this line");
        }
        if ((fresh && yp_tabbed(y)) || (!fresh && yp_tab_before(y))) {
            return yp_fail(y, CF_REASON_SYNTAX, "a tab cannot indent");
        }
        return yp_block_seq(y, yp_in(y, y->p), &pr);
    }
    if ((c == '?') && yp_blankz(yp_c(y, 1)) && (props_inline != 1)) {
        if ((props_inline == 2) || (!fresh && !compact)) {
            return yp_fail(y, CF_REASON_SYNTAX, "a mapping cannot start on this line");
        }
        if (!fresh && yp_tab_before(y)) {
            return yp_fail(y, CF_REASON_SYNTAX, "a tab cannot indent");
        }
        return yp_block_map(y, yp_in(y, y->p), &pr);
    }
    /* A block scalar's header is read before anything else: `|` and `>`
       cannot begin a plain key, and the rest of the line is the header's
       (a comment glued to it is its message, not a second `: `). */
    if (((c == '|') || (c == '>')) && (props_inline != 1)) {
        return yp_block_scalar(y, n, &pr);
    }
    if ((props_inline != 2) && yp_is_key(y)) {
        if (!fresh && !compact) {
            return yp_fail(y, CF_REASON_SYNTAX,
                           "a mapping cannot start on this line: a value "
                           "with ': ' in it is quoted");
        }
        if ((fresh && yp_tabbed(y)) || (!fresh && yp_tab_before(y))) {
            return yp_fail(y, CF_REASON_SYNTAX, "a tab cannot indent");
        }
        return yp_block_map(y, yp_in(y, entry), &pr);
    }
    if (c == '*') {
        if (!yp_alias(y, &pr)) {
            return CF_FALSE;
        }
    } else if ((c == '[') || (c == '{')) {
        if (!yp_flow_collection(y, n, &pr)) {
            return CF_FALSE;
        }
    } else if ((c == '"') || (c == '\'')) {
        if (!yp_quoted(y, n, CF_FALSE, &pr)) {
            return CF_FALSE;
        }
    } else {
        if (!yp_plain(y, n, CF_FALSE, &pr)) {
            return CF_FALSE;
        }
    }
    return yp_line_rest(y);
}

/* ------------------------------------------------------------------ *
 * Documents
 * ------------------------------------------------------------------ */

/* One directive line: %YAML, %TAG, or a reserved one, which is read past. */
static cf_bool yp_directive(yp* y, int* seen_yaml) {
    const char* name = ++y->p;
    size_t      nlen;

    while ((y->p < y->end) && !yp_blankz((unsigned char)*y->p)) {
        ++y->p;
    }
    nlen = (size_t)(y->p - name);
    yp_blanks(y);
    if ((nlen == 4u) && (memcmp(name, "YAML", 4) == 0)) {
        if (*seen_yaml) {
            return yp_fail(y, CF_REASON_SYNTAX, "a second YAML directive");
        }
        *seen_yaml = 1;
        if (!cf_is_digit(yp_c(y, 0))) {
            return yp_fail(y, CF_REASON_SYNTAX, "the YAML directive names a version");
        }
        while (cf_is_digit(yp_c(y, 0))) {
            ++y->p;
        }
        if ((yp_c(y, 0) != '.') || !cf_is_digit(yp_c(y, 1))) {
            return yp_fail(y, CF_REASON_SYNTAX,
                           "the YAML directive names a version, as 1.2");
        }
        ++y->p;
        while (cf_is_digit(yp_c(y, 0))) {
            ++y->p;
        }
    } else if ((nlen == 3u) && (memcmp(name, "TAG", 3) == 0)) {
        yp_tagdef d;
        size_t    k;
        int       i;
        d.h = y->p;
        while ((y->p < y->end) && !yp_blankz((unsigned char)*y->p)) {
            ++y->p;
        }
        d.hn = (size_t)(y->p - d.h);
        if ((d.hn == 0u) || (d.h[0] != '!') || (d.h[d.hn - 1u] != '!')) {
            return yp_fail(y, CF_REASON_SYNTAX,
                           "the TAG directive names a handle, as !e!");
        }
        yp_blanks(y);
        d.pre = y->p;
        while ((y->p < y->end) && !yp_blankz((unsigned char)*y->p)) {
            ++y->p;
        }
        d.pn = (size_t)(y->p - d.pre);
        if (d.pn == 0u) {
            return yp_fail(y, CF_REASON_SYNTAX, "the TAG directive names a prefix");
        }
        /* an escape in it is one whether a tag uses the prefix or not (ns-uri-char) */
        for (k = 0; k < d.pn; ++k) {
            if ((d.pre[k] == '%') &&
                (((d.pn - k) < 3u) ||
                 (cf_text_hex_value((unsigned char)d.pre[k + 1u]) < 0) ||
                 (cf_text_hex_value((unsigned char)d.pre[k + 2u]) < 0))) {
                return yp_fail(y, CF_REASON_ESCAPE,
                               "an escape in a tag is two hexadecimal digits");
            }
        }
        for (i = 0; i < y->ntags; ++i) {
            if ((y->tags[i].hn == d.hn) && (memcmp(y->tags[i].h, d.h, d.hn) == 0)) {
                return yp_fail(y, CF_REASON_SYNTAX, "a handle declared twice");
            }
        }
        if (y->ntags >= YP_TAGS) {
            return yp_fail(y, CF_REASON_SYNTAX, "too many TAG directives");
        }
        if (cfi_streamed(y->w) != CF_FALSE) {
            /* Its line goes: a copy. */
            char*  own = NULL;
            size_t cap = 0;

            if (!yp_grow(y, &own, &cap, 0u, d.hn + d.pn) || (own == NULL)) {
                return CF_FALSE;
            }
            (void)memcpy(own, d.h, d.hn);
            (void)memcpy(own + d.hn, d.pre, d.pn);
            d.h   = own;
            d.pre = own + d.hn;
        }
        y->tags[y->ntags++] = d;
    } else {
        while ((y->p < y->end) && !yp_brk(*y->p)) {
            ++y->p; /* reserved: read past */
        }
    }
    return yp_line_rest(y);
}

static void yp_init(yp* y, const char* file, const cf_yp_events* ev, cf_error* err) {
    (void)memset(y, 0, sizeof *y);
    y->file = file;
    y->err  = err;
    y->ev   = ev;
    y->keep = CF_YP_NOWHERE;
    y->most = YP_DEPTH(CF_MAX_DEPTH);
}

/* The documents, from y->p. */
static cf_bool yp_documents(yp* y) {
    cf_text_track_init(&y->tr, y->p);
    for (;;) {
        int seen_yaml  = 0;
        int directives = 0;

        y->ntags = 0;
        if (!yp_skip(y)) {
            return CF_FALSE;
        }
        /* a document may start with a byte order mark, after "..." or
           before its "---" (yp_bom_document); the stream's own is skipped
           above, and the line starts after the mark, as that one does */
        if ((y->p == y->tr.line_start) && (yp_bom_at(y, y->p) != 0)) {
            y->p += 3;
            y->tr.line_start = y->p;
            if (!yp_skip(y)) {
                return CF_FALSE;
            }
        }
        while ((y->p < y->end) && (y->p == y->tr.line_start) && (*y->p == '%')) {
            directives = 1;
            if (!yp_directive(y, &seen_yaml)) {
                return CF_FALSE;
            }
            if (!yp_skip(y)) {
                return CF_FALSE;
            }
        }
        if (y->p >= y->end) {
            if (directives) {
                return yp_fail(y, CF_REASON_TRUNCATED,
                               "directives without a document after them");
            }
            break;
        }
        if (yp_marker(y) && (*y->p == '.')) {
            if (directives) {
                return yp_fail(y, CF_REASON_SYNTAX, "directives need '---' after them");
            }
            y->p += 3;
            if (!yp_line_rest(y)) {
                return CF_FALSE;
            }
            continue;
        }
        if (!yp_marker(y) && directives) {
            return yp_fail(y, CF_REASON_SYNTAX, "directives need '---' after them");
        }
        if (yp_lost(y) || !y->ev->document(y->ev->ctx, y->tr.line, yp_col(y, y->p))) {
            return CF_FALSE;
        }
        if (yp_marker(y)) {
            y->p += 3;
        }
        if (!yp_block_node(y, -1, YP_DOC)) {
            return CF_FALSE;
        }
        if (!yp_skip(y)) {
            return CF_FALSE;
        }
        if (y->p >= y->end) {
            break;
        }
        if (yp_marker(y) && (*y->p == '.')) {
            y->p += 3;
            if (!yp_line_rest(y)) {
                return CF_FALSE;
            }
            continue;
        }
        if (yp_marker(y)) {
            continue;
        }
        return yp_fail(y, CF_REASON_SYNTAX,
                       (yp_bom_at(y, y->p) != 0) ? yp_bom_inside
                                                 : "expected the end of the document");
    }
    if (yp_lost(y) != CF_FALSE) {
        return CF_FALSE;
    }
    return y->ev->stream_end(y->ev->ctx, y->tr.line, yp_col(y, y->p));
}

cf_bool cfi_yaml_parse_within(const cf_blob* in, const char* file,
                              const cf_yp_events* ev, size_t most, cf_error* err) {
    yp y;

    yp_init(&y, file, ev, err);
    y.most = YP_DEPTH((int)most);
    y.base = in->p;
    y.p    = in->p + cf_blob_skip_bom(in);
    y.end  = in->p + in->n;
    /* One value at a time, and a value may outgrow its own text: "\L" and
       "\P" are two bytes for a three-byte character (YAML 1.2.2 5.7), so
       the most a value can be is half as long again as the document. */
    y.cap = in->n + (in->n / 2u) + 2u;
    y.buf = (ev->work != NULL) ? (char*)ev->work(ev->ctx, y.cap) : NULL;
    return (y.buf != NULL) ? yp_documents(&y) : yp_no_room(&y);
}

cf_bool cf_yaml_parse(const cf_blob* in, const char* file, const cf_yp_events* ev,
                      cf_error* err) {
    return cfi_yaml_parse_within(in, file, ev, (size_t)CF_MAX_DEPTH, err);
}

cf_bool cfi_yaml_parse_window(cfi_window* w, const char* file, const cf_yp_events* ev,
                              size_t most, size_t* read, cf_error* err) {
    const char* p   = NULL;
    size_t      got = cfi_window_peek(w, &p, 3u);
    cf_blob     b;
    yp          y;

    yp_init(&y, file, ev, err);
    y.most = YP_DEPTH((int)most);
    y.w    = w;
    y.read = read;
    if (cfi_window_failed(w) || !yp_grow(&y, &y.buf, &y.cap, 0u, 256u)) {
        return CF_FALSE;
    }
    cf_blob_mem(&b, p, got, NULL);
    cfi_window_take(w, cf_blob_skip_bom(&b));
    y.off           = cfi_window_mark(w);
    y.base          = p;
    y.p             = p;
    y.end           = p;
    y.tr.line_start = p;
    yp_more(&y);
    return yp_documents(&y);
}

#else

/* ISO C wants a translation unit to declare something. */
typedef int cf_yamlparse_empty;

#endif /* the built-in YAML parser */
