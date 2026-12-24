/*
 * properties_edit.c - a Java .properties document changed in its own bytes
 * (F-3c, D-129, D-130). C89.
 *
 * A logical line, its continuations with it, that is neither blank nor a
 * comment is one value: the n-th such line is the engine's list's n-th entry.
 * The format has no writer of its own (properties.c); a value set here is text
 * to a reader, as every value of the format is.
 */

#include "configforge/cf_docedit.h"
#include "configforge/cf_docedit_engine.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_PROPERTIES && CF_WITH_DOCEDIT

/* A logical line, as offsets. */
typedef struct pe_line {
    size_t  start;
    size_t  key;
    size_t  key_end;
    size_t  from; /* the value */
    size_t  to;
    size_t  next;
    cf_bool open; /* the file ends in its continuation */
} pe_line;

static cf_bool pe_blank(char c) {
    return (c == ' ' || c == '\t' || c == '\f') ? CF_TRUE : CF_FALSE;
}

static size_t pe_blanks(const cf_doc_text* t, size_t at) {
    while (at < t->n && pe_blank(t->p[at])) {
        ++at;
    }
    return at;
}

/* Past the line break at `at`. */
static size_t pe_break(const cf_doc_text* t, size_t at) {
    return at + cf_text_break(CF_NL_ANY, t->p + at, t->p + t->n);
}

static cf_bool pe_at_break(const cf_doc_text* t, size_t at) {
    return (at >= t->n || t->p[at] == '\n' || t->p[at] == '\r') ? CF_TRUE : CF_FALSE;
}

/* The end of a key or a value that starts at `at`, continuations followed. */
static size_t pe_element(const cf_doc_text* t, size_t at, cf_bool is_key,
                         cf_bool* open) {
    while (!pe_at_break(t, at)) {
        if (is_key && (pe_blank(t->p[at]) || t->p[at] == '=' || t->p[at] == ':')) {
            return at;
        }
        if (t->p[at] != '\\') {
            ++at;
        } else if (!pe_at_break(t, at + 1u)) {
            at += 2u;
        } else {
            at = pe_blanks(t, pe_break(t, at + 1u));
            if (at >= t->n) {
                *open = CF_TRUE;
            }
        }
    }
    return at;
}

/* The line at `start`, whose first byte past blanks is `key`. */
static void pe_split(const cf_doc_text* t, size_t start, size_t key, pe_line* l) {
    l->start   = start;
    l->key     = key;
    l->open    = CF_FALSE;
    l->key_end = pe_element(t, key, CF_TRUE, &l->open);
    l->from    = pe_blanks(t, l->key_end);
    if (l->from < t->n && (t->p[l->from] == '=' || t->p[l->from] == ':')) {
        l->from = pe_blanks(t, l->from + 1u);
    }
    l->to   = pe_element(t, l->from, CF_FALSE, &l->open);
    l->next = pe_break(t, l->to);
}

/* The value line number `target`, from 1, in *l; the first in *like; CF_FALSE
   when there is none. For target 0 the last line is in *l. */
static cf_bool pe_find(const cf_doc_text* t, size_t target, pe_line* l, pe_line* like) {
    cf_blob in;
    size_t  at;
    size_t  met = 0u;

    cf_blob_mem(&in, t->p, t->n, NULL);
    at = cf_blob_skip_bom(&in);
    while (at < t->n && (target == 0u || met < target)) {
        const size_t start = at;

        at = pe_blanks(t, at);
        if (at < t->n && t->p[at] != '#' && t->p[at] != '!' && !pe_at_break(t, at)) {
            pe_split(t, start, at, l);
            ++met;
            if (met == 1u) {
                *like = *l;
            }
            at = l->next;
        } else {
            while (!pe_at_break(t, at)) {
                ++at;
            }
            at = pe_break(t, at);
        }
    }
    return (met > 0u && met >= target) ? CF_TRUE : CF_FALSE;
}

/* Text as Java's Properties.store escapes it, but for a character past ASCII,
   which the reader takes as its UTF-8 bytes. */
static void pe_put_text(cf_sink* s, const char* p, size_t n, cf_bool is_key) {
    static const char from[] = "\\\n\r\t\f";
    static const char to[]   = "\\nrtf";
    size_t            i;

    for (i = 0u; i < n; ++i) {
        const char  c = p[i];
        const char* e = (c != '\0') ? strchr(from, c) : NULL;

        if (e != NULL) {
            cf_sink_putc(s, '\\');
            cf_sink_putc(s, to[e - from]);
        } else {
            if ((c == ' ' && (is_key || i == 0u)) ||
                ((c == '=' || c == ':') && (is_key || i == 0u)) ||
                (is_key && i == 0u && (c == '#' || c == '!'))) {
                cf_sink_putc(s, '\\');
            }
            cf_sink_putc(s, c);
        }
    }
}

typedef struct pe_new {
    const char*     before;
    const char*     key;  /* NULL: the value alone */
    const char*     mark; /* what is between them, `nmark` bytes */
    size_t          nmark;
    const char*     after;
    const cf_value* value;
} pe_new;

static void pe_put(cf_sink* s, const void* what) {
    const pe_new* w = (const pe_new*)what;

    cf_sink_puts(s, w->before);
    if (w->key != NULL) {
        pe_put_text(s, w->key, strlen(w->key), CF_TRUE);
        cf_sink_write(s, w->mark, w->nmark);
    }
    if (w->value->type == CF_TYPE_TEXT) {
        pe_put_text(s, w->value->u.t.p, w->value->u.t.n, CF_FALSE);
    } else {
        char         tmp[CF_VALUE_TEXT_MAX];
        const size_t n = cf_value_to_text(w->value, tmp, sizeof tmp);

        cf_sink_write(s, tmp, n);
    }
    cf_sink_puts(s, w->after);
}

cf_bool cfi_properties_edit(cf_doc_text* t, const cf_doc_pos* pos, size_t npos,
                            const cf_doc_change* ch, cf_error* err) {
    const size_t target  = cfi_doc_find(pos, npos, ch->key);
    const char*  newline = cfi_doc_newline(t);
    pe_line      l;
    pe_line      like;
    pe_new       put;
    cf_bool      any;

    (void)memset(&put, 0, sizeof put);
    (void)memset(&l, 0, sizeof l);
    (void)memset(&like, 0, sizeof like);
    any        = pe_find(t, target, &l, &like);
    put.value  = &ch->value;
    put.before = "";
    put.after  = "";
    if (target != 0u) {
        if (!any) {
            return cf_error_set(err, CF_E_SOURCE, ch->key, "properties",
                                "the place of '%s' was not found", ch->key);
        }
        if (ch->op == CF_DOC_UNSET) {
            return cfi_doc_splice(t, l.start, l.next, "", 0u);
        }
        if (l.from == l.key_end) {
            put.before = " = "; /* a key alone on its line */
            if (l.open && t->p[t->n - 1u] == '\\') {
                --l.from; /* the backslash the file ends in would escape it */
            }
        }
        return cfi_doc_write(t, l.from, l.to, pe_put, &put);
    }
    put.key   = ch->key;
    put.after = newline;
    put.mark  = " = ";
    put.nmark = 3u;
    if (any && like.from > like.key_end) {
        put.mark  = t->p + like.key_end;
        put.nmark = like.from - like.key_end;
    }
    /* The last line ended, and its continuation, which a new line would be. */
    if (t->n > 0u && !pe_at_break(t, t->n - 1u) &&
        !cfi_doc_splice(t, t->n, t->n, newline, strlen(newline))) {
        return CF_FALSE;
    }
    if (any && l.open) {
        /* A line feed after a carriage return would only complete its break. */
        const char* end =
            (t->p[t->n - 1u] == '\r' && newline[0] == '\n') ? "\r" : newline;

        if (!cfi_doc_splice(t, t->n, t->n, end, strlen(end))) {
            return CF_FALSE;
        }
    }
    return cfi_doc_write(t, t->n, t->n, pe_put, &put);
}

#endif /* CF_WITH_PROPERTIES && CF_WITH_DOCEDIT */
