/*
 * html.c - the data that an HTML page carries (D-313): its JSON scripts, each under its
 * id, and its named meta values, under "meta". The page is stepped through as a
 * browser's tokenizer does, from one '<' to the next, and nothing else in it is kept.
 * Read only. C89.
 */

#include "codecs_internal.h"

#include "configforge/cf_build_options.h"

#include "doc_sink_internal.h"
#include "html_internal.h"

#if CF_WITH_HTML

#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include "window_internal.h"

#include <string.h>

#define HTML_META "meta"
#define HTML_META_N (sizeof(HTML_META) - 1u)

typedef struct html_str {
    const char* p; /* NULL: there is none */
    size_t      n;
} html_str;

typedef enum html_kind { HTML_TOP, HTML_SCRIPT, HTML_VALUE } html_kind;

/* What the page gives, in its order. */
typedef struct html_item {
    html_kind     kind;
    html_str      key;
    html_str      text; /* the script, or the value */
    const char*   at;
    cf_text_track tr; /* the line of the text */
} html_item;

typedef struct html_scan {
    const char*        p;
    cfi_text           t; /* t.tr: the line of the last place that was asked for */
    const char*        counted;
    const char*        file;
    const cf_doc_sink* out;
    cf_error*          err;
    html_item*         items;
    size_t             n;
    size_t             cap;
    size_t             metas;
    const html_item*   top; /* the script without an id */
    cf_u32*            seen;
    size_t             room;
    size_t             seed;
} html_scan;

/* The attributes that decide, of one tag. */
typedef struct html_attrs {
    html_str type;
    html_str id;
    html_str name;
    html_str content;
    html_str charset;
    html_str equiv;
} html_attrs;

/* ------------------------------------------------------------------ *
 * Places and errors
 * ------------------------------------------------------------------ */

/* The line of `at`, which is not before the last place asked for. */
static void html_line(html_scan* s, const char* at) {
    while (s->counted < at) {
        const char* const nl =
            (const char*)memchr(s->counted, '\n', (size_t)(at - s->counted));

        if (nl == NULL) {
            s->counted = at;
        } else {
            s->counted = &nl[1];
            cf_text_track_line(&s->t.tr, s->counted);
        }
    }
}

static cf_bool html_fail_at(html_scan* s, const cf_text_track* tr, const char* at,
                            int reason, const char* what) {
    return cf_text_fail_at(s->err, CF_E_SOURCE, s->file, tr->line,
                           cf_text_track_col(tr, at), cfi_text_offset(&s->t, at),
                           reason, "%s", what);
}

static cf_bool html_fail(html_scan* s, const char* at, int reason, const char* what) {
    html_line(s, at);
    return html_fail_at(s, &s->t.tr, at, reason, what);
}

static cf_bool html_no_room(html_scan* s) {
    return cf_error_set(s->err, CF_E_MEMORY, NULL, s->file,
                        "no room for what the page carries");
}

/* ------------------------------------------------------------------ *
 * Letters and words
 * ------------------------------------------------------------------ */

CF_INLINE cf_bool html_blank(char c) {
    return ((c == ' ') || (c == '\n') || (c == '\t') || (c == '\r') || (c == '\f'))
               ? CF_TRUE
               : CF_FALSE;
}

CF_INLINE cf_bool html_letter(char c) {
    const char low = (char)((unsigned char)c | 0x20u);

    return ((low >= 'a') && (low <= 'z')) ? CF_TRUE : CF_FALSE;
}

/* Whether the n bytes at p are `word`, which is in small letters, in either case. */
static cf_bool html_is(const char* p, size_t n, const char* word) {
    size_t i;

    for (i = 0u; i < n; ++i) {
        const int c   = (int)(unsigned char)p[i];
        const int low = ((c >= 'A') && (c <= 'Z')) ? (c + ('a' - 'A')) : c;

        if ((word[i] == '\0') || (low != (int)(unsigned char)word[i])) {
            return CF_FALSE;
        }
    }
    return (word[n] == '\0') ? CF_TRUE : CF_FALSE;
}

/* Whether a tag's name `word` of n bytes is at p, and ends there. */
static cf_bool html_named(const html_scan* s, const char* p, const char* word,
                          size_t n) {
    return (((size_t)(s->t.end - p) > n) && html_is(p, n, word) &&
            (html_blank(p[n]) || (p[n] == '/') || (p[n] == '>')))
               ? CF_TRUE
               : CF_FALSE;
}

/* The first `mark` of n bytes, which ends in '>', at p or behind it; NULL for none. */
static const char* html_find_end(const html_scan* s, const char* p, const char* mark,
                                 size_t n) {
    const char* q = p + (n - 1u);

    while (q < s->t.end) {
        q = (const char*)memchr(q, '>', (size_t)(s->t.end - q));
        if (q == NULL) {
            break;
        }
        if (memcmp(q - (n - 1u), mark, n) == 0) {
            return q - (n - 1u);
        }
        ++q;
    }
    return NULL;
}

/* ------------------------------------------------------------------ *
 * What is kept
 * ------------------------------------------------------------------ */

/* The number of the reference whose "&#" p is past: past its ';', or NULL. 0x80 to 0x9F
   are other characters to a browser than the numbers say, and are none here. */
static const char* html_number(const char* p, const char* end, cf_u32* cp) {
    const cf_bool hex =
        ((p < end) && ((*p == 'x') || (*p == 'X'))) ? CF_TRUE : CF_FALSE;
    const char* digits;
    cf_u32      v = 0u;

    p += hex ? 1 : 0;
    digits = p;
    while (p < end) {
        const int d = cf_text_hex_value((int)(unsigned char)*p);

        if ((d < 0) || (!hex && (d > 9))) {
            break;
        }
        v = (v > 0x10FFFFu) ? v : ((v * (hex ? 16u : 10u)) + (cf_u32)d);
        ++p;
    }
    if ((p >= end) || (*p != ';') || (p == digits) || (v == 0u) || (v > 0x10FFFFu) ||
        ((v >= 0xD800u) && (v <= 0xDFFFu)) || ((v >= 0x80u) && (v <= 0x9Fu))) {
        return NULL;
    }
    *cp = v;
    return &p[1];
}

/* The reference at p, an '&': its character in out, *n bytes, and how long it is; 0
   where what stands there stays as it is. */
static size_t html_ref(const char* p, const char* end, char* out, size_t* n) {
    static const struct {
        const char* name;
        size_t      n;
        char        is;
    } refs[]          = {{"&amp;", 5u, '&'},
                         {"&lt;", 4u, '<'},
                         {"&gt;", 4u, '>'},
                         {"&quot;", 6u, '"'},
                         {"&apos;", 6u, '\''}};
    const size_t left = (size_t)(end - p);
    size_t       i;

    if ((left > 2u) && (p[1] == '#')) {
        cf_u32            cp   = 0u;
        const char* const past = html_number(&p[2], end, &cp);

        if (past == NULL) {
            return 0u;
        }
        out[0] = (char)cp;
        *n     = (cp < 0x80u) ? 1u : cf_text_utf8_encode(cp, out);
        return (size_t)(past - p);
    }
    for (i = 0u; i < (sizeof refs / sizeof refs[0]); ++i) {
        if ((left >= refs[i].n) && (memcmp(p, refs[i].name, refs[i].n) == 0)) {
            out[0] = refs[i].is;
            *n     = 1u;
            return refs[i].n;
        }
    }
    return 0u;
}

/* An attribute's value without its references: where it lies, when it has none. */
static cf_bool html_text(html_scan* s, html_str* v) {
    const char* const end = v->p + v->n;
    const char*       p   = (const char*)memchr(v->p, '&', v->n);
    char*             to;
    size_t            n;

    if (p == NULL) {
        return CF_TRUE;
    }
    to = (char*)s->out->reserve_work(s->out->ctx, v->n); /* none is shorter than its
                                                            character */
    if (to == NULL) {
        return html_no_room(s);
    }
    n = (size_t)(p - v->p);
    (void)memcpy(to, v->p, n);
    while (p < end) {
        char         c[4];
        size_t       k   = 0u;
        const size_t ref = (*p == '&') ? html_ref(p, end, c, &k) : 0u;

        if (ref != 0u) {
            (void)memcpy(&to[n], c, k);
            p += ref;
        } else {
            const char* const next =
                (const char*)memchr(&p[1], '&', (size_t)(end - p) - 1u);

            k = (size_t)(((next != NULL) ? next : end) - p);
            (void)memcpy(&to[n], p, k);
            p += k;
        }
        n += k;
    }
    v->p = to;
    v->n = n;
    return CF_TRUE;
}

/* One more item, whose text starts at `text`. */
static cf_bool html_add(html_scan* s, html_kind kind, const html_str* key,
                        const html_str* text, const char* at) {
    html_item* it;

    if (s->n == s->cap) {
        const size_t     cap = (s->cap != 0u) ? (s->cap * 2u) : 16u;
        html_item* const more =
            (html_item*)s->out->reserve_work(s->out->ctx, cap * sizeof *more);

        if (more == NULL) {
            return html_no_room(s);
        }
        if (s->n != 0u) {
            (void)memcpy(more, s->items, s->n * sizeof *more);
        }
        s->items = more;
        s->cap   = cap;
    }
    html_line(s, at);
    it       = &s->items[s->n];
    it->kind = kind;
    it->key  = *key;
    it->text = *text;
    it->at   = at;
    it->tr   = s->t.tr;
    if (key->n > cf_sink_key_limit(s->out)) {
        return html_fail(s, at, CF_REASON_TOO_LONG,
                         (kind == HTML_VALUE) ? "the name of a meta is too long"
                                              : "the id of a script is too long");
    }
    ++s->n;
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * Tags
 * ------------------------------------------------------------------ */

/* The attribute that is wanted under this name, when the tag has not had it: the first
   of two is the one a browser takes. */
static html_str* html_wanted(html_attrs* a, const char* p, size_t n) {
    html_str* v = NULL;

    switch (n) {
    case 2u:
        v = html_is(p, n, "id") ? &a->id : NULL;
        break;
    case 4u:
        v = html_is(p, n, "type") ? &a->type
                                  : (html_is(p, n, "name") ? &a->name : NULL);
        break;
    case 7u:
        v = html_is(p, n, "content") ? &a->content
                                     : (html_is(p, n, "charset") ? &a->charset : NULL);
        break;
    case 10u:
        v = html_is(p, n, "http-equiv") ? &a->equiv : NULL;
        break;
    default:
        break;
    }
    return ((v != NULL) && (v->p == NULL)) ? v : NULL;
}

/* The value behind an attribute's '=': the cursor past it, or at the page's end. */
static html_str html_value(html_scan* s) {
    const char* const end = s->t.end;
    html_str          v;

    while ((s->p < end) && html_blank(*s->p)) {
        ++s->p;
    }
    v.p = s->p;
    v.n = 0u;
    if ((s->p < end) && ((*s->p == '"') || (*s->p == '\''))) {
        const char* const q =
            (const char*)memchr(&s->p[1], *s->p, (size_t)(end - s->p) - 1u);

        ++v.p;
        v.n  = (size_t)(((q != NULL) ? q : end) - v.p);
        s->p = (q != NULL) ? &q[1] : end;
    } else {
        while ((s->p < end) && !html_blank(*s->p) && (*s->p != '>')) {
            ++s->p;
        }
        v.n = (size_t)(s->p - v.p);
    }
    return v;
}

/* Past the '>' of the tag that began at `tag`, the cursor behind its name. */
static cf_bool html_attributes(html_scan* s, const char* tag, html_attrs* a) {
    const char* const end = s->t.end;

    while (s->p < end) {
        const char* name;
        html_str*   to;
        size_t      n;

        if (*s->p == '>') {
            ++s->p;
            return CF_TRUE;
        }
        if (html_blank(*s->p) || (*s->p == '/')) {
            ++s->p;
            continue;
        }
        name = s->p;
        do { /* a '=' that a name begins with is part of it */
            ++s->p;
        } while ((s->p < end) && !html_blank(*s->p) && (*s->p != '/') &&
                 (*s->p != '>') && (*s->p != '='));
        n = (size_t)(s->p - name);
        while ((s->p < end) && html_blank(*s->p)) {
            ++s->p;
        }
        to = (a != NULL) ? html_wanted(a, name, n) : NULL;
        if ((s->p < end) && (*s->p == '=')) {
            html_str v;

            ++s->p;
            v = html_value(s);
            if (to != NULL) {
                *to = v;
            }
        } else if (to != NULL) {
            to->p = name; /* there, and empty */
            to->n = 0u;
        } else {
            /* one that nobody asks for */
        }
    }
    return html_fail(s, tag, CF_REASON_TRUNCATED, "the page ends inside a tag");
}

/* To the end tag of the element `word`, whose content is text: a '<' that is no such
   tag is text too. NULL when the page has none. */
static const char* html_raw_end(const html_scan* s, const char* p, const char* word,
                                size_t n) {
    while (p < s->t.end) {
        const char* const lt = (const char*)memchr(p, '<', (size_t)(s->t.end - p));

        if (lt == NULL) {
            break;
        }
        p += (size_t)(lt - p) + 1u;
        if ((p < s->t.end) && (*p == '/') && html_named(s, &p[1], word, n)) {
            return lt;
        }
    }
    return NULL;
}

/* The same for a script, in which "<!--" and a "<script" behind it make the next end
   tag text, until "-->" (the double escaped state of the HTML standard). */
static const char* html_script_end(const html_scan* s, const char* p) {
    const char* const end    = s->t.end;
    cf_bool           nested = CF_FALSE;
    const char*       shut   = NULL; /* the "-->" of the comment p is in */

    while (p < end) {
        const char* const lt = (const char*)memchr(p, '<', (size_t)(end - p));
        size_t            past; /* the '<', from p: p is moved and not set to it */

        if (lt == NULL) {
            break;
        }
        past = (size_t)(lt - p) + 1u;
        if ((shut != NULL) && (lt > shut)) {
            shut   = NULL;
            nested = CF_FALSE;
        }
        p += past;
        if ((p < end) && (*p == '/') && html_named(s, &p[1], "script", 6u)) {
            if (!nested) {
                return lt;
            }
            nested = CF_FALSE;
        } else if ((shut != NULL) && html_named(s, p, "script", 6u)) {
            nested = CF_TRUE;
        } else if ((shut == NULL) && ((end - p) >= 3) && (memcmp(p, "!--", 3u) == 0)) {
            shut = html_find_end(s, &p[1], "-->", 3u);
            shut = (shut != NULL) ? shut : end;
        } else {
            /* text */
        }
    }
    return NULL;
}

/* Whether a character set's name is UTF-8's. */
static cf_bool html_utf8(const char* p, size_t n) {
    while ((n != 0u) && html_blank(*p)) {
        ++p;
        --n;
    }
    while ((n != 0u) && html_blank(p[n - 1u])) {
        --n;
    }
    return (html_is(p, n, "utf-8") || html_is(p, n, "utf8")) ? CF_TRUE : CF_FALSE;
}

/* The character set that a content type names. */
static html_str html_charset(const html_str* type) {
    html_str v = {NULL, 0u};
    size_t   i;

    for (i = 0u; (i + 7u) < type->n; ++i) {
        if (html_is(&type->p[i], 7u, "charset")) {
            size_t k = i + 7u;

            while ((k < type->n) && html_blank(type->p[k])) {
                ++k;
            }
            if ((k < type->n) && (type->p[k] == '=')) {
                ++k;
                while ((k < type->n) && (html_blank(type->p[k]) ||
                                         (type->p[k] == '"') || (type->p[k] == '\''))) {
                    ++k;
                }
                v.p = &type->p[k];
                while (((k + v.n) < type->n) && (v.p[v.n] != ';') &&
                       (v.p[v.n] != '"') && (v.p[v.n] != '\'')) {
                    ++v.n;
                }
                break;
            }
        }
    }
    return v;
}

static cf_bool html_meta(html_scan* s, const char* tag, html_attrs* a) {
    html_str set = a->charset;

    if ((set.p == NULL) && (a->equiv.p != NULL) && (a->content.p != NULL) &&
        html_is(a->equiv.p, a->equiv.n, "content-type")) {
        set = html_charset(&a->content);
    }
    if ((set.p != NULL) && !html_utf8(set.p, set.n)) {
        return html_fail(s, set.p, CF_REASON_ENCODING,
                         "the page names a character set that is not UTF-8");
    }
    if ((a->name.n == 0u) || (a->content.p == NULL)) {
        return CF_TRUE;
    }
    html_line(s, tag);
    if (!html_text(s, &a->name) || !html_text(s, &a->content)) {
        return CF_FALSE;
    }
    ++s->metas;
    return html_add(s, HTML_VALUE, &a->name, &a->content, tag);
}

/* The script whose start tag, at `tag`, the cursor is past. */
static cf_bool html_script(html_scan* s, const char* tag, html_attrs* a) {
    const char* const end = html_script_end(s, s->p);
    html_str          text;
    size_t            n = 0u;

    if (end == NULL) {
        return html_fail(s, tag, CF_REASON_TRUNCATED, "the page ends inside a script");
    }
    text.p = s->p;
    text.n = (size_t)(end - s->p);
    s->p   = end;
    while ((a->type.n != 0u) && html_blank(*a->type.p)) {
        ++a->type.p;
        --a->type.n;
    }
    while ((n < a->type.n) && (a->type.p[n] != ';') && !html_blank(a->type.p[n])) {
        ++n;
    }
    if ((a->type.p == NULL) || !html_is(a->type.p, n, "application/json")) {
        return CF_TRUE; /* a program, or another's data */
    }
    if (a->id.n == 0u) {
        a->id.n = 0u;
        a->id.p = NULL;
    } else if (!html_text(s, &a->id)) {
        return CF_FALSE;
    } else {
        /* its key */
    }
    return html_add(s, (a->id.p == NULL) ? HTML_TOP : HTML_SCRIPT, &a->id, &text,
                    text.p);
}

/* The start tag at `tag`, the cursor at its name. */
static cf_bool html_element(html_scan* s, const char* tag) {
    static const struct {
        const char* name;
        size_t      n;
    } raw[] = {{"style", 5u},  {"title", 5u},   {"textarea", 8u}, {"xmp", 3u},
               {"iframe", 6u}, {"noembed", 7u}, {"noframes", 8u}};
    const char* const name = s->p;
    html_attrs        a;
    size_t            n;
    size_t            i;

    while ((s->p < s->t.end) && !html_blank(*s->p) && (*s->p != '/') &&
           (*s->p != '>')) {
        ++s->p;
    }
    n = (size_t)(s->p - name);
    if ((n == 6u) && html_is(name, n, "script")) {
        (void)memset(&a, 0, sizeof a);
        return (html_attributes(s, tag, &a) && html_script(s, tag, &a)) ? CF_TRUE
                                                                        : CF_FALSE;
    }
    if ((n == 4u) && html_is(name, n, "meta")) {
        (void)memset(&a, 0, sizeof a);
        return (html_attributes(s, tag, &a) && html_meta(s, tag, &a)) ? CF_TRUE
                                                                      : CF_FALSE;
    }
    if (!html_attributes(s, tag, NULL)) {
        return CF_FALSE;
    }
    for (i = 0u; (n >= 3u) && (i < (sizeof raw / sizeof raw[0])); ++i) {
        if ((n == raw[i].n) && html_is(name, n, raw[i].name)) {
            const char* const end = html_raw_end(s, s->p, raw[i].name, n);

            if (end == NULL) {
                return html_fail(s, tag, CF_REASON_TRUNCATED,
                                 "the page ends inside an element of text");
            }
            s->p = end;
            break;
        }
    }
    return CF_TRUE;
}

/* The comment at `at`, "<!--": "-->" ends it, "--!>" too, and so does a '>' at once. */
static cf_bool html_comment(html_scan* s, const char* at) {
    const char* const p   = &at[4];
    const char* const end = s->t.end;
    const char*       a;
    const char*       b;

    if ((p < end) && (*p == '>')) {
        s->p = &p[1];
        return CF_TRUE;
    }
    a = html_find_end(s, &at[2], "-->", 3u);
    b = (a != NULL) ? a : end;
    /* "--!>" is rare: looked for in what the comment holds only. */
    while ((b != NULL) && (p < b)) {
        const char* q = (const char*)memchr(p, '!', (size_t)(b - p));

        while ((q != NULL) && !(((q - p) >= 2) && ((end - q) >= 2) &&
                                (memcmp(q - 2, "--!>", 4u) == 0))) {
            ++q;
            q = (q < b) ? (const char*)memchr(q, '!', (size_t)(b - q)) : NULL;
        }
        if (q != NULL) {
            s->p = &q[2];
            return CF_TRUE;
        }
        break;
    }
    if (a == NULL) {
        return html_fail(s, at, CF_REASON_TRUNCATED, "the page ends inside a comment");
    }
    s->p = &a[3];
    return CF_TRUE;
}

/* The page, from one '<' to the next. */
static cf_bool html_page(html_scan* s) {
    const char* const end = s->t.end;

    for (;;) {
        const char* const lt =
            (s->p < end) ? (const char*)memchr(s->p, '<', (size_t)(end - s->p)) : NULL;
        cf_bool ok = CF_TRUE;

        if ((lt == NULL) || (&lt[1] >= end)) {
            return CF_TRUE;
        }
        s->p = &lt[1];
        if (html_letter(*s->p)) {
            ok = html_element(s, lt);
        } else if ((*s->p == '/') && (&s->p[1] < end) && html_letter(s->p[1])) {
            ok = html_attributes(s, lt, NULL);
        } else if (((end - lt) >= 4) && (memcmp(lt, "<!--", 4u) == 0)) {
            ok = html_comment(s, lt);
        } else if ((*s->p == '!') || (*s->p == '?') || (*s->p == '/')) {
            /* A doctype, or what a browser takes for a comment. */
            const char* const gt = (const char*)memchr(s->p, '>', (size_t)(end - s->p));

            if (gt == NULL) {
                return html_fail(s, lt, CF_REASON_TRUNCATED,
                                 "the page ends inside a tag");
            }
            s->p = &gt[1];
        } else {
            /* text */
        }
        if (!ok) {
            return CF_FALSE;
        }
    }
}

/* ------------------------------------------------------------------ *
 * One value a key
 * ------------------------------------------------------------------ */

static cf_bool html_twice(html_scan* s, const cf_text_track* tr, const char* at) {
    return html_fail_at(s, tr, at, CF_REASON_DUPLICATE_KEY,
                        "the page has another value for this key");
}

/* The place in s->seen of the item with this key, or the free one for it. */
static size_t html_slot(const html_scan* s, html_kind kind, const char* key, size_t n) {
    size_t h = (cf_text_hash(s->seed, key, n) + (size_t)kind) & (s->room - 1u);

    while (s->seen[h] != 0u) {
        const html_item* const was = &s->items[s->seen[h] - 1u];

        if ((was->kind == kind) && (was->key.n == n) &&
            (memcmp(was->key.p, key, n) == 0)) {
            break;
        }
        h = (h + 1u) & (s->room - 1u);
    }
    return h;
}

/* The page's keys, each once: `first` is the place of the first meta. */
static cf_bool html_keys(html_scan* s) {
    const html_item* meta = NULL;
    const html_item* same = NULL; /* the script called "meta" */
    size_t           i;

    s->room = 8u;
    while ((s->room / 2u) < s->n) {
        s->room *= 2u;
    }
    s->seen = (cf_u32*)s->out->reserve_work(s->out->ctx, s->room * sizeof *s->seen);
    if (s->seen == NULL) {
        return html_no_room(s);
    }
    (void)memset(s->seen, 0, s->room * sizeof *s->seen);
    s->seed = cf_text_seed(s);
    for (i = 0u; i < s->n; ++i) {
        const html_item* const it = &s->items[i];

        if (it->kind == HTML_TOP) {
            if (s->top != NULL) {
                return html_fail_at(s, &it->tr, it->at, CF_REASON_DUPLICATE_KEY,
                                    "a second JSON script without an id");
            }
            s->top = it;
        } else {
            const size_t h = html_slot(s, it->kind, it->key.p, it->key.n);

            if (s->seen[h] != 0u) {
                return html_twice(s, &it->tr, it->at);
            }
            s->seen[h] = (cf_u32)(i + 1u);
            if (it->kind == HTML_VALUE) {
                meta = (meta != NULL) ? meta : it;
            } else if ((it->key.n == HTML_META_N) &&
                       (memcmp(it->key.p, HTML_META, HTML_META_N) == 0)) {
                same = it;
            } else {
                /* another script */
            }
            if ((meta != NULL) && (same != NULL)) {
                return html_twice(s, &it->tr, it->at);
            }
        }
    }
    return CF_TRUE;
}

/* Whether the script without an id may have a member of this name: not one that another
   script or the metas have. The later of the two in the page is refused. */
static cf_bool html_member_ok(void* ctx, const char* name, size_t n, const cfi_text* t,
                              const char* at) {
    html_scan* const s = (html_scan*)ctx;
    const html_item* was;

    if ((s->metas != 0u) && (n == HTML_META_N) && (memcmp(name, HTML_META, n) == 0)) {
        for (was = s->items; was->kind != HTML_VALUE; ++was) {
        }
    } else {
        const size_t h = html_slot(s, HTML_SCRIPT, name, n);

        if (s->seen[h] == 0u) {
            return CF_TRUE;
        }
        was = &s->items[s->seen[h] - 1u];
    }
    return (was->at > at) ? html_twice(s, &was->tr, was->at)
                          : html_twice(s, &t->tr, at);
}

/* ------------------------------------------------------------------ *
 * The document
 * ------------------------------------------------------------------ */

static cf_bool html_refused(html_scan* s, const html_item* it) {
    return html_fail_at(s, &it->tr, it->at, CF_REASON_KEY, "key is not valid");
}

static cf_bool html_json(html_scan* s, const html_item* it) {
    cfi_text t = s->t;

    t.p    = it->text.p;
    t.end  = it->text.p + it->text.n;
    t.soft = t.end;
    t.tr   = it->tr;
    return cfi_json_part(&t, s->file, s->out, it->key.p, it->key.n,
                         (it->kind == HTML_TOP) ? html_member_ok : NULL, s, s->err);
}

static cf_bool html_give(html_scan* s) {
    const cf_doc_sink* const out = s->out;
    size_t                   i;

    if (!out->begin_table(out->ctx, NULL, 0)) {
        return html_fail(s, s->t.end, CF_REASON_STORAGE, "sink refused");
    }
    if ((s->top != NULL) && !html_json(s, s->top)) {
        return CF_FALSE;
    }
    for (i = 0u; i < s->n; ++i) {
        if ((s->items[i].kind == HTML_SCRIPT) && !html_json(s, &s->items[i])) {
            return CF_FALSE;
        }
    }
    if (s->metas != 0u) {
        if (!out->begin_table(out->ctx, HTML_META, HTML_META_N)) {
            return html_fail(s, s->t.end, CF_REASON_STORAGE, "sink refused");
        }
        for (i = 0u; i < s->n; ++i) {
            const html_item* const it = &s->items[i];

            if (it->kind == HTML_VALUE) {
                cf_value v;
                cf_loc   at;

                at.file = s->file;
                at.line = it->tr.line;
                at.col  = cf_text_track_col(&it->tr, it->at);
                cf_value_text(&v, it->text.p, it->text.n);
                if (!out->scalar(out->ctx, it->key.p, it->key.n, &v, CF_TRUE, &at)) {
                    return html_refused(s, it);
                }
            }
        }
        if (!out->end(out->ctx)) {
            return html_fail(s, s->t.end, CF_REASON_STORAGE, "sink refused");
        }
    }
    return out->end(out->ctx)
               ? CF_TRUE
               : html_fail(s, s->t.end, CF_REASON_STORAGE, "sink refused");
}

static cf_bool html_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    html_scan s;

    (void)memset(&s, 0, sizeof s);
    cfi_text_open(&s.t, in);
    s.p       = s.t.p;
    s.counted = s.t.p;
    s.file    = (in->name != NULL) ? in->name : "<html>";
    s.out     = out;
    s.err     = err;
    if (!cfi_doc_sink_has_work(out)) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, s.file,
                            "this sink has no room for what the page carries; give it "
                            "reserve_work");
    }
    return (html_page(&s) && html_keys(&s) && html_give(&s)) ? CF_TRUE : CF_FALSE;
}

const cf_codec cf_codec_html = {sizeof(cf_codec),
                                "html",
                                ".html;.htm",
                                CF_CODEC_READ | CF_CODEC_TYPED | CF_CODEC_ARRAYS,
                                html_decode,
                                NULL,
                                0u,
                                NULL,
                                NULL,
                                NULL,
                                NULL};

#endif /* CF_WITH_HTML */
