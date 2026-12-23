/*
 * ini_edit.c - an INI document changed in its own bytes (F-3c, D-129, D-130).
 * C89.
 *
 * A line that is neither blank, a comment nor a header is one value, and the
 * engine's list has the values in the lines' order: the n-th such line is the
 * list's n-th value.
 */

#include "configforge/cf_docedit_engine.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_dom.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"
#include "ini_internal.h"
#include "number_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_INI && CF_WITH_EMIT && CF_WITH_DOM

#define IE_NONE ((size_t)-1)

/* A `key = value` line, as offsets. */
typedef struct ie_line {
    size_t start;
    size_t key;
    size_t key_end;
    size_t eq;
    size_t from; /* the value, its quotes included */
    size_t to;
    size_t next; /* the line after it */
} ie_line;

typedef struct ie_walk {
    size_t  target; /* the value looked for, or 0 */
    ie_line line;   /* it, or the last value of the section looked for */
    cf_bool found;
    cf_bool any; /* `like` is a line of the document's */
    ie_line like;
    size_t  header; /* past the section's header; IE_NONE: it has none */
    size_t  first;  /* the first header's line; IE_NONE: no header */
} ie_walk;

static cf_bool ie_blank(char c) {
    return (c == ' ' || c == '\t' || c == '\r') ? CF_TRUE : CF_FALSE;
}

static size_t ie_line_end(const cf_doc_text* t, size_t at) {
    while (at < t->n && t->p[at] != '\n') {
        ++at;
    }
    return at;
}

/* The document's first line break: a carriage return alone is none to INI. */
static const char* ie_newline(const cf_doc_text* t) {
    const size_t at = ie_line_end(t, 0u);

    return (at > 0u && at < t->n && t->p[at - 1u] == '\r') ? "\r\n" : "\n";
}

/* The line at `start`, whose first byte past blanks is `key`. */
static void ie_split(const cf_doc_text* t, size_t start, size_t key, ie_line* l) {
    size_t end = ie_line_end(t, start);

    l->start = start;
    l->key   = key;
    l->next  = (end < t->n) ? (end + 1u) : end;
    l->eq    = key;
    while (l->eq < end && t->p[l->eq] != '=') {
        ++l->eq;
    }
    l->key_end = l->eq;
    while (l->key_end > key && ie_blank(t->p[l->key_end - 1u])) {
        --l->key_end;
    }
    l->from = (l->eq < end) ? (l->eq + 1u) : end;
    while (l->from < end && ie_blank(t->p[l->from])) {
        ++l->from;
    }
    l->to = end;
    while (l->to > l->from && ie_blank(t->p[l->to - 1u])) {
        --l->to;
    }
}

/* Whether the header whose '[' is at `at` is of the section `path`. */
static cf_bool ie_is_section(const cf_doc_text* t, size_t at, const char* path,
                             size_t n) {
    const char*  name;
    const size_t end = ie_line_end(t, at);
    size_t       to  = at + 1u;
    size_t       len;

    while (to < end && t->p[to] != ']') {
        ++to;
    }
    len = cf_text_trim(t->p + at + 1u, to - at - 1u, &name);
    return (len == n && memcmp(name, path, n) == 0) ? CF_TRUE : CF_FALSE;
}

/* The line of the value w->target, or, when that is 0, where the section
   `path` is: its header and its last value. An empty path is the lines
   before every header. */
static void ie_find(const cf_doc_text* t, const cf_doc_pos* pos, size_t npos,
                    ie_walk* w, const char* path, size_t plen) {
    cf_blob in;
    size_t  at;
    size_t  met    = 0u; /* the list's entry of the last value line */
    cf_bool inside = (plen == 0u) ? CF_TRUE : CF_FALSE;

    cf_blob_mem(&in, t->p, t->n, NULL);
    at = cf_blob_skip_bom(&in);
    while (at < t->n && !(w->found && w->target != 0u)) {
        const size_t start = at;

        while (at < t->n && ie_blank(t->p[at])) {
            ++at;
        }
        if (at < t->n && t->p[at] == '[') {
            inside = ie_is_section(t, at, path, plen);
            at     = ie_line_end(t, at);
            at     = (at < t->n) ? (at + 1u) : at;
            if (w->first == IE_NONE) {
                w->first = start;
            }
            if (inside) {
                /* The last header of the section is the one that counts. */
                w->header = at;
                w->found  = (w->target != 0u) ? w->found : CF_FALSE;
            }
        } else if (at < t->n && t->p[at] != '\n' && t->p[at] != '#' &&
                   t->p[at] != ';') {
            ie_line l;

            ie_split(t, start, at, &l);
            do {
                ++met;
            } while (met < npos && pos[met].kind != CF_DOM_SCALAR);
            if ((w->target != 0u) ? (met == w->target) : inside) {
                w->line  = l;
                w->found = CF_TRUE;
            }
            if (!w->any || inside) {
                w->like = l;
                w->any  = CF_TRUE;
            }
            at = l.next;
        } else {
            at = ie_line_end(t, at);
            at = (at < t->n) ? (at + 1u) : at;
        }
    }
}

/* What is written: a value, or a line, with a header before it or without. */
typedef struct ie_new {
    const cf_doc_text* t;
    const ie_line*     like;   /* the line whose blanks a new one takes, or NULL */
    const char*        before; /* goes first, as it is */
    const char*        after;  /* and last */
    const char*        newline;
    const char*        section; /* its header's path, `nsection` bytes; 0: none */
    size_t             nsection;
    const char*        name; /* NULL: the value alone */
    const cf_value*    value;
} ie_new;

static void ie_put(cf_sink* s, const void* what) {
    const ie_new* w = (const ie_new*)what;

    cf_sink_puts(s, w->before);
    if (w->nsection > 0u) {
        cf_sink_putc(s, '[');
        cf_sink_write(s, w->section, w->nsection);
        cf_sink_puts(s, "]");
        cf_sink_puts(s, w->newline);
    }
    if (w->name != NULL) {
        const ie_line* l = w->like;

        if (l != NULL) {
            cf_sink_write(s, w->t->p + l->start, l->key - l->start);
        }
        cf_sink_puts(s, w->name);
        if (l != NULL && l->from < l->to) {
            cf_sink_write(s, w->t->p + l->key_end, l->from - l->key_end);
        } else {
            cf_sink_puts(s, " = ");
        }
    }
    cfi_ini_put_value(s, w->value);
    if (w->name != NULL) {
        cf_sink_puts(s, w->newline);
    }
    cf_sink_puts(s, w->after);
}

/* Where a value before every header goes in a document that has none yet:
   above the first header, and above the comment on it when a blank line is
   between that comment and what is before it. */
static size_t ie_top(const cf_doc_text* t, size_t header) {
    size_t at = header;

    while (at > 0u) {
        size_t start = at - 1u;
        size_t i;

        while (start > 0u && t->p[start - 1u] != '\n') {
            --start;
        }
        i = start;
        while (i < at && ie_blank(t->p[i])) {
            ++i;
        }
        if (t->p[i] == '\n') {
            return at;
        }
        at = start;
    }
    return header; /* the comment begins the file: it is the file's */
}

static cf_bool ie_add(cf_doc_text* t, const ie_walk* w, ie_new* put) {
    size_t at;

    put->like = w->any ? &w->like : NULL;
    if (w->found) {
        at = w->line.next;
    } else if (w->header != IE_NONE) {
        at = w->header;
    } else if (put->nsection == 0u && w->first != IE_NONE) {
        at         = ie_top(t, w->first);
        put->after = put->newline;
    } else {
        at = t->n;
    }
    if (w->found || w->header != IE_NONE) {
        put->nsection = 0u;
    }
    if (at > 0u && at == t->n && t->p[at - 1u] != '\n') {
        /* The last line has no end yet. */
        if (!cfi_doc_splice(t, at, at, put->newline, strlen(put->newline))) {
            return CF_FALSE;
        }
        at = t->n;
    }
    if (put->nsection > 0u && at > 0u) {
        put->before = put->newline;
    }
    return cfi_doc_write(t, at, at, ie_put, put);
}

static cf_bool ie_set(cf_doc_text* t, const ie_line* l, ie_new* put) {
    size_t from = l->from;

    if (l->from == l->to) {
        /* No value yet: as many blanks after the '=' as go before it. */
        from        = l->eq + 1u;
        put->before = (l->key_end < l->eq) ? " " : "";
        while (from < l->to && (t->p[from] == ' ' || t->p[from] == '\t')) {
            ++from;
            put->before = "";
        }
        return cfi_doc_write(t, from, from, ie_put, put);
    }
    return cfi_doc_write(t, from, l->to, ie_put, put);
}

/* Whether INI has a spelling for a new value's name and its section's. */
static cf_bool ie_name_ok(const char* section, size_t n, const char* name) {
    size_t i = 0u;

    if (!cfi_ini_key_ok(name, strlen(name), CF_FALSE)) {
        return CF_FALSE;
    }
    if (n > 0u && (ie_blank(section[0]) || ie_blank(section[n - 1u]))) {
        return CF_FALSE;
    }
    while (i < n) {
        size_t end = i;

        while (end < n && section[end] != '.') {
            ++end;
        }
        if (!cfi_ini_segment_ok(section + i, end - i)) {
            return CF_FALSE;
        }
        i = end + 1u;
    }
    return CF_TRUE;
}

cf_bool cfi_ini_edit(cf_doc_text* t, const cf_doc_pos* pos, size_t npos,
                     const cf_doc_change* ch, cf_error* err) {
    const char* dot = strrchr(ch->key, '.');
    ie_walk     w;
    ie_new      put;

    if (ch->op == CF_DOC_SET && cfi_value_nonfinite(&ch->value)) {
        return cf_error_set(err, CF_E_CAPABILITY, ch->key, "ini",
                            "'ini' cannot hold a number that is not finite");
    }
    (void)memset(&w, 0, sizeof w);
    (void)memset(&put, 0, sizeof put);
    put.t        = t;
    put.before   = "";
    put.after    = "";
    put.newline  = ie_newline(t);
    put.section  = ch->key;
    put.nsection = (dot != NULL) ? (size_t)(dot - ch->key) : 0u;
    put.value    = &ch->value;
    w.header     = IE_NONE;
    w.first      = IE_NONE;
    w.target     = cfi_doc_find(pos, npos, ch->key);
    ie_find(t, pos, npos, &w, put.section, put.nsection);
    if (w.target != 0u && !w.found) {
        return cf_error_set(err, CF_E_SOURCE, ch->key, "ini",
                            "the place of '%s' was not found", ch->key);
    }
    if (ch->op == CF_DOC_UNSET) {
        return cfi_doc_splice(t, w.line.start, w.line.next, "", 0u);
    }
    if (w.target != 0u) {
        put.nsection = 0u;
        return ie_set(t, &w.line, &put);
    }
    put.name = (dot != NULL) ? (dot + 1) : ch->key;
    if (!ie_name_ok(put.section, put.nsection, put.name)) {
        return cf_error_set(err, CF_E_CAPABILITY, ch->key, "ini",
                            "'ini' has no spelling for the key '%s'", ch->key);
    }
    return ie_add(t, &w, &put);
}

#endif /* CF_WITH_INI && CF_WITH_EMIT && CF_WITH_DOM */
