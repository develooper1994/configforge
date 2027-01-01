/*
 * tidy.c - `configforge codec format --keep-comments` (Q-19-m, D-335): the white space
 * of a document set right, and every other byte as it was. C89.
 *
 * JSON, JSON5 and TOML are read as marks, words, texts and comments, and the space
 * between two of them is written again: a line stays a line, and what a bracket holds
 * is one level in. YAML is read by its lines, for there white space has a meaning: the
 * columns of block collections are set, and a scalar or a flow collection over several
 * lines moves with the line it began on.
 *
 * Nothing is trusted: what came out has to have the bytes of what went in but for white
 * space, to read as the same document, and to be left alone by a second run.
 */

#include "codec.h"
#include "configforge/cf_dom.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "codec_output.h"

#define TD_RUNS 6 /* the unit of YAML may settle in more than one */

typedef struct td_text {
    char*   p;
    size_t  n;
    size_t  cap;
    cf_bool full; /* no memory */
} td_text;

static void td_put(td_text* t, const char* s, size_t n) {
    if (t->full || n == 0u) {
        return;
    }
    if (n > t->cap - t->n) {
        const size_t cap  = 2u * (t->n + n) + 256u;
        char*        more = (cap > n) ? (char*)realloc(t->p, cap) : NULL;

        if (more == NULL) {
            t->full = CF_TRUE;
            return;
        }
        t->p   = more;
        t->cap = cap;
    }
    memcpy(t->p + t->n, s, n);
    t->n += n;
}

static void td_spaces(td_text* t, size_t n) {
    for (; n > 0u && !t->full; --n) {
        td_put(t, " ", 1u);
    }
}

static cf_bool td_blank(char c) {
    return (c == ' ' || c == '\t') ? CF_TRUE : CF_FALSE;
}

/* A line's end as the document's first one is written. */
static const char* td_line_end(const char* p, size_t n) {
    const char* nl = (n != 0u) ? (const char*)memchr(p, '\n', n) : NULL;

    return (nl != NULL && nl != p && nl[-1] == '\r') ? "\r\n" : "\n";
}

/* The bytes of a byte order mark at the start. */
static size_t td_mark(const char* p, size_t n) {
    return (n >= 3u && memcmp(p, "\xEF\xBB\xBF", 3u) == 0) ? 3u : 0u;
}

/* ------------------------------------------------------------------ *
 * JSON, JSON5 and TOML
 * ------------------------------------------------------------------ */

typedef enum td_kind {
    TD_NONE, /* before the first, and after the last */
    TD_WORD, /* a number, a key, true; and a text */
    TD_OPEN,
    TD_CLOSE,
    TD_COMMA,
    TD_IS,   /* ':', or TOML's '=' */
    TD_LINE, /* a comment up to the line's end */
    TD_BLOCK /* a comment that ends itself */
} td_kind;

typedef struct td_token {
    td_kind kind;
    size_t  at;
    size_t  end;
    size_t  lines; /* line ends before it, */
    size_t  bol;   /* and where its line's blanks begin */
} td_token;

/* Past a text that begins at `at`; `three`: TOML's may be over lines. */
static size_t td_quoted(const char* p, size_t n, size_t at, cf_bool toml) {
    const char    q     = p[at];
    const cf_bool three = toml && n - at >= 3u && p[at + 1u] == q && p[at + 2u] == q;
    const cf_bool plain = toml && q == '\'';
    size_t        i     = at + (three ? 3u : 1u);

    while (i < n) {
        if (p[i] == '\\' && !plain) {
            i += 2u;
        } else if (p[i] == q && !three) {
            return i + 1u;
        } else if (p[i] == q && n - i >= 3u && p[i + 1u] == q && p[i + 2u] == q) {
            i += 3u;
            /* one or two of the text's own may stand before the three */
            while (i < n && p[i] == q) {
                ++i;
            }
            return i;
        } else {
            ++i;
        }
    }
    return n;
}

static cf_bool td_line_break(char c) {
    return (c == '\n' || c == '\r') ? CF_TRUE : CF_FALSE;
}

/* Where a word or a comment that begins at `at` ends, and which it is. */
static size_t td_ends(const char* p, size_t n, size_t at, cf_bool toml, td_kind* kind) {
    size_t i = at;

    if (toml ? (p[at] == '#') : (n - at >= 2u && p[at] == '/' && p[at + 1u] == '/')) {
        *kind = TD_LINE;
        while (i < n && !td_line_break(p[i])) {
            ++i;
        }
        while (td_blank(p[i - 1u])) {
            --i;
        }
        return i;
    }
    if (!toml && n - at >= 2u && p[at] == '/' && p[at + 1u] == '*') {
        *kind = TD_BLOCK;
        i += 2u;
        while (i < n && !(p[i] == '/' && p[i - 1u] == '*' && i >= at + 3u)) {
            ++i;
        }
        return (i < n) ? i + 1u : n;
    }
    *kind = TD_WORD;
    if (p[at] == '"' || p[at] == '\'') {
        return td_quoted(p, n, at, toml);
    }
    while (i < n && !td_blank(p[i]) && !td_line_break(p[i]) &&
           strchr(toml ? "[]{},=#\"'" : "[]{},:/\"'", p[i]) == NULL) {
        ++i;
    }
    return (i > at) ? i : at + 1u;
}

static void td_next(const char* p, size_t n, cf_bool toml, td_token* t) {
    size_t i = t->end;

    t->lines = 0u;
    t->bol   = i;
    while (i < n && (td_blank(p[i]) || td_line_break(p[i]))) {
        if (p[i] == '\n' || (p[i] == '\r' && !(i + 1u < n && p[i + 1u] == '\n'))) {
            ++t->lines;
            t->bol = i + 1u;
        }
        ++i;
    }
    t->at  = i;
    t->end = i + 1u;
    if (i >= n) {
        t->kind = TD_NONE;
        t->end  = n;
        return;
    }
    switch (p[i]) {
    case '[':
    case '{':
        t->kind = TD_OPEN;
        return;
    case ']':
    case '}':
        t->kind = TD_CLOSE;
        return;
    case ',':
        t->kind = TD_COMMA;
        return;
    default:
        break;
    }
    if (p[i] == (toml ? '=' : ':')) {
        t->kind = TD_IS;
    } else {
        t->end = td_ends(p, n, i, toml, &t->kind);
    }
}

/* What stands between two tokens of one line. */
static void td_between(td_text* out, const char* p, const td_token* was,
                       const td_token* t, cf_bool toml) {
    const size_t gap = t->at - was->end;
    size_t       n   = (gap != 0u) ? 1u : 0u;

    if (t->kind == TD_LINE && gap != 0u) {
        td_put(out, p + was->end, gap); /* comments may stand in a column */
        return;
    }
    if (t->kind == TD_COMMA || (t->kind == TD_IS && !toml) ||
        (was->kind == TD_OPEN && t->kind == TD_CLOSE)) {
        n = 0u;
    } else if (t->kind == TD_LINE || t->kind == TD_IS || was->kind == TD_COMMA ||
               was->kind == TD_IS) {
        n = 1u;
    } else {
        /* one, if there is any: inside braces both ways are usual */
    }
    /* None inside a '[' and before a ']'. */
    if ((was->kind == TD_OPEN && p[was->at] == '[' && t->kind != TD_LINE) ||
        (t->kind == TD_CLOSE && p[t->at] == ']')) {
        n = 0u;
    }
    td_spaces(out, n);
}

/* The document in `out`, each level `unit` deep. With no `unit` nothing is written, and
   the first line that is one level in gives it. CF_FALSE past the depth. */
static cf_bool td_marks(const char* p, size_t n, cf_bool toml, const char** unit,
                        size_t* width, td_text* out) {
    static unsigned short in[CF_DEPTH_CEILING]; /* the level of the line of each open */
    const cf_bool         find  = (*unit == NULL) ? CF_TRUE : CF_FALSE;
    const char* const     nl    = td_line_end(p, n);
    unsigned              level = 0u;
    size_t                depth = 0u;
    td_token              t;
    td_token              was;

    memset(&t, 0, sizeof t);
    t.end = td_mark(p, n);
    td_put(out, p, t.end);
    was = t;
    for (td_next(p, n, toml, &t); t.kind != TD_NONE; td_next(p, n, toml, &t)) {
        if (was.kind != TD_NONE && t.lines != 0u) {
            unsigned i;

            level =
                (depth == 0u) ? 0u : in[depth - 1u] + ((t.kind == TD_CLOSE) ? 0u : 1u);
            if (find && level == 1u && t.at != t.bol) {
                *unit  = p + t.bol;
                *width = t.at - t.bol;
                return CF_TRUE;
            }
            td_put(out, nl, strlen(nl));
            if (t.lines > 1u && was.kind != TD_OPEN && t.kind != TD_CLOSE) {
                td_put(out, nl, strlen(nl));
            }
            for (i = 0; i < level && !find; ++i) {
                td_put(out, *unit, *width);
            }
        } else if (was.kind != TD_NONE) {
            td_between(out, p, &was, &t, toml);
        } else {
            /* the first */
        }
        if (t.kind == TD_OPEN) {
            if (depth == sizeof in / sizeof in[0]) {
                return CF_FALSE;
            }
            in[depth] = (unsigned short)level;
            ++depth;
        } else if (t.kind == TD_CLOSE && depth != 0u) {
            --depth;
        } else {
            /* no level */
        }
        td_put(out, p + t.at, t.end - t.at);
        was = t;
    }
    if (was.kind != TD_NONE) {
        td_put(out, nl, strlen(nl));
    }
    return CF_TRUE;
}

/* Up to eight blanks of one kind are a level; anything else is two spaces. */
static cf_bool td_marked(const char* p, size_t n, cf_bool toml, td_text* out) {
    const char* unit  = NULL;
    size_t      width = 0u;
    size_t      i;

    if (!td_marks(p, n, toml, &unit, &width, out)) {
        return CF_FALSE;
    }
    for (i = 0; i < width && unit[i] == unit[0]; ++i) {
    }
    if (unit == NULL || i < width || width > 8u || !td_blank(unit[0])) {
        unit  = "  ";
        width = 2u;
    }
    out->n = 0u;
    return td_marks(p, n, toml, &unit, &width, out);
}

/* ------------------------------------------------------------------ *
 * YAML
 * ------------------------------------------------------------------ */

/* A block collection that is open: its column as it was, and as it will be. */
typedef struct ty_col {
    size_t was;
    size_t now;
} ty_col;

typedef struct ty_scan {
    const char* p;
    size_t      n;
    size_t      at; /* the line that is next */
    const char* nl;
    size_t      unit;
    ty_col      in[CF_DEPTH_CEILING + 1];
    size_t      depth;
    size_t      empty; /* lines before the next */
    cf_bool     bare;  /* a block scalar went to the end with no line end */
    const char* fault;
    td_text*    out;
} ty_scan;

/* A line without its end: [from, end), and where the next begins. */
typedef struct ty_line {
    size_t  from;
    size_t  first; /* past its spaces */
    size_t  end;
    size_t  next;
    cf_bool blank;
} ty_line;

static ty_line ty_look(const ty_scan* s, size_t at) {
    ty_line l;
    size_t  i;

    l.from  = at;
    l.first = at;
    while (l.first < s->n && s->p[l.first] == ' ') {
        ++l.first;
    }
    l.end = l.first;
    while (l.end < s->n && s->p[l.end] != '\n') {
        ++l.end;
    }
    l.next = (l.end < s->n) ? l.end + 1u : s->n;
    if (l.end > at && s->p[l.end - 1u] == '\r') {
        --l.end;
    }
    if (l.first > l.end) {
        l.first = l.end;
    }
    for (i = l.first; i < l.end && td_blank(s->p[i]); ++i) {
    }
    l.blank = (i == l.end) ? CF_TRUE : CF_FALSE;
    return l;
}

/* "---" or "..." alone or before a blank, which ends a document. */
static cf_bool ty_border(const ty_scan* s, const ty_line* l) {
    const char* p = s->p + l->from;

    return (l->first == l->from && l->end - l->from >= 3u &&
            (memcmp(p, "---", 3u) == 0 || memcmp(p, "...", 3u) == 0) &&
            (l->end - l->from == 3u || td_blank(p[3])))
               ? CF_TRUE
               : CF_FALSE;
}

/* The column that `was` is set to. With `keep` it is an open collection from now on,
   and those deeper in are over. */
static size_t ty_column(ty_scan* s, size_t was, cf_bool keep) {
    size_t i = s->depth;
    size_t now;

    while (i != 0u && s->in[i - 1u].was > was) {
        --i;
    }
    now = (i == 0u) ? 0u : s->in[i - 1u].now;
    if (i != 0u && s->in[i - 1u].was < was) {
        now += s->unit;
    }
    if (keep) {
        if (i == 0u || s->in[i - 1u].was != was) {
            if (i == sizeof s->in / sizeof s->in[0]) {
                s->fault = "nesting is too deep";
                return now;
            }
            s->in[i].was = was;
            s->in[i].now = now;
            ++i;
        }
        s->depth = i;
    }
    return now;
}

/* Where the text before a comment ends, from `i` on in a plain scalar's line. */
static size_t ty_plain_end(const ty_scan* s, size_t i, size_t end) {
    size_t last = i;

    for (; i < end; ++i) {
        if (s->p[i] == '#' && (last != i)) {
            return last;
        }
        if (!td_blank(s->p[i])) {
            last = i + 1u;
        }
    }
    return last;
}

/* [from, end) of a line as it is, without the blanks at its end. */
static void ty_rest(ty_scan* s, size_t from, size_t end) {
    while (end > from && td_blank(s->p[end - 1u])) {
        --end;
    }
    td_put(s->out, s->p + from, end - from);
}

/* Past tags and anchors and the blanks after them. */
static size_t ty_props(const ty_scan* s, size_t i, size_t end) {
    while (i < end && (s->p[i] == '&' || s->p[i] == '!')) {
        while (i < end && !td_blank(s->p[i])) {
            ++i;
        }
        while (i < end && td_blank(s->p[i])) {
            ++i;
        }
    }
    return i;
}

/* Past a quoted scalar or a flow collection that begins at `i`, over lines too. */
static size_t ty_closed(const ty_scan* s, size_t i, size_t end) {
    size_t deep = 0u;

    do {
        const char c = s->p[i];

        if ((c == '"' || c == '\'') &&
            (deep == 0u || strchr(" \t\r\n[{,:", s->p[i - 1u]) != NULL)) {
            for (++i; i < end; ++i) {
                if (s->p[i] == '\\' && c == '"') {
                    ++i;
                } else if (s->p[i] == c) {
                    if (c == '\'' && i + 1u < end && s->p[i + 1u] == c) {
                        ++i;
                    } else {
                        break;
                    }
                } else {
                    /* the scalar's */
                }
            }
        } else if (c == '[' || c == '{') {
            ++deep;
        } else if (c == ']' || c == '}') {
            --deep;
        } else if (c == '#' && strchr(" \t\r\n", s->p[i - 1u]) != NULL) {
            while (i + 1u < end && s->p[i + 1u] != '\n') {
                ++i;
            }
        } else {
            /* inside */
        }
        ++i;
    } while (deep != 0u && i < end);
    return (i < end) ? i : end;
}

/* The ':' of an implicit key that begins at `i`, or `end`. */
static size_t ty_key(const ty_scan* s, size_t i, size_t end) {
    i = ty_props(s, i, end);
    if (i < end && strchr("\"'[{", s->p[i]) != NULL) {
        i = ty_closed(s, i, end);
        while (i < end && td_blank(s->p[i])) {
            ++i;
        }
        return (i < end && s->p[i] == ':' && (i + 1u == end || td_blank(s->p[i + 1u])))
                   ? i
                   : end;
    }
    for (; i < end; ++i) {
        if (s->p[i] == ':' && (i + 1u == end || td_blank(s->p[i + 1u]))) {
            return i;
        }
        if (s->p[i] == '#' && td_blank(s->p[i - 1u])) {
            return end;
        }
    }
    return end;
}

/* The line at `l` moved as `from` moved to `to`, and right of the column `over`. */
static void ty_moved(ty_scan* s, const ty_line* l, size_t from, size_t to, long over) {
    long now = (long)(l->first - l->from) + (long)to - (long)from;

    if (now <= over) {
        now = over + 1;
    }
    td_spaces(s->out, (size_t)((now > 0) ? now : 0));
}

/* The lines of a block scalar in a collection at the column `in`. */
static void ty_block(ty_scan* s, long in, long now) {
    while (s->at < s->n) {
        const ty_line l    = ty_look(s, s->at);
        const long    move = now - in;
        const long    col  = (long)(l.first - l.from);

        if ((!l.blank && col <= in) || ty_border(s, &l)) {
            break;
        }
        td_spaces(s->out, (size_t)((col + move > 0) ? col + move : 0));
        td_put(s->out, s->p + l.first, l.end - l.first);
        s->at = l.next;
        if (l.next == s->n && s->p[s->n - 1u] != '\n') {
            s->bare = CF_TRUE;
            return;
        }
        td_put(s->out, s->nl, strlen(s->nl));
    }
}

/* The lines that go on with a plain scalar in a collection at the column `in`. */
static void ty_plain(ty_scan* s, long in, long now, size_t from, size_t to) {
    for (;;) {
        size_t  at    = s->at;
        size_t  empty = 0u;
        size_t  end;
        ty_line l;

        for (;;) {
            if (at >= s->n) {
                return;
            }
            l = ty_look(s, at);
            if (!l.blank) {
                break;
            }
            ++empty;
            at = l.next;
        }
        if ((long)(l.first - l.from) <= in || s->p[l.first] == '#' ||
            ty_border(s, &l)) {
            return;
        }
        for (; empty != 0u; --empty) {
            td_put(s->out, s->nl, strlen(s->nl)); /* each is a line end in the text */
        }
        ty_moved(s, &l, from, to, now);
        ty_rest(s, l.first, l.end);
        td_put(s->out, s->nl, strlen(s->nl));
        s->at = l.next;
        end   = ty_plain_end(s, l.first, l.end);
        while (end < l.end && td_blank(s->p[end])) {
            ++end;
        }
        if (end != l.end) {
            return; /* a comment ends it */
        }
    }
}

/* A value at `i` on the line `l`, which moved from the column `from` to `to`, in a
   collection at the column `in` that is at `now`. Its line is ended. */
static void ty_value(ty_scan* s, const ty_line* l, size_t i, long in, long now,
                     size_t from, size_t to) {
    const size_t body = ty_props(s, i, l->end);

    s->at = l->next;
    if (body == l->end || s->p[body] == '#') {
        ty_rest(s, i, l->end);
        td_put(s->out, s->nl, strlen(s->nl));
    } else if (s->p[body] == '|' || s->p[body] == '>') {
        ty_rest(s, i, l->end);
        td_put(s->out, s->nl, strlen(s->nl));
        ty_block(s, in, now);
    } else if (strchr("\"'[{", s->p[body]) != NULL) {
        const size_t end = ty_closed(s, body, s->n);
        ty_line      on  = *l;

        while (end > on.end && on.next < s->n) {
            td_put(s->out, s->p + i, on.end - i);
            td_put(s->out, s->nl, strlen(s->nl));
            on = ty_look(s, on.next);
            i  = on.first;
            if (on.blank) {
                i = on.end;
            } else {
                ty_moved(s, &on, from, to, now);
            }
        }
        ty_rest(s, i, on.end);
        td_put(s->out, s->nl, strlen(s->nl));
        s->at = on.next;
    } else {
        size_t end = ty_plain_end(s, body, l->end);

        ty_rest(s, i, l->end);
        td_put(s->out, s->nl, strlen(s->nl));
        while (end < l->end && td_blank(s->p[end])) {
            ++end;
        }
        if (end == l->end && s->p[body] != '*') {
            ty_plain(s, in, now, from, to);
        }
    }
}

/* The empty lines before this one, as one; none at the start. */
static void ty_begin(ty_scan* s) {
    if (s->empty != 0u && s->out->n > td_mark(s->p, s->n)) {
        td_put(s->out, s->nl, strlen(s->nl));
    }
    s->empty = 0u;
}

/* A comment on a line of its own goes with a collection that is open at its column, or
   else with the line after it. */
static void ty_comment(ty_scan* s, const ty_line* l) {
    const size_t col = l->first - l->from;
    size_t       at  = l->next;
    size_t       now = 0u;
    size_t       i;

    for (i = s->depth; i != 0u && s->in[i - 1u].was != col; --i) {
    }
    if (i != 0u) {
        now = s->in[i - 1u].now;
    } else {
        while (at < s->n) {
            const ty_line k = ty_look(s, at);

            if (!k.blank && s->p[k.first] != '#') {
                now = ty_border(s, &k) ? 0u : ty_column(s, k.first - k.from, CF_FALSE);
                break;
            }
            at = k.next;
        }
    }
    td_spaces(s->out, now);
    ty_rest(s, l->first, l->end);
    td_put(s->out, s->nl, strlen(s->nl));
    s->at = l->next;
}

/* A line that begins a node: its dashes, its key and its value. */
static void ty_node(ty_scan* s, const ty_line* l) {
    const size_t from   = l->first - l->from;
    size_t       i      = l->first;
    size_t       was    = from;
    size_t       now    = ty_column(s, from, CF_FALSE);
    const size_t to     = now;
    cf_bool      dashes = CF_FALSE;
    size_t       key;

    if (s->p[i] == '\t') {
        s->fault = "a tab indents a line";
        return;
    }
    td_spaces(s->out, now);
    while (strchr("-?:", s->p[i]) != NULL &&
           (i + 1u == l->end || td_blank(s->p[i + 1u]))) {
        size_t k = i + 1u;

        if (dashes) {
            s->in[s->depth].was = was;
            s->in[s->depth].now = now;
            ++s->depth;
        } else {
            (void)ty_column(s, was, CF_TRUE);
        }
        if (s->fault != NULL || s->depth >= sizeof s->in / sizeof s->in[0] - 1u) {
            s->fault = "nesting is too deep";
            return;
        }
        dashes = CF_TRUE;
        td_put(s->out, s->p + i, 1u);
        while (k < l->end && s->p[k] == ' ') {
            ++k;
        }
        if (k == l->end || s->p[k] == '#' || s->p[k] == '\t') {
            if (k != l->end && s->p[k] == '\t') {
                s->fault = "a tab after a '-'";
                return;
            }
            ty_rest(s, i + 1u, l->end);
            td_put(s->out, s->nl, strlen(s->nl));
            s->at = l->next;
            return;
        }
        td_put(s->out, " ", 1u);
        was += k - i;
        now += 2u;
        i = k;
    }
    key = ty_key(s, i, l->end);
    if (key != l->end) {
        size_t v = key + 1u;

        if (dashes) {
            s->in[s->depth].was = was;
            s->in[s->depth].now = now;
            ++s->depth;
        } else {
            (void)ty_column(s, was, CF_TRUE);
        }
        ty_rest(s, i, key);
        /* A ':' may end an alias's name: the blank before it says that it does not. */
        td_put(s->out, " :", (s->p[ty_props(s, i, key)] == '*') ? 2u : 0u);
        td_put(s->out, ":", (s->p[ty_props(s, i, key)] == '*') ? 0u : 1u);
        while (v < l->end && td_blank(s->p[v])) {
            ++v;
        }
        if (v == l->end || s->p[v] == '#') {
            ty_rest(s, key + 1u, l->end);
            td_put(s->out, s->nl, strlen(s->nl));
            s->at = l->next;
            return;
        }
        td_put(s->out, " ", 1u);
        ty_value(s, l, v, (long)was, (long)now, from, to);
    } else {
        size_t k = s->depth;

        while (k != 0u && !dashes && s->in[k - 1u].was >= from) {
            --k;
        }
        ty_value(s, l, i, (k != 0u) ? (long)s->in[k - 1u].was : -1,
                 (k != 0u) ? (long)s->in[k - 1u].now : -1, from, to);
    }
}

static void ty_lines(ty_scan* s) {
    s->at = td_mark(s->p, s->n);
    td_put(s->out, s->p, s->at);
    while (s->at < s->n && s->fault == NULL && !s->bare) {
        const ty_line l = ty_look(s, s->at);

        if (l.blank) {
            ++s->empty;
            s->at = l.next;
            continue;
        }
        ty_begin(s);
        if (ty_border(s, &l) || (l.first == l.from && s->p[l.first] == '%')) {
            size_t i = l.from + 3u;

            s->depth = 0u;
            while (i < l.end && td_blank(s->p[i])) {
                ++i;
            }
            if (s->p[l.from] == '-' && i < l.end && s->p[i] != '#') {
                td_put(s->out, "--- ", 4u);
                ty_value(s, &l, i, -1, -1, 0u, 0u);
            } else {
                ty_rest(s, l.from, l.end);
                td_put(s->out, s->nl, strlen(s->nl));
                s->at = l.next;
            }
        } else if (s->p[l.first] == '#') {
            ty_comment(s, &l);
        } else {
            ty_node(s, &l);
        }
    }
}

static const char* td_yaml(const cf_blob* in, td_text* out) {
    static ty_scan s;

    memset(&s, 0, sizeof s);
    s.p    = in->p;
    s.n    = in->n;
    s.nl   = td_line_end(in->p, in->n);
    s.unit = codec_yaml_level(in);
    s.out  = out;
    ty_lines(&s);
    s.out = NULL; /* the caller's, and s stays */
    return s.fault;
}

/* ------------------------------------------------------------------ *
 * What came out
 * ------------------------------------------------------------------ */

static cf_bool td_space(char c) {
    return (td_blank(c) || td_line_break(c)) ? CF_TRUE : CF_FALSE;
}

/* The same bytes, but for white space. */
static cf_bool td_bytes(const cf_blob* a, const td_text* b) {
    size_t i = 0u;
    size_t j = 0u;

    for (;;) {
        while (i < a->n && td_space(a->p[i])) {
            ++i;
        }
        while (j < b->n && td_space(b->p[j])) {
            ++j;
        }
        if (i == a->n || j == b->n) {
            return (i == a->n && j == b->n) ? CF_TRUE : CF_FALSE;
        }
        if (a->p[i] != b->p[j]) {
            return CF_FALSE;
        }
        ++i;
        ++j;
    }
}

/* One run over `in`: NULL, or why there is none. */
static const char* td_run(const cf_codec* c, const cf_blob* in, td_text* out) {
    const char* why = NULL;

    out->n = 0u;
    if (strcmp(c->name, "yaml") == 0) {
        why = td_yaml(in, out);
    } else if (!td_marked(in->p, in->n, strcmp(c->name, "toml") == 0, out)) {
        why = "nesting is too deep";
    } else {
        /* done */
    }
    return out->full ? "out of memory" : why;
}

/* `in` tidied into `out`: 0, or 2 with what is wrong said. */
static int td_tidy(const char* path, const cf_codec* c, const cf_blob* in,
                   td_text* out) {
    cf_error    err = CF_ERROR_INIT;
    cf_blob     now = *in;
    cf_dom*     was = cf_dom_read(c, in, NULL, &err);
    cf_dom*     is  = NULL;
    td_text     last;
    const char* why = NULL;
    int         run;

    memset(&last, 0, sizeof last);
    if (was == NULL) {
        fprintf(stderr, "codec: %s\n", err.message);
        cf_error_clear(&err);
        return 2;
    }
    for (run = 0; run < TD_RUNS && why == NULL; ++run) {
        const td_text spare = last;

        why = td_run(c, &now, out);
        if (why == NULL && out->n == now.n &&
            (now.n == 0u || memcmp(out->p, now.p, now.n) == 0)) {
            break;
        }
        last = *out;
        *out = spare;
        cf_blob_mem(&now, (last.p != NULL) ? last.p : "", last.n, in->name);
    }
    if (why == NULL && run == TD_RUNS) {
        why = "its white space does not settle";
    }
    if (why == NULL) {
        cf_blob_mem(&now, (out->p != NULL) ? out->p : "", out->n, in->name);
        is = cf_dom_read(c, &now, NULL, &err);
        if (is == NULL || !td_bytes(in, out) ||
            !codec_same_nodes(cf_dom_root(was), cf_dom_root(is))) {
            why = "its white space cannot be changed without changing what it says";
        }
    }
    if (why != NULL) {
        fprintf(stderr, "codec format: %s: %s\n", path, why);
    }
    free(last.p);
    cf_dom_free(is);
    cf_dom_free(was);
    cf_error_clear(&err);
    return (why == NULL) ? 0 : 2;
}

static int td_usage(void) {
    fputs("codec: format <file> --keep-comments [--as json|json5|toml|yaml] "
          "[--write | --out <file>]\n",
          stderr);
    return 2;
}

int codec_tidy(int argc, char** argv) {
    const char*     path  = NULL;
    const char*     as    = NULL;
    const char*     to    = NULL;
    cf_bool         write = CF_FALSE;
    cf_arena*       ar;
    cf_blob         in;
    cf_detect       how;
    const cf_codec* c      = NULL;
    const char*     method = NULL;
    td_text         out;
    int             rc;
    int             i;

    for (i = 0; i < argc; ++i) {
        const cf_bool more = (i + 1 < argc) ? CF_TRUE : CF_FALSE;

        if (strcmp(argv[i], "--keep-comments") == 0) {
            continue;
        }
        if (strcmp(argv[i], "--write") == 0) {
            write = CF_TRUE;
        } else if (strcmp(argv[i], "--as") == 0 && more) {
            as = argv[++i];
        } else if (strcmp(argv[i], "--out") == 0 && more) {
            to = argv[++i];
        } else if ((argv[i][0] != '-' || argv[i][1] == '\0') && path == NULL) {
            path = argv[i];
        } else {
            return td_usage();
        }
    }
    if (path == NULL || (write && to != NULL)) {
        return td_usage();
    }
    if (write && strcmp(path, "-") == 0) {
        fputs("codec: standard input is not written back; say --out\n", stderr);
        return 2;
    }
    ar = cf_arena_new(NULL, 0);
    if (ar == NULL) {
        fputs("codec: out of memory\n", stderr);
        return 2;
    }
    memset(&out, 0, sizeof out);
    rc = codec_read(path, as, CODEC_REFUSE, ar, &in, &c, &how, &method, NULL);
    if (rc != 0) {
        rc = 2;
    } else if (strcmp(c->name, "json") != 0 && strcmp(c->name, "json5") != 0 &&
               strcmp(c->name, "toml") != 0 && strcmp(c->name, "yaml") != 0) {
        fprintf(stderr,
                "codec format: %s is not tidied with --keep-comments: JSON, JSON5, "
                "TOML and YAML are\n",
                c->name);
        rc = 2;
    } else {
        rc = td_tidy(path, c, &in, &out);
    }
    if (rc == 0 &&
        (!write || out.n != in.n || (in.n != 0u && memcmp(out.p, in.p, in.n) != 0))) {
        rc = codec_write_bytes(write ? path : to, (out.p != NULL) ? out.p : "", out.n);
    }
    free(out.p);
    cf_arena_free(ar);
    return rc;
}
