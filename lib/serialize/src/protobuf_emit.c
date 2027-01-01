/*
 * protobuf_emit.c - the writer of a Protocol Buffers message by a descriptor set (W-6),
 * linked only where CF_WITH_EMIT and CF_WITH_DOM are on. The schema's tables are
 * protobuf.c's. C89.
 *
 * A length stands before what it measures. So the message is written from its end to
 * its start, as upb does: when the first byte of a message has been written its length
 * is known, and nothing is counted in a pass of its own or moved. That asks for the
 * whole document, which a tree is and a row of events is not.
 *
 * A tree's nodes are linked forwards only. What is in a table, a list or a map is noted
 * when it is opened, and taken from the last one; the notes of what is open are one
 * stack.
 */

#include "binscan_internal.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_dom.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "number_internal.h"
#include "protobuf_internal.h"
#include "schema_internal.h"

#include <float.h>
#include <stddef.h>
#include <string.h>

#if CF_WITH_PROTOBUF && CF_WITH_EMIT && CF_WITH_DOM

typedef enum pw_state {
    PW_MESSAGE = 0,
    PW_LIST,
    PW_MAP,
    PW_ENTRY /* of a map, whose value is a message */
} pw_state;

/* What is open. */
typedef struct pw_open {
    pw_state           state;
    const cf_dom_node* node;
    unsigned           type;  /* a message's, and a map's entry's */
    unsigned           field; /* that it is a value of; the top one has none */
    unsigned           base;  /* its notes */
    unsigned           left;  /* how many are to be written */
    size_t             end;   /* how many bytes are behind it */
} pw_open;

/* A note: a node, and in a message the field that it is, from 0 in its type. */
typedef struct pw_note {
    const cf_dom_node* node;
    unsigned           field;
} pw_note;

typedef struct pw_out {
    cfi_bin        b; /* for the work storage and the error */
    cfi_pb_tables  t;
    cf_arena*      ar;
    unsigned char* buf; /* the message, at the end of it */
    size_t         cap;
    size_t         n;
    pw_open*       open;
    unsigned       nopen;
    unsigned       copen;
    pw_note*       notes;
    unsigned       nnotes;
    unsigned       cnotes;
    unsigned*      names; /* the fields and the symbols of a type by their names */
    unsigned       mask;
    cf_u64         turn;
} pw_out;

/* ---- the error ------------------------------------------------------------------- */

/* Where `node` is, in the last of the first `open` containers of the stack: "a.b[2].c".
 */
static void pw_path(const pw_out* w, unsigned open, const cf_dom_node* node, char* to,
                    size_t cap) {
    cf_sink  s;
    unsigned i;

    cf_sink_init(&s, to, cap);
    for (i = 1u; i <= open; ++i) {
        const pw_open* const in = &w->open[i - 1u];
        size_t               n  = 0u;
        const char*          name;

        if ((i < open) && (w->open[i].node == in->node)) {
            continue; /* a map's entry, which is its value */
        }
        name = cf_dom_name((i < open) ? w->open[i].node : node, &n);
        if (in->state == PW_LIST) {
            cf_sink_fmt(&s, "[%u]", in->left);
        } else if (name != NULL) {
            if (s.len != 0u) {
                cf_sink_putc(&s, '.');
            }
            cf_sink_write(&s, name, n);
        } else {
            /* the document itself */
        }
    }
    cf_sink_terminate(&s);
}

static CF_NOINLINE cf_bool pw_fail(const pw_out* w, const cf_dom_node* node, int reason,
                                   const char* what) {
    char path[CF_KEY_MAX];

    pw_path(w, w->nopen, node, path, sizeof path);
    (void)cf_error_set(w->b.err, CF_E_SOURCE, path, w->b.name, "%s: '%s': %s",
                       w->b.name, path, what);
    cf_error_place(w->b.err, reason, 0, 0);
    return CF_FALSE;
}

/* The message on top of the stack, which is `node`, has no `name`. */
static CF_NOINLINE cf_bool pw_lacks(const pw_out* w, const cf_dom_node* node,
                                    const pb_str* name) {
    char path[CF_KEY_MAX];

    pw_path(w, w->nopen - 1u, node, path, sizeof path);
    (void)cf_error_set(w->b.err, CF_E_SOURCE, path, w->b.name,
                       "%s: the message '%s' has to have '%S'", w->b.name, path,
                       name->p, name->n);
    cf_error_place(w->b.err, CF_REASON_STRUCTURE, 0, 0);
    return CF_FALSE;
}

/* ---- the bytes, each before the ones that are there ------------------------------ */

static CF_NOINLINE cf_bool pw_grow(pw_out* w, size_t n) {
    const size_t   want = w->n + n + 64u;
    const size_t   more = (want < w->cap) ? want : ((w->cap * 2u) + want);
    unsigned char* p    = NULL;

    if ((w->n <= (((size_t)-1) / 8u)) && (n <= (((size_t)-1) / 8u))) {
        p = (unsigned char*)cf_arena_alloc(w->ar, more);
    }
    if (p == NULL) {
        return cf_error_set(w->b.err, CF_E_MEMORY, NULL, w->b.name,
                            "no memory for the '%s' message", w->b.name);
    }
    if (w->n != 0u) {
        (void)memcpy(&p[more - w->n], &w->buf[w->cap - w->n], w->n);
    }
    w->buf = p;
    w->cap = more;
    return CF_TRUE;
}

/* Room for `n` more bytes. */
CF_INLINE cf_bool pw_room(pw_out* w, size_t n) {
    return ((w->cap - w->n) >= n) ? CF_TRUE : pw_grow(w, n);
}

static cf_bool pw_bytes(pw_out* w, const char* p, size_t n) {
    if (!pw_room(w, n)) {
        return CF_FALSE;
    }
    w->n += n;
    if (n != 0u) {
        (void)memcpy(&w->buf[w->cap - w->n], p, n);
    }
    return CF_TRUE;
}

CF_INLINE cf_bool pw_varint(pw_out* w, cf_u64 u) {
    unsigned char* p;
    cf_u64         x = u;
    size_t         n = 1u;
    size_t         i;

    while (x > 0x7Fu) {
        x >>= 7;
        ++n;
    }
    if (!pw_room(w, n)) {
        return CF_FALSE;
    }
    w->n += n;
    p = &w->buf[w->cap - w->n];
    x = u;
    for (i = 0u; (i + 1u) < n; ++i) {
        p[i] = (unsigned char)((x & 0x7Fu) | 0x80u);
        x >>= 7;
    }
    p[i] = (unsigned char)x;
    return CF_TRUE;
}

/* The `n` low bytes of a number, the lowest first. */
CF_INLINE cf_bool pw_fixed(pw_out* w, cf_u64 u, size_t n) {
    unsigned char* p;
    size_t         i;

    if (!pw_room(w, n)) {
        return CF_FALSE;
    }
    w->n += n;
    p = &w->buf[w->cap - w->n];
    for (i = 0u; i < n; ++i) {
        p[i] = (unsigned char)((u >> (8u * i)) & 0xFFu);
    }
    return CF_TRUE;
}

CF_INLINE cf_bool pw_tag(pw_out* w, unsigned number, unsigned wire) {
    return pw_varint(w, ((cf_u64)number << 3) | (cf_u64)wire);
}

/* ---- the names ------------------------------------------------------------------- */

static cf_u32 pw_hash(unsigned type, const char* p, size_t n) {
    return cfi_schema_hash(CFI_SCHEMA_HASH ^ (cf_u32)type, p, n);
}

static const pb_str* pw_named(const pw_out* w, unsigned at) {
    return (at < w->t.nfields) ? &w->t.fields[at].name
                               : &w->t.symbols[at - w->t.nfields].name;
}

/* Each field and each symbol under its type and its name; of two symbols of one name
   there is none, for the schema's compiler refuses them. */
static cf_bool pw_names(pw_out* w) {
    const unsigned n    = w->t.nfields + w->t.nsymbols;
    unsigned       size = 16u;
    unsigned       i;

    while ((size / 2u) <= n) { /* which cfi_schema_room holds to a quarter of them */
        size *= 2u;
    }
    w->names = (unsigned*)cfi_schema_again(&w->b, size, sizeof *w->names);
    if (w->names == NULL) {
        return CF_FALSE;
    }
    (void)memset(w->names, 0, (size_t)size * sizeof *w->names);
    w->mask = size - 1u;
    for (i = 0u; i < w->t.ntypes; ++i) {
        const pb_type* const t  = &w->t.types[i];
        unsigned             at = t->first;
        unsigned             k;

        if (t->symbols != CF_FALSE) {
            at += w->t.nfields;
        }
        for (k = 0u; k < t->n; ++k) {
            const pb_str* const s  = pw_named(w, at + k);
            unsigned            to = (unsigned)pw_hash(i, s->p, s->n) & w->mask;

            while (w->names[to] != 0u) {
                to = (to + 1u) & w->mask;
            }
            w->names[to] = at + k + 1u;
        }
    }
    return CF_TRUE;
}

/* What has the name in the type, from 0 in it; its `n` when there is none. */
static unsigned pw_find(const pw_out* w, unsigned type, const char* p, size_t n) {
    const pb_type* const t = &w->t.types[type];
    const unsigned       first =
        (t->symbols != CF_FALSE) ? (t->first + w->t.nfields) : t->first;
    unsigned at = (unsigned)pw_hash(type, p, n) & w->mask;

    while (w->names[at] != 0u) {
        const unsigned      i = w->names[at] - 1u;
        const pb_str* const s = pw_named(w, i);

        if ((i >= first) && ((i - first) < t->n) && (s->n == n) &&
            (memcmp(s->p, p, n) == 0)) {
            return i - first;
        }
        at = (at + 1u) & w->mask;
    }
    return t->n;
}

/* ---- a value --------------------------------------------------------------------- */

/* An integer as the kind's wire type has it; NULL, or what is wrong. */
static const char* pw_integer(pb_kind k, cf_i64 i, cf_u64* u) {
    const cf_bool below = (i < 0) ? CF_TRUE : CF_FALSE;
    cf_bool       ok    = CF_TRUE;

    *u = (below != CF_FALSE) ? ~(cf_u64)(-(i + 1)) : (cf_u64)i;
    switch ((int)k) {
    case PB_UINT64:
    case PB_F64:
        return (below != CF_FALSE) ? "a number below 0, and its type has no sign"
                                   : NULL;
    case PB_UINT32:
    case PB_F32:
        if (below != CF_FALSE) {
            return "a number below 0, and its type has no sign";
        }
        ok = (*u <= (cf_u64)PB_U32_MAX) ? CF_TRUE : CF_FALSE;
        break;
    case PB_INT32:
    case PB_ENUM:
    case PB_SF32:
    case PB_SINT32:
        ok = ((i >= (-(cf_i64)2147483647 - 1)) && (i <= (cf_i64)2147483647)) ? CF_TRUE
                                                                             : CF_FALSE;
        break;
    default: /* the signed of 64 bits */
        break;
    }
    if (ok == CF_FALSE) {
        return "a number past 32 bits";
    }
    if ((k == PB_SINT32) || (k == PB_SINT64)) {
        /* 0, -1, 1, -2: the sign is the lowest bit. */
        *u = (below != CF_FALSE) ? ((~*u << 1) | 1u) : (*u << 1);
    }
    return NULL;
}

#if CF_WITH_REAL
/* The texts that a reader has for the numbers that are not finite. */
static cf_bool pw_endless(const cf_text* t, double* d) {
    static const char* const names[] = {"inf", "-inf", "nan"};
    unsigned                 i;

    for (i = 0u; i < 3u; ++i) {
        if ((t->n == strlen(names[i])) && (memcmp(t->p, names[i], t->n) == 0)) {
            *d = cfi_f64_nonfinite(i == 2u, i == 1u);
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}
#endif

/* A number with a point, or a whole one that it holds as it is. */
static const char* pw_real(pb_kind k, const cf_value* v, cf_u64* u) {
#if CF_WITH_REAL
    double d = 0.0;

    if (v->type == CF_TYPE_REAL) {
        d = v->u.r;
    } else if (v->type == CF_TYPE_INT) {
        if ((v->u.i > ((cf_i64)1 << 53)) || (v->u.i < -((cf_i64)1 << 53))) {
            return "a whole number that no double holds";
        }
        d = (double)v->u.i;
    } else if ((v->type == CF_TYPE_TEXT) && pw_endless(&v->u.t, &d)) {
        /* as it was read */
    } else {
        return "its type is a number with a point";
    }
    if (k == PB_FLOAT) {
        float  f;
        cf_u32 bits = 0u;

        if (((d > (double)FLT_MAX) && (d <= DBL_MAX)) ||
            ((d < -(double)FLT_MAX) && (d >= -DBL_MAX))) {
            return "a number past what a float holds";
        }
        f = (float)d;
        (void)memcpy(&bits, &f, sizeof bits);
        *u = (cf_u64)bits;
    } else {
        (void)memcpy(u, &d, sizeof *u);
    }
    return NULL;
#else
    (void)k;
    (void)v;
    *u = 0u;
    return "this build has no floating point support";
#endif
}

/* The value of a field that is no message and no string, as its wire type has it. */
static const char* pw_number(const pw_out* w, const pb_field* f, const cf_value* v,
                             cf_u64* u) {
    *u = 0u;
    switch ((int)f->kind) {
    case PB_DOUBLE:
    case PB_FLOAT:
        return pw_real(f->kind, v, u);
    case PB_BYTES:
        return "bytes, which a configuration has no type for";
    case PB_BOOL:
        if (v->type != CF_TYPE_BOOL) {
            return "its type is a boolean";
        }
        *u = (v->u.b != CF_FALSE) ? 1u : 0u;
        return NULL;
    case PB_ENUM:
        if (v->type == CF_TYPE_TEXT) {
            const pb_type* const t = &w->t.types[f->type];
            const unsigned       i = pw_find(w, f->type, v->u.t.p, v->u.t.n);

            return (i == t->n)
                       ? "no value of its enum has that name"
                       : pw_integer(PB_ENUM, w->t.symbols[t->first + i].number, u);
        }
        break;
    default:
        break;
    }
    return (v->type == CF_TYPE_INT) ? pw_integer(f->kind, v->u.i, u)
                                    : "its type is a whole number";
}

/* The bytes of a number by its wire type. */
static cf_bool pw_put(pw_out* w, unsigned wire, cf_u64 u) {
    if (wire == PB_VARINT) {
        return pw_varint(w, u);
    }
    return pw_fixed(w, u, (wire == PB_FIXED64) ? 8u : 4u);
}

/* What a source without types wrote, a YAML file or an INI file, as its field's type
   has it; an enum's name stays one. */
static void pw_typed(const pw_out* w, const pb_field* f, const cf_dom_node* node,
                     cf_value* v) {
    const cf_text t  = v->u.t;
    cf_type       as = CF_TYPE_INT;

    if (!cfi_dom_textual(node) || (f->kind == PB_STRING) || (f->kind == PB_BYTES)) {
        return;
    }
    if (f->kind == PB_BOOL) {
        as = CF_TYPE_BOOL;
    } else if ((f->kind == PB_ENUM) &&
               (pw_find(w, f->type, t.p, t.n) != w->t.types[f->type].n)) {
        return;
    } else {
#if CF_WITH_REAL
        if ((f->kind == PB_DOUBLE) || (f->kind == PB_FLOAT)) {
            as = CF_TYPE_REAL;
        }
#endif
    }
    if (!cf_value_from_text(as, t.p, t.n, v)) {
        cf_value_text(v, t.p, t.n); /* which is no value of that type */
    }
}

/* A value, its tag before it where `tagged`; `*none` instead, where the field is one
   that is not written with its type's own value. */
static cf_bool pw_scalar(pw_out* w, const pb_field* f, const cf_dom_node* node,
                         cf_bool tagged, cf_bool leave) {
    const unsigned wire = cfi_protobuf_wire(f->kind);
    cf_value       v;
    cf_u64         u = 0u;

    if (!cf_dom_value(node, &v)) {
        return pw_fail(w, node, CF_REASON_STRUCTURE,
                       "a table or a list, and its type is a single value");
    }
    if (v.type == CF_TYPE_TEXT) {
        pw_typed(w, f, node, &v);
    }
    if (f->kind == PB_STRING) {
        if (v.type != CF_TYPE_TEXT) {
            return pw_fail(w, node, CF_REASON_STRUCTURE, "its type is a text");
        }
        if ((leave != CF_FALSE) && (v.u.t.n == 0u)) {
            return CF_TRUE;
        }
        if (!pw_bytes(w, v.u.t.p, v.u.t.n) || !pw_varint(w, (cf_u64)v.u.t.n)) {
            return CF_FALSE;
        }
    } else {
        const char* const bad = pw_number(w, f, &v, &u);

        if (bad != NULL) {
            return pw_fail(w, node, CF_REASON_STRUCTURE, bad);
        }
        if ((leave != CF_FALSE) && (u == 0u)) {
            return CF_TRUE;
        }
        if (!pw_put(w, wire, u)) {
            return CF_FALSE;
        }
    }
    return ((tagged == CF_FALSE) || pw_tag(w, f->number, wire)) ? CF_TRUE : CF_FALSE;
}

/* A map's key, which is the name of its value. */
static cf_bool pw_key(pw_out* w, const pb_field* f, const cf_dom_node* node) {
    const unsigned wire = cfi_protobuf_wire(f->kind);
    size_t         n    = 0u;
    const char*    p    = cf_dom_name(node, &n);
    const char*    bad  = NULL;
    cf_u64         u    = 0u;
    cf_i64         i    = 0;
    char           same[32];

    if (p == NULL) {
        return pw_fail(w, node, CF_REASON_STRUCTURE, "a map's value without a name");
    }
    if (f->kind == PB_STRING) {
        return (pw_bytes(w, p, n) && pw_varint(w, (cf_u64)n) &&
                pw_tag(w, f->number, PB_LEN))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    if (f->kind == PB_BOOL) {
        if ((n == 4u) && (memcmp(p, "true", 4u) == 0)) {
            u = 1u;
        } else if ((n != 5u) || (memcmp(p, "false", 5u) != 0)) {
            bad = "a map's key that is neither true nor false";
        } else {
            /* false */
        }
    } else if (cf_text_to_i64(p, n, &i, NULL) &&
               (cf_fmt(same, sizeof same, "%I", i) == n) && (memcmp(same, p, n) == 0)) {
        bad = pw_integer(f->kind, i, &u);
    } else {
        bad = "a map's key that is no whole number";
    }
    if (bad != NULL) {
        return pw_fail(w, node, CF_REASON_STRUCTURE, bad);
    }
    return (pw_put(w, wire, u) && pw_tag(w, f->number, wire)) ? CF_TRUE : CF_FALSE;
}

/* ---- what holds others ----------------------------------------------------------- */

static pw_note* pw_add(pw_out* w, const cf_dom_node* node, unsigned field) {
    pw_note* const to =
        (pw_note*)cfi_schema_room(&w->b, w->notes, w->nnotes, &w->cnotes, sizeof *to);

    if (to != NULL) {
        w->notes            = to;
        to[w->nnotes].node  = node;
        to[w->nnotes].field = field;
        ++w->nnotes;
    }
    return to;
}

static pw_open* pw_push(pw_out* w, pw_state state, const cf_dom_node* node,
                        unsigned field) {
    pw_open* const to =
        (pw_open*)cfi_schema_room(&w->b, w->open, w->nopen, &w->copen, sizeof *to);

    if (to == NULL) {
        return NULL;
    }
    w->open            = to;
    to[w->nopen].state = state;
    to[w->nopen].node  = node;
    to[w->nopen].type  = 0u;
    to[w->nopen].field = field;
    to[w->nopen].base  = w->nnotes;
    to[w->nopen].left  = 0u;
    to[w->nopen].end   = w->n;
    ++w->nopen;
    return &to[w->nopen - 1u];
}

/* Notes of a list's values, or a map's. */
static cf_bool pw_list(pw_out* w, pw_state state, const cf_dom_node* node,
                       unsigned field) {
    const cf_dom_node* in = cf_dom_first(node);
    pw_open* const     to = pw_push(w, state, node, field);

    if (to == NULL) {
        return CF_FALSE;
    }
    to->type = w->t.fields[field].type;
    while (in != NULL) {
        if (pw_add(w, in, 0u) == NULL) {
            return CF_FALSE;
        }
        in = cf_dom_next(in);
    }
    to->left = w->nnotes - to->base;
    return CF_TRUE;
}

/* The notes from `base` in the order of their fields. */
static cf_bool pw_sorted(pw_out* w, unsigned base) {
    const unsigned          n = w->nnotes - base;
    cfi_schema_order*       of;
    const cfi_schema_order* by;
    pw_note*                was;
    unsigned                i;

    for (i = 1u; i < n; ++i) {
        if (w->notes[base + i].field < w->notes[(base + i) - 1u].field) {
            break;
        }
    }
    if (i >= n) {
        return CF_TRUE;
    }
    of  = (cfi_schema_order*)cfi_schema_again(&w->b, n * 2u, sizeof *of);
    was = (pw_note*)cfi_schema_again(&w->b, n, sizeof *was);
    if ((of == NULL) || (was == NULL)) {
        return CF_FALSE;
    }
    (void)memcpy(was, &w->notes[base], (size_t)n * sizeof *was);
    for (i = 0u; i < n; ++i) {
        of[i].number = (cf_i64)was[i].field;
        of[i].at     = i;
    }
    by = cfi_schema_merge(of, n);
    for (i = 0u; i < n; ++i) {
        w->notes[base + i] = was[by[i].at];
    }
    return CF_TRUE;
}

/* Whether what the message has may be together: no field twice, one member of a oneof,
   and every required one. */
static cf_bool pw_whole(pw_out* w, const pw_open* in) {
    const pb_type* const t    = &w->t.types[in->type];
    unsigned             need = t->required;
    unsigned             i;

    ++w->turn;
    for (i = in->base; i < w->nnotes; ++i) {
        const pw_note* const  x = &w->notes[i];
        const pb_field* const f = &w->t.fields[t->first + x->field];

        if ((i > in->base) && (w->notes[i - 1u].field == x->field)) {
            return pw_fail(w, x->node, CF_REASON_DUPLICATE_KEY, "it is given twice");
        }
        if (f->oneof != 0u) {
            pb_oneof* const of = &w->t.oneofs[f->oneof - 1u];

            if (of->turn == w->turn) {
                return pw_fail(w, x->node, CF_REASON_STRUCTURE,
                               "another member of its oneof is given too");
            }
            of->turn = w->turn;
        }
        if (f->required != CF_FALSE) {
            --need;
        }
    }
    if (need != 0u) {
        unsigned at = in->base;

        for (i = 0u; i < t->n; ++i) {
            const pb_field* const f = &w->t.fields[t->first + i];

            if ((at < w->nnotes) && (w->notes[at].field == i)) {
                ++at;
            } else if (f->required != CF_FALSE) {
                return pw_lacks(w, in->node, &f->name);
            } else {
                /* it may be left out */
            }
        }
    }
    return CF_TRUE;
}

/* A message: its members by their fields. One that is null is not there. */
static cf_bool pw_message(pw_out* w, const cf_dom_node* node, unsigned type,
                          unsigned field) {
    const pb_type* const t    = &w->t.types[type];
    const cf_dom_node*   in   = cf_dom_first(node);
    unsigned             next = 0u;
    unsigned             top;

    if (cf_dom_kind(node) != CF_DOM_TABLE) {
        return pw_fail(w, node, CF_REASON_STRUCTURE,
                       "its type is a message, a table here");
    }
    if (pw_push(w, PW_MESSAGE, node, field) == NULL) {
        return CF_FALSE;
    }
    top               = w->nopen - 1u;
    w->open[top].type = type;
    while (in != NULL) {
        size_t      n = 0u;
        const char* p = cf_dom_name(in, &n);
        unsigned    at;
        cf_value    v;

        if ((next < t->n) && (w->t.fields[t->first + next].name.n == n) &&
            (memcmp(w->t.fields[t->first + next].name.p, p, n) == 0)) {
            at = next; /* mostly they are in order */
        } else {
            at = pw_find(w, type, p, n);
        }
        if (at == t->n) {
            return pw_fail(w, in, CF_REASON_STRUCTURE,
                           "its message has no field of that name");
        }
        if ((!cf_dom_value(in, &v) || (v.type != CF_TYPE_NULL)) &&
            (pw_add(w, in, at) == NULL)) {
            return CF_FALSE;
        }
        next = at + 1u;
        in   = cf_dom_next(in);
    }
    w->open[top].left = w->nnotes - w->open[top].base;
    return (pw_sorted(w, w->open[top].base) && pw_whole(w, &w->open[top])) ? CF_TRUE
                                                                           : CF_FALSE;
}

/* A value that is a message, under its field's tag when it is closed. */
static cf_bool pw_nested(pw_out* w, unsigned field, const cf_dom_node* node) {
    const pb_field* const f = &w->t.fields[field];

    if ((f->says.messages == 2u) && !pw_tag(w, f->number, PB_END)) {
        return CF_FALSE;
    }
    return pw_message(w, node, f->type, field);
}

static cf_bool pw_is_message(const pb_field* f) {
    return ((f->kind == PB_MESSAGE) || (f->kind == PB_GROUP)) ? CF_TRUE : CF_FALSE;
}

/* The numbers of a packed list, in one value. */
static cf_bool pw_packed(pw_out* w, unsigned field, const cf_dom_node* node) {
    const pb_field* const f = &w->t.fields[field];

    if (!pw_list(w, PW_LIST, node, field)) {
        return CF_FALSE;
    }
    while (w->open[w->nopen - 1u].left != 0u) {
        pw_open* const in = &w->open[w->nopen - 1u];

        --in->left;
        if (!pw_scalar(w, f, w->notes[in->base + in->left].node, CF_FALSE, CF_FALSE)) {
            return CF_FALSE;
        }
    }
    --w->nopen;
    w->nnotes = w->open[w->nopen].base;
    if (w->n == w->open[w->nopen].end) {
        return CF_TRUE; /* an empty list is not written */
    }
    return (pw_varint(w, (cf_u64)(w->n - w->open[w->nopen].end)) &&
            pw_tag(w, f->number, PB_LEN))
               ? CF_TRUE
               : CF_FALSE;
}

/* A field of the message that is open. */
static cf_bool pw_field(pw_out* w, unsigned field, const cf_dom_node* node) {
    const pb_field* const f = &w->t.fields[field];

    if (f->repeated == CF_FALSE) {
        return pw_is_message(f)
                   ? pw_nested(w, field, node)
                   : pw_scalar(w, f, node, CF_TRUE,
                               (f->says.presence == 2u) ? CF_TRUE : CF_FALSE);
    }
    if (pw_is_message(f) && (w->t.types[f->type].map != CF_FALSE)) {
        return (cf_dom_kind(node) == CF_DOM_TABLE)
                   ? pw_list(w, PW_MAP, node, field)
                   : pw_fail(w, node, CF_REASON_STRUCTURE,
                             "its type is a map, a table here");
    }
    if (cf_dom_kind(node) != CF_DOM_ARRAY) {
        return pw_fail(w, node, CF_REASON_STRUCTURE, "its type is a list");
    }
    return (f->says.lists == 1u) ? pw_packed(w, field, node)
                                 : pw_list(w, PW_LIST, node, field);
}

/* The head of an entry whose value is written: its key, its length and its tag. */
static cf_bool pw_entry(pw_out* w, const pw_open* map, const cf_dom_node* node,
                        size_t end) {
    const unsigned number = w->t.fields[map->field].number;

    return (pw_key(w, &w->t.fields[w->t.types[map->type].first], node) &&
            pw_varint(w, (cf_u64)(w->n - end)) && pw_tag(w, number, PB_LEN))
               ? CF_TRUE
               : CF_FALSE;
}

/* What is open has nothing more: its length or its start, and its tag. */
static cf_bool pw_close(pw_out* w) {
    const pw_open         in = w->open[w->nopen - 1u];
    const pb_field* const f  = &w->t.fields[in.field];

    --w->nopen;
    w->nnotes = in.base;
    if ((in.state != PW_MESSAGE) || (w->nopen == 0u)) {
        return CF_TRUE;
    }
    if (f->says.messages == 2u) {
        return pw_tag(w, f->number, PB_START);
    }
    return (pw_varint(w, (cf_u64)(w->n - in.end)) && pw_tag(w, f->number, PB_LEN))
               ? CF_TRUE
               : CF_FALSE;
}

/* One step in the container that is open. */
static cf_bool pw_step(pw_out* w) {
    pw_open* const in = &w->open[w->nopen - 1u];
    pw_note        x;
    unsigned       value;

    if (in->state == PW_ENTRY) {
        const pw_open was = *in;

        --w->nopen;
        return pw_entry(w, &w->open[w->nopen - 1u], was.node, was.end);
    }
    if (in->left == 0u) {
        return pw_close(w);
    }
    --in->left;
    x = w->notes[in->base + in->left];
    if (in->state == PW_MESSAGE) {
        return pw_field(w, w->t.types[in->type].first + x.field, x.node);
    }
    if (in->state == PW_LIST) {
        return pw_is_message(&w->t.fields[in->field])
                   ? pw_nested(w, in->field, x.node)
                   : pw_scalar(w, &w->t.fields[in->field], x.node, CF_TRUE, CF_FALSE);
    }
    value = w->t.types[in->type].first + 1u;
    if (pw_is_message(&w->t.fields[value])) {
        return ((pw_push(w, PW_ENTRY, x.node, in->field) != NULL) &&
                pw_nested(w, value, x.node))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    {
        const size_t end = w->n;

        return (pw_scalar(w, &w->t.fields[value], x.node, CF_TRUE, CF_FALSE) &&
                pw_entry(w, &w->open[w->nopen - 1u], x.node, end))
                   ? CF_TRUE
                   : CF_FALSE;
    }
}

static void* pw_lend(void* ctx, size_t n) {
    return cf_arena_alloc((cf_arena*)ctx, n);
}

cf_bool cfi_protobuf_encode(const cf_codec* self, const cf_dom* tree, size_t max_depth,
                            cf_sink* out, cf_error* err) {
    const cf_codec_schema* const schema = (const cf_codec_schema*)self->data;
    cf_doc_sink                  lend;
    cf_blob                      none;
    pw_out                       w;
    cf_bool                      ok;

    (void)max_depth; /* cf_dom_write_within holds the tree to it */
    (void)memset(&w, 0, sizeof w);
    (void)memset(&lend, 0, sizeof lend);
    (void)memset(&none, 0, sizeof none);
    w.ar = cf_arena_new(NULL, 0u);
    if (w.ar == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, self->name,
                            "no memory for the '%s' message", self->name);
    }
    lend.size         = sizeof lend;
    lend.ctx          = w.ar;
    lend.reserve_work = pw_lend;
    none.name         = self->name;
    cfi_bin_blob(&w.b, &none, &lend, "Protobuf", "<protobuf>", err);
    ok = (cfi_protobuf_tables(schema, &lend, &w.t, err) && pw_names(&w) &&
          pw_message(&w, cf_dom_root(tree), 0u, 0u))
             ? CF_TRUE
             : CF_FALSE;
    while ((ok != CF_FALSE) && (w.nopen != 0u)) {
        ok = pw_step(&w);
    }
    if ((ok != CF_FALSE) && (w.n != 0u)) {
        cf_sink_write(out, (const char*)&w.buf[w.cap - w.n], w.n);
    }
    cf_arena_free(w.ar);
    return ok;
}

#endif /* CF_WITH_PROTOBUF && CF_WITH_EMIT && CF_WITH_DOM */
