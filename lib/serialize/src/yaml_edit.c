/*
 * yaml_edit.c - a YAML document changed in its own bytes (F-3f, F-3g, D-129,
 * D-130). C89.
 *
 * The document is read once more, through the events of the built-in parser,
 * which say where each node's own bytes begin and end. The one table looked
 * at is found by its path, and so is the value in it: the engine's list is
 * not the document's order where an alias stands for a table. What is kept is
 * where the value, its neighbours and its table are. The walk is over a
 * document the reader has taken, and what it gets wrong the engine's check
 * refuses.
 */

#include "configforge/cf_docedit.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_docedit_engine.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "configforge/cf_yamlparse.h"
#include "docedit_internal.h"
#include "yaml_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_YAML && CF_WITH_DOCEDIT && !CF_YAML_LIBYAML && !CF_YAML_LIBFYAML

#define YE_NONE CF_YP_NOWHERE

typedef enum ye_tag { YE_TAG_NONE, YE_TAG_FITS, YE_TAG_OTHER } ye_tag;

/* A member of the table looked at. */
typedef struct ye_entry {
    size_t  key;     /* its name, with its properties; YE_NONE in an array */
    size_t  key_end; /* the byte after the name */
    size_t  off;     /* its value, with its properties */
    size_t  tok;     /* the value alone: cf_yp_node */
    size_t  to;      /* the byte after everything in it */
    size_t  block;   /* the block scalar it ends in, or YE_NONE */
    int     style;
    ye_tag  tag;
    cf_bool alias;
} ye_entry;

/* A table or an array the walk is in. */
typedef struct ye_frame {
    const char* rest;  /* what is left of the table's path here, "" for the table
                          itself, NULL when it is not on the way to it */
    const char* below; /* the same for the member being read */
    size_t      index;
    cf_bool     seq;
    cf_bool     flow;
    cf_bool     named; /* a name has been read, and its value has not */
} ye_frame;

typedef struct ye_walk {
    cf_doc_text* t;
    const char*  name; /* the member looked for, NULL when it is to be added */
    const char*  want; /* the tag of the value to set */
    ye_frame     in[CF_MAX_DEPTH + 2];
    size_t       depth;
    size_t       home; /* the depth of the table looked at, 0 before it */
    size_t       open; /* its first byte, and the end of the name it goes by */
    size_t       open_name;
    cf_bool      flow;
    cf_bool      past; /* the walk has left it */
    cf_bool      found;
    cf_bool      hit;     /* the member being read is the one looked for */
    cf_bool      aliased; /* an alias is on the way to it */
    size_t       count;   /* the table's members */
    size_t       name_end;
    size_t       end; /* the byte after what was read last */
    size_t       block;
    ye_entry     cur;
    ye_entry     last;
    ye_entry     m;            /* the one looked for */
    size_t       before;       /* the end of the member before it, YE_NONE for none */
    size_t       before_block; /* and the block scalar that ends in */
} ye_walk;

static cf_bool ye_blank(char c) {
    return (c == ' ' || c == '\t') ? CF_TRUE : CF_FALSE;
}

static cf_bool ye_break(char c) {
    return (c == '\n' || c == '\r') ? CF_TRUE : CF_FALSE;
}

/* `at`, less the blanks before it. */
static size_t ye_trim(const cf_doc_text* t, size_t at) {
    size_t i = at;

    while (i > 0u && ye_blank(t->p[i - 1u])) {
        --i;
    }
    return i;
}

/* ------------------------------------------------------------------ *
 * The walk
 * ------------------------------------------------------------------ */

/* Whether the walk is in the table looked at, not inside a member of it. */
static cf_bool ye_home(const ye_walk* w) {
    return (w->home != 0u && w->depth == w->home && !w->past) ? CF_TRUE : CF_FALSE;
}

/* What is left of `rest` past a member's name, or NULL. */
static const char* ye_past(const char* rest, const char* name, size_t n) {
    if (rest == NULL || rest[0] == '\0' || strncmp(rest, name, n) != 0) {
        return NULL;
    }
    return (rest[n] == '\0') ? (rest + n) : ((rest[n] == '.') ? (rest + n + 1u) : NULL);
}

/* A member begins, by its name or its index. */
static void ye_begin(ye_walk* w, const char* name, size_t n, size_t key, size_t end) {
    ye_frame* f = &w->in[w->depth];

    f->below    = ye_past(f->rest, name, n);
    w->name_end = end;
    if (ye_home(w)) {
        (void)memset(&w->cur, 0, sizeof w->cur);
        w->cur.key     = key;
        w->cur.key_end = end;
        w->hit =
            (w->name != NULL && strlen(w->name) == n && memcmp(w->name, name, n) == 0)
                ? CF_TRUE
                : CF_FALSE;
    }
}

/* A value begins: in an array, so does its member. */
static void ye_value(ye_walk* w) {
    ye_frame* f = &w->in[w->depth];

    if (f->seq) {
        char         digits[CF_VALUE_TEXT_MAX];
        const size_t n = cf_fmt(digits, sizeof digits, "%zu", f->index);

        ye_begin(w, digits, n, YE_NONE, YE_NONE);
        ++f->index;
    }
    f->named = CF_FALSE;
}

/* A value has ended, and its member with it. */
static void ye_finish(ye_walk* w) {
    if (!ye_home(w)) {
        return;
    }
    w->cur.to    = w->end;
    w->cur.block = w->block;
    if (w->hit && !w->found) {
        w->found        = CF_TRUE;
        w->m            = w->cur;
        w->before       = (w->count > 0u) ? w->last.to : YE_NONE;
        w->before_block = (w->count > 0u) ? w->last.block : YE_NONE;
    }
    ++w->count;
    w->last = w->cur;
}

static cf_bool ye_push(ye_walk* w, const cf_yp_node* n) {
    const char* rest = w->in[w->depth].below;
    ye_frame*   f;

    if (w->depth >= (size_t)CF_MAX_DEPTH + 1u) {
        return CF_FALSE;
    }
    ++w->depth;
    f = &w->in[w->depth];
    (void)memset(f, 0, sizeof *f);
    f->rest = rest;
    f->seq  = (n->kind == CF_YP_SEQ) ? CF_TRUE : CF_FALSE;
    f->flow = (n->style != 0) ? CF_TRUE : CF_FALSE;
    if ((w->home == 0u || (w->past && !w->found)) && rest != NULL && rest[0] == '\0') {
        /* The first of its path, or the next, where a name is given again. */
        w->past      = CF_FALSE;
        w->count     = 0u;
        w->home      = w->depth;
        w->open      = n->tok;
        w->open_name = w->name_end;
        w->flow      = f->flow;
    }
    return CF_TRUE;
}

static cf_bool ye_node(void* ctx, const cf_yp_node* n) {
    ye_walk*  w = (ye_walk*)ctx;
    ye_frame* f = &w->in[w->depth];

    if (n->kind == CF_YP_END) {
        if (f->flow && n->to > w->end) {
            w->end   = ye_trim(w->t, n->to);
            w->block = YE_NONE;
        }
        if (ye_home(w)) {
            w->past = CF_TRUE;
        }
        --w->depth;
        ye_finish(w);
        return CF_TRUE;
    }
    if (n->kind == CF_YP_SCALAR) {
        size_t to = n->to;

        if (to != YE_NONE) {
            w->end   = (n->style == ':') ? ye_trim(w->t, to) : to;
            w->block = (n->style == '|' || n->style == '>') ? n->tok : YE_NONE;
        }
        if (w->depth == 0u) {
            return CF_TRUE; /* an empty document */
        }
        if (!f->seq && !f->named) {
            f->named = CF_TRUE;
            ye_begin(w, n->text, n->n, n->off, w->end);
            return CF_TRUE;
        }
    }
    if (w->depth > 0u) {
        ye_value(w);
    }
    if (ye_home(w)) {
        w->cur.off   = n->off;
        w->cur.tok   = n->tok;
        w->cur.style = n->style;
        w->cur.tag   = (n->tag == NULL) ? YE_TAG_NONE
                       : ((strcmp(n->tag, w->want) == 0) ||
                          (strcmp(n->tag, "!") == 0 &&
                           strcmp(w->want, "tag:yaml.org,2002:str") == 0))
                           ? YE_TAG_FITS
                           : YE_TAG_OTHER;
    }
    if (n->kind != CF_YP_SCALAR) {
        return ye_push(w, n);
    }
    ye_finish(w);
    return CF_TRUE;
}

static cf_bool ye_alias(void* ctx, const char* name, size_t n, unsigned line,
                        unsigned col) {
    ye_walk*     w = (ye_walk*)ctx;
    ye_frame*    f = &w->in[w->depth];
    const size_t at =
        (size_t)(name - w->t->p); /* the parser gives the document's own */

    (void)line;
    (void)col;
    w->end   = at + n;
    w->block = YE_NONE;
    if (!f->seq && !f->named) {
        f->named = CF_TRUE;
        ye_begin(w, "", 0u, at - 1u, w->end);
        w->hit = CF_FALSE;
        return CF_TRUE;
    }
    ye_value(w);
    if (f->below != NULL) {
        w->aliased = CF_TRUE;
    }
    if (ye_home(w)) {
        w->cur.off   = at - 1u;
        w->cur.tok   = at - 1u;
        w->cur.alias = CF_TRUE;
    }
    ye_finish(w);
    return CF_TRUE;
}

static cf_bool ye_place(void* ctx, unsigned line, unsigned col) {
    (void)ctx;
    (void)line;
    (void)col;
    return CF_TRUE;
}

static void* ye_work(void* ctx, size_t n) {
    return cf_arena_alloc(((ye_walk*)ctx)->t->ar, n);
}

/* ------------------------------------------------------------------ *
 * What is written
 * ------------------------------------------------------------------ */

/* A value, or a member with one, and the bytes about it. */
typedef struct ye_new {
    const char*     lead;    /* what goes first */
    const char*     newline; /* a line of its own: its break before it, */
    cf_bool         closed;  /* or after it */
    size_t          indent;
    const char*     rest; /* its name, or names joined by '.'; NULL: the value alone */
    const cf_value* value;
    cf_bool         flow; /* its tables in braces */
} ye_new;

static void ye_spaces(cf_sink* s, size_t n) {
    size_t i;

    for (i = 0u; i < n; ++i) {
        cf_sink_putc(s, ' ');
    }
}

static void ye_put(cf_sink* s, const void* what) {
    const ye_new* w     = (const ye_new*)what;
    const char*   rest  = w->rest;
    size_t        depth = 0u;

    if (w->newline != NULL && !w->closed) {
        cf_sink_puts(s, w->newline);
    }
    if (w->newline != NULL) {
        ye_spaces(s, w->indent);
    }
    cf_sink_puts(s, w->lead);
    while (rest != NULL) {
        const char* dot = strchr(rest, '.');

        (void)cfi_yaml_put_key(s, rest,
                               (dot != NULL) ? (size_t)(dot - rest) : strlen(rest));
        cf_sink_putc(s, ':');
        if (dot == NULL) {
            cf_sink_putc(s, ' ');
        } else {
            ++dot;
            ++depth;
            if (w->flow) {
                cf_sink_puts(s, " {");
            } else {
                cf_sink_puts(s, w->newline);
                ye_spaces(s, w->indent + (2u * depth));
            }
        }
        rest = dot;
    }
    (void)cfi_yaml_put_value(s, w->value);
    for (; w->flow && depth > 0u; --depth) {
        cf_sink_putc(s, '}');
    }
    if (w->newline != NULL && w->closed) {
        cf_sink_puts(s, w->newline);
    }
}

/* The column of the byte at `at`, a byte order mark not counted. */
static size_t ye_column(const cf_doc_text* t, size_t at) {
    const size_t line = cfi_doc_line(t, at);
    cf_blob      in;

    cf_blob_mem(&in, t->p, t->n, NULL);
    return at - ((line == 0u) ? cf_blob_skip_bom(&in) : line);
}

/* The byte after a block scalar's header, the comment on it included. */
static size_t ye_header(const cf_doc_text* t, size_t at) {
    size_t i = at;

    while (i < t->n && !ye_break(t->p[i])) {
        ++i;
    }
    return i;
}

/* What the block scalar at `at` does with its last line's break and the empty
   lines after it: '+' keeps them, '-' drops them, 0 is one break. */
static char ye_chomp(const cf_doc_text* t, size_t at) {
    size_t i;

    for (i = at + 1u; i < t->n && i < (at + 3u); ++i) {
        if (t->p[i] == '+' || t->p[i] == '-') {
            return t->p[i];
        }
    }
    return '\0';
}

/* The end of a member, before its last line's break. A block scalar's bytes go
   on to the line after it: the empty lines there are left out. `column` is the
   member's own. */
static size_t ye_end(const cf_doc_text* t, const ye_entry* e, size_t column) {
    size_t at = e->to;
    size_t floor;

    if (e->block == YE_NONE) {
        return at;
    }
    if (ye_trim(t, at) == cfi_doc_line(t, at)) {
        at = cfi_doc_line(t, at); /* past the next line's indent */
    }
    floor = ye_header(t, e->block);
    while (at > floor && ye_break(t->p[at - 1u])) {
        size_t line;

        --at;
        if (at > floor && t->p[at] == '\n' && t->p[at - 1u] == '\r') {
            --at;
        }
        line = cfi_doc_line(t, at);
        if (line <= floor || (at - line) > column ||
            cfi_doc_blanks(t, line) < (at - line)) {
            break;
        }
        at = line;
    }
    return at;
}

/* ------------------------------------------------------------------ *
 * Set
 * ------------------------------------------------------------------ */

/* The member's tag taken out, with the blanks after it. */
static cf_bool ye_untag(cf_doc_text* t, const ye_entry* m) {
    size_t at = (m->off < m->tok) ? m->off : m->key_end;

    while (at < m->tok) {
        size_t to = at;

        if (t->p[at] == '#') {
            at = ye_header(t, at);
            continue;
        }
        while (to < m->tok && !ye_blank(t->p[to]) && !ye_break(t->p[to])) {
            ++to;
        }
        if (t->p[at] == '!') {
            return cfi_doc_splice(t, at, to + cfi_doc_blanks(t, to), "", 0u);
        }
        at = (to > at) ? to : (at + 1u);
    }
    return CF_TRUE;
}

static cf_bool ye_set(cf_doc_text* t, const ye_walk* w, ye_new* put) {
    const ye_entry* m = &w->m;
    size_t          from;
    size_t          to;

    if (m->tok == YE_NONE) {
        /* `{a}`, or `? a` with no ':' */
        put->lead = ": ";
        if (!w->flow) {
            put->newline = cfi_doc_newline(t);
            put->indent  = ye_column(t, w->open);
        }
        to = w->flow ? m->key_end : cfi_doc_tail(t, m->key_end, '#');
        return cfi_doc_write(t, to, to, ye_put, put);
    }
    from = m->tok;
    to   = m->to;
    if (m->style == '|' || m->style == '>') {
        /* The lines first, then the indicators: a comment beside them stays. */
        const size_t head = ye_header(t, from);
        const size_t end  = ye_end(t, m, 0u);

        if (end > head && !cfi_doc_splice(t, head, end, "", 0u)) {
            return CF_FALSE;
        }
        to = from;
        while (to < head && !ye_blank(t->p[to])) {
            ++to;
        }
    } else if (to <= from) {
        from      = ye_trim(t, from);
        to        = from + cfi_doc_blanks(t, from);
        put->lead = " ";
        if (to < t->n && !ye_break(t->p[to])) {
            to = from; /* before a comment, whose blank stays */
        }
    } else {
        /* its own bytes */
    }
    return (cfi_doc_write(t, from, to, ye_put, put) &&
            (m->tag != YE_TAG_OTHER || ye_untag(t, m)))
               ? CF_TRUE
               : CF_FALSE;
}

/* ------------------------------------------------------------------ *
 * Unset
 * ------------------------------------------------------------------ */

/* The ',' after `at`, past blanks, line breaks and comments, or
   CF_DOC_NOWHERE. */
static size_t ye_comma(const cf_doc_text* t, size_t at) {
    size_t i = at;

    while (i < t->n && (ye_blank(t->p[i]) || ye_break(t->p[i]) || t->p[i] == '#')) {
        i = (t->p[i] == '#') ? ye_header(t, i) : (i + 1u);
    }
    return (i < t->n && t->p[i] == ',') ? i : CF_DOC_NOWHERE;
}

static cf_bool ye_only_space(const cf_doc_text* t, size_t from, size_t to) {
    size_t i = from;

    while (i < to && (ye_blank(t->p[i]) || ye_break(t->p[i]))) {
        ++i;
    }
    return (i >= to) ? CF_TRUE : CF_FALSE;
}

/* The table's only member removed: what is left of it is `{}`. */
static cf_bool ye_empty(cf_doc_text* t, const ye_walk* w, size_t from, size_t to) {
    size_t at = w->open_name;

    if (at != YE_NONE) {
        at += cfi_doc_blanks(t, at);
        if (at < from && t->p[at] == ':') {
            size_t i = ++at;

            /* On the name's line, past the table's own properties. */
            for (;;) {
                i += cfi_doc_blanks(t, i);
                if (i >= from || (t->p[i] != '&' && t->p[i] != '!')) {
                    break;
                }
                while (i < from && !ye_blank(t->p[i]) && !ye_break(t->p[i])) {
                    ++i;
                }
                at = i;
            }
            if (ye_only_space(t, at, from)) {
                return cfi_doc_splice(t, at, to, " {}", 3u);
            }
        }
    }
    return cfi_doc_splice(t, from, to, "{}", 2u);
}

/* The lines of the member at `from`, whole, with the comments on lines after
   it that are inside it by their indent, and the empty lines there when they
   would become a block scalar's before it. */
static cf_bool ye_lines(cf_doc_text* t, size_t from, size_t end, size_t column,
                        cf_bool kept) {
    size_t to = cfi_doc_tail(t, end, '#');
    size_t at;

    to += cfi_doc_blanks(t, to);
    to += cfi_doc_break(t, to);
    at = to;
    while (at < t->n) {
        const size_t text = at + cfi_doc_blanks(t, at);

        if (text < t->n && t->p[text] == '#' && (text - at) > column) {
            at = ye_header(t, text);
            at += cfi_doc_break(t, at);
            to = at;
        } else if (text < t->n && cfi_doc_break(t, text) != 0u) {
            at = text + cfi_doc_break(t, text);
            to = kept ? at : to;
        } else if (text >= t->n && kept) {
            at = t->n;
            to = at;
        } else {
            break;
        }
    }
    return cfi_doc_splice(t, from - ye_column(t, from), to, "", 0u);
}

static cf_bool ye_unset(cf_doc_text* t, const ye_walk* w) {
    const ye_entry* m      = &w->m;
    const size_t    column = ye_column(t, w->open);
    size_t          from   = m->key;
    size_t          end;
    size_t          lead;

    if (w->flow) {
        cf_doc_member d;

        if (t->p[w->open] != '{') {
            return cfi_doc_splice(t, from, m->to, "{}", 2u); /* `[a: 1]` */
        }
        lead = from;
        while (lead > w->open &&
               (ye_blank(t->p[lead - 1u]) || ye_break(t->p[lead - 1u]))) {
            --lead;
        }
        if (t->p[lead - 1u] == '?') {
            from = lead - 1u;
        }
        d.open   = w->open;
        d.from   = from;
        d.to     = m->to;
        d.before = (w->before != YE_NONE) ? ye_comma(t, w->before) : CF_DOC_NOWHERE;
        d.after  = ye_comma(t, m->to);
        return cfi_doc_drop(t, &d, '#');
    }
    end  = ye_end(t, m, column);
    lead = ye_trim(t, from);
    if (lead > 0u && t->p[lead - 1u] == '?' && ye_column(t, lead - 1u) == column) {
        from = lead - 1u;
    }
    if (w->count == 1u && w->home != 1u) {
        return ye_empty(t, w, from, end);
    }
    if (ye_trim(t, from) == (from - ye_column(t, from))) {
        return ye_lines(
            t, from, end, column,
            (w->before_block != YE_NONE && ye_chomp(t, w->before_block) == '+')
                ? CF_TRUE
                : CF_FALSE);
    }
    return cfi_doc_splice(t, from, cfi_doc_tail(t, end, '#'), "", 0u);
}

/* ------------------------------------------------------------------ *
 * Added
 * ------------------------------------------------------------------ */

static cf_bool ye_add(cf_doc_text* t, const ye_walk* w, ye_new* put) {
    const ye_entry* last = &w->last;
    size_t          at;

    put->flow = w->flow;
    if (w->flow) {
        put->lead = (w->count > 0u) ? ", " : "";
        at        = (w->count > 0u) ? last->to : (w->open + 1u);
        return cfi_doc_write(t, at, at, ye_put, put);
    }
    put->newline = cfi_doc_newline(t);
    if (w->home == 0u) {
        /* A document with nothing in it, but comments perhaps. */
        put->closed = CF_TRUE;
        for (at = 0u; at < t->n && strncmp(t->p + at, "...", 3u) != 0;) {
            at = ye_header(t, at);
            at += cfi_doc_break(t, at);
        }
        if (at >= t->n && ye_column(t, t->n) > 0u && !ye_break(t->p[t->n - 1u])) {
            if (!cfi_doc_splice(t, at, at, put->newline, strlen(put->newline))) {
                return CF_FALSE;
            }
            at = t->n;
        }
        return cfi_doc_write(t, at, at, ye_put, put);
    }
    put->indent = ye_column(t, w->open);
    if (last->block != YE_NONE && ye_chomp(t, last->block) == '+') {
        /* It ends where the next line's text starts: before its indent. */
        at = (last->to < t->n) ? (last->to - ye_column(t, last->to)) : last->to;
        if (ye_break(t->p[at - 1u])) {
            put->closed = CF_TRUE;
            return cfi_doc_write(t, at, at, ye_put, put);
        }
    }
    if (last->block != YE_NONE && last->to >= t->n && !ye_break(t->p[t->n - 1u]) &&
        ye_chomp(t, last->block) != '-') {
        /* A break after its last line would be the block scalar's: before it. */
        at          = cfi_doc_line(t, last->key);
        put->closed = CF_TRUE;
        at += (at == 0u) ? (last->key - ye_column(t, last->key)) : 0u;
        return cfi_doc_write(t, at, at, ye_put, put);
    }
    at = ye_end(t, last, put->indent);
    if (last->block == YE_NONE) {
        at = cfi_doc_tail(t, at, '#');
    }
    return cfi_doc_write(t, at, at, ye_put, put);
}

/* Whether one of the names in `rest` is empty: the reader takes none. */
static cf_bool ye_nameless(const char* rest) {
    return (rest[0] == '\0' || rest[0] == '.' || strstr(rest, "..") != NULL ||
            rest[strlen(rest) - 1u] == '.')
               ? CF_TRUE
               : CF_FALSE;
}

static const char* ye_tag_of(cf_type type) {
    return (type == CF_TYPE_TEXT)   ? "tag:yaml.org,2002:str"
           : (type == CF_TYPE_INT)  ? "tag:yaml.org,2002:int"
           : (type == CF_TYPE_REAL) ? "tag:yaml.org,2002:float"
           : (type == CF_TYPE_BOOL) ? "tag:yaml.org,2002:bool"
                                    : "tag:yaml.org,2002:null";
}

cf_bool cfi_yaml_edit(cf_doc_text* t, const cf_doc_pos* pos, size_t npos,
                      const cf_doc_change* ch, cf_error* err) {
    const size_t target = cfi_doc_find(pos, npos, ch->key);
    cf_blob      in;
    cf_yp_events ev;
    ye_walk*     w = (ye_walk*)cf_arena_calloc(t->ar, sizeof *w);
    ye_new       put;
    size_t       home;

    if (w == NULL) {
        t->failed = CF_TRUE;
        return CF_TRUE; /* the engine says so */
    }
    (void)memset(&put, 0, sizeof put);
    put.value = &ch->value;
    put.lead  = "";
    home =
        (target != 0u) ? pos[target].up : cfi_doc_home(pos, npos, ch->key, &put.rest);
    if (ch->op == CF_DOC_SET) {
        cf_sink s;

        cf_sink_init(&s, NULL, 0u);
        if (!cfi_yaml_put_value(&s, &ch->value)) {
            return cf_error_set(err, CF_E_CAPABILITY, ch->key, "yaml",
                                "'yaml' cannot hold a text that is not UTF-8");
        }
    }
    if (target != 0u) {
        w->name = ch->key + ((home != 0u) ? (pos[home].plen + 1u) : 0u);
    }
    w->t            = t;
    w->want         = ye_tag_of(ch->value.type);
    w->in[0].below  = pos[home].path;
    w->open_name    = YE_NONE;
    w->name_end     = YE_NONE;
    w->block        = YE_NONE;
    w->before       = YE_NONE;
    w->before_block = YE_NONE;
    cf_blob_mem(&in, t->p, t->n, NULL);
    ev.ctx        = w;
    ev.document   = ye_place;
    ev.node       = ye_node;
    ev.alias      = ye_alias;
    ev.stream_end = ye_place;
    ev.work       = ye_work;
    ev.pair       = NULL;
    if (!cf_yaml_parse(&in, "yaml", &ev, err)) {
        return CF_FALSE;
    }
    if ((target != 0u && !w->found) || (w->home == 0u && home != 0u)) {
        if (w->aliased) {
            return cf_error_set(err, CF_E_CAPABILITY, ch->key, "yaml",
                                "'%s' is in an alias of an anchor; change the anchor's "
                                "own",
                                ch->key);
        }
        return cf_error_set(err, CF_E_SOURCE, ch->key, "yaml",
                            "the place of '%s' was not found", ch->key);
    }
    if (ch->op == CF_DOC_UNSET) {
        return ye_unset(t, w);
    }
    if (target == 0u) {
        if (ye_nameless(put.rest)) {
            return cf_error_set(
                err, CF_E_KEY, ch->key, "yaml",
                "'%s' has an empty name in it, which 'yaml' cannot hold", ch->key);
        }
        return ye_add(t, w, &put);
    }
    if (w->m.alias) {
        return cf_error_set(err, CF_E_CAPABILITY, ch->key, "yaml",
                            "'%s' is an alias of an anchor; set the anchor's own key",
                            ch->key);
    }
    return ye_set(t, w, &put);
}

#endif /* CF_WITH_YAML && CF_WITH_DOCEDIT, and the built-in parser */
