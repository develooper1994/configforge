/*
 * doc_comments.c - the comments of a document cut out of its bytes (D-226).
 *
 * Each format is scanned for what a comment may be inside of and is not: a
 * string, a value to the line's end, a block of text. The scan is not trusted:
 * the engine reads the result and holds it against the document (docedit.c). C89.
 */

#include "docedit_internal.h"

#include "configforge/cf_serialize.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_docedit_engine.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_text.h"

#include <string.h>

#if CF_WITH_DOCEDIT

#include "configforge/cf_yamlparse.h"

#if CF_WITH_YAML && !CF_YAML_LIBYAML && !CF_YAML_LIBFYAML
#define DC_YAML 1
#else
#define DC_YAML 0
#endif

#define DC_LINES                                                                       \
    (CF_WITH_JSON || CF_WITH_TOML || CF_WITH_INI || CF_WITH_PROPERTIES || DC_YAML)

/* The bytes kept so far: the copy is never longer than the document. */
typedef struct dc_cut {
    const char* p;
    size_t      n;
    char*       out;
    size_t      outn;
    size_t      from; /* what is before it is copied or cut */
    size_t      bom;  /* where the first line starts */
    cf_arena*   ar;
} dc_cut;

static void dc_keep(dc_cut* c, size_t to) {
    if (to > c->from) {
        (void)memmove(c->out + c->outn, c->p + c->from, to - c->from);
        c->outn += to - c->from;
        c->from = to;
    }
}

#if DC_LINES

static cf_bool dc_blank(char c) {
    return (c == ' ' || c == '\t') ? CF_TRUE : CF_FALSE;
}

#if CF_WITH_TOML || CF_WITH_INI || CF_WITH_PROPERTIES || DC_YAML
/* Where the line `at` is in ends, before its break. */
static size_t dc_line_end(const dc_cut* c, size_t at) {
    const char* nl = (const char*)memchr(c->p + at, '\n', c->n - at);
    size_t      to = (nl != NULL) ? (size_t)(nl - c->p) : c->n;

    return (nl != NULL && to > at && c->p[to - 1u] == '\r') ? (to - 1u) : to;
}
#endif

/* The comment [at, to) cut: with its line where the line holds nothing else, with
   the blanks before it where nothing follows it, and alone where something does. */
static void dc_cut_out(dc_cut* c, size_t at, size_t to) {
    size_t  start = at;
    size_t  end   = to;
    cf_bool first;

    while (start > c->from && dc_blank(c->p[start - 1u])) {
        --start;
    }
    while (end < c->n && dc_blank(c->p[end])) {
        ++end;
    }
    /* What was cut before it on the line left the line's start behind. */
    first = ((start <= c->bom || c->p[start - 1u] == '\n') &&
             (c->outn + (start - c->from) <= c->bom || start > c->from ||
              c->out[c->outn - 1u] == '\n'))
                ? CF_TRUE
                : CF_FALSE;
    if (end < c->n && c->p[end] != '\n' && c->p[end] != '\r') {
        dc_keep(c, at);
        c->from = (first || at > start) ? end : to;
        return;
    }
    if (start == c->from) {
        /* Blanks that a comment cut before this one stood after. */
        while (c->outn > 0u && dc_blank(c->out[c->outn - 1u])) {
            --c->outn;
        }
    }
    dc_keep(c, start);
    if (first && end < c->n) {
        end += (c->p[end] == '\r' && (end + 1u) < c->n) ? 1u : 0u;
        end += (c->p[end] == '\n') ? 1u : 0u;
    }
    c->from = end;
}

#endif

#if CF_WITH_JSON || CF_WITH_TOML

/* Past the string at `at`, which ends with `quote` `run` times; `escapes` says
   whether a backslash takes the byte after it with it. */
static size_t dc_string(const dc_cut* c, size_t at, size_t run, cf_bool escapes) {
    const char quote = c->p[at];
    size_t     met   = 0u;
    size_t     i     = at + run;

    while (i < c->n && met < run) {
        met = (c->p[i] == quote) ? (met + 1u) : 0u;
        if (escapes && c->p[i] == '\\') {
            ++i;
        }
        ++i;
    }
    /* Three quotes may have one or two of the text's own before them. */
    while (run == 3u && i < c->n && c->p[i] == quote) {
        ++i;
    }
    return (i < c->n) ? i : c->n;
}

#endif

#if CF_WITH_JSON
/* JSON5's lines end at more than a line feed. */
static size_t dc_json5_line_end(const dc_cut* c, size_t at) {
    return (size_t)(cf_text_eol(CF_NL_JSON5, c->p + at, c->p + c->n) - c->p);
}

static void dc_json5(dc_cut* c) {
    size_t i = 0u;

    while (i < c->n) {
        const char ch = c->p[i];

        if (ch == '"' || ch == '\'') {
            i = dc_string(c, i, 1u, CF_TRUE);
        } else if (ch == '/' && (i + 1u) < c->n && c->p[i + 1u] == '/') {
            const size_t to = dc_json5_line_end(c, i);

            dc_cut_out(c, i, to);
            i = to;
        } else if (ch == '/' && (i + 1u) < c->n && c->p[i + 1u] == '*') {
            size_t to = i + 2u;

            while ((to + 1u) < c->n && !(c->p[to] == '*' && c->p[to + 1u] == '/')) {
                ++to;
            }
            to = ((to + 2u) < c->n) ? (to + 2u) : c->n;
            dc_cut_out(c, i, to);
            i = to;
        } else {
            ++i;
        }
    }
}
#endif

#if CF_WITH_TOML
static void dc_toml(dc_cut* c) {
    size_t i = 0u;

    while (i < c->n) {
        const char ch = c->p[i];

        if (ch == '"' || ch == '\'') {
            const cf_bool three =
                ((i + 2u) < c->n && c->p[i + 1u] == ch && c->p[i + 2u] == ch)
                    ? CF_TRUE
                    : CF_FALSE;

            i = dc_string(c, i, three ? 3u : 1u, (ch == '"') ? CF_TRUE : CF_FALSE);
        } else if (ch == '#') {
            const size_t to = dc_line_end(c, i);

            dc_cut_out(c, i, to);
            i = to;
        } else {
            ++i;
        }
    }
}
#endif

#if CF_WITH_INI || CF_WITH_PROPERTIES

/* Past the line at `at`, and in a .properties document past the lines that go on
   with it: those after one that ends in an odd number of backslashes. */
static size_t dc_line(const dc_cut* c, size_t at, cf_bool goes_on) {
    size_t i = at;

    for (;;) {
        size_t back = 0u;

        while (i < c->n && c->p[i] != '\n' && !(goes_on && c->p[i] == '\r')) {
            back = (c->p[i] == '\\') ? (back + 1u) : 0u;
            ++i;
        }
        if (i < c->n) {
            i += (c->p[i] == '\r' && (i + 1u) < c->n && c->p[i + 1u] == '\n') ? 2u : 1u;
        }
        if (!goes_on || (back % 2u) == 0u || i >= c->n) {
            return i;
        }
    }
}

/* Lines whose first sign is `a` or `b`, and what follows a section's header. */
static void dc_lines(dc_cut* c, char a, char b, cf_bool ini) {
    size_t i = c->bom;

    while (i < c->n) {
        const char* first =
            cf_text_blanks(ini ? CF_BLANK_INI : CF_BLANK_PROP, c->p + i, c->p + c->n);
        const size_t at = (size_t)(first - c->p);

        if (at < c->n && (c->p[at] == a || c->p[at] == b)) {
            size_t to = dc_line_end(c, at);

            if (!ini) { /* a CR alone ends its line */
                const char* cr = (const char*)memchr(c->p + at, '\r', to - at);

                to = (cr != NULL) ? (size_t)(cr - c->p) : to;
            }
            dc_cut_out(c, at, to);
            i = dc_line(c, at, CF_FALSE);
            i = (to < i && c->p[to] == '\r' && c->p[to + 1u] != '\n') ? (to + 1u) : i;
        } else {
            i = dc_line(c, at, (ini) ? CF_FALSE : CF_TRUE);
            if (ini && at < c->n && c->p[at] == '[') {
                const char* close = (const char*)memchr(c->p + at, ']', i - at);
                size_t      tail  = (close != NULL) ? ((size_t)(close - c->p) + 1u) : i;

                while (tail < i && dc_blank(c->p[tail])) {
                    ++tail;
                }
                if (tail < i && (c->p[tail] == a || c->p[tail] == b)) {
                    dc_cut_out(c, tail, dc_line_end(c, tail));
                }
            }
        }
    }
}

#endif

#if DC_YAML

/* Past the lines at `at` that hold nothing. */
static size_t dc_empty_lines(const dc_cut* c, size_t at) {
    size_t from = at;
    size_t i    = at;

    while (i < c->n) {
        const char ch = c->p[i];

        ++i;
        if (ch == '\n' || (ch == '\r' && !(i < c->n && c->p[i] == '\n'))) {
            from = i;
        } else if (!dc_blank(ch) && ch != '\r') {
            i = c->n;
        } else {
            /* the same line */
        }
    }
    return from;
}

/* The comments of [at, to), where no scalar is: a '#' that starts a line or
   follows a blank. `kept`: before them is a block scalar that keeps the empty
   lines after it, which those after a comment must not become. */
static void dc_gap(dc_cut* c, size_t at, size_t to, cf_bool kept) {
    size_t i = at;

    while (i < to) {
        if (c->p[i] == '#' && (i == c->bom || dc_blank(c->p[i - 1u]) ||
                               c->p[i - 1u] == '\n' || c->p[i - 1u] == '\r')) {
            const size_t end = dc_line_end(c, i);

            dc_cut_out(c, i, end);
            if (kept && c->from > end) {
                c->from = dc_empty_lines(c, c->from);
            }
            i = (c->from > end) ? c->from : end;
        } else {
            ++i;
        }
    }
}

/* Whether the block scalar whose sign is at `at` keeps the empty lines after it. */
static cf_bool dc_keeps(const dc_cut* c, size_t at) {
    size_t i = at + 1u;

    while (i < c->n && c->p[i] >= '1' && c->p[i] <= '9') {
        ++i;
    }
    return (i < c->n && c->p[i] == '+') ? CF_TRUE : CF_FALSE;
}

typedef struct dc_yaml {
    dc_cut* c;
    size_t  at;   /* what is before it was looked at */
    cf_bool kept; /* and ends in a block scalar that keeps empty lines */
} dc_yaml;

static cf_bool dc_node(void* ctx, const cf_yp_node* n) {
    dc_yaml* w = (dc_yaml*)ctx;

    if (n->kind == CF_YP_SCALAR && n->tok != CF_YP_NOWHERE && n->to > n->tok &&
        n->tok >= w->at) {
        dc_gap(w->c, w->at, n->tok, w->kept);
        w->kept = CF_FALSE;
        if (n->style == '|' || n->style == '>') {
            /* The comment after the block's sign is one. */
            dc_gap(w->c, n->tok, dc_line_end(w->c, n->tok), CF_FALSE);
            w->kept = dc_keeps(w->c, n->tok);
        }
        w->at = n->to;
    }
    return CF_TRUE;
}

static cf_bool dc_alias(void* ctx, const char* name, size_t n, unsigned line,
                        unsigned col) {
    (void)ctx;
    (void)name;
    (void)n;
    (void)line;
    (void)col;
    return CF_TRUE;
}

static cf_bool dc_place(void* ctx, unsigned line, unsigned col) {
    (void)ctx;
    (void)line;
    (void)col;
    return CF_TRUE;
}

static void* dc_work(void* ctx, size_t n) {
    return cf_arena_alloc(((dc_yaml*)ctx)->c->ar, n);
}

static cf_bool dc_yaml_cut(dc_cut* c, cf_error* err) {
    cf_yp_events ev;
    cf_blob      in;
    dc_yaml      w;

    w.c           = c;
    w.at          = c->bom;
    w.kept        = CF_FALSE;
    ev.ctx        = &w;
    ev.document   = dc_place;
    ev.node       = dc_node;
    ev.alias      = dc_alias;
    ev.stream_end = dc_place;
    ev.work       = dc_work;
    ev.pair       = NULL;
    cf_blob_mem(&in, c->p, c->n, NULL);
    if (!cf_yaml_parse(&in, "yaml", &ev, err)) {
        return CF_FALSE;
    }
    dc_gap(c, w.at, c->n, w.kept);
    return CF_TRUE;
}

#endif

cf_bool cfi_doc_uncomment(cf_doc_text* t, cf_error* err) {
    const char* name = t->codec->name;
    dc_cut      c;
    cf_blob     in;
    cf_bool     ok = CF_TRUE;

    c.p    = t->p;
    c.n    = t->n;
    c.outn = 0u;
    c.from = 0u;
    cf_blob_mem(&in, c.p, c.n, NULL);
    c.bom = cf_blob_skip_bom(&in);
    c.ar  = t->ar;
    c.out = (char*)cf_arena_alloc(t->ar, t->n + 1u);
    if (c.out == NULL) {
        t->failed = CF_TRUE;
        return CF_TRUE; /* the engine says so */
    }
#if CF_WITH_JSON
    if (strcmp(name, "json5") == 0) {
        dc_json5(&c);
    }
#endif
#if CF_WITH_TOML
    if (strcmp(name, "toml") == 0) {
        dc_toml(&c);
    }
#endif
#if CF_WITH_INI
    if (strcmp(name, "ini") == 0) {
        dc_lines(&c, '#', ';', CF_TRUE);
    }
#endif
#if CF_WITH_PROPERTIES
    if (strcmp(name, "properties") == 0) {
        dc_lines(&c, '#', '!', CF_FALSE);
    }
#endif
#if DC_YAML
    if (strcmp(name, "yaml") == 0) {
        ok = dc_yaml_cut(&c, err);
    }
#endif
    (void)name;
    (void)err;
    dc_keep(&c, c.n);
    if (ok && c.outn < t->n && !cfi_doc_splice(t, 0u, t->n, c.out, c.outn)) {
        t->failed = CF_TRUE;
    }
    return ok;
}

#else

typedef int cfi_doc_comments_unused;

#endif /* CF_WITH_DOCEDIT */
