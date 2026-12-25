/*
 * docedit.c - a document changed in its own bytes (wave 6, F-3a, D-129,
 * D-130): what a change may be, the splice, the formats with no layout
 * written again, and the check that reads the result back. C89.
 *
 * The check walks the document before and after side by side: both are in
 * document order, and a change moves nothing, so one pass over the two is
 * enough, and a member that changed its place is seen as well.
 */

#include "configforge/cf_docedit.h"
#include "configforge/cf_docedit_engine.h"
#include "configforge/cf_yamlparse.h"
#include "docedit_internal.h"
#include "tlv_internal.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_dom.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

const cf_doc_editor* cfi_doc_editor(const char* format) {
    /* A format's `apply`, by the name of its codec. */
    static const cf_doc_editor doc_editors[] = {
#if CF_WITH_JSON && CF_WITH_DOCEDIT
        {"json", cfi_json_edit, CF_FALSE},
        {"json5", cfi_json_edit, CF_FALSE},
#endif
#if CF_WITH_INI && CF_WITH_DOCEDIT
        {"ini", cfi_ini_edit, CF_TRUE},
#endif
#if CF_WITH_TOML && CF_WITH_DOCEDIT
        {"toml", cfi_toml_edit, CF_TRUE},
#endif
#if CF_WITH_PROPERTIES && CF_WITH_DOCEDIT
        {"properties", cfi_properties_edit, CF_FALSE},
#endif
#if CF_WITH_YAML && CF_WITH_DOCEDIT && !CF_YAML_LIBYAML && !CF_YAML_LIBFYAML
        {"yaml", cfi_yaml_edit, CF_FALSE},
#endif
        {NULL, NULL, CF_FALSE}};
    const cf_doc_editor* e = doc_editors;

    while ((e->format != NULL) && (strcmp(e->format, format) != 0)) {
        ++e;
    }
    return (e->format != NULL) ? e : NULL;
}

const cf_doc_editor* cfi_doc_editor_for(const cf_codec* codec) {
#if CF_WITH_TLV && CF_WITH_DOCEDIT
    static const cf_doc_editor tlv = {"tlv", cfi_tlv_edit, CF_FALSE};

    const cf_tlv_layout* l = cfi_tlv_layout_of(codec);
    cfi_tlv_more         more;

    if (l != NULL) {
        /* It writes a tag of a number, a length and a value, whole bytes each (D-147).
         */
        cfi_tlv_more_of(l, &more);
        return (more.any || (l->kind == CF_TLV_KLV)) ? NULL : &tlv;
    }
#endif
    return (cf_codec_by_name(codec->name) == codec) ? cfi_doc_editor(codec->name)
                                                    : NULL;
}

#if CF_WITH_DOCEDIT

size_t cfi_doc_find(const cf_doc_pos* pos, size_t npos, const char* key) {
    const size_t len = strlen(key);
    size_t       i;

    for (i = 1u; i < npos; ++i) {
        if (pos[i].kind == CF_DOM_SCALAR && pos[i].plen == len &&
            memcmp(pos[i].path, key, len) == 0) {
            return i;
        }
    }
    return 0u;
}

size_t cfi_doc_home(const cf_doc_pos* pos, size_t npos, const char* key,
                    const char** rest) {
    const size_t len  = strlen(key);
    size_t       home = 0u;
    size_t       i;

    for (i = 1u; i < npos; ++i) {
        if (pos[i].kind == CF_DOM_TABLE && pos[i].plen >= pos[home].plen &&
            pos[i].plen < len && key[pos[i].plen] == '.' &&
            memcmp(pos[i].path, key, pos[i].plen) == 0) {
            home = i;
        }
    }
    *rest = key + ((home != 0u) ? (pos[home].plen + 1u) : 0u);
    return home;
}

cf_bool cfi_doc_splice(cf_doc_text* t, size_t from, size_t to, const char* bytes,
                       size_t n) {
    size_t kept;

    if (from > to || to > t->n) {
        t->failed = CF_TRUE;
        return CF_FALSE;
    }
    kept = t->n - (to - from);
    if (n >= (size_t)-1 - kept) {
        t->failed = CF_TRUE;
        return CF_FALSE;
    }
    if ((kept + n) >= t->cap) {
        size_t cap = kept + n + 1u;
        char*  p;

        cap += cap / 2u;
        p = (cap > (kept + n)) ? (char*)cf_arena_alloc(t->ar, cap) : NULL;
        if (p == NULL) {
            t->failed = CF_TRUE;
            return CF_FALSE;
        }
        if (t->n > 0u) {
            (void)memcpy(p, t->p, t->n);
        }
        t->p   = p;
        t->cap = cap;
    }
    if (to < t->n) {
        (void)memmove(t->p + from + n, t->p + to, t->n - to);
    }
    if (n > 0u) {
        (void)memcpy(t->p + from, bytes, n);
    }
    t->n       = kept + n;
    t->p[t->n] = '\0';
    return CF_TRUE;
}

cf_bool cfi_doc_write(cf_doc_text* t, size_t from, size_t to,
                      void (*writer)(cf_sink* s, const void* what), const void* what) {
    cf_sink s;
    char*   buf;

    cf_sink_init(&s, NULL, 0u);
    writer(&s, what);
    buf = (char*)cf_arena_alloc(t->ar, s.len + 1u);
    if (buf == NULL) {
        t->failed = CF_TRUE;
        return CF_FALSE;
    }
    cf_sink_init(&s, buf, s.len + 1u);
    writer(&s, what);
    return cfi_doc_splice(t, from, to, buf, s.len);
}

const char* cfi_doc_newline(const cf_doc_text* t) {
    size_t i = 0u;

    while (i < t->n && t->p[i] != '\n' && t->p[i] != '\r') {
        ++i;
    }
    if (i < t->n && t->p[i] == '\r') {
        return ((i + 1u) < t->n && t->p[i + 1u] == '\n') ? "\r\n" : "\r";
    }
    return "\n";
}

/* ------------------------------------------------------------------ *
 * Lines, and members with commas between them, for the editors
 * ------------------------------------------------------------------ */

static cf_bool doc_blank(char c) {
    return (c == ' ' || c == '\t') ? CF_TRUE : CF_FALSE;
}

static cf_bool doc_break(char c) {
    return (c == '\n' || c == '\r') ? CF_TRUE : CF_FALSE;
}

/* Where the line `at` is in starts. */
size_t cfi_doc_line(const cf_doc_text* t, size_t at) {
    size_t line = at;

    while (line > 0u && !doc_break(t->p[line - 1u])) {
        --line;
    }
    return line;
}

/* Whether only blanks are before `at` on its line, and a line is before it. */
cf_bool cfi_doc_own_line(const cf_doc_text* t, size_t at) {
    size_t i = at;

    while (i > 0u && doc_blank(t->p[i - 1u])) {
        --i;
    }
    return (i > 0u && doc_break(t->p[i - 1u])) ? CF_TRUE : CF_FALSE;
}

/* How many bytes the blanks at `at` are. */
size_t cfi_doc_blanks(const cf_doc_text* t, size_t at) {
    size_t n = 0u;

    while ((at + n) < t->n && doc_blank(t->p[at + n])) {
        ++n;
    }
    return n;
}

/* How long the line break at `at` is, 0 for none. */
size_t cfi_doc_break(const cf_doc_text* t, size_t at) {
    if (at >= t->n || !doc_break(t->p[at])) {
        return 0u;
    }
    return (t->p[at] == '\r' && (at + 1u) < t->n && t->p[at + 1u] == '\n') ? 2u : 1u;
}

/* Past the blanks and the comments that end on `at`'s line; a comment that
   goes on past it is not that line's. */
size_t cfi_doc_tail(const cf_doc_text* t, size_t at, char comment) {
    size_t end = at;

    for (;;) {
        size_t i = end + cfi_doc_blanks(t, end);

        if (i >= t->n || t->p[i] != comment || (comment == '/' && (i + 1u) >= t->n)) {
            return end;
        }
        if (comment == '#' || t->p[i + 1u] == '/') {
            while (i < t->n && !doc_break(t->p[i])) {
                ++i;
            }
            return i;
        }
        i += 2u;
        while ((i + 1u) < t->n && !(t->p[i] == '*' && t->p[i + 1u] == '/')) {
            if (doc_break(t->p[i])) {
                return end;
            }
            ++i;
        }
        end = (i + 2u <= t->n) ? (i + 2u) : t->n;
    }
}

/* Where a value before every header goes in a document that has none yet:
   above the first header, and above the comment on it when a blank line is
   between that comment and what is before it. */
size_t cfi_doc_top(const cf_doc_text* t, size_t header) {
    size_t at = header;

    while (at > 0u) {
        size_t start = at - 1u;
        size_t i;

        while (start > 0u && t->p[start - 1u] != '\n') {
            --start;
        }
        i = start;
        while (i < at && (doc_blank(t->p[i]) || t->p[i] == '\r')) {
            ++i;
        }
        if (t->p[i] == '\n') {
            return at;
        }
        at = start;
    }
    return header; /* the comment begins the file: it is the file's */
}

cf_bool cfi_doc_drop(cf_doc_text* t, const cf_doc_member* m, char comment) {
    const cf_bool last = (m->after == CF_DOC_NOWHERE) ? CF_TRUE : CF_FALSE;
    size_t        from = m->from;
    size_t        to   = last ? m->to : (m->after + 1u);
    const size_t  tail = cfi_doc_tail(t, to, comment);
    const size_t  rest = tail + cfi_doc_blanks(t, tail);

    if (cfi_doc_own_line(t, from) && (rest >= t->n || doc_break(t->p[rest]))) {
        /* Its lines, whole. */
        from = cfi_doc_line(t, from);
        to   = rest + cfi_doc_break(t, rest);
    } else if (!last) {
        to += cfi_doc_blanks(t, to);
        if (to > (m->after + 1u) && to < t->n && t->p[to] == '#') {
            --to; /* a '#' right after a bracket begins no comment in YAML */
        }
    } else if (m->before != CF_DOC_NOWHERE &&
               (m->before + 1u + cfi_doc_blanks(t, m->before + 1u)) == from) {
        return cfi_doc_splice(t, m->before, to, "", 0u);
    } else {
        /* The value alone, and its comma apart from it. */
    }
    if (!cfi_doc_splice(t, from, to, "", 0u)) {
        return CF_FALSE;
    }
    if (last && m->before != CF_DOC_NOWHERE) {
        return cfi_doc_splice(t, m->before, m->before + 1u, "", 0u);
    }
    if (m->before == CF_DOC_NOWHERE) {
        /* A table with nothing left in it but blanks is `{}`. */
        size_t i = m->open + 1u;

        while (i < t->n && (doc_blank(t->p[i]) || doc_break(t->p[i]))) {
            ++i;
        }
        if (i < t->n && t->p[i] == '}') {
            return cfi_doc_splice(t, m->open + 1u, i, "", 0u);
        }
    }
    return CF_TRUE;
}

/* The document read once: its tree, and its nodes in one list. */
typedef struct doc_view {
    cf_dom*     dom;
    cf_arena*   ar;
    cf_doc_pos* pos;
    size_t      n;
    size_t      cap;
} doc_view;

static void view_free(doc_view* v) {
    cf_dom_free(v->dom);
    cf_arena_free(v->ar);
    v->dom = NULL;
    v->ar  = NULL;
}

static cf_bool view_no_room(cf_error* err) {
    return cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room to edit the document");
}

/* The path of a member of pos[up]: its name, or its index in an array. */
static cf_bool view_path(doc_view* v, cf_doc_pos* e, size_t up) {
    const cf_doc_pos* in = &v->pos[up];
    char              digits[CF_VALUE_TEXT_MAX];
    size_t            nlen;
    const char*       name = cf_dom_name(e->node, &nlen);
    size_t            head = (up != 0u) ? (in->plen + 1u) : 0u;
    char*             p;

    if (in->kind == CF_DOM_ARRAY) {
        nlen = cf_fmt(digits, sizeof digits, "%zu", in->count);
        name = digits;
    }
    if (name == NULL || nlen >= ((size_t)-1 - head)) {
        return CF_FALSE;
    }
    p = (char*)cf_arena_alloc(v->ar, head + nlen + 1u);
    if (p == NULL) {
        return CF_FALSE;
    }
    if (up != 0u) {
        (void)memcpy(p, in->path, in->plen);
        p[in->plen] = '.';
    }
    if (nlen > 0u) {
        (void)memcpy(p + head, name, nlen);
    }
    p[head + nlen] = '\0';
    e->path        = p;
    e->plen        = head + nlen;
    return CF_TRUE;
}

static cf_bool view_add(doc_view* v, const cf_dom_node* node, size_t up) {
    cf_doc_pos* e;

    if (v->n == v->cap) {
        size_t      cap = (v->cap != 0u) ? (v->cap * 2u) : 32u;
        cf_doc_pos* p   = (cap < ((size_t)-1 / sizeof *p))
                              ? (cf_doc_pos*)cf_arena_alloc(v->ar, cap * sizeof *p)
                              : NULL;

        if (p == NULL) {
            return CF_FALSE;
        }
        if (v->n > 0u) {
            (void)memcpy(p, v->pos, v->n * sizeof *p);
        }
        v->pos = p;
        v->cap = cap;
    }
    e = &v->pos[v->n];
    (void)memset(e, 0, sizeof *e);
    e->node = node;
    e->kind = cf_dom_kind(node);
    e->up   = up;
    e->byte = CF_DOC_NOWHERE;
    if (v->n == 0u) {
        e->path = "";
    } else {
        if (!view_path(v, e, up)) {
            return CF_FALSE;
        }
        ++v->pos[up].count;
    }
    if (e->kind == CF_DOM_SCALAR) {
        (void)cf_dom_value(node, &e->value);
        e->textual = cfi_dom_textual(node);
    }
    ++v->n;
    return CF_TRUE;
}

/* The tree's nodes in document order. */
static cf_bool view_list(doc_view* v) {
    const cf_dom_node* node = cf_dom_root(v->dom);
    size_t             in   = 0u;

    if (!view_add(v, node, 0u)) {
        return CF_FALSE;
    }
    node = cf_dom_first(node);
    for (;;) {
        while (node == NULL) {
            if (in == 0u) {
                return CF_TRUE;
            }
            node = cf_dom_next(v->pos[in].node);
            in   = v->pos[in].up;
        }
        if (!view_add(v, node, in)) {
            return CF_FALSE;
        }
        if (cf_dom_kind(node) == CF_DOM_SCALAR) {
            node = cf_dom_next(node);
        } else {
            in   = v->n - 1u;
            node = cf_dom_first(node);
        }
    }
}

/* Where each line starts, the first after a byte order mark; `*n` of them. NULL
   without memory. */
static size_t* view_lines(cf_arena* ar, const cf_blob* in, size_t* n) {
    size_t* lines;
    size_t  met = 1u;
    size_t  i;

    for (i = 0u; i < in->n; ++i) {
        met += (in->p[i] == '\n') ? 1u : 0u;
    }
    lines = (size_t*)cf_arena_alloc(ar, met * sizeof *lines);
    if (lines != NULL) {
        lines[0] = cf_blob_skip_bom(in);
        *n       = 1u;
        for (i = 0u; i < in->n; ++i) {
            if (in->p[i] == '\n') {
                lines[(*n)++] = i + 1u;
            }
        }
    }
    return lines;
}

/* Each value's line and column as an offset. A reader counts lines by their
   line feeds and columns in bytes, both from 1 after a byte order mark. The
   values do not come in order: an alias has its anchor's place. */
static cf_bool view_bytes(doc_view* v, const cf_blob* in) {
    size_t        count = 0u;
    const size_t* lines = view_lines(v->ar, in, &count);
    size_t        i;

    if (lines == NULL) {
        return CF_FALSE;
    }
    for (i = 1u; i < v->n; ++i) {
        const cf_loc at = cf_dom_at(v->pos[i].node);

        if (v->pos[i].kind == CF_DOM_SCALAR && at.line != 0u && at.col != 0u &&
            at.line <= count &&
            ((size_t)at.col - 1u) <= (in->n - lines[at.line - 1u])) {
            v->pos[i].byte = lines[at.line - 1u] + ((size_t)at.col - 1u);
        }
    }
    return CF_TRUE;
}

static cf_bool view_read(doc_view* v, const cf_codec* codec, const cf_blob* in,
                         const cf_allocator* alloc, cf_error* err) {
    (void)memset(v, 0, sizeof *v);
    v->dom = cf_dom_read(codec, in, alloc, err);
    if (v->dom == NULL) {
        return CF_FALSE;
    }
    v->ar = cf_arena_new(alloc, 0);
    if (v->ar == NULL || !view_list(v)) {
        view_free(v);
        (void)view_no_room(err);
        return CF_FALSE;
    }
    if ((codec->caps & CF_CODEC_BINARY) == 0u && !view_bytes(v, in)) {
        view_free(v);
        (void)view_no_room(err);
        return CF_FALSE;
    }
    return CF_TRUE;
}

static cf_bool same_path(const cf_doc_pos* e, const char* key, size_t len) {
    return (e->plen == len && memcmp(e->path, key, len) == 0) ? CF_TRUE : CF_FALSE;
}

/* Whether `key` names something inside e's path. */
static cf_bool path_holds(const cf_doc_pos* e, const char* key, size_t len) {
    return (e->plen < len && key[e->plen] == '.' && memcmp(e->path, key, e->plen) == 0)
               ? CF_TRUE
               : CF_FALSE;
}

/* The codec being edited, with what its format can hold. */
typedef struct doc_format {
    const cf_codec*      codec;
    const cf_doc_editor* ed;
    unsigned             holds;
    cf_bool              known; /* the library knows what it holds */
} doc_format;

static cf_bool same_value(const cf_value* a, const cf_value* b) {
    if (a->type != b->type) {
        return CF_FALSE;
    }
    switch (a->type) {
    case CF_TYPE_BOOL:
        return ((a->u.b != CF_FALSE) == (b->u.b != CF_FALSE)) ? CF_TRUE : CF_FALSE;
    case CF_TYPE_INT:
        return (a->u.i == b->u.i) ? CF_TRUE : CF_FALSE;
#if CF_WITH_REAL
    case CF_TYPE_REAL:
        /* By its bits: -0.0 is not 0.0, and a NaN is itself. */
        return (cf_f64_bits(a->u.r) == cf_f64_bits(b->u.r)) ? CF_TRUE : CF_FALSE;
#endif
    case CF_TYPE_TEXT:
        return (a->u.t.n == b->u.t.n &&
                (a->u.t.n == 0u || memcmp(a->u.t.p, b->u.t.p, a->u.t.n) == 0))
                   ? CF_TRUE
                   : CF_FALSE;
#if !CF_WITH_REAL
    case CF_TYPE_REAL:
#endif
    case CF_TYPE_NULL:
    default:
        return CF_TRUE;
    }
}

/* Whether the format has the type; one that has not gives its text back. */
static cf_bool has_type(const doc_format* f, cf_type type) {
    unsigned bit = 0u;

    if (!f->known) {
        return ((f->codec->caps & CF_CODEC_TYPED) != 0u) ? CF_TRUE : CF_FALSE;
    }
    if (type == CF_TYPE_INT) {
        bit = CF_HOLDS_INT;
    } else if (type == CF_TYPE_BOOL) {
        bit = CF_HOLDS_BOOL;
    } else if (type == CF_TYPE_NULL) {
        bit = CF_HOLDS_NULL;
    } else if (type != CF_TYPE_TEXT) {
        bit = CF_HOLDS_REAL;
    } else {
        return CF_TRUE;
    }
    return ((f->holds & bit) != 0u) ? CF_TRUE : CF_FALSE;
}

/* Whether `got` is what `set` reads back as. */
static cf_bool set_as(const doc_format* f, const cf_value* set, const cf_value* got) {
    char   text[CF_VALUE_TEXT_MAX + 8];
    size_t n;

    if (same_value(set, got)) {
        return CF_TRUE;
    }
    if (got->type != CF_TYPE_TEXT || has_type(f, set->type)) {
        return CF_FALSE;
    }
    n = cf_value_to_text(set, text, sizeof text);
    return (got->u.t.n == n && memcmp(got->u.t.p, text, n) == 0) ? CF_TRUE : CF_FALSE;
}

/* What the document says of a change's key. */
typedef struct doc_place {
    size_t at;       /* the value, or 0 */
    size_t array;    /* an array that holds it, or 0 */
    size_t scalar;   /* a value it is inside, or 0 */
    size_t matching; /* how many nodes have the key itself */
} doc_place;

static void place_of(const doc_view* v, const char* key, doc_place* p) {
    const size_t len = strlen(key);
    size_t       i;

    (void)memset(p, 0, sizeof *p);
    for (i = 1u; i < v->n; ++i) {
        const cf_doc_pos* e = &v->pos[i];

        if (same_path(e, key, len)) {
            p->at = i;
            ++p->matching;
        } else if (path_holds(e, key, len)) {
            if (e->kind == CF_DOM_ARRAY) {
                p->array = i;
            } else if (e->kind == CF_DOM_SCALAR) {
                p->scalar = i;
            } else {
                /* A table: cfi_doc_home. */
            }
        }
    }
}

/* Whether the format can hold a value to set. */
static cf_bool value_fits(const doc_format* f, const cf_value* v, cf_error* err) {
    const char* name = f->codec->name;
    const char* what = NULL;

    if (v->type == CF_TYPE_NULL && f->known && (f->holds & CF_REFUSES_NULL) != 0u) {
        what = "a null";
    } else if (v->type == CF_TYPE_TEXT && v->u.t.n > 0u) {
        if (!cf_text_is_utf8(v->u.t.p, v->u.t.n)) {
            what = "a text that is not UTF-8";
        } else if (f->known && (f->holds & CF_HOLDS_LINE_BREAK) == 0u &&
                   memchr(v->u.t.p, '\n', v->u.t.n) != NULL) {
            what = "a text with a line break";
        } else if (f->known && (f->holds & CF_HOLDS_NUL) == 0u &&
                   memchr(v->u.t.p, 0, v->u.t.n) != NULL) {
            what = "a text with a NUL";
        } else {
            what = NULL;
        }
    } else {
        what = NULL;
    }
    if (what != NULL) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, name, "'%s' cannot hold %s",
                            name, what);
    }
    return CF_TRUE;
}

/* 1: make the change; 0: there is nothing to change; -1: refused. */
static int change_look(const doc_format* f, const doc_view* v, const cf_doc_change* ch,
                       doc_place* p, cf_error* err) {
    const char* key  = ch->key;
    const char* name = f->codec->name;

    if (key == NULL || key[0] == '\0') {
        (void)cf_error_set(err, CF_E_KEY, NULL, name, "a change needs a key");
        return -1;
    }
    place_of(v, key, p);
    if (p->matching > 1u) {
        (void)cf_error_set(err, CF_E_KEY, key, name,
                           "'%s' is in the document more than once", key);
        return -1;
    }
    if (p->matching == 1u && v->pos[p->at].kind != CF_DOM_SCALAR) {
        (void)cf_error_set(err, CF_E_KEY, key, name, "'%s' is %s, set its members", key,
                           (v->pos[p->at].kind == CF_DOM_TABLE) ? "a table"
                                                                : "an array");
        return -1;
    }
    if (p->array != 0u && (p->at == 0u || ch->op == CF_DOC_UNSET)) {
        (void)cf_error_set(err, CF_E_CAPABILITY, key, name,
                           "'%s' is in an array; an array's length is changed by "
                           "writing the array",
                           key);
        return -1;
    }
    if (ch->op == CF_DOC_UNSET) {
        return (p->at != 0u) ? 1 : 0;
    }
    if (p->at == 0u && p->scalar != 0u) {
        (void)cf_error_set(err, CF_E_KEY, key, name,
                           "'%s' is a value, and '%s' would be inside it",
                           v->pos[p->scalar].path, key);
        return -1;
    }
    if (!value_fits(f, &ch->value, err)) {
        return -1;
    }
    return (p->at != 0u && same_value(&v->pos[p->at].value, &ch->value)) ? 0 : 1;
}

/* ------------------------------------------------------------------ *
 * The check
 * ------------------------------------------------------------------ */

static cf_bool same_node(const cf_doc_pos* a, const cf_doc_pos* b) {
    size_t an;
    size_t bn;

    /* The name as well: `a.b` may be one name or two. */
    (void)cf_dom_name(a->node, &an);
    (void)cf_dom_name(b->node, &bn);
    return (a->kind == b->kind && an == bn && same_path(a, b->path, b->plen) &&
            (a->kind != CF_DOM_SCALAR ||
             (a->textual == b->textual && same_value(&a->value, &b->value))))
               ? CF_TRUE
               : CF_FALSE;
}

/* Whether `e`, which is not in the document before, is the change's own: the
   value it adds, or a table made to hold it. */
static cf_bool is_added(const doc_format* f, const doc_view* was, const cf_doc_pos* e,
                        const cf_doc_change* ch, cf_bool* seen) {
    const size_t len = strlen(ch->key);
    size_t       i;

    if (ch->op != CF_DOC_SET || *seen) {
        return CF_FALSE;
    }
    if (e->kind == CF_DOM_SCALAR) {
        *seen = (same_path(e, ch->key, len) && set_as(f, &ch->value, &e->value))
                    ? CF_TRUE
                    : CF_FALSE;
        return *seen;
    }
    if (e->kind != CF_DOM_TABLE || !path_holds(e, ch->key, len)) {
        return CF_FALSE;
    }
    for (i = 1u; i < was->n; ++i) {
        if (same_path(&was->pos[i], e->path, e->plen)) {
            return CF_FALSE; /* a second table of the name */
        }
    }
    return CF_TRUE;
}

static cf_bool would_change(const doc_format* f, const cf_doc_change* ch,
                            const cf_doc_pos* e, const char* how, cf_error* err) {
    return cf_error_set(err, CF_E_SOURCE, ch->key, f->codec->name,
                        "editing '%s' would change '%s' (%s); nothing was written",
                        ch->key, e->path, how);
}

/* The tables of a list by their paths: a slot holds an entry's index, or 0. */
typedef struct doc_index {
    const doc_view* v;
    size_t*         slot;
    size_t          cap; /* a power of two */
    size_t          seed;
} doc_index;

/* The slot of the table `e` is, or the free one where it would go. */
static size_t* index_slot(const doc_index* x, const cf_doc_pos* e) {
    size_t i = cf_text_hash(x->seed, e->path, e->plen) & (x->cap - 1u);

    while (x->slot[i] != 0u && !same_node(&x->v->pos[x->slot[i]], e)) {
        i = (i + 1u) & (x->cap - 1u);
    }
    return &x->slot[i];
}

static cf_bool index_make(doc_index* x, const doc_view* v) {
    size_t i;

    x->v    = v;
    x->cap  = 16u;
    x->seed = cf_text_seed(x);
    while ((x->cap / 2u) < v->n) {
        x->cap *= 2u;
    }
    x->slot = (x->cap < ((size_t)-1 / sizeof *x->slot))
                  ? (size_t*)cf_arena_alloc(v->ar, x->cap * sizeof *x->slot)
                  : NULL;
    if (x->slot == NULL) {
        return CF_FALSE;
    }
    (void)memset(x->slot, 0, x->cap * sizeof *x->slot);
    for (i = 1u; i < v->n; ++i) {
        if (v->pos[i].kind == CF_DOM_TABLE) {
            size_t* at = index_slot(x, &v->pos[i]);

            *at = (*at == 0u) ? i : *at;
        }
    }
    return CF_TRUE;
}

/* The tables of two lists, each held against the other: only those the change's
   value is in may be of one alone. A format whose table is in several places
   gives it several times, and where depends on what else is there. */
static cf_bool tables_check(const doc_format* f, const doc_view* was,
                            const doc_view* now, const cf_doc_change* ch,
                            cf_error* err) {
    const size_t len = strlen(ch->key);
    doc_index    old;
    doc_index    fresh;
    size_t       i;

    if (!index_make(&old, was) || !index_make(&fresh, now)) {
        return view_no_room(err);
    }
    for (i = 1u; i < was->n; ++i) {
        const cf_doc_pos* e = &was->pos[i];

        if (e->kind == CF_DOM_TABLE && *index_slot(&fresh, e) == 0u &&
            !(ch->op == CF_DOC_UNSET && path_holds(e, ch->key, len))) {
            return would_change(f, ch, e, "it is not there", err);
        }
    }
    for (i = 1u; i < now->n; ++i) {
        const cf_doc_pos* e = &now->pos[i];

        if (e->kind == CF_DOM_TABLE && *index_slot(&old, e) == 0u &&
            !(ch->op == CF_DOC_SET && path_holds(e, ch->key, len))) {
            return would_change(f, ch, e, "it was not there", err);
        }
    }
    return CF_TRUE;
}

/* The next entry from `i` that is held against the other list's by its place. */
static size_t next_placed(const doc_format* f, const doc_view* v, size_t from) {
    size_t i = from;

    while (f->ed != NULL && f->ed->again && i < v->n &&
           v->pos[i].kind == CF_DOM_TABLE) {
        ++i;
    }
    return i;
}

/* The document `now` is `was` with the change `ch`, of the value was[at] or
   of none, and nothing else. */
static cf_bool change_check(const doc_format* f, const doc_view* was,
                            const doc_view* now, const cf_doc_change* ch, size_t at,
                            cf_error* err) {
    const size_t len  = strlen(ch->key);
    cf_bool      seen = (at != 0u || ch->op == CF_DOC_UNSET) ? CF_TRUE : CF_FALSE;
    size_t       i    = next_placed(f, was, 1u);
    size_t       j    = next_placed(f, now, 1u);

    if (f->ed != NULL && f->ed->again && !tables_check(f, was, now, ch, err)) {
        return CF_FALSE;
    }
    while (i < was->n) {
        const cf_doc_pos* a    = &was->pos[i];
        const cf_doc_pos* b    = (j < now->n) ? &now->pos[j] : NULL;
        const cf_bool     same = (b != NULL && same_node(a, b)) ? CF_TRUE : CF_FALSE;

        if (ch->op == CF_DOC_UNSET && (i == at || (!same && a->kind == CF_DOM_TABLE &&
                                                   path_holds(a, ch->key, len)))) {
            /* The value, or a table it leaves empty: were it not, its other
               members would be missed. */
            i = next_placed(f, was, i + 1u);
        } else if (i == at) {
            if (b == NULL || b->kind != CF_DOM_SCALAR ||
                !same_path(b, a->path, a->plen) || !set_as(f, &ch->value, &b->value)) {
                return would_change(f, ch, a, "it does not read as the new value", err);
            }
            i = next_placed(f, was, i + 1u);
            j = next_placed(f, now, j + 1u);
        } else if (same) {
            i = next_placed(f, was, i + 1u);
            j = next_placed(f, now, j + 1u);
        } else if (b != NULL && is_added(f, was, b, ch, &seen)) {
            j = next_placed(f, now, j + 1u);
        } else {
            return would_change(f, ch, a, "it is not as it was", err);
        }
    }
    while (j < now->n) {
        if (!is_added(f, was, &now->pos[j], ch, &seen)) {
            return would_change(f, ch, &now->pos[j], "it was not there", err);
        }
        j = next_placed(f, now, j + 1u);
    }
    if (!seen) {
        return cf_error_set(err, CF_E_SOURCE, ch->key, f->codec->name,
                            "editing '%s' did not add it; nothing was written",
                            ch->key);
    }
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * A format with no layout, written again
 * ------------------------------------------------------------------ */

#if (CF_WITH_CBOR || CF_WITH_MSGPACK || CF_WITH_BSON || CF_WITH_UBJSON || CF_WITH_SMILE)

/* The tables of `rest`, but for its last name, and the value in them. */
static cf_bool put_added(const cf_doc_sink* s, const char* rest, const cf_value* v) {
    size_t      depth = 0u;
    const char* dot   = strchr(rest, '.');
    cf_bool     ok    = CF_TRUE;

    while (ok && dot != NULL) {
        ok   = s->begin_table(s->ctx, rest, (size_t)(dot - rest));
        rest = dot + 1;
        dot  = strchr(rest, '.');
        ++depth;
    }
    if (ok) {
        ok = s->scalar(s->ctx, rest, strlen(rest), v, CF_FALSE, NULL);
    }
    for (; ok && depth > 0u; --depth) {
        ok = s->end(s->ctx);
    }
    return ok;
}

/* The document's events with the change in them. */
static cf_bool put_events(const cf_doc_sink* s, const doc_view* v, const doc_place* p,
                          const cf_doc_change* ch) {
    const char*  rest;
    const size_t home = cfi_doc_home(v->pos, v->n, ch->key, &rest);
    size_t       in   = 0u;
    size_t       i    = 1u;
    cf_bool      ok   = s->begin_table(s->ctx, NULL, 0u);

    while (ok) {
        const cf_doc_pos* e = (i < v->n) ? &v->pos[i] : NULL;

        if (e == NULL || e->up != in) {
            if (p->at == 0u && in == home) {
                ok = put_added(s, rest, &ch->value);
            }
            ok = (ok && s->end(s->ctx)) ? CF_TRUE : CF_FALSE;
            if (in == 0u) {
                return ok;
            }
            in = v->pos[in].up;
        } else {
            size_t      n;
            const char* name = cf_dom_name(e->node, &n);

            if (e->kind != CF_DOM_SCALAR) {
                ok = (e->kind == CF_DOM_TABLE) ? s->begin_table(s->ctx, name, n)
                                               : s->begin_array(s->ctx, name, n);
                in = i;
            } else if (i != p->at) {
                ok = s->scalar(s->ctx, name, n, &e->value, e->textual, NULL);
            } else if (ch->op == CF_DOC_SET) {
                ok = s->scalar(s->ctx, name, n, &ch->value, CF_FALSE, NULL);
            } else {
                /* The value removed. */
            }
            ++i;
        }
    }
    return CF_FALSE;
}

static cf_bool rewrite_pass(const cf_codec* c, cf_sink* out, void* state,
                            const doc_view* v, const doc_place* p,
                            const cf_doc_change* ch) {
    cf_doc_sink sink;

    (void)memset(&sink, 0, sizeof sink);
    return (c->encoder(out, state, &sink) && put_events(&sink, v, p, ch)) ? CF_TRUE
                                                                          : CF_FALSE;
}

static cf_bool rewrite(const doc_format* f, cf_doc_text* t, const doc_view* v,
                       const doc_place* p, const cf_doc_change* ch, cf_error* err) {
    const cf_codec* c = f->codec;
    cf_sink         out;
    void*           state = cf_arena_calloc(v->ar, c->encoder_state_size + 1u);
    char*           buf;

    if (state == NULL) {
        return view_no_room(err);
    }
    cf_sink_init(&out, NULL, 0u);
    if (!rewrite_pass(c, &out, state, v, p, ch)) {
        return cf_error_set(err, CF_E_SOURCE, ch->key, c->name,
                            "the '%s' encoder refused the document", c->name);
    }
    buf = (char*)cf_arena_alloc(v->ar, out.len + 1u);
    if (buf == NULL) {
        return view_no_room(err);
    }
    cf_sink_init(&out, buf, out.len + 1u);
    if (!rewrite_pass(c, &out, state, v, p, ch)) {
        return cf_error_set(err, CF_E_SOURCE, ch->key, c->name,
                            "the '%s' encoder refused the document", c->name);
    }
    if (!cfi_doc_splice(t, 0u, t->n, buf, out.len)) {
        return view_no_room(err);
    }
    return CF_TRUE;
}

/* The codec that reads what is written again: the library's own CBOR,
   MessagePack or BSON, refusing what its writer would lose. CF_FALSE for another. */
static cf_bool rewritten(const cf_codec* c, cf_codec* own) {
    cf_bool (*decode)(const cf_blob*, const cf_doc_sink*, cf_error*) = NULL;

#if CF_WITH_CBOR
    if (c == cf_codec_by_name("cbor")) {
        decode = cfi_cbor_decode_writeback;
    }
#endif
#if CF_WITH_MSGPACK
    if (c == cf_codec_by_name("msgpack")) {
        decode = cfi_msgpack_decode_writeback;
    }
#endif
#if CF_WITH_BSON
    if (c == cf_codec_by_name("bson")) {
        decode = cfi_bson_decode_writeback;
    }
#endif
#if CF_WITH_UBJSON
    if (c == cf_codec_by_name("ubjson")) {
        decode = cfi_ubjson_decode_writeback;
    }
#endif
#if CF_WITH_SMILE
    if (c == cf_codec_by_name("smile")) {
        decode = cfi_smile_decode_writeback;
    }
#endif
    if (decode == NULL) {
        return CF_FALSE;
    }
    *own             = *c;
    own->decode      = decode;
    own->decode_self = NULL;
    return CF_TRUE;
}

#else

static cf_bool rewrite(const doc_format* f, cf_doc_text* t, const doc_view* v,
                       const doc_place* p, const cf_doc_change* ch, cf_error* err) {
    (void)f;
    (void)t;
    (void)v;
    (void)p;
    (void)ch;
    return view_no_room(err);
}

static cf_bool rewritten(const cf_codec* c, cf_codec* own) {
    (void)c;
    (void)own;
    return CF_FALSE;
}

#endif

/* One change made in `t`, and `v` read again from it. */
static cf_bool change_make(const doc_format* f, cf_doc_text* t, doc_view* v,
                           const char* name, const cf_doc_change* ch,
                           const cf_allocator* alloc, cf_error* err) {
    doc_place p;
    doc_view  now;
    cf_blob   in;
    cf_bool   ok;
    int       look = change_look(f, v, ch, &p, err);

    if (look <= 0) {
        return (look == 0) ? CF_TRUE : CF_FALSE;
    }
    if (f->ed == NULL) {
        ok = rewrite(f, t, v, &p, ch, err);
    } else {
        ok = f->ed->apply(t, v->pos, v->n, ch, err);
        if (ok && t->failed) {
            ok = view_no_room(err);
        }
    }
    if (!ok) {
        return CF_FALSE;
    }
    cf_blob_mem(&in, t->p, t->n, name);
    if (!view_read(&now, f->codec, &in, alloc, err)) {
        return CF_FALSE;
    }
    if (!change_check(f, v, &now, ch, p.at, err)) {
        view_free(&now);
        return CF_FALSE;
    }
    view_free(v);
    *v = now;
    return CF_TRUE;
}

/* The text as the caller's own. */
static cf_bool give(const cf_doc_text* t, const cf_allocator* alloc, char** out,
                    size_t* n, cf_error* err) {
    char* p = (char*)alloc->alloc(alloc->ctx, t->n + 1u);

    if (p == NULL) {
        return view_no_room(err);
    }
    if (t->n > 0u) {
        (void)memcpy(p, t->p, t->n);
    }
    p[t->n] = '\0';
    *out    = p;
    *n      = t->n;
    return CF_TRUE;
}

/* The comments cut out of `t`, and what is left held against `v`: the same nodes
   in the same order. */
static cf_bool comments_cut(const doc_format* f, cf_doc_text* t, const doc_view* v,
                            const char* name, const cf_allocator* alloc,
                            cf_error* err) {
    const size_t was = t->n;
    doc_view     now;
    cf_blob      in;
    cf_bool      same;
    size_t       i;

    if (!cfi_doc_uncomment(t, err)) {
        return CF_FALSE;
    }
    if (t->failed) {
        return view_no_room(err);
    }
    if (t->n == was) {
        return CF_TRUE;
    }
    cf_blob_mem(&in, t->p, t->n, name);
    if (!view_read(&now, f->codec, &in, alloc, err)) {
        return CF_FALSE;
    }
    same = (now.n == v->n) ? CF_TRUE : CF_FALSE;
    for (i = 1u; same && i < v->n; ++i) {
        same = (now.pos[i].up == v->pos[i].up && same_node(&now.pos[i], &v->pos[i]))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    view_free(&now);
    if (!same) {
        return cf_error_set(err, CF_E_SOURCE, NULL, f->codec->name,
                            "cutting the comments would change the document; nothing "
                            "was written");
    }
    return CF_TRUE;
}

static cf_bool docedit(const cf_codec* codec, const cf_doc_editor* ed,
                       const cf_blob* in, const cf_doc_change* ch, size_t count,
                       cf_bool bare, const cf_allocator* alloc, char** out, size_t* n,
                       cf_error* err) {
    const cf_allocator* a = (alloc != NULL) ? alloc : cf_default_allocator();
    doc_format          f;
    cf_codec            own;
    cf_doc_text         t;
    doc_view            v;
    cf_bool             ok;
    size_t              i;

    *out = NULL;
    *n   = 0u;
    (void)memset(&f, 0, sizeof f);
    f.codec = codec;
    f.ed    = ed;
    if (ed == NULL) {
        if (!rewritten(codec, &own)) {
            return cf_error_set(err, CF_E_CAPABILITY, NULL, codec->name,
                                "'%s' cannot be edited in place: it has no editor",
                                codec->name);
        }
        f.codec = &own;
    }
    f.known = cf_format_holds(codec->name, &f.holds);
    if (a == NULL) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, codec->name,
                            "this build has no allocator to edit a document with");
    }
    if (!view_read(&v, f.codec, in, a, err)) {
        return CF_FALSE;
    }
    (void)memset(&t, 0, sizeof t);
    t.ar    = cf_arena_new(a, 0);
    t.codec = codec;
    ok =
        (t.ar != NULL && cfi_doc_splice(&t, 0u, 0u, in->p, in->n)) ? CF_TRUE : CF_FALSE;
    if (!ok) {
        (void)view_no_room(err);
    }
    for (i = 0u; ok && i < count; ++i) {
        ok = change_make(&f, &t, &v, in->name, &ch[i], a, err);
    }
    if (ok && bare) {
        ok = comments_cut(&f, &t, &v, in->name, a, err);
    }
    if (ok) {
        ok = give(&t, a, out, n, err);
    }
    cf_arena_free(t.ar);
    view_free(&v);
    return ok;
}

cf_bool cfi_docedit(const cf_codec* codec, const cf_doc_editor* ed, const cf_blob* in,
                    const cf_doc_change* ch, size_t count, const cf_allocator* alloc,
                    char** out, size_t* n, cf_error* err) {
    return docedit(codec, ed, in, ch, count, CF_FALSE, alloc, out, n, err);
}

cf_bool cfi_docedit_bare(const cf_codec* codec, const cf_doc_editor* ed,
                         const cf_blob* in, const cf_doc_change* ch, size_t count,
                         const cf_allocator* alloc, char** out, size_t* n,
                         cf_error* err) {
    return docedit(codec, ed, in, ch, count, CF_TRUE, alloc, out, n, err);
}

#else /* !CF_WITH_DOCEDIT */

cf_bool cfi_docedit(const cf_codec* codec, const cf_doc_editor* ed, const cf_blob* in,
                    const cf_doc_change* ch, size_t count, const cf_allocator* alloc,
                    char** out, size_t* n, cf_error* err) {
    (void)codec;
    (void)ed;
    (void)in;
    (void)ch;
    (void)count;
    (void)alloc;
    *out = NULL;
    *n   = 0u;
    return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                        "a document's edit, and this build was compiled without "
                        "CF_WITH_DOCEDIT");
}

cf_bool cfi_docedit_bare(const cf_codec* codec, const cf_doc_editor* ed,
                         const cf_blob* in, const cf_doc_change* ch, size_t count,
                         const cf_allocator* alloc, char** out, size_t* n,
                         cf_error* err) {
    return cfi_docedit(codec, ed, in, ch, count, alloc, out, n, err);
}

/* What the editors are made of: exported for the library's own tests. */
size_t cfi_doc_find(const cf_doc_pos* pos, size_t npos, const char* key) {
    (void)pos;
    (void)npos;
    (void)key;
    return 0u;
}

size_t cfi_doc_home(const cf_doc_pos* pos, size_t npos, const char* key,
                    const char** rest) {
    (void)pos;
    (void)npos;
    *rest = key;
    return 0u;
}

cf_bool cfi_doc_splice(cf_doc_text* t, size_t from, size_t to, const char* bytes,
                       size_t n) {
    (void)from;
    (void)to;
    (void)bytes;
    (void)n;
    t->failed = CF_TRUE;
    return CF_FALSE;
}

#endif /* CF_WITH_DOCEDIT */
