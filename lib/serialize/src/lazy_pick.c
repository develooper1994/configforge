/*
 * lazy_pick.c - cf_lazy_pick: the values at a few paths of a JSON document, in one pass
 * that keeps nothing and ends at the last of them (D-337).
 *
 * A value nobody asked for is passed over by its brackets and quotes alone, sixty-four
 * bytes at a step: simdjson's masks for quotes and escapes, but only counted, with no
 * index made of them.
 */

#include "configforge/cf_lazy.h"

#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_dom.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include "../../text/src/vector_internal.h"
#include "lazy_internal.h"

#include <string.h>

#if CF_WITH_LAZY && CF_WITH_JSON

#define PICK_BLOCK ((size_t)64u)
#define PICK_ALL(b) ((((cf_u64)0x01010101u << 32) | (cf_u64)0x01010101u) * (cf_u64)(b))

/* The bytes of a block that mean something outside a string, and in one. */
typedef struct pick_marks {
    cf_u64 quote;
    cf_u64 back;
    cf_u64 open;  /* '[' and '{' */
    cf_u64 close; /* ']' and '}' */
} pick_marks;

#ifdef VECTOR_BYTES
CF_INLINE void pick_look(const char* p, pick_marks* m) {
    const vector low = vector_all(0x20u);
    size_t       i;

    m->quote = 0;
    m->back  = 0;
    m->open  = 0;
    m->close = 0;
    for (i = 0; i < PICK_BLOCK; i += VECTOR_BYTES) {
        const vector v = vector_load(&p[i]);
        const vector w = vector_or(v, low); /* '[' as '{', ']' as '}' */

        m->quote |= (cf_u64)vector_mask(vector_is(v, 0x22u)) << i;
        m->back |= (cf_u64)vector_mask(vector_is(v, 0x5Cu)) << i;
        m->open |= (cf_u64)vector_mask(vector_is(w, 0x7Bu)) << i;
        m->close |= (cf_u64)vector_mask(vector_is(w, 0x7Du)) << i;
    }
}
#else
CF_INLINE void pick_look(const char* p, pick_marks* m) {
    cf_u64 bit = 1;
    size_t i;

    m->quote = 0;
    m->back  = 0;
    m->open  = 0;
    m->close = 0;
    for (i = 0; i < PICK_BLOCK; ++i) {
        const unsigned w = (unsigned)(unsigned char)p[i] | 0x20u;

        m->quote |= (p[i] == '"') ? bit : (cf_u64)0;
        m->back |= (p[i] == '\\') ? bit : (cf_u64)0;
        m->open |= (w == 0x7Bu) ? bit : (cf_u64)0;
        m->close |= (w == 0x7Du) ? bit : (cf_u64)0;
        bit <<= 1;
    }
}
#endif

/* The marks of the sixty-four bytes at p, or of the fewer there are before `end`. */
CF_INLINE void pick_marked(const char* p, const char* end, cf_bool wide,
                           pick_marks* m) {
    const char* at = p;
    char        last[64];

    if ((size_t)(end - p) < PICK_BLOCK) {
        (void)memset(last, ' ', sizeof last);
        (void)memcpy(last, p, (size_t)(end - p));
        at = last;
    }
#ifdef VECTOR_WIDE
    if (wide != CF_FALSE) {
        cf_u64 w[4];

        cfi_wide_marks(at, w);
        m->quote = w[0];
        m->back  = w[1];
        m->open  = w[2];
        m->close = w[3];
        return;
    }
#endif
    (void)wide;
    pick_look(at, m);
}

CF_INLINE cf_bool pick_wide(void) {
#ifdef VECTOR_WIDE
    return vector_wide() ? CF_TRUE : CF_FALSE;
#else
    return CF_FALSE;
#endif
}

CF_INLINE unsigned pick_count(cf_u64 v) {
    v -= (v >> 1) & PICK_ALL(0x55u);
    v = (v & PICK_ALL(0x33u)) + ((v >> 2) & PICK_ALL(0x33u));
    v = (v + (v >> 4)) & PICK_ALL(0x0Fu);
    return (unsigned)((v * PICK_ALL(1u)) >> 56);
}

/* Behind the end of the containers that are open at p, `depth` of them; NULL when they
   are not closed. */
static const char* pick_past(const char* p, const char* end, size_t depth) {
    cf_u64        inside = 0; /* all ones while a string goes on */
    cf_u64        carry  = 0;
    const cf_bool wide   = pick_wide();

    while (p < end) {
        pick_marks m;

        pick_marked(p, end, wide, &m);
        if ((m.back | carry) != (cf_u64)0) {
            m.quote &= ~vector_escaped(m.back, &carry);
        }
        /* Each quote turns all behind it. */
        m.quote ^= m.quote << 1;
        m.quote ^= m.quote << 2;
        m.quote ^= m.quote << 4;
        m.quote ^= m.quote << 8;
        m.quote ^= m.quote << 16;
        m.quote ^= m.quote << 32;
        m.quote ^= inside;
        inside = (cf_u64)0 - (m.quote >> 63);
        m.open &= ~m.quote;
        m.close &= ~m.quote;
        if (m.close != (cf_u64)0) {
            const size_t closes = pick_count(m.close);

            if (closes >= depth) {
                /* It may end here: a bracket at a time. */
                while (m.close != (cf_u64)0) {
                    const cf_u64 bit   = m.close & ((cf_u64)0 - m.close);
                    const cf_u64 under = m.open & (bit - (cf_u64)1);

                    depth += pick_count(under);
                    m.open ^= under;
                    --depth;
                    if (depth == 0u) {
                        return &p[pick_count(bit - (cf_u64)1) + 1u];
                    }
                    m.close ^= bit;
                }
            } else {
                depth -= closes;
            }
        }
        depth += pick_count(m.open);
        p += ((size_t)(end - p) < PICK_BLOCK) ? (size_t)(end - p) : PICK_BLOCK;
    }
    return NULL;
}

/* The first quote at p or behind it that no backslash escapes, and past it; NULL when
   there is none. */
static const char* pick_quote(const char* p, const char* end) {
    const cf_bool wide  = pick_wide();
    cf_u64        carry = 0;

#ifdef VECTOR_WIDE
    if (wide != CF_FALSE) {
        p = cfi_wide_quote(p, end, &carry);
    }
#endif
    while (p < end) {
        pick_marks m;

        pick_marked(p, end, wide, &m);
        if ((m.back | carry) != (cf_u64)0) {
            m.quote &= ~vector_escaped(m.back, &carry);
        }
        if (m.quote != (cf_u64)0) {
            return &p[pick_count((m.quote & ((cf_u64)0 - m.quote)) - (cf_u64)1) + 1u];
        }
        p += ((size_t)(end - p) < PICK_BLOCK) ? (size_t)(end - p) : PICK_BLOCK;
    }
    return NULL;
}

/* Behind the string whose quote is at p; NULL when it is not closed. */
CF_INLINE const char* pick_string(const char* p, const char* end) {
    ++p;
#ifdef VECTOR_BYTES
    if ((size_t)(end - p) >= VECTOR_BYTES) {
        /* Most are short, and end here. */
        const vector   v = vector_load(p);
        const unsigned q = vector_mask(vector_is(v, 0x22u));
        const unsigned b = vector_mask(vector_is(v, 0x5Cu));

        if ((q != 0u) && (((q & (0u - q)) - 1u) & b) == 0u) {
            return &p[vector_first(q) + 1u];
        }
        p += (b == 0u) ? VECTOR_BYTES : 0u;
    }
#endif
    return pick_quote(p, end);
}

CF_INLINE cf_bool pick_blank(char c) {
    return ((c == ' ') || (c == '\n') || (c == '\t') || (c == '\r')) ? CF_TRUE
                                                                     : CF_FALSE;
}

CF_INLINE const char* pick_space(const char* p, const char* end) {
    size_t i = 0u;

    while ((p < end) && pick_blank(*p)) {
        ++p;
        ++i;
        if (i == 8u) {
            cf_text_track t; /* its lines are for a refusal alone, and counted there */

            cf_text_track_init(&t, p);
            p = cfi_text_blank_run(&t, p, end);
            i = 0u;
        }
    }
    return p;
}

/* Behind the value at p; NULL when it does not end. */
CF_INLINE const char* pick_over(const char* p, const char* end) {
    if (p >= end) {
        return NULL;
    }
    if (*p == '"') {
        return pick_string(p, end);
    }
    if (((unsigned char)*p | 0x20u) == 0x7Bu) {
        return pick_past(p + 1, end, 1u);
    }
    while ((p < end) && (*p != ',') && (((unsigned char)*p | 0x20u) != 0x7Du) &&
           !pick_blank(*p)) {
        ++p;
    }
    return p;
}

/* ------------------------------------------------------------------ *
 * The walk
 * ------------------------------------------------------------------ */

/* One step of a path: a member's name, or an element's number. */
typedef struct pick_step {
    const char* name; /* NULL for an element */
    size_t      n;    /* the name's bytes, or the element */
    const char* rest; /* of the path */
} pick_step;

typedef struct pick_run {
    const cf_blob* in;
    const char*    end;
    cf_pick*       pick;
    size_t         n;
    size_t         left; /* the paths that are not settled */
    cf_arena*      ar;
    cf_error*      err;
    pick_step      step[CF_PICK_MAX];
    size_t         at[CF_PICK_MAX]; /* how deep its path has come, from 1; 0 settled */
} pick_run;

/* An open container on the way. */
typedef struct pick_level {
    size_t element; /* the next one's number */
    size_t live;    /* the paths that look for something in it */
    char   close;
} pick_level;

static cf_bool pick_fail(const pick_run* r, const char* at, int reason,
                         const char* what) {
    const size_t off  = (size_t)(at - r->in->p);
    cf_u32       line = 0;
    cf_u32       col  = 0;

    cf_text_place(r->in->p, off, 1u, &line, &col);
    return cf_text_fail_at(r->err, CF_E_SOURCE, r->in->name, (unsigned)line,
                           (unsigned)col, off, reason, "%s", what);
}

/* The first step of the path at s->rest, which is not at its end: `name`, `.name`,
   `[3]` or `["any name"]`. */
static cf_bool pick_next(pick_step* s, cf_bool first) {
    const char* p = s->rest;

    if (*p == '[') {
        ++p;
        if (*p == '"') {
            s->name = ++p;
            while ((*p != '\0') && ((p[0] != '"') || (p[1] != ']'))) {
                ++p;
            }
            s->n    = (size_t)(p - s->name);
            s->rest = &p[2];
            return (*p != '\0') ? CF_TRUE : CF_FALSE;
        }
        s->name = NULL;
        s->n    = 0;
        if (cf_is_digit((unsigned char)*p) == CF_FALSE) {
            return CF_FALSE;
        }
        while (cf_is_digit((unsigned char)*p) && (s->n < (((size_t)-1) / 16u))) {
            s->n = (s->n * 10u) + (size_t)(unsigned)(*p - '0');
            ++p;
        }
        s->rest = p + 1;
        return (*p == ']') ? CF_TRUE : CF_FALSE;
    }
    if (first == CF_FALSE) {
        if (*p != '.') {
            return CF_FALSE;
        }
        ++p;
    }
    s->name = p;
    while ((*p != '\0') && (*p != '.') && (*p != '[')) {
        ++p;
    }
    s->n    = (size_t)(p - s->name);
    s->rest = p;
    return (s->n != 0u) ? CF_TRUE : CF_FALSE;
}

/* The value from p to `behind` is what path i asks for. */
static cf_bool pick_take(pick_run* r, size_t i, const char* p, const char* behind,
                         cf_bool in_table) {
    cf_pick* const k = &r->pick[i];

    r->at[i] = 0u;
    --r->left;
    k->raw   = p;
    k->raw_n = (size_t)(behind - p);
    k->kind = (*p == '{') ? CF_DOM_TABLE : ((*p == '[') ? CF_DOM_ARRAY : CF_DOM_SCALAR);
    if (k->kind == CF_DOM_SCALAR) {
        const size_t good = cf_text_utf8_valid(p, k->raw_n);

        if (good != k->raw_n) {
            return pick_fail(r, &p[good], CF_REASON_ENCODING, "the text is not UTF-8");
        }
        if (!cfi_json_lazy_value(r->in, CF_FALSE, (size_t)(p - r->in->p), in_table,
                                 r->ar, &k->value, r->err)) {
            return CF_FALSE;
        }
    }
    k->found = CF_TRUE;
    return CF_TRUE;
}

/* The value at p, whose name is `name` (NULL for an element): the paths that end here
   are given it, and those that go on are counted in *below. */
static cf_bool pick_match(pick_run* r, size_t depth, pick_level* level,
                          const char* name, size_t n, const char* p, size_t* below) {
    const char* behind = NULL;
    size_t      i;

    *below = 0u;
    for (i = 0; i < r->n; ++i) {
        pick_step* const s = &r->step[i];
        cf_bool          is;

        if (r->at[i] != depth) {
            continue;
        }
        if (name == NULL) {
            is = (s->n == level->element) ? CF_TRUE : CF_FALSE;
        } else if ((n == s->n) && (memcmp(name, s->name, n) == 0)) {
            is = (memchr(name, '\\', n) == NULL) ? CF_TRUE : CF_FALSE;
        } else {
            is = ((n > s->n) && (memchr(name, '\\', n) != NULL) &&
                  cfi_json_lazy_named(r->in, CF_FALSE, (size_t)(name - 1 - r->in->p),
                                      s->name, s->n))
                     ? CF_TRUE
                     : CF_FALSE;
        }
        if (is == CF_FALSE) {
            continue;
        }
        --level->live;
        if (*s->rest != '\0') {
            (void)pick_next(s, CF_FALSE); /* the path was read before */
            r->at[i] = depth + 1u;
            ++*below;
            continue;
        }
        if (behind == NULL) {
            behind = pick_over(p, r->end);
            if (behind == NULL) {
                return pick_fail(r, p, CF_REASON_SYNTAX, "this value has no end");
            }
        }
        if (!pick_take(r, i, p, behind, (name != NULL) ? CF_TRUE : CF_FALSE)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The paths at `depth` that find nothing there: all, or those that look for a member in
   an array or for an element in a table. How many are left. */
static size_t pick_settle(pick_run* r, size_t depth, char close) {
    size_t live = 0u;
    size_t i;

    for (i = 0; i < r->n; ++i) {
        if (r->at[i] == depth) {
            if (close == ((r->step[i].name != NULL) ? '}' : ']')) {
                ++live;
            } else {
                r->at[i] = 0u;
                --r->left;
            }
        }
    }
    return live;
}

/* From the document's bracket on, until every path is settled. */
static cf_bool pick_walk(pick_run* r, pick_level* open, const char* from) {
    size_t      depth = 1u;
    const char* p     = from;
    cf_bool     enter = CF_TRUE;
    cf_bool     first = CF_TRUE;

    while (r->left != 0u) {
        pick_level* const l     = &open[depth];
        const char*       name  = NULL;
        size_t            n     = 0u;
        size_t            below = 0u;

        if (enter != CF_FALSE) {
            l->close   = (*p == '{') ? '}' : ']';
            l->element = 0u;
            l->live    = pick_settle(r, depth, l->close);
            enter      = CF_FALSE;
            first      = CF_TRUE;
            ++p;
        }
        if (r->left == 0u) {
            break;
        }
        if (l->live == 0u) {
            p = pick_past(p, r->end, 1u); /* nothing more in here */
            if (p == NULL) {
                return pick_fail(r, r->end, CF_REASON_SYNTAX,
                                 "a bracket is not closed");
            }
            --depth;
            first = CF_FALSE;
            continue;
        }
        p = pick_space(p, r->end);
        if ((p < r->end) && (*p == l->close)) {
            ++p;
            (void)pick_settle(r, depth, '\0');
            --depth;
            first = CF_FALSE;
            continue;
        }
        if (first == CF_FALSE) {
            if ((p >= r->end) || (*p != ',')) {
                return pick_fail(r, p, CF_REASON_SYNTAX,
                                 (l->close == '}') ? "expected ',' or '}'"
                                                   : "expected ',' or ']'");
            }
            p = pick_space(p + 1, r->end);
        }
        first = CF_FALSE;
        if (l->close == '}') {
            const char* behind =
                ((p < r->end) && (*p == '"')) ? pick_string(p, r->end) : NULL;

            if (behind == NULL) {
                return pick_fail(r, p, CF_REASON_SYNTAX, "expected a name in quotes");
            }
            name = p + 1;
            n    = (size_t)(behind - name) - 1u;
            p    = pick_space(behind, r->end);
            if ((p >= r->end) || (*p != ':')) {
                return pick_fail(r, p, CF_REASON_SYNTAX, "expected ':'");
            }
            p = pick_space(p + 1, r->end);
        }
        if (!pick_match(r, depth, l, name, n, p, &below)) {
            return CF_FALSE;
        }
        ++l->element;
        if ((below != 0u) && (p < r->end) &&
            (((unsigned)(unsigned char)*p | 0x20u) == 0x7Bu)) {
            ++depth;
            enter = CF_TRUE;
            continue;
        }
        if (below != 0u) {
            (void)pick_settle(r, depth + 1u, '\0');
        }
        if (r->left != 0u) {
            const char* const behind = pick_over(p, r->end);

            if ((behind == NULL) || (behind == p)) {
                return pick_fail(r, p, CF_REASON_SYNTAX, "expected a value");
            }
            p = behind;
        }
    }
    return CF_TRUE;
}

static cf_bool pick_no_room(cf_error* err, const cf_blob* in) {
    return cf_error_set(err, CF_E_MEMORY, NULL, in->name, "no room to pick values");
}

cf_bool cf_lazy_pick(const cf_codec* c, const cf_blob* in, cf_pick* picks, size_t n,
                     cf_arena* ar, cf_error* err) {
    pick_run*   r;
    pick_level* open;
    const char* p;
    size_t      i;
    size_t      deep = 1u; /* the steps of the longest path */

    if ((c == NULL) || (in == NULL) || (picks == NULL) || (ar == NULL) ||
        (n > CF_PICK_MAX)) {
        return cf_error_set(err, CF_E_CONVERT, NULL, NULL,
                            "cf_lazy_pick takes a codec, a document, at most %u paths "
                            "and an arena",
                            (unsigned)CF_PICK_MAX);
    }
    if (c != cf_codec_by_name("json")) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, in->name,
                            "values are picked from JSON; '%s' is read with "
                            "cf_codec_decode",
                            (c->name != NULL) ? c->name : "");
    }
    r = (pick_run*)cf_arena_alloc(ar, sizeof *r);
    if (r == NULL) {
        return pick_no_room(err, in);
    }
    r->in   = in;
    r->end  = in->p + in->n;
    r->pick = picks;
    r->n    = n;
    r->left = n;
    r->ar   = ar;
    r->err  = err;
    for (i = 0; i < n; ++i) {
        const char* const path = picks[i].path;
        pick_step         s;
        size_t            steps = 0u;
        cf_bool           ok    = (path != NULL) ? CF_TRUE : CF_FALSE;

        picks[i].found = CF_FALSE;
        picks[i].kind  = CF_DOM_SCALAR;
        picks[i].raw   = NULL;
        picks[i].raw_n = 0u;
        cf_value_null(&picks[i].value);
        s.rest = path;
        while ((ok != CF_FALSE) && (*s.rest != '\0')) {
            ok = pick_next(&s, (s.rest == path) ? CF_TRUE : CF_FALSE);
            ++steps;
        }
        deep = (steps > deep) ? steps : deep;
        if (ok == CF_FALSE) {
            return cf_error_set(err, CF_E_CONVERT, NULL, in->name, "'%s' is no path",
                                (path != NULL) ? path : "");
        }
        r->step[i].rest = path;
        r->at[i]        = 1u;
    }
    p = pick_space(in->p + cf_blob_skip_bom(in), r->end);
    if ((p >= r->end) || (((unsigned)(unsigned char)*p | 0x20u) != 0x7Bu)) {
        return pick_fail(r, p, CF_REASON_TOP_LEVEL, "expected a table or an array");
    }
    for (i = 0; i < n; ++i) {
        if (*r->step[i].rest == '\0') { /* the document itself */
            const char* const behind = pick_over(p, r->end);

            if (behind == NULL) {
                return pick_fail(r, p, CF_REASON_SYNTAX, "this value has no end");
            }
            if (!pick_take(r, i, p, behind, CF_FALSE)) {
                return CF_FALSE;
            }
        } else {
            (void)pick_next(&r->step[i], CF_TRUE);
        }
    }
    open = (pick_level*)cf_arena_alloc(ar, (deep + 1u) * sizeof *open);
    return (open != NULL) ? pick_walk(r, open, p) : pick_no_room(err, in);
}

#else

cf_bool cf_lazy_pick(const cf_codec* c, const cf_blob* in, cf_pick* picks, size_t n,
                     cf_arena* ar, cf_error* err) {
    (void)c;
    (void)picks;
    (void)n;
    (void)ar;
    return cf_error_set(err, CF_E_CAPABILITY, NULL, (in != NULL) ? in->name : NULL,
                        "picking values, and this build was compiled without "
                        "CF_WITH_LAZY or without JSON");
}

#endif
