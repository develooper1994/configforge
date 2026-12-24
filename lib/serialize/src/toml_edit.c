/*
 * toml_edit.c - a TOML document changed in its own bytes (F-3d, F-3e, D-129,
 * D-130). C89.
 *
 * The reader has taken the document, so what is walked here is well formed:
 * the walk tells keys, strings, comments and brackets apart and nothing more.
 * A value that is there is found by the place the reader gave it, the table a
 * new one goes into by its name.
 */

#include "configforge/cf_docedit.h"
#include "configforge/cf_docedit_engine.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_dom.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"
#include "docedit_internal.h"
#include "toml_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_TOML && CF_WITH_DOCEDIT

#define TE_NONE CF_DOC_NOWHERE

/* ------------------------------------------------------------------ *
 * The walk
 * ------------------------------------------------------------------ */

static char te_at(const cf_doc_text* t, size_t at) {
    if (at >= t->n) {
        return '\0';
    }
    return t->p[at];
}

static size_t te_line_end(const cf_doc_text* t, size_t at) {
    while (at < t->n && t->p[at] != '\n') {
        ++at;
    }
    return at;
}

/* Past the string at `at`, of any of the four kinds. */
static size_t te_string(const cf_doc_text* t, size_t at) {
    const char    q = t->p[at];
    const cf_bool three =
        (te_at(t, at + 1u) == q && te_at(t, at + 2u) == q) ? CF_TRUE : CF_FALSE;

    at += three ? 3u : 1u;
    while (at < t->n) {
        if (t->p[at] == '\\' && q == '"') {
            at += 2u;
        } else if (t->p[at] == q && !three) {
            return at + 1u;
        } else if (t->p[at] == q && te_at(t, at + 1u) == q && te_at(t, at + 2u) == q) {
            /* One or two quotes of the text may be before the three. */
            at += 3u;
            at += (te_at(t, at) == q) ? 1u : 0u;
            at += (te_at(t, at) == q) ? 1u : 0u;
            return at;
        } else {
            ++at;
        }
    }
    return t->n;
}

/* Past blanks, line breaks and comments. */
static size_t te_skip(const cf_doc_text* t, size_t at) {
    while (at < t->n) {
        const char c = t->p[at];

        if (c == '#') {
            at = te_line_end(t, at);
        } else if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            ++at;
        } else {
            break;
        }
    }
    return at;
}

/* Past the array or the inline table at `at`. */
static size_t te_nest(const cf_doc_text* t, size_t at) {
    size_t depth = 0u;

    while (at < t->n) {
        const char c = t->p[at];

        if (c == '"' || c == '\'') {
            at = te_string(t, at);
        } else if (c == '#') {
            at = te_line_end(t, at);
        } else {
            ++at;
            if (c == '[' || c == '{') {
                ++depth;
            } else if (c == ']' || c == '}') {
                --depth;
                if (depth == 0u) {
                    break;
                }
            } else {
                /* Of a value, or between two. */
            }
        }
    }
    return at;
}

/* Past the value at `at`. */
static size_t te_value(const cf_doc_text* t, size_t at) {
    const size_t from = at;
    const char   c    = te_at(t, at);

    if (c == '"' || c == '\'') {
        return te_string(t, at);
    }
    if (c == '[' || c == '{') {
        return te_nest(t, at);
    }
    while (at < t->n && strchr(" \t\r\n,]}#", t->p[at]) == NULL) {
        ++at;
    }
    /* A blank may stand for the 'T' of a date and time. */
    if (at == from + 10u && t->p[from + 4u] == '-' && te_at(t, at) == ' ' &&
        te_at(t, at + 1u) >= '0' && te_at(t, at + 1u) <= '9') {
        ++at;
        while (at < t->n && strchr(" \t\r\n,]}#", t->p[at]) == NULL) {
            ++at;
        }
    }
    return at;
}

/* ------------------------------------------------------------------ *
 * Names
 * ------------------------------------------------------------------ */

/* How far a key, a header's and then a line's, follows the path of a table. */
typedef struct te_match {
    const char* path;
    size_t      n;
    size_t      got;  /* bytes of the path met */
    cf_bool     off;  /* it is another path */
    size_t      more; /* names past the path */
    size_t      rest; /* where the first of them is */
} te_match;

/* The next character of the name at *at, which ends at `end`, into `c`;
   its length. */
static size_t te_char(const cf_doc_text* t, size_t* at, size_t end, cf_bool escapes,
                      char c[4]) {
    if (escapes && t->p[*at] == '\\') {
        cf_text_esc r;

        cf_text_esc_decode(&cfi_toml_family, t->p + *at + 1u, t->p + end, &r);
        if (r.kind == CF_ESC_CP) {
            *at += 1u + r.used;
            return cf_text_utf8_encode(r.cp, c);
        }
    }
    c[0] = t->p[*at];
    ++*at;
    return 1u;
}

/* One name of a key, from..to with its quotes, held against the path. */
static void te_name(const cf_doc_text* t, te_match* m, size_t from, size_t to) {
    const cf_bool quoted =
        (t->p[from] == '"' || t->p[from] == '\'') ? CF_TRUE : CF_FALSE;
    const cf_bool basic = (t->p[from] == '"') ? CF_TRUE : CF_FALSE;
    size_t        at    = from + (quoted ? 1u : 0u);
    const size_t  end   = to - (quoted ? 1u : 0u);

    if (m->off) {
        return;
    }
    if (m->got == m->n) {
        if (m->more == 0u) {
            m->rest = from;
        }
        ++m->more;
        return;
    }
    if (m->got > 0u) {
        ++m->got; /* the '.' */
    }
    while (at < end) {
        char         c[4];
        const size_t k = te_char(t, &at, end, basic, c);

        if (k > (m->n - m->got) || memcmp(m->path + m->got, c, k) != 0) {
            m->off = CF_TRUE;
            return;
        }
        m->got += k;
    }
    if (m->got < m->n && m->path[m->got] != '.') {
        m->off = CF_TRUE;
    }
}

/* Past the key at `at`: its end, with no blanks after it. */
static size_t te_key(const cf_doc_text* t, size_t at, te_match* m) {
    for (;;) {
        const size_t from = at + cfi_doc_blanks(t, at);
        size_t       end  = from;

        if (te_at(t, from) == '"' || te_at(t, from) == '\'') {
            end = te_string(t, from);
        } else {
            while (end < t->n && strchr(" \t.=]\r\n", t->p[end]) == NULL) {
                ++end;
            }
        }
        if (m != NULL && end > from) {
            te_name(t, m, from, end);
        }
        at = end + cfi_doc_blanks(t, end);
        if (te_at(t, at) != '.') {
            return end;
        }
        ++at;
    }
}

/* ------------------------------------------------------------------ *
 * Lines
 * ------------------------------------------------------------------ */

/* A `key = value` line, as offsets. */
typedef struct te_line {
    size_t start;
    size_t key;
    size_t key_end;
    size_t from; /* the value */
    size_t to;
    size_t next; /* the line after it */
} te_line;

/* What a document says of a place in it, and of a table. */
typedef struct te_find {
    size_t  byte; /* of the value looked for, or TE_NONE */
    te_line line; /* the one it is in, or the table's last */
    cf_bool found;
    size_t  rest;   /* the name in line.key past the table's own */
    size_t  header; /* past the table's header, or TE_NONE */
    size_t  first;  /* the first header's line, or TE_NONE */
    cf_bool braces; /* the table is written inside a value */
} te_find;

/* The line at `start`, whose key is at `key`. */
static void te_split(const cf_doc_text* t, size_t start, size_t key, te_match* m,
                     te_line* l) {
    l->start   = start;
    l->key     = key;
    l->key_end = te_key(t, key, m);
    l->from    = l->key_end + cfi_doc_blanks(t, l->key_end) + 1u;
    l->from += cfi_doc_blanks(t, l->from);
    l->to   = te_value(t, l->from);
    l->next = te_line_end(t, l->to);
    l->next += (l->next < t->n) ? 1u : 0u;
}

/* The whole document, or up to the line f->byte is in. */
static void te_look(const cf_doc_text* t, te_find* f, const char* path, size_t n) {
    cf_blob  in;
    te_match none;
    te_match head;
    size_t   at;

    (void)memset(&none, 0, sizeof none);
    none.path = path;
    none.n    = n;
    head      = none;
    cf_blob_mem(&in, t->p, t->n, NULL);
    at = cf_blob_skip_bom(&in);
    while (at < t->n) {
        const size_t start = at;
        const char   c     = te_at(t, at + cfi_doc_blanks(t, at));

        at += cfi_doc_blanks(t, at);
        if (c == '[') {
            const cf_bool element = (te_at(t, at + 1u) == '[') ? CF_TRUE : CF_FALSE;

            head = none;
            (void)te_key(t, at + (element ? 2u : 1u), &head);
            at = te_line_end(t, at);
            at += (at < t->n) ? 1u : 0u;
            if (f->first == TE_NONE) {
                f->first = start;
            }
            if (!element && !head.off && head.got == n && head.more == 0u) {
                f->header = at;
            }
        } else if (at < t->n && c != '#' && c != '\r' && c != '\n') {
            te_match m = head;
            te_line  l;

            te_split(t, start, at, &m, &l);
            at = l.next;
            if (f->byte != TE_NONE) {
                if (f->byte >= l.from && f->byte < l.to) {
                    f->line  = l;
                    f->found = CF_TRUE;
                    return;
                }
            } else if (m.off || head.more > 0u) {
                /* Of another table, or of one inside it. */
            } else if (m.more > 0u) {
                f->line  = l;
                f->rest  = m.rest;
                f->found = CF_TRUE;
            } else {
                f->braces = CF_TRUE;
            }
        } else {
            at = te_line_end(t, at);
            at += (at < t->n) ? 1u : 0u;
        }
    }
}

/* The member whose value is at `byte`, inside the value at `at`. */
static cf_bool te_member(const cf_doc_text* t, size_t at, size_t byte,
                         cf_doc_member* m) {
    cf_bool table = CF_FALSE;

    m->open = TE_NONE;
    while (at < t->n) {
        size_t from;
        size_t to;

        if (m->open == TE_NONE) {
            table     = (t->p[at] == '{') ? CF_TRUE : CF_FALSE;
            m->open   = at;
            m->before = TE_NONE;
            ++at;
        }
        at = te_skip(t, at);
        if (te_at(t, at) == ',') {
            m->before = at;
            ++at;
            continue;
        }
        if (at >= t->n || t->p[at] == '}' || t->p[at] == ']') {
            return CF_FALSE;
        }
        m->from = at;
        from    = at;
        if (table) {
            from = te_key(t, at, NULL);
            from += cfi_doc_blanks(t, from) + 1u;
            from += cfi_doc_blanks(t, from);
        }
        to = te_value(t, from);
        if (from == byte && table) {
            m->to    = to;
            at       = te_skip(t, to);
            m->after = (te_at(t, at) == ',') ? at : TE_NONE;
            return CF_TRUE;
        }
        if (from <= byte && byte < to) {
            if (t->p[from] != '{' && t->p[from] != '[') {
                return CF_FALSE;
            }
            m->open = TE_NONE;
            at      = from;
        } else {
            at = to;
        }
    }
    return CF_FALSE;
}

/* ------------------------------------------------------------------ *
 * What is written
 * ------------------------------------------------------------------ */

typedef struct te_new {
    const cf_doc_text* t;
    const char*        before; /* goes first, as it is */
    const char*        after;  /* and last */
    const char*        newline;
    te_line            like;  /* the line whose blanks a new one takes */
    cf_bool            alike; /* there is one */
    size_t             rest;  /* and the end of its table's own names */
    const cf_doc_pos*  pos;   /* a header to write: of the table pos[home]... */
    size_t             home;
    const char*        names; /* ...and these names inside it, `nnames` bytes */
    size_t             nnames;
    cf_bool            header;
    const char*        name; /* NULL: the value alone */
    const cf_value*    value;
    cf_bool            literal; /* a text in single quotes */
} te_new;

/* The header's path: the names of the tables that are there, outermost first,
   then those of the new ones. */
static void te_put_header(cf_sink* s, const te_new* w) {
    size_t depth = 0u;
    size_t i;
    size_t from = 0u;

    for (i = w->home; i != 0u; i = w->pos[i].up) {
        ++depth;
    }
    cf_sink_putc(s, '[');
    for (; depth > 0u; --depth) {
        const char* name;
        size_t      n;
        size_t      up = depth - 1u;

        for (i = w->home; up > 0u; --up) {
            i = w->pos[i].up;
        }
        name = cf_dom_name(w->pos[i].node, &n);
        cfi_toml_put_name(s, name, n);
        if (depth > 1u || w->nnames > 0u) {
            cf_sink_putc(s, '.');
        }
    }
    for (i = 0u; i < w->nnames; ++i) {
        if (w->names[i] == '.') {
            cfi_toml_put_name(s, w->names + from, i - from);
            cf_sink_putc(s, '.');
            from = i + 1u;
        }
    }
    if (w->nnames > 0u) {
        cfi_toml_put_name(s, w->names + from, w->nnames - from);
    }
    cf_sink_putc(s, ']');
    cf_sink_puts(s, w->newline);
}

static void te_put(cf_sink* s, const void* what) {
    const te_new*  w = (const te_new*)what;
    const te_line* l = w->alike ? &w->like : NULL;

    cf_sink_puts(s, w->before);
    if (w->header) {
        te_put_header(s, w);
    }
    if (w->name != NULL) {
        if (l != NULL) {
            cf_sink_write(s, w->t->p + l->start, w->rest - l->start);
        }
        cfi_toml_put_name(s, w->name, strlen(w->name));
        if (l != NULL) {
            cf_sink_write(s, w->t->p + l->key_end, l->from - l->key_end);
        } else {
            cf_sink_puts(s, " = ");
        }
    }
    if (w->literal) {
        cf_sink_putc(s, '\'');
        cf_sink_write(s, w->value->u.t.p, w->value->u.t.n);
        cf_sink_putc(s, '\'');
    } else {
        cfi_toml_put_value(s, w->value);
    }
    if (w->name != NULL) {
        cf_sink_puts(s, w->newline);
    }
    cf_sink_puts(s, w->after);
}

/* Whether a text can go between single quotes, where nothing is escaped. */
static cf_bool te_literal_ok(const cf_value* v) {
    size_t i;

    if (v->type != CF_TYPE_TEXT) {
        return CF_FALSE;
    }
    for (i = 0u; i < v->u.t.n; ++i) {
        const unsigned char c = (unsigned char)v->u.t.p[i];

        if (c == (unsigned char)'\'' || (c < 0x20u && c != (unsigned char)'\t') ||
            c == 0x7Fu) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * The change
 * ------------------------------------------------------------------ */

static cf_bool te_lost(const cf_doc_change* ch, cf_error* err) {
    return cf_error_set(err, CF_E_SOURCE, ch->key, "toml",
                        "the place of '%s' was not found", ch->key);
}

static cf_bool te_unset(cf_doc_text* t, const cf_doc_change* ch, size_t byte,
                        cf_error* err) {
    te_find       f;
    cf_doc_member m;

    (void)memset(&f, 0, sizeof f);
    f.byte = byte;
    te_look(t, &f, "", 0u);
    if (!f.found) {
        return te_lost(ch, err);
    }
    if (f.line.from == byte) {
        return cfi_doc_splice(t, f.line.start, f.line.next, "", 0u);
    }
    return te_member(t, f.line.from, byte, &m) ? cfi_doc_drop(t, &m, '#')
                                               : te_lost(ch, err);
}

static cf_bool te_set(cf_doc_text* t, size_t byte, te_new* put) {
    put->literal = (t->p[byte] == '\'') ? te_literal_ok(put->value) : CF_FALSE;
    return cfi_doc_write(t, byte, te_value(t, byte), te_put, put);
}

/* A value into the table pos[put->home], or into one inside it that is not
   there yet: after the table's last line, after its header, or, for a table
   that has neither, under a header at the end. */
static cf_bool te_add(cf_doc_text* t, const cf_doc_change* ch, te_new* put,
                      cf_error* err) {
    const cf_doc_pos* home = &put->pos[put->home];
    te_find           f;
    size_t            at = t->n;

    (void)memset(&f, 0, sizeof f);
    f.byte   = TE_NONE;
    f.header = TE_NONE;
    f.first  = TE_NONE;
    te_look(t, &f, home->path, home->plen);
    if (f.braces) {
        return cf_error_set(err, CF_E_CAPABILITY, ch->key, "toml",
                            "'%s' is in an inline table; set the table whole", ch->key);
    }
    put->header = CF_TRUE;
    if (put->nnames == 0u) {
        put->header = CF_FALSE;
        if (f.found) {
            at         = f.line.next;
            put->like  = f.line;
            put->alike = CF_TRUE;
            put->rest  = f.rest;
        } else if (f.header != TE_NONE) {
            at = f.header;
        } else if (put->home != 0u) {
            put->header = CF_TRUE;
        } else if (f.first != TE_NONE) {
            at         = cfi_doc_top(t, f.first);
            put->after = put->newline;
        } else {
            /* Nothing but comments: at the end. */
        }
    }
    if (at > 0u && at == t->n && t->p[at - 1u] != '\n') {
        /* The last line has no end yet. */
        if (!cfi_doc_splice(t, at, at, put->newline, strlen(put->newline))) {
            return CF_FALSE;
        }
        at = t->n;
    }
    if (put->header && at > 0u) {
        put->before = put->newline;
    }
    return cfi_doc_write(t, at, at, te_put, put);
}

cf_bool cfi_toml_edit(cf_doc_text* t, const cf_doc_pos* pos, size_t npos,
                      const cf_doc_change* ch, cf_error* err) {
    const size_t target = cfi_doc_find(pos, npos, ch->key);
    te_new       put;
    const char*  dot;

    if (target != 0u && pos[target].byte >= t->n) {
        return te_lost(ch, err);
    }
    if (ch->op == CF_DOC_UNSET) {
        return te_unset(t, ch, pos[target].byte, err);
    }
    (void)memset(&put, 0, sizeof put);
    put.t       = t;
    put.before  = "";
    put.after   = "";
    put.newline = cfi_doc_newline(t);
    put.pos     = pos;
    put.value   = &ch->value;
    if (target != 0u) {
        return te_set(t, pos[target].byte, &put);
    }
    if (ch->key[0] == '.') {
        return cf_error_set(err, CF_E_CAPABILITY, ch->key, "toml",
                            "'%s' is in a table with an empty name, to which nothing "
                            "is added",
                            ch->key);
    }
    put.home = cfi_doc_home(pos, npos, ch->key, &put.names);
    dot      = strrchr(put.names, '.');
    if (dot != NULL) {
        put.nnames = (size_t)(dot - put.names);
    }
    put.name = (dot != NULL) ? (dot + 1) : put.names;
    return te_add(t, ch, &put, err);
}

#endif /* CF_WITH_TOML && CF_WITH_DOCEDIT */
