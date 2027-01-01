/*
 * avro_emit.c - the writer of Avro's object container file (W-8, D-340), linked only
 * where CF_WITH_EMIT and CF_WITH_DOM are on: one record, one block, no compression.
 * C89.
 *
 * The schema is made of the document. What stands in one place of it, a field or the
 * items of an array, has one type, a union where there are several. A table is a
 * record, by the names that it has; or a map, where a name is none that Avro allows,
 * where it has very many, or where the tables of one place are of very many shapes. So
 * every document but one whose top has such a name is written whole.
 *
 * The nodes are numbered in the order of the document. A type's values are a list of
 * them, and the types are made from the top down, each one's parts behind it; so no
 * step here needs a stack.
 */

#include "codecs_internal.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_dom.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "schema_internal.h"
#include "tree_emit_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_AVRO && CF_WITH_EMIT && CF_WITH_DOM

#define AW_TYPES_MAX 1024u /* the reader's limit */
#define AW_FIELDS_MAX 256u /* of a record that is not the top; more are a map */
#define AW_SHAPES_MAX 16u  /* of the records in one place; more are maps */
#define AW_NONE 0xFFFFFFFFu

typedef enum aw_kind {
    AW_NULL = 0, /* as many as AW_STRING have no parts */
    AW_BOOLEAN,
    AW_LONG,
    AW_DOUBLE,
    AW_STRING,
    AW_ARRAY,
    AW_MAP,
    AW_RECORD,
    AW_UNION,
    AW_OPEN /* not looked at yet */
} aw_kind;

/* A node of the document. */
typedef struct aw_node {
    const cf_dom_node* node;
    unsigned           up;    /* the one it is in */
    unsigned           next;  /* the one after it there; AW_NONE at the end */
    unsigned           link;  /* the next of its type's values */
    unsigned           type;  /* which is no union */
    unsigned           n;     /* how many are in it */
    cf_u32             shape; /* of a table: the hash of its names in their order */
    aw_kind            kind;
} aw_node;

typedef struct aw_type {
    aw_kind            kind;
    unsigned           up;
    unsigned           first; /* its fields, branches or items, which are one behind */
    unsigned           n;     /* another */
    unsigned           head;  /* its values */
    unsigned           tail;
    unsigned           branch; /* which of a union it is; AW_NONE for none */
    const cf_dom_node* field;  /* whose name is the field's; NULL for no field */
    cf_bool            boxed;  /* a union of this one alone is around it */
    cf_bool            hollow; /* its values take no byte */
} aw_type;

typedef struct aw_out {
    cfi_te   d;
    aw_node* nodes;
    unsigned nnodes;
    unsigned cnodes;
    aw_type* types;
    unsigned ntypes;
    unsigned ctypes;
} aw_out;

/* ---- the nodes ------------------------------------------------------------------- */

static cf_bool aw_letter(char c) {
    return (((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z')) || (c == '_'))
               ? CF_TRUE
               : CF_FALSE;
}

/* Whether Avro allows it as a field's name. */
static cf_bool aw_allowed(const char* p, size_t n) {
    size_t i = 1u;

    if ((n == 0u) || !aw_letter(p[0])) {
        return CF_FALSE;
    }
    while ((i < n) && (aw_letter(p[i]) || ((p[i] >= '0') && (p[i] <= '9')))) {
        ++i;
    }
    return (i == n) ? CF_TRUE : CF_FALSE;
}

static aw_kind aw_scalar(const cf_dom_node* node) {
    aw_kind  kind = AW_STRING;
    cf_value v;

    if (cf_dom_value(node, &v)) {
        if (v.type == CF_TYPE_NULL) {
            kind = AW_NULL;
        } else if (v.type == CF_TYPE_BOOL) {
            kind = AW_BOOLEAN;
        } else if (v.type == CF_TYPE_INT) {
            kind = AW_LONG;
#if CF_WITH_REAL
        } else if (v.type == CF_TYPE_REAL) {
            kind = AW_DOUBLE;
#endif
        } else {
            /* a text */
        }
    }
    return kind;
}

static cf_bool aw_node_add(aw_out* w, const cf_dom_node* node, unsigned up) {
    aw_node* const to =
        (aw_node*)cfi_schema_room(&w->d.b, w->nodes, w->nnodes, &w->cnodes, sizeof *to);
    aw_node* const in = (to != NULL) ? &to[w->nnodes] : NULL;

    if (in == NULL) {
        return CF_FALSE;
    }
    w->nodes = to;
    (void)memset(in, 0, sizeof *in);
    in->node = node;
    in->up   = up;
    in->next = AW_NONE;
    in->link = AW_NONE;
    if (cf_dom_kind(node) == CF_DOM_TABLE) {
        in->kind  = AW_RECORD;
        in->shape = CFI_SCHEMA_HASH;
    } else if (cf_dom_kind(node) == CF_DOM_ARRAY) {
        in->kind = AW_ARRAY;
    } else {
        in->kind = aw_scalar(node);
    }
    if (up != AW_NONE) {
        aw_node* const over = &to[up];

        ++over->n;
        if (over->kind != AW_ARRAY) {
            size_t            n = 0u;
            const char* const p = cf_dom_name(node, &n);

            /* The length between two names tells "ab", "c" from "a", "bc". */
            over->shape = cfi_schema_hash(over->shape ^ (cf_u32)n, p, n);
            if (!aw_allowed(p, n) || ((up != 0u) && (over->n > AW_FIELDS_MAX))) {
                if (up == 0u) {
                    return cfi_te_fail(&w->d, node, CF_REASON_KEY,
                                       "the top of an Avro file is a record, whose "
                                       "fields' names are letters, digits and _");
                }
                over->kind = AW_MAP;
            }
        }
    }
    ++w->nnodes;
    return CF_TRUE;
}

/* The document's nodes in its order. */
static cf_bool aw_nodes(aw_out* w, const cf_dom_node* root) {
    const cf_dom_node* node = root;
    unsigned           up   = AW_NONE;

    while (node != NULL) {
        const cf_dom_node* next = cf_dom_first(node);
        const unsigned     at   = w->nnodes;

        if (!aw_node_add(w, node, up)) {
            return CF_FALSE;
        }
        if (next != NULL) {
            up = at;
        } else {
            unsigned was = at;

            next = (up != AW_NONE) ? cf_dom_next(node) : NULL;
            while ((next == NULL) && (up != AW_NONE)) {
                was  = up;
                up   = w->nodes[was].up;
                next = (up != AW_NONE) ? cf_dom_next(w->nodes[was].node) : NULL;
            }
            if (next != NULL) {
                w->nodes[was].next = w->nnodes;
            }
        }
        node = next;
    }
    return CF_TRUE;
}

/* No table has two members of one name. */
static cf_bool aw_apart(aw_out* w, unsigned table) {
    const unsigned          n = w->nodes[table].n;
    cfi_schema_order* const of =
        (cfi_schema_order*)cfi_schema_again(&w->d.b, n, 2u * sizeof *of);
    const cfi_schema_order* by;
    unsigned                at = table + 1u;
    unsigned                i;
    unsigned                k;

    if (of == NULL) {
        return CF_FALSE;
    }
    for (i = 0u; i < n; ++i) {
        size_t            len = 0u;
        const char* const p   = cf_dom_name(w->nodes[at].node, &len);

        of[i].number = (cf_i64)cfi_schema_hash(CFI_SCHEMA_HASH, p, len);
        of[i].at     = at;
        at           = w->nodes[at].next;
    }
    by = cfi_schema_merge(of, n);
    for (i = 1u; i < n; ++i) {
        for (k = i; (k != 0u) && (by[k - 1u].number == by[i].number); --k) {
            size_t            a = 0u;
            size_t            b = 0u;
            const char* const p = cf_dom_name(w->nodes[by[i].at].node, &a);
            const char* const q = cf_dom_name(w->nodes[by[k - 1u].at].node, &b);

            if ((a == b) && ((a == 0u) || (memcmp(p, q, a) == 0))) {
                return cfi_te_fail(&w->d, w->nodes[by[i].at].node,
                                   CF_REASON_DUPLICATE_KEY, "it is given twice");
            }
        }
    }
    return CF_TRUE;
}

/* ---- the types ------------------------------------------------------------------- */

static cf_bool aw_many(const aw_out* w) {
    (void)cf_error_set(w->d.b.err, CF_E_SOURCE, NULL, w->d.b.name,
                       "%s: the document makes a schema of more than %u types",
                       w->d.b.name, AW_TYPES_MAX);
    cf_error_place(w->d.b.err, CF_REASON_BUDGET, 0, 0);
    return CF_FALSE;
}

static cf_bool aw_type_add(aw_out* w, aw_kind kind, unsigned up) {
    aw_type* to;

    to =
        (aw_type*)cfi_schema_room(&w->d.b, w->types, w->ntypes, &w->ctypes, sizeof *to);
    if (to == NULL) {
        return CF_FALSE;
    }
    w->types = to;
    (void)memset(&to[w->ntypes], 0, sizeof *to);
    to[w->ntypes].kind   = kind;
    to[w->ntypes].up     = up;
    to[w->ntypes].head   = AW_NONE;
    to[w->ntypes].tail   = AW_NONE;
    to[w->ntypes].branch = AW_NONE;
    ++w->ntypes;
    return CF_TRUE;
}

/* One more value of the type. */
static void aw_join(aw_out* w, unsigned type, unsigned node) {
    aw_type* const t = &w->types[type];

    w->nodes[node].link = AW_NONE;
    w->nodes[node].type = type;
    if (t->head == AW_NONE) {
        t->head = node;
    } else {
        w->nodes[t->tail].link = node;
    }
    t->tail = node;
}

/* Whether two tables have the same names in the same order. */
static cf_bool aw_alike(const aw_out* w, unsigned a, unsigned b) {
    unsigned i  = a + 1u;
    unsigned k  = b + 1u;
    unsigned n  = w->nodes[a].n;
    cf_bool  ok = ((n == w->nodes[b].n) && (w->nodes[a].shape == w->nodes[b].shape))
                      ? CF_TRUE
                      : CF_FALSE;

    while ((ok != CF_FALSE) && (n != 0u)) {
        size_t            x = 0u;
        size_t            y = 0u;
        const char* const p = cf_dom_name(w->nodes[i].node, &x);
        const char* const q = cf_dom_name(w->nodes[k].node, &y);

        ok = ((x == y) && (memcmp(p, q, x) == 0)) ? CF_TRUE : CF_FALSE;
        i  = w->nodes[i].next;
        k  = w->nodes[k].next;
        --n;
    }
    return ok;
}

/* The branch from `first` on that the node is of, by the first value of each; w->ntypes
   when there is none yet. */
static unsigned aw_branch(const aw_out* w, unsigned first, unsigned node) {
    const aw_kind kind = w->nodes[node].kind;
    unsigned      i    = first;

    while ((i < w->ntypes) &&
           ((w->types[i].kind != kind) ||
            ((kind == AW_RECORD) && !aw_alike(w, w->types[i].head, node)))) {
        ++i;
    }
    return i;
}

/* A type behind the others for each kind of value that `type` has, and each value's is
   said in its node. `*many` when its records are of more shapes than they may be. */
static cf_bool aw_look(aw_out* w, unsigned type, cf_bool* many) {
    const unsigned first  = w->ntypes;
    unsigned       shapes = 0u;
    unsigned       node   = w->types[type].head;

    *many = CF_FALSE;
    while ((node != AW_NONE) && (*many == CF_FALSE)) {
        const unsigned at = aw_branch(w, first, node);

        if (at == w->ntypes) {
            if (!aw_type_add(w, w->nodes[node].kind, type)) {
                return CF_FALSE;
            }
            w->types[at].head = node;
            if (w->nodes[node].kind == AW_RECORD) {
                ++shapes;
                *many = (shapes > AW_SHAPES_MAX) ? CF_TRUE : CF_FALSE;
            }
        }
        w->nodes[node].type = at;
        node                = w->nodes[node].link;
    }
    return CF_TRUE;
}

/* What the open type `type` is: its values' one kind, or a union of several. */
static cf_bool aw_close(aw_out* w, unsigned type) {
    const unsigned first = w->ntypes;
    unsigned       node;
    unsigned       next;
    unsigned       i;
    cf_bool        many = CF_FALSE;

    if (w->types[type].head == AW_NONE) {
        w->types[type].kind = AW_NULL; /* the items of arrays that are all empty */
        return CF_TRUE;
    }
    if (!aw_look(w, type, &many)) {
        return CF_FALSE;
    }
    if (many != CF_FALSE) {
        for (node = w->types[type].head; node != AW_NONE; node = w->nodes[node].link) {
            if (w->nodes[node].kind == AW_RECORD) {
                w->nodes[node].kind = AW_MAP;
            }
        }
        w->ntypes = first;
        if (!aw_look(w, type, &many)) {
            return CF_FALSE;
        }
    }
    if (w->ntypes == (first + 1u)) {
        w->types[type].kind = w->types[first].kind;
        w->ntypes           = first;
        for (node = w->types[type].head; node != AW_NONE; node = w->nodes[node].link) {
            w->nodes[node].type = type;
        }
        return CF_TRUE;
    }
    w->types[type].kind  = AW_UNION;
    w->types[type].first = first;
    w->types[type].n     = w->ntypes - first;
    for (i = first; i < w->ntypes; ++i) {
        w->types[i].head   = AW_NONE;
        w->types[i].branch = i - first;
    }
    for (node = w->types[type].head; node != AW_NONE; node = next) {
        next = w->nodes[node].link;
        aw_join(w, w->nodes[node].type, node);
    }
    return CF_TRUE;
}

/* The parts of an array, a map or a record, behind the types that there are. */
static cf_bool aw_parts(aw_out* w, unsigned type) {
    const cf_bool  record = (w->types[type].kind == AW_RECORD) ? CF_TRUE : CF_FALSE;
    const unsigned head   = w->types[type].head;
    const unsigned first  = w->ntypes;
    const unsigned n      = (record != CF_FALSE) ? w->nodes[head].n : 1u;
    unsigned       in     = head + 1u;
    unsigned       node;
    unsigned       i;

    for (i = 0u; i < n; ++i) {
        if (!aw_type_add(w, AW_OPEN, type)) {
            return CF_FALSE;
        }
        if (record != CF_FALSE) {
            w->types[first + i].field = w->nodes[in].node;
            in                        = w->nodes[in].next;
        }
    }
    w->types[type].first = first;
    w->types[type].n     = n;
    if ((record != CF_FALSE) && !aw_apart(w, head)) {
        return CF_FALSE; /* the others have the same names */
    }
    for (node = head; node != AW_NONE; node = w->nodes[node].link) {
        unsigned to = first;

        if ((w->types[type].kind == AW_MAP) && !aw_apart(w, node)) {
            return CF_FALSE;
        }
        in = node + 1u;
        for (i = 0u; i < w->nodes[node].n; ++i) {
            aw_join(w, to, in);
            in = w->nodes[in].next;
            if (record != CF_FALSE) {
                ++to;
            }
        }
    }
    return CF_TRUE;
}

/* The types of the whole document. */
static cf_bool aw_infer(aw_out* w) {
    unsigned boxes = 0u;
    unsigned i;
    unsigned k;

    if (!aw_type_add(w, AW_RECORD, AW_NONE)) {
        return CF_FALSE;
    }
    aw_join(w, 0u, 0u);
    for (i = 0u; i < w->ntypes; ++i) {
        if ((w->types[i].kind == AW_OPEN) && !aw_close(w, i)) {
            return CF_FALSE;
        }
        if (((w->types[i].kind == AW_ARRAY) || (w->types[i].kind == AW_MAP) ||
             (w->types[i].kind == AW_RECORD)) &&
            !aw_parts(w, i)) {
            return CF_FALSE;
        }
        if (w->ntypes > AW_TYPES_MAX) {
            return aw_many(w);
        }
    }
    /* Items that take no byte, as nulls, are what a reader takes for a bomb: each has a
       union's number before it. The parts of a type are behind it. */
    for (i = w->ntypes; i != 0u; --i) {
        aw_type* const t = &w->types[i - 1u];

        t->hollow =
            ((t->kind == AW_NULL) || (t->kind == AW_RECORD)) ? CF_TRUE : CF_FALSE;
        for (k = 0u; (t->kind == AW_RECORD) && (k < t->n); ++k) {
            if (w->types[t->first + k].hollow == CF_FALSE) {
                t->hollow = CF_FALSE;
            }
        }
        if ((t->kind == AW_ARRAY) && (w->types[t->first].hollow != CF_FALSE) &&
            (w->types[t->first].head != AW_NONE)) {
            w->types[t->first].boxed = CF_TRUE;
            ++boxes;
        }
    }
    return ((w->ntypes + boxes) <= AW_TYPES_MAX) ? CF_TRUE : aw_many(w);
}

/* ---- the schema ------------------------------------------------------------------ */

static cf_bool aw_bytes(aw_out* w, const char* p, size_t n) {
    unsigned char* const to = cfi_te_room(&w->d, n);

    if (to == NULL) {
        return CF_FALSE;
    }
    if (n != 0u) {
        (void)memcpy(to, p, n);
    }
    return CF_TRUE;
}

static cf_bool aw_say(aw_out* w, const char* text) {
    return aw_bytes(w, text, strlen(text));
}

/* A type up to its parts. */
static cf_bool aw_before(aw_out* w, unsigned type) {
    static const char* const opens[] = {"\"null\"",
                                        "\"boolean\"",
                                        "\"long\"",
                                        "\"double\"",
                                        "\"string\"",
                                        "{\"type\":\"array\",\"items\":",
                                        "{\"type\":\"map\",\"values\":",
                                        "{\"type\":\"record\",\"name\":\"",
                                        "["};
    const aw_type* const     t       = &w->types[type];
    char                     name[48];
    size_t                   n = 0u;

    if (t->field != NULL) {
        const char* const p = cf_dom_name(t->field, &n); /* which needs no escape */

        if (!aw_say(w, "{\"name\":\"") || !aw_bytes(w, p, n) ||
            !aw_say(w, "\",\"type\":")) {
            return CF_FALSE;
        }
    }
    if (((t->boxed != CF_FALSE) && !aw_say(w, "[")) ||
        !aw_say(w, opens[(unsigned)t->kind])) {
        return CF_FALSE;
    }
    if (t->kind != AW_RECORD) {
        return CF_TRUE;
    }
    n = cf_fmt(name, sizeof name, "r%u\",\"fields\":[", type);
    return aw_bytes(w, name, n);
}

/* And behind them. */
static cf_bool aw_behind(aw_out* w, unsigned type) {
    const aw_type* const t     = &w->types[type];
    const char*          close = "";

    if ((t->kind == AW_ARRAY) || (t->kind == AW_MAP)) {
        close = "}";
    } else if (t->kind == AW_RECORD) {
        close = "]}";
    } else if (t->kind == AW_UNION) {
        close = "]";
    } else {
        /* a word, which has no parts */
    }
    return (aw_say(w, close) && ((t->boxed == CF_FALSE) || aw_say(w, "]")) &&
            ((t->field == NULL) || aw_say(w, "}")))
               ? CF_TRUE
               : CF_FALSE;
}

static cf_bool aw_schema(aw_out* w) {
    unsigned type = 0u;

    while (type != AW_NONE) {
        if (!aw_before(w, type)) {
            return CF_FALSE;
        }
        if (w->types[type].n != 0u) {
            type = w->types[type].first;
        } else {
            cf_bool up = CF_TRUE;

            while (up !=
                   CF_FALSE) { /* the next one beside it, or beside what it is in */
                const unsigned over = w->types[type].up;

                if (!aw_behind(w, type)) {
                    return CF_FALSE;
                }
                if (over == AW_NONE) {
                    type = AW_NONE;
                    up   = CF_FALSE;
                } else if ((type + 1u) < (w->types[over].first + w->types[over].n)) {
                    ++type;
                    up = CF_FALSE;
                    if (!aw_say(w, ",")) {
                        return CF_FALSE;
                    }
                } else {
                    type = over;
                }
            }
        }
    }
    return CF_TRUE;
}

/* ---- the data -------------------------------------------------------------------- */

/* 0, -1, 1, -2 as 0, 1, 2, 3, seven bits in each byte, the low ones first; what it
   takes at `to`, which has room for ten. */
static size_t aw_zigzag(unsigned char* to, cf_i64 i) {
    cf_u64 u;
    size_t n = 0u;

    (void)memcpy(&u, &i, sizeof u);
    u = (i < 0) ? ((~u << 1) | 1u) : (u << 1);
    while (u > 0x7Fu) {
        to[n] = (unsigned char)((u & 0x7Fu) | 0x80u);
        u >>= 7;
        ++n;
    }
    to[n] = (unsigned char)u;
    return n + 1u;
}

static cf_bool aw_long(aw_out* w, cf_i64 i) {
    unsigned char part[10];
    const size_t  n = aw_zigzag(part, i);

    return aw_bytes(w, (const char*)part, n);
}

static cf_bool aw_string(aw_out* w, const char* p, size_t n) {
    return (aw_long(w, (cf_i64)n) && aw_bytes(w, p, n)) ? CF_TRUE : CF_FALSE;
}

static cf_bool aw_value(aw_out* w, const aw_node* in) {
    cf_value v;
#if CF_WITH_REAL
    unsigned char part[8];
    cf_u64        u;
    unsigned      i;
#endif

    if (!cf_dom_value(in->node, &v)) { /* a map or an array; a record has nothing */
        return ((in->n != 0u) && (in->kind != AW_RECORD)) ? aw_long(w, (cf_i64)in->n)
                                                          : CF_TRUE;
    }
    switch ((int)in->kind) {
    case AW_BOOLEAN:
        return aw_bytes(w, (v.u.b != CF_FALSE) ? "\x01" : "\0", 1u);
    case AW_LONG:
        return aw_long(w, v.u.i);
#if CF_WITH_REAL
    case AW_DOUBLE:
        u = cf_f64_bits(v.u.r);
        for (i = 0u; i < 8u; ++i) {
            part[i] = (unsigned char)(u & 0xFFu);
            u >>= 8;
        }
        return aw_bytes(w, (const char*)part, sizeof part);
#endif
    case AW_STRING:
        return aw_string(w, v.u.t.p, v.u.t.n);
    default: /* a null */
        return CF_TRUE;
    }
}

/* The record, in the order of the nodes. */
static cf_bool aw_data(aw_out* w) {
    unsigned i;

    for (i = 0u; i < w->nnodes; ++i) {
        const aw_node* const in = &w->nodes[i];
        const aw_type* const t  = &w->types[in->type];
        unsigned             at = i;

        if ((in->up != AW_NONE) && (w->nodes[in->up].kind == AW_MAP)) {
            size_t            n = 0u;
            const char* const p = cf_dom_name(in->node, &n);

            if (!aw_string(w, p, n)) {
                return CF_FALSE;
            }
        }
        if (((t->branch != AW_NONE) && !aw_long(w, (cf_i64)t->branch)) ||
            ((t->boxed != CF_FALSE) && !aw_long(w, 0)) || !aw_value(w, in)) {
            return CF_FALSE;
        }
        /* Behind the last thing in an array or a map stands a block of none. */
        while ((at != AW_NONE) && ((at != i) || (in->n == 0u))) {
            const aw_node* const over = &w->nodes[at];

            if (((over->kind == AW_ARRAY) || (over->kind == AW_MAP)) &&
                !aw_long(w, 0)) {
                return CF_FALSE;
            }
            at = (over->next == AW_NONE) ? over->up : AW_NONE;
        }
    }
    return CF_TRUE;
}

/* ---- the file -------------------------------------------------------------------- */

static void aw_put_long(cf_sink* out, size_t n) {
    unsigned char part[10];
    const size_t  took = aw_zigzag(part, (cf_i64)n);

    cf_sink_write(out, (const char*)part, took);
}

static void aw_put_text(cf_sink* out, const char* p, size_t n) {
    aw_put_long(out, n);
    cf_sink_write(out, p, n);
}

/* The schema is the first `schema` bytes of what was made, and the data the others. The
   sync marker is made of the schema, so that a document is always the same file. */
static void aw_file(const aw_out* w, size_t schema, cf_sink* out) {
    const char* const made = (const char*)w->d.buf;
    char              sync[16];
    size_t            i;

    for (i = 0u; i < 4u; ++i) {
        const cf_u32 h = cfi_schema_hash(CFI_SCHEMA_HASH ^ (cf_u32)i, made, schema);

        sync[i * 4u]        = (char)(unsigned char)(h & 0xFFu);
        sync[(i * 4u) + 1u] = (char)(unsigned char)((h >> 8) & 0xFFu);
        sync[(i * 4u) + 2u] = (char)(unsigned char)((h >> 16) & 0xFFu);
        sync[(i * 4u) + 3u] = (char)(unsigned char)((h >> 24) & 0xFFu);
    }
    cf_sink_write(out, "Obj\x01", 4u);
    aw_put_long(out, 2u);
    aw_put_text(out, "avro.codec", 10u);
    aw_put_text(out, "null", 4u);
    aw_put_text(out, "avro.schema", 11u);
    aw_put_text(out, made, schema);
    aw_put_long(out, 0u);
    cf_sink_write(out, sync, sizeof sync);
    aw_put_long(out, 1u);
    aw_put_text(out, &made[schema], w->d.n - schema);
    cf_sink_write(out, sync, sizeof sync);
}

cf_bool cfi_avro_encode(const cf_codec* self, const cf_dom* tree, size_t max_depth,
                        cf_sink* out, cf_error* err) {
    const cf_dom_node* const root = cf_dom_root(tree);
    size_t                   schema;
    aw_out                   w;
    cf_bool                  ok = CF_FALSE;

    (void)max_depth; /* cf_dom_write_within holds the tree to it */
    (void)memset(&w, 0, sizeof w);
    if (!cfi_te_open(&w.d, self, "Avro", err)) {
        return CF_FALSE;
    }
    if (cf_dom_kind(root) != CF_DOM_TABLE) {
        (void)cfi_te_fail(&w.d, root, CF_REASON_TOP_LEVEL,
                          "the top of an Avro file is a record, a table here");
    } else if (aw_nodes(&w, root) && aw_infer(&w) && aw_schema(&w)) {
        schema = w.d.n;
        ok     = aw_data(&w);
        if (ok != CF_FALSE) {
            aw_file(&w, schema, out);
        }
    } else {
        /* the error says why */
    }
    cf_arena_free(w.d.ar);
    return ok;
}

#endif /* CF_WITH_AVRO && CF_WITH_EMIT && CF_WITH_DOM */
