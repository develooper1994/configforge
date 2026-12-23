/*
 * json_edit.c - a JSON, JSON5 or JSONC document changed in its own bytes
 * (F-3b, D-129, D-130). C89.
 *
 * The document is walked once from its first byte, token by token, beside
 * the engine's list of its nodes: both are in document order, so the n-th
 * value met is the list's n-th. What is kept is where the one member and its
 * object are. The walk is over a document the reader has taken, and what it
 * gets wrong the engine's check refuses.
 */

#include "configforge/cf_docedit_engine.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_dom.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"
#include "json_internal.h"
#include "number_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_JSON && CF_WITH_EMIT && CF_WITH_DOM

#define JE_NONE ((size_t)-1)

/* Where a member is: its name, its value, and the commas beside it. */
typedef struct je_member {
    size_t name;  /* JE_NONE in an array */
    size_t colon; /* the byte after the ':' */
    size_t from;  /* the value */
    size_t to;
    size_t before; /* the ',' before the name, or JE_NONE */
    size_t after;  /* the ',' after the value, or JE_NONE */
} je_member;

typedef struct je_walk {
    const char*       p;
    size_t            n;
    size_t            at;
    const cf_doc_pos* pos;
    size_t            npos;
    size_t            home;   /* the object looked at */
    size_t            target; /* the member looked for, or 0: the last one */
    je_member         m;      /* it; m.from is JE_NONE for none */
    size_t            open;   /* the object's '{' and '}' */
    size_t            close;
    size_t            first;  /* the name of the document's first member */
    cf_bool           spaced; /* a space follows that member's ':' */
} je_walk;

static cf_bool je_blank(char c) {
    return (c == ' ' || c == '\t') ? CF_TRUE : CF_FALSE;
}

static cf_bool je_break(char c) {
    return (c == '\n' || c == '\r') ? CF_TRUE : CF_FALSE;
}

/* Past blanks, line breaks and comments. */
static void je_skip(je_walk* w) {
    static const cf_text_syntax sy = {CF_BLANK_SPTAB, CF_NL_JSON5, CF_SYN_SLASH};
    cf_text_track               t;
    const char*                 p   = w->p + w->at;
    const char*                 bad = NULL;

    cf_text_track_init(&t, w->p);
    (void)cf_text_skip(&sy, &t, &p, w->p + w->n, &bad);
    w->at = (size_t)(p - w->p);
}

/* Past a string, or a name, number or word with no quotes. */
static void je_token(je_walk* w) {
    const char q = w->p[w->at];

    if (q == '"' || q == '\'') {
        ++w->at;
        while (w->at < w->n && w->p[w->at] != q) {
            w->at += (w->p[w->at] == '\\') ? 2u : 1u;
        }
        w->at = (w->at < w->n) ? (w->at + 1u) : w->n;
        return;
    }
    while (w->at < w->n && strchr(",:{}[]/ \t\r\n\v\f", w->p[w->at]) == NULL) {
        const size_t was = w->at;

        if ((unsigned char)w->p[was] >= 0x80u) {
            je_skip(w); /* JSON5's blanks past ASCII end a token */
            if (w->at != was) {
                w->at = was;
                return;
            }
        }
        ++w->at;
    }
}

/* A member not read yet, after the ',' at `comma` or JE_NONE. */
static void je_begin(je_member* m, size_t comma) {
    m->name   = JE_NONE;
    m->colon  = JE_NONE;
    m->from   = JE_NONE;
    m->to     = JE_NONE;
    m->before = comma;
    m->after  = JE_NONE;
}

/* The walk's end is the '}' of the object looked at. CF_FALSE for a document
   that is not laid out as its list says. */
static cf_bool je_find(je_walk* w) {
    je_member cur;              /* the member of the home object being read */
    size_t    in    = 0u;       /* the container the walk is in */
    size_t    met   = 0u;       /* how many values it has met */
    cf_bool   named = CF_FALSE; /* a name and its ':' have been read */

    je_begin(&cur, JE_NONE);
    w->m     = cur;
    w->open  = JE_NONE;
    w->first = JE_NONE;
    je_skip(w);
    if (w->at >= w->n || w->p[w->at] != '{') {
        return CF_FALSE;
    }
    if (w->home == 0u) {
        w->open = w->at;
    }
    ++w->at;
    for (;;) {
        char c;

        je_skip(w);
        if (w->at >= w->n) {
            return CF_FALSE;
        }
        c = w->p[w->at];
        if (c == '}' || c == ']') {
            if (in == w->home) {
                w->close = w->at;
                return (w->open != JE_NONE && (w->target == 0u || w->m.from != JE_NONE))
                           ? CF_TRUE
                           : CF_FALSE;
            }
            ++w->at;
            in = w->pos[in].up;
            if (in == w->home) {
                cur.to = w->at;
                if (w->target == 0u) {
                    w->m = cur;
                }
            }
        } else if (c == ',') {
            if (in == w->home) {
                if (w->m.from != JE_NONE && w->m.from == cur.from) {
                    w->m.after = w->at;
                }
                je_begin(&cur, w->at);
            }
            ++w->at;
        } else if (w->pos[in].kind == CF_DOM_TABLE && !named) {
            const size_t name = w->at;

            je_token(w);
            je_skip(w);
            if (w->at >= w->n || w->p[w->at] != ':') {
                return CF_FALSE;
            }
            ++w->at;
            named = CF_TRUE;
            if (met == 0u) {
                w->first  = name;
                w->spaced = (w->at < w->n && w->p[w->at] == ' ') ? CF_TRUE : CF_FALSE;
            }
            if (in == w->home) {
                cur.name  = name;
                cur.colon = w->at;
            }
        } else {
            ++met;
            named = CF_FALSE;
            if (met >= w->npos || w->pos[met].up != in) {
                return CF_FALSE;
            }
            if (in == w->home) {
                cur.from = w->at;
            }
            if (c == '{' || c == '[') {
                if (met == w->home) {
                    w->open = w->at;
                    je_begin(&cur, JE_NONE);
                }
                in = met;
                ++w->at;
            } else {
                je_token(w);
                if (in == w->home) {
                    cur.to = w->at;
                    if (w->target == 0u || met == w->target) {
                        w->m = cur;
                    }
                }
            }
        }
    }
}

/* ------------------------------------------------------------------ *
 * Lines
 * ------------------------------------------------------------------ */

/* Where the line `at` is in starts. */
static size_t je_line(const cf_doc_text* t, size_t at) {
    while (at > 0u && !je_break(t->p[at - 1u])) {
        --at;
    }
    return at;
}

/* Whether only blanks are before `at` on its line, and a line is before it. */
static cf_bool je_own_line(const cf_doc_text* t, size_t at) {
    while (at > 0u && je_blank(t->p[at - 1u])) {
        --at;
    }
    return (at > 0u && je_break(t->p[at - 1u])) ? CF_TRUE : CF_FALSE;
}

/* How many bytes the blanks at `at` are. */
static size_t je_blanks(const cf_doc_text* t, size_t at) {
    size_t n = 0u;

    while ((at + n) < t->n && je_blank(t->p[at + n])) {
        ++n;
    }
    return n;
}

/* How long the line break at `at` is, 0 for none. */
static size_t je_break_len(const cf_doc_text* t, size_t at) {
    if (at >= t->n || !je_break(t->p[at])) {
        return 0u;
    }
    return (t->p[at] == '\r' && (at + 1u) < t->n && t->p[at + 1u] == '\n') ? 2u : 1u;
}

/* The document's first line break. */
static const char* je_newline(const cf_doc_text* t) {
    size_t i = 0u;

    while (i < t->n && !je_break(t->p[i])) {
        ++i;
    }
    if (je_break_len(t, i) == 2u) {
        return "\r\n";
    }
    return (i < t->n && t->p[i] == '\r') ? "\r" : "\n";
}

/* Past the blanks and the comments that end on `at`'s line; a comment that
   goes on past it is not that line's. */
static size_t je_tail(const cf_doc_text* t, size_t at) {
    size_t end = at;

    for (;;) {
        size_t i = end + je_blanks(t, end);

        if ((i + 1u) >= t->n || t->p[i] != '/') {
            return end;
        }
        if (t->p[i + 1u] == '/') {
            while (i < t->n && !je_break(t->p[i])) {
                ++i;
            }
            return i;
        }
        i += 2u;
        while ((i + 1u) < t->n && !(t->p[i] == '*' && t->p[i + 1u] == '/')) {
            if (je_break(t->p[i])) {
                return end;
            }
            ++i;
        }
        end = (i + 2u <= t->n) ? (i + 2u) : t->n;
    }
}

/* ------------------------------------------------------------------ *
 * What is written
 * ------------------------------------------------------------------ */

/* A member to add, and the bytes about it. */
typedef struct je_new {
    const char*     lead; /* what goes before it, `nlead` bytes */
    size_t          nlead;
    const char*     newline; /* a line of its own: its break; NULL: none */
    const char*     indent;  /* and its indent */
    size_t          nindent;
    const char*     more; /* the indent past that, `nmore` bytes */
    size_t          nmore;
    const char*     rest; /* its name, or names joined by '.'; NULL: the value alone */
    const cf_value* value;
    cf_bool         spaced; /* a space after ':' */
    cf_bool         comma;  /* a comma after it */
    cf_bool         closed; /* its line's break and `indent` again after it */
} je_new;

static void je_put(cf_sink* s, const je_new* w) {
    const char* colon = w->spaced ? ": " : ":";
    const char* rest  = w->rest;
    size_t      depth = 0u;

    cf_sink_write(s, w->lead, w->nlead);
    if (w->newline != NULL) {
        cf_sink_puts(s, w->newline);
        cf_sink_write(s, w->indent, w->nindent);
        cf_sink_write(s, w->more, w->nmore);
    }
    while (rest != NULL) {
        const char* dot = strchr(rest, '.');

        cf_sink_json_string(s, rest,
                            (dot != NULL) ? (size_t)(dot - rest) : strlen(rest));
        cf_sink_puts(s, colon);
        if (dot != NULL) {
            cf_sink_putc(s, '{');
            ++depth;
            ++dot;
        }
        rest = dot;
    }
    cfi_json_put_value(s, w->value);
    for (; depth > 0u; --depth) {
        cf_sink_putc(s, '}');
    }
    if (w->comma) {
        cf_sink_putc(s, ',');
    }
    if (w->closed && w->newline != NULL) {
        cf_sink_puts(s, w->newline);
        cf_sink_write(s, w->indent, w->nindent);
    }
}

/* The bytes from..to replaced by the member. */
static cf_bool je_write(cf_doc_text* t, size_t from, size_t to, const je_new* w) {
    cf_sink s;
    char*   buf;

    cf_sink_init(&s, NULL, 0u);
    je_put(&s, w);
    buf = (char*)cf_arena_alloc(t->ar, s.len + 1u);
    if (buf == NULL) {
        t->failed = CF_TRUE;
        return CF_FALSE;
    }
    cf_sink_init(&s, buf, s.len + 1u);
    je_put(&s, w);
    return cfi_doc_splice(t, from, to, buf, s.len);
}

/* The first member of an object: `w` holds its name and value. */
static cf_bool je_add_first(cf_doc_text* t, const je_walk* at, je_new* w) {
    const size_t line  = je_line(t, at->open);
    size_t       end   = at->close;
    cf_bool      lines = CF_FALSE;

    while (end > (at->open + 1u) &&
           (je_blank(t->p[end - 1u]) || je_break(t->p[end - 1u]))) {
        --end;
        if (je_break(t->p[end])) {
            lines = CF_TRUE;
        }
    }
    /* On a line of its own when the object has one, or the document is laid out
       in lines. */
    if (at->first == JE_NONE || je_own_line(t, at->first)) {
        lines = CF_TRUE;
    }
    w->spaced = (at->first == JE_NONE) ? CF_TRUE : at->spaced;
    if (lines) {
        w->newline = je_newline(t);
        w->indent  = t->p + line;
        w->nindent = je_blanks(t, line);
        w->more    = "  ";
        w->nmore   = 2u;
        if (at->first != JE_NONE && je_own_line(t, at->first)) {
            const size_t first = je_line(t, at->first);

            if (at->first > first) {
                w->more  = t->p + first;
                w->nmore = at->first - first;
            }
        }
        w->closed = CF_TRUE;
        return je_write(t, end, at->close, w);
    }
    if (end > (at->open + 1u)) {
        w->lead  = " "; /* after a comment */
        w->nlead = 1u;
    }
    return je_write(t, end, end, w);
}

/* A member after the object's last. */
static cf_bool je_add_after(cf_doc_text* t, const je_walk* at, je_new* w) {
    const je_member* m     = &at->m;
    const cf_bool    comma = (m->after != JE_NONE) ? CF_TRUE : CF_FALSE;

    w->spaced = (m->colon < t->n && t->p[m->colon] != ' ') ? CF_FALSE : CF_TRUE;
    if (!je_own_line(t, m->name)) {
        const size_t end = comma ? (m->after + 1u) : m->to;

        w->lead  = comma ? " " : ", ";
        w->nlead = (comma ? 0u : 1u) + (w->spaced ? 1u : 0u);
        w->comma = comma;
        return je_write(t, end, end, w);
    }
    {
        const size_t line = je_line(t, m->name);
        const size_t end  = je_tail(t, comma ? (m->after + 1u) : m->to);

        w->newline = je_newline(t);
        w->indent  = t->p + line;
        w->nindent = m->name - line;
        w->comma   = comma;
        /* The later place first, so that the earlier one stays. */
        return (je_write(t, end, end, w) &&
                (comma || cfi_doc_splice(t, m->to, m->to, ",", 1u)))
                   ? CF_TRUE
                   : CF_FALSE;
    }
}

static cf_bool je_remove(cf_doc_text* t, const je_walk* at) {
    const je_member* m    = &at->m;
    const cf_bool    last = (m->after == JE_NONE) ? CF_TRUE : CF_FALSE;
    size_t           from = m->name;
    size_t           to   = last ? m->to : (m->after + 1u);
    const size_t     tail = je_tail(t, to);
    const size_t     rest = tail + je_blanks(t, tail);

    if (je_own_line(t, from) && (rest >= t->n || je_break(t->p[rest]))) {
        /* Its lines, whole. */
        from = je_line(t, from);
        to   = rest + je_break_len(t, rest);
    } else if (!last) {
        to += je_blanks(t, to);
    } else if (m->before != JE_NONE &&
               (m->before + 1u + je_blanks(t, m->before + 1u)) == from) {
        return cfi_doc_splice(t, m->before, to, "", 0u);
    } else {
        /* The value alone, and its comma apart from it. */
    }
    if (!cfi_doc_splice(t, from, to, "", 0u)) {
        return CF_FALSE;
    }
    if (last && m->before != JE_NONE) {
        return cfi_doc_splice(t, m->before, m->before + 1u, "", 0u);
    }
    if (m->before == JE_NONE) {
        /* An object with nothing left in it but blanks is `{}`. */
        size_t i = at->open + 1u;

        while (i < t->n && (je_blank(t->p[i]) || je_break(t->p[i]))) {
            ++i;
        }
        if (i < t->n && t->p[i] == '}') {
            return cfi_doc_splice(t, at->open + 1u, i, "", 0u);
        }
    }
    return CF_TRUE;
}

cf_bool cfi_json_edit(cf_doc_text* t, const cf_doc_pos* pos, size_t npos,
                      const cf_doc_change* ch, cf_error* err) {
    cf_blob in;
    je_walk w;
    je_new  put;

    (void)memset(&w, 0, sizeof w);
    (void)memset(&put, 0, sizeof put);
    if (ch->op == CF_DOC_SET && cfi_value_nonfinite(&ch->value)) {
        return cf_error_set(err, CF_E_CAPABILITY, ch->key, "json",
                            "'json' cannot hold a number that is not finite");
    }
    cf_blob_mem(&in, t->p, t->n, NULL);
    w.p      = t->p;
    w.n      = t->n;
    w.at     = cf_blob_skip_bom(&in);
    w.pos    = pos;
    w.npos   = npos;
    w.target = cfi_doc_find(pos, npos, ch->key);
    w.home   = (w.target != 0u) ? pos[w.target].up
                                : cfi_doc_home(pos, npos, ch->key, &put.rest);
    if (!je_find(&w)) {
        return cf_error_set(err, CF_E_SOURCE, ch->key, "json",
                            "the place of '%s' was not found", ch->key);
    }
    put.value = &ch->value;
    put.lead  = "";
    if (ch->op == CF_DOC_UNSET) {
        return je_remove(t, &w);
    }
    if (w.target != 0u) {
        return je_write(t, w.m.from, w.m.to, &put);
    }
    return (w.m.from == JE_NONE) ? je_add_first(t, &w, &put)
                                 : je_add_after(t, &w, &put);
}

#endif /* CF_WITH_JSON && CF_WITH_EMIT && CF_WITH_DOM */
