/*
 * repair.c - `configforge codec repair` (Q-18-m): a document that its reader refuses,
 * mended where the fault has one meaning, with a line for each change. C89.
 *
 * Only the tool does this. No reader of the library mends anything: a configuration is
 * never loaded from a guess. What is mended here is read by the strict reader before a
 * byte of it is shown, and a fault with two meanings is refused with its place.
 *
 * JSON: a comma missing between two lines; True, False and None; curly quotes around a
 * text; and, with --truncated, what was open where the document was cut off. YAML: tabs
 * that indent. Both: a fence of Markdown around the document.
 */

#include "codec.h"
#include "configforge/cf_dom.h"

#include <stdio.h>
#include <string.h>

#include "codec_output.h"
#include "../say.h"

/* How wide a tab may be meant. One column is nobody's. */
#define RP_TAB_MIN 2u
#define RP_TAB_MAX 8u

/* What may come next. */
typedef enum rp_state {
    RP_FIRST, /* a value or a key, or the end of what was just opened */
    RP_NEXT,  /* one after a comma */
    RP_COLON,
    RP_VALUE, /* after a colon, and the document itself */
    RP_AFTER  /* a comma, or the end of what is open */
} rp_state;

/* A place in the document as it was given. */
typedef struct rp_place {
    unsigned long line;
    unsigned long col;
} rp_place;

typedef struct rp_scan {
    const char*   path;
    const char*   p; /* the document, and where in it the scan is */
    size_t        n;
    size_t        at;
    unsigned long line;
    size_t        bol; /* where that line begins */
    char*         out; /* what it becomes */
    size_t        w;
    size_t        end;      /* in `out`: after the last token */
    size_t        end_at;   /* in `p`: the same */
    rp_place      end_from; /* the last token's first byte */
    rp_place      end_to;   /* and the place after it */
    char          open[CF_DEPTH_CEILING];
    size_t        depth;
    rp_state      state;
    cf_bool       number; /* the last token was one: cut off, it is another */
    cf_bool       json5;  /* what was refused may be right in JSON5 */
    size_t        changes;
} rp_scan;

typedef struct rp_args {
    const char* path;
    const char* as;
    const char* out;
    cf_bool     write;
    cf_bool     truncated;
} rp_args;

static int rp_usage(void) {
    fputs("codec: repair <file> [--as json|yaml] [--truncated] "
          "[--write | --out <file>]\n",
          stderr);
    return 2;
}

/* ------------------------------------------------------------------ *
 * What is said
 * ------------------------------------------------------------------ */

static void rp_say(const char* path, rp_place at, const char* what) {
    char place[64];

    (void)sprintf(place, ":%lu:%lu: ", at.line, at.col);
    fputs("codec repair: ", stderr);
    fputs(path, stderr);
    fputs(place, stderr);
    tool_line(stderr, what);
}

static rp_place rp_here(const rp_scan* s) {
    rp_place at;

    at.line = s->line;
    at.col  = (unsigned long)(s->at - s->bol) + 1ul;
    return at;
}

static cf_bool rp_refuse(const rp_scan* s, rp_place at, const char* what) {
    rp_say(s->path, at, what);
    return CF_FALSE;
}

static void rp_changed(rp_scan* s, rp_place at, const char* what) {
    rp_say(s->path, at, what);
    ++s->changes;
}

/* ------------------------------------------------------------------ *
 * JSON
 * ------------------------------------------------------------------ */

static cf_bool rp_is_word(char c) {
    return ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_')
               ? CF_TRUE
               : CF_FALSE;
}

/* U+201C, U+201D and U+201E are 0xE2 0x80 and this third byte; 0 for anything else. */
static unsigned rp_curly(const rp_scan* s, size_t at) {
    const unsigned char* p = (const unsigned char*)s->p + at;

    if (s->n - at >= 3u && p[0] == 0xE2u && p[1] == 0x80u && p[2] >= 0x9Cu &&
        p[2] <= 0x9Eu) {
        return p[2];
    }
    return 0u;
}

static void rp_put(rp_scan* s, const char* p, size_t n) {
    memcpy(s->out + s->w, p, n);
    s->w += n;
}

/* A token that began at `from` has been taken: what it leaves is `next`. */
static void rp_took(rp_scan* s, rp_place from, rp_state next) {
    s->state    = next;
    s->end      = s->w;
    s->end_at   = s->at;
    s->end_from = from;
    s->end_to   = rp_here(s);
}

/* A text between straight quotes, as it is. */
static cf_bool rp_straight(rp_scan* s) {
    const rp_place from = rp_here(s);
    size_t         i    = s->at + 1u;

    while (i < s->n && s->p[i] != '"' && s->p[i] != '\n') {
        i += (s->p[i] == '\\' && i + 1u < s->n && s->p[i + 1u] != '\n') ? 2u : 1u;
    }
    if (i >= s->n || s->p[i] != '"') {
        return rp_refuse(s, from, "a text whose end is not on its line");
    }
    rp_put(s, s->p + s->at, i + 1u - s->at);
    s->at = i + 1u;
    return CF_TRUE;
}

/* A text between curly quotes. A quote inside it could be its end, or not. */
static cf_bool rp_curled(rp_scan* s) {
    const rp_place from  = rp_here(s);
    const unsigned first = rp_curly(s, s->at);
    size_t         i     = s->at + 3u;

    s->out[s->w++] = '"';
    while (i < s->n && s->p[i] != '\n') {
        const unsigned mark = rp_curly(s, i);

        if (mark == 0x9Du || (mark == 0x9Cu && first == 0x9Eu)) {
            s->out[s->w++] = '"';
            s->at          = i + 3u;
            rp_changed(s, from, "the curly quotes of this text made straight");
            return CF_TRUE;
        }
        if (mark != 0u || s->p[i] == '"') {
            return rp_refuse(
                s, from,
                "a text in curly quotes with another quote in it: where it "
                "ends is not certain");
        }
        if (s->p[i] == '\\' && i + 1u < s->n && s->p[i + 1u] != '\n') {
            s->out[s->w++] = s->p[i++];
        }
        s->out[s->w++] = s->p[i++];
    }
    return rp_refuse(s, from, "a text whose end is not on its line");
}

/* A number, or a word: Python's three have JSON's in their place. */
static cf_bool rp_plain(rp_scan* s) {
    static const char* const python[] = {"True", "False", "None"};
    static const char* const json[]   = {"true", "false", "null"};
    const rp_place           from     = rp_here(s);
    const char*              p        = s->p + s->at;
    const cf_bool number = (*p == '-' || (*p >= '0' && *p <= '9')) ? CF_TRUE : CF_FALSE;
    char          text[64];
    size_t        n = 0u;
    size_t        i;

    while (
        n < s->n - s->at &&
        (rp_is_word(p[n]) || (number && (p[n] == '-' || p[n] == '+' || p[n] == '.')))) {
        ++n;
    }
    s->number = number;
    for (i = 0; i < 3u && !number; ++i) {
        if (n == strlen(json[i]) && memcmp(p, json[i], n) == 0) {
            break;
        }
        if (n == strlen(python[i]) && memcmp(p, python[i], n) == 0) {
            rp_put(s, json[i], strlen(json[i]));
            s->at += n;
            (void)sprintf(text, "'%s' made '%s'", python[i], json[i]);
            rp_changed(s, from, text);
            return CF_TRUE;
        }
    }
    if (i == 3u) {
        (void)sprintf(text, "'%.*s' is no value of JSON", (int)((n < 30u) ? n : 30u),
                      p);
        return rp_refuse(s, from, text);
    }
    rp_put(s, p, n);
    s->at += n;
    return CF_TRUE;
}

static cf_bool rp_opened(const rp_scan* s, char c) {
    return (s->depth != 0u && s->open[s->depth - 1u] == c) ? CF_TRUE : CF_FALSE;
}

/* The end of what is open. */
static cf_bool rp_close(rp_scan* s) {
    const rp_place from = rp_here(s);
    const char     c    = s->p[s->at];

    if (!rp_opened(s, (c == '}') ? '{' : '[')) {
        return rp_refuse(s, from, "this ends what is not open");
    }
    if (s->state == RP_NEXT) {
        s->json5 = CF_TRUE;
        return rp_refuse(s, from, "a value is expected after the comma");
    }
    if (s->state != RP_AFTER && s->state != RP_FIRST) {
        return rp_refuse(s, from, "a key without a value");
    }
    rp_put(s, &c, 1u);
    ++s->at;
    --s->depth;
    s->number = CF_FALSE;
    rp_took(s, from, RP_AFTER);
    return CF_TRUE;
}

/* The two that stand between values. */
static cf_bool rp_mark(rp_scan* s) {
    const rp_place from = rp_here(s);
    const char     c    = s->p[s->at];

    if ((c == ',') ? (s->state != RP_AFTER || s->depth == 0u)
                   : (s->state != RP_COLON)) {
        return rp_refuse(s, from,
                         (c == ',') ? "a comma with no value before it"
                                    : "a colon with no key before it");
    }
    rp_put(s, &c, 1u);
    ++s->at;
    rp_took(s, from, (c == ',') ? RP_NEXT : RP_VALUE);
    return CF_TRUE;
}

/* A comma after the last token, before the space that follows it. */
static void rp_comma(rp_scan* s) {
    memmove(s->out + s->end + 1u, s->out + s->end, s->w - s->end);
    s->out[s->end] = ',';
    ++s->w;
    s->state = RP_NEXT;
    rp_changed(s, s->end_to, "a comma put between this value and the next line");
}

/* A value or a key begins here: whether one may, a comma put before it where only that
   was missing. */
static cf_bool rp_may(rp_scan* s) {
    if (s->state == RP_AFTER && s->depth == 0u) {
        return rp_refuse(s, rp_here(s), "the document has ended before this");
    }
    if (s->state == RP_AFTER && s->line == s->end_to.line) {
        return rp_refuse(
            s, rp_here(s),
            "nothing between this and the value before it: a comma, or one "
            "value mistyped");
    }
    if (s->state == RP_COLON) {
        return rp_refuse(s, rp_here(s), "a colon is expected after the key");
    }
    if ((s->state == RP_AFTER || s->state == RP_FIRST || s->state == RP_NEXT) &&
        rp_opened(s, '{') && s->p[s->at] != '"' && rp_curly(s, s->at) == 0u) {
        s->json5 = rp_is_word(s->p[s->at]);
        return rp_refuse(s, rp_here(s), "a key in quotes is expected");
    }
    if (s->state == RP_AFTER) {
        rp_comma(s);
    }
    return CF_TRUE;
}

static cf_bool rp_value(rp_scan* s) {
    const rp_place from = rp_here(s);
    const char     c    = s->p[s->at];
    cf_bool        key;
    cf_bool        done;

    if (!rp_may(s)) {
        return CF_FALSE;
    }
    key = (rp_opened(s, '{') && s->state != RP_VALUE) ? CF_TRUE : CF_FALSE;
    if (c == '{' || c == '[') {
        if (s->depth == sizeof s->open) {
            return rp_refuse(s, from, "nesting is too deep");
        }
        rp_put(s, &c, 1u);
        ++s->at;
        s->open[s->depth++] = c;
        rp_took(s, from, RP_FIRST);
        return CF_TRUE;
    }
    s->number = CF_FALSE;
    done      = (c == '"')                   ? rp_straight(s)
                : (rp_curly(s, s->at) != 0u) ? rp_curled(s)
                                             : rp_plain(s);
    if (done) {
        rp_took(s, from, key ? RP_COLON : RP_AFTER);
    }
    return done;
}

/* The document ended with something open. */
static cf_bool rp_cut_off(rp_scan* s, cf_bool truncated) {
    char text[80];

    if (s->state == RP_COLON || s->state == RP_VALUE) {
        return rp_refuse(s, s->end_from, "the document ends before this has a value");
    }
    if (!truncated) {
        return rp_refuse(s, rp_here(s),
                         "the document ends before what is open in it; --truncated "
                         "closes it, and what is missing stays missing");
    }
    if (s->state == RP_AFTER && s->number && s->end_at == s->n) {
        return rp_refuse(s, s->end_from,
                         "the document ends in this number, which may have had more "
                         "digits");
    }
    if (s->state == RP_NEXT) {
        s->w = s->end - 1u;
        rp_changed(s, s->end_from, "the comma at the end taken out");
    }
    (void)sprintf(text, "%lu closed that the document left open",
                  (unsigned long)s->depth);
    while (s->depth != 0u) {
        s->out[s->w++] = (s->open[--s->depth] == '{') ? '}' : ']';
    }
    rp_changed(s, rp_here(s), text);
    return CF_TRUE;
}

/* `s->p` mended into `s->out`, which has room for a comma a byte and for all the ends:
   false when it was refused, with the reason on stderr. */
static CF_NOINLINE cf_bool rp_json(rp_scan* s, cf_bool truncated) {
    cf_bool ok = CF_TRUE;

    s->state = RP_VALUE;
    if (s->n >= 3u && memcmp(s->p, "\xEF\xBB\xBF", 3u) == 0) {
        rp_put(s, s->p, 3u);
        s->at = 3u;
    }
    while (ok && s->at < s->n) {
        const char c = s->p[s->at];

        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            s->out[s->w++] = c;
            ++s->at;
            if (c == '\n') {
                ++s->line;
                s->bol = s->at;
            }
        } else if (c == ',' || c == ':') {
            ok = rp_mark(s);
        } else if (c == '}' || c == ']') {
            ok = rp_close(s);
        } else if (c == '{' || c == '[' || c == '"' || c == '-' || rp_is_word(c) ||
                   rp_curly(s, s->at) != 0u) {
            ok = rp_value(s);
        } else {
            s->json5 = CF_TRUE;
            ok       = rp_refuse(s, rp_here(s), "this begins no value of JSON");
        }
    }
    if (!ok) {
        return CF_FALSE;
    }
    if (s->depth != 0u) {
        return rp_cut_off(s, truncated);
    }
    return (s->state == RP_AFTER)
               ? CF_TRUE
               : rp_refuse(s, rp_here(s), "the document has no value");
}

/* ------------------------------------------------------------------ *
 * YAML
 * ------------------------------------------------------------------ */

/* `in` with each tab that begins a line as `width` spaces, into `out`: its length. */
static size_t rp_untab(const cf_blob* in, size_t width, char* out) {
    size_t  w = 0u;
    size_t  i;
    cf_bool begins = CF_TRUE;

    for (i = 0; i < in->n; ++i) {
        const char c = in->p[i];

        if (begins && c == '\t') {
            memset(out + w, ' ', width);
            w += width;
        } else {
            begins   = (c == '\n') ? CF_TRUE : CF_FALSE;
            out[w++] = c;
        }
    }
    return w;
}

cf_bool codec_same_nodes(const cf_dom_node* a, const cf_dom_node* b) {
    const cf_dom_node* x = cf_dom_first(a);
    const cf_dom_node* y = cf_dom_first(b);
    cf_value           v, u;
    size_t             n, m;
    const char*        s   = cf_dom_name(a, &n);
    const char*        t   = cf_dom_name(b, &m);
    const cf_bool      has = cf_dom_value(a, &v);

    if (cf_dom_kind(a) != cf_dom_kind(b) || (s == NULL) != (t == NULL) ||
        (s != NULL && (n != m || memcmp(s, t, n) != 0)) || has != cf_dom_value(b, &u) ||
        (has && !cf_value_equal(&v, &u))) {
        return CF_FALSE;
    }
    while (x != NULL && y != NULL && codec_same_nodes(x, y)) {
        x = cf_dom_next(x);
        y = cf_dom_next(y);
    }
    return (x == NULL && y == NULL) ? CF_TRUE : CF_FALSE;
}

/* The fewest spaces that indent a line, or 2: how wide a level is here. */
size_t codec_yaml_level(const cf_blob* in) {
    size_t least = 0u;
    size_t i     = 0u;

    while (i < in->n) {
        size_t n = 0u;

        while (i < in->n && in->p[i] == ' ') {
            ++n;
            ++i;
        }
        if (n != 0u && i < in->n && strchr("\t\r\n#", in->p[i]) == NULL &&
            (least == 0u || n < least)) {
            least = n;
        }
        while (i < in->n && in->p[i] != '\n') {
            ++i;
        }
        ++i;
    }
    return (least >= RP_TAB_MIN && least <= RP_TAB_MAX) ? least : 2u;
}

/* A line for each line of `in` that tabs indent; how many. */
static size_t rp_tabs(const char* path, const cf_blob* in, size_t width, cf_bool say) {
    rp_place at;
    size_t   lines = 0u;
    size_t   i     = 0u;

    at.line = 0ul;
    at.col  = 1ul;
    while (i < in->n) {
        size_t n = 0u;

        ++at.line;
        while (i < in->n && in->p[i] == '\t') {
            ++n;
            ++i;
        }
        if (n != 0u) {
            char text[80];

            ++lines;
            (void)sprintf(text, "%lu tab%s made %lu spaces", (unsigned long)n,
                          (n == 1u) ? "" : "s", (unsigned long)(n * width));
            if (say) {
                rp_say(path, at, (n == 1u) ? "a tab made spaces" : text);
            }
        }
        while (i < in->n && in->p[i] != '\n') {
            ++i;
        }
        ++i;
    }
    return lines;
}

/* Where a tab indents the first line that one does, for a refusal. */
static rp_place rp_first_tab(const cf_blob* in) {
    rp_place at;
    size_t   i;
    cf_bool  begins = CF_TRUE;

    at.line = 1ul;
    at.col  = 1ul;
    for (i = 0; i < in->n && !(begins && in->p[i] == '\t'); ++i) {
        begins = (in->p[i] == '\n') ? CF_TRUE : CF_FALSE;
        at.line += begins ? 1ul : 0ul;
    }
    return at;
}

/* `in` with its tabs as spaces, `n` bytes in `out`: the widths a tab may have are all
   tried, and those that read have to be one document. */
static CF_NOINLINE cf_bool rp_yaml(const char* path, const cf_codec* c,
                                   const cf_blob* in, char* out, size_t* n) {
    static cf_error err  = CF_ERROR_INIT;
    const size_t    like = codec_yaml_level(in);
    cf_dom*         kept = NULL;
    cf_blob         one  = *in;
    size_t          best = 0u;
    size_t          width;
    cf_bool         same = CF_TRUE;

    one.p = out;
    for (width = RP_TAB_MIN; width <= RP_TAB_MAX && same; ++width) {
        cf_dom* dom;

        one.n = rp_untab(in, width, out);
        dom   = cf_dom_read(c, &one, NULL, &err);
        if (dom == NULL) {
            if (err.code == (int)CF_E_CAPABILITY) {
                /* A build without the tree cannot tell one document from two. */
                rp_say(path, rp_first_tab(in), err.message);
                return CF_FALSE;
            }
            continue;
        }
        best = (best == 0u || width == like) ? width : best;
        if (kept == NULL) {
            kept = dom;
        } else {
            same = codec_same_nodes(cf_dom_root(kept), cf_dom_root(dom));
            cf_dom_free(dom);
        }
    }
    cf_dom_free(kept);
    if (!same) {
        rp_say(path, rp_first_tab(in),
               "the tabs here can be read in more than one way: what this belongs to "
               "changes with their width");
        return CF_FALSE;
    }
    *n = rp_untab(in, (best != 0u) ? best : like, out);
    /* What is still wrong is said by the check that follows. */
    (void)rp_tabs(path, in, (best != 0u) ? best : like, CF_TRUE);
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * The command
 * ------------------------------------------------------------------ */

/* The bytes of a line from `at`, without its end; *next is where the next begins. */
static size_t rp_line(const cf_blob* in, size_t at, size_t* next) {
    size_t i = at;

    while (i < in->n && in->p[i] != '\n') {
        ++i;
    }
    *next = (i < in->n) ? i + 1u : i;
    return (i > at && in->p[i - 1u] == '\r') ? i - at - 1u : i - at;
}

/* A fence of Markdown around the document: *in is what is between, *from the lines
   before it. */
static cf_bool rp_fence(cf_blob* in, unsigned long* from) {
    size_t        at   = 0u;
    size_t        next = 0u;
    size_t        last = 0u;
    size_t        n    = 0u;
    size_t        body, i;
    unsigned long lines = 0ul;

    while (at < in->n && n == 0u) {
        at = next;
        n  = rp_line(in, at, &next);
        ++lines;
    }
    if (n < 3u || memcmp(in->p + at, "```", 3u) != 0) {
        return CF_FALSE;
    }
    for (i = 3u; i < n; ++i) {
        if (!rp_is_word(in->p[at + i]) && in->p[at + i] != ' ') {
            return CF_FALSE;
        }
    }
    body = next;
    for (at = body; at < in->n; at = next) {
        n = rp_line(in, at, &next);
        if (n != 0u) {
            last = at;
        }
    }
    if (last < body || rp_line(in, last, &next) != 3u ||
        memcmp(in->p + last, "```", 3u) != 0) {
        return CF_FALSE;
    }
    in->p += body;
    in->n = last - body;
    *from = lines;
    return CF_TRUE;
}

/* The mended document read as strictly as any: false with the reason on stderr. Its
   lines are counted from where they were. */
static cf_bool rp_reads(const char* path, const cf_codec* c, const cf_blob* like,
                        const char* p, size_t n, unsigned long from, cf_arena* ar) {
    static cf_error err = CF_ERROR_INIT;
    cf_blob         now = *like;
    rp_place        at;

    now.p = p;
    now.n = n;
    if (cf_codec_check(c, &now, ar, &err)) {
        return CF_TRUE;
    }
    at.line = (unsigned long)err.where.line + from;
    at.col  = (unsigned long)err.where.col;
    if (err.where.line == 0) {
        fputs("codec repair: ", stderr);
        tool_line(stderr, err.message);
    } else {
        /* The reader's message has a place of its own, in the mended text. */
        const char* text = strstr(err.message, ": ");

        rp_say(path, at, (text != NULL) ? text + 2 : err.message);
    }
    return CF_FALSE;
}

/* A refusal of the scan that another reader has no fault with. */
static void rp_hint(const char* path, const cf_blob* in, cf_arena* ar) {
    static cf_error err   = CF_ERROR_INIT;
    const cf_codec* json5 = cf_codec_by_name("json5");

    if (json5 != NULL && cf_codec_check(json5, in, ar, &err)) {
        fputs("codec repair: it is JSON5: configforge convert ", stderr);
        fputs(path, stderr);
        fputs(" --as json5 --to json\n", stderr);
    }
}

/* `in` mended into *p, *n; *changes says whether it was: the exit code. */
/* Apart, as rp_json and rp_yaml are: their texts are not one frame. */
static CF_NOINLINE int rp_mend(const rp_args* a, const cf_codec* c, cf_arena* ar,
                               cf_blob* in, const char** p, size_t* n,
                               cf_bool* changed) {
    static rp_scan  s;
    static cf_error err  = CF_ERROR_INIT;
    const cf_bool   json = (strcmp(c->name, "json") == 0) ? CF_TRUE : CF_FALSE;
    const size_t    each = json ? 2u : RP_TAB_MAX;
    unsigned long   from = 0ul;
    char*           out;
    cf_bool         ok;

    *p = in->p;
    *n = in->n;
    if (cf_codec_check(c, in, ar, &err)) {
        return 0;
    }
    if (err.code == (int)CF_E_MEMORY || in->n > ((size_t)-1 - sizeof s.open) / each) {
        fputs("codec repair: ", stderr);
        tool_line(stderr, err.message);
        return 2;
    }
    *changed = CF_TRUE;
    out      = (char*)cf_arena_alloc(ar, in->n * each + sizeof s.open);
    if (out == NULL) {
        fputs("codec: out of memory\n", stderr);
        return 2;
    }
    if (rp_fence(in, &from)) {
        rp_place at;

        at.line = from;
        at.col  = 1ul;
        rp_say(a->path, at, "the fence of Markdown around the document taken out");
    }
    if (json) {
        memset(&s, 0, sizeof s);
        s.path = a->path;
        s.p    = in->p;
        s.n    = in->n;
        s.out  = out;
        s.line = from + 1ul;
        ok     = rp_json(&s, a->truncated);
        *n     = s.w;
        if (!ok && s.json5) {
            rp_hint(a->path, in, ar);
        }
    } else if (rp_tabs(a->path, in, 0u, CF_FALSE) != 0u) {
        ok = rp_yaml(a->path, c, in, out, n);
    } else {
        memcpy(out, in->p, in->n);
        *n = in->n;
        ok = CF_TRUE;
    }
    *p = out;
    return (ok && rp_reads(a->path, c, in, out, *n, from, ar)) ? 0 : 2;
}

static cf_bool rp_parse(int argc, char** argv, rp_args* a) {
    int i;

    memset(a, 0, sizeof *a);
    for (i = 0; i < argc; ++i) {
        const char** slot = NULL;

        if (strcmp(argv[i], "--as") == 0) {
            slot = &a->as;
        } else if (strcmp(argv[i], "--out") == 0) {
            slot = &a->out;
        } else if (strcmp(argv[i], "--write") == 0) {
            a->write = CF_TRUE;
        } else if (strcmp(argv[i], "--truncated") == 0) {
            a->truncated = CF_TRUE;
        } else if (a->path != NULL || strncmp(argv[i], "--", 2) == 0) {
            return CF_FALSE;
        } else {
            a->path = argv[i];
        }
        if (slot != NULL) {
            if (*slot != NULL || i + 1 >= argc) {
                return CF_FALSE;
            }
            *slot = argv[++i];
        }
    }
    return (a->path != NULL && !(a->write && a->out != NULL)) ? CF_TRUE : CF_FALSE;
}

int codec_repair(int argc, char** argv) {
    rp_args         a;
    cf_arena*       ar;
    cf_blob         in;
    cf_detect       how;
    const cf_codec* c       = NULL;
    const char*     method  = NULL;
    const char*     p       = NULL;
    size_t          n       = 0u;
    cf_bool         changed = CF_FALSE;
    int             rc;

    if (!rp_parse(argc, argv, &a)) {
        return rp_usage();
    }
    if (a.write && strcmp(a.path, "-") == 0) {
        fputs("codec: standard input is not written back; say --out\n", stderr);
        return 2;
    }
    ar = cf_arena_new(NULL, 0);
    if (ar == NULL) {
        fputs("codec: out of memory\n", stderr);
        return 2;
    }
    rc = codec_read(a.path, a.as, CODEC_REFUSE, ar, &in, &c, &how, &method, NULL);
    if (rc == 0 && strcmp(c->name, "json") != 0 && strcmp(c->name, "yaml") != 0) {
        fprintf(stderr, "codec repair: %s is not mended: JSON and YAML are\n", c->name);
        rc = 2;
    }
    if (rc == 0) {
        rc = rp_mend(&a, c, ar, &in, &p, &n, &changed);
    } else {
        rc = 2;
    }
    if (rc == 0 && (!a.write || changed)) {
        rc = codec_write_bytes(a.write ? a.path : a.out, p, n);
        if (rc == 0 && changed && !a.write && a.out == NULL) {
            rc = 1; /* it was shown, and the file is as it was */
        }
    }
    cf_arena_free(ar);
    return rc;
}
