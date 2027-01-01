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

#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_dom.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "dom_internal.h"
#include "protobuf_internal.h"
#include "schema_internal.h"
#include "tree_emit_internal.h"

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

typedef struct pw_out {
    cfi_te         d; /* the document, and the names and members of it */
    cfi_pb_tables  t;
    unsigned char* buf; /* the message, at the end of it */
    size_t         cap;
    size_t         n;
    size_t         front; /* the bytes of a packed list, at the start of it */
    pw_open*       open;
    unsigned       nopen;
    unsigned       copen;
    cf_u64         turn;
} pw_out;

/* ---- the bytes, each before the ones that are there ------------------------------ */

static CF_NOINLINE cf_bool pw_grow(pw_out* w, size_t n) {
    const size_t   want = w->n + w->front + n + 64u;
    const size_t   more = (want < w->cap) ? want : ((w->cap * 2u) + want);
    unsigned char* p    = NULL;

    if ((w->n <= (((size_t)-1) / 8u)) && (n <= (((size_t)-1) / 8u))) {
        p = (unsigned char*)cf_arena_alloc(w->d.ar, more);
    }
    if (p == NULL) {
        return cf_error_set(w->d.b.err, CF_E_MEMORY, NULL, w->d.b.name,
                            "no memory for the '%s' message", w->d.b.name);
    }
    if (w->n != 0u) {
        (void)memcpy(&p[more - w->n], &w->buf[w->cap - w->n], w->n);
    }
    if (w->front != 0u) {
        (void)memcpy(p, w->buf, w->front);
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
    if (!pw_room(w, 10u)) {
        return CF_FALSE;
    }
    if (u <= 0x7Fu) {
        ++w->n;
        w->buf[w->cap - w->n] = (unsigned char)u;
#if CF_WORD_LITTLE
    } else if (u < ((cf_u64)1 << CFI_TE_GROUPS)) {
        /* The word's last bytes are the number's: what is before them is room. */
        unsigned     n  = 0u;
        cf_u64       x  = cfi_te_groups(u, &n);
        const size_t at = w->cap - w->n - sizeof x;

        x = x << (8u * (8u - n));
        (void)memcpy(&w->buf[at], &x, sizeof x);
        w->n += (size_t)n;
#endif
    } else {
        unsigned char part[10];
        const size_t  n = cfi_te_varint(part, u);

        w->n += n;
        (void)memcpy(&w->buf[w->cap - w->n], part, n);
    }
    return CF_TRUE;
}

/* The `n` low bytes of a number, 4 or 8 of them, the lowest first. */
CF_INLINE cf_bool pw_fixed(pw_out* w, cf_u64 u, size_t n) {
    if (!pw_room(w, n)) {
        return CF_FALSE;
    }
    w->n += n;
    cfi_te_fixed(&w->buf[w->cap - w->n], u, n);
    return CF_TRUE;
}

CF_INLINE cf_bool pw_tag(pw_out* w, unsigned number, unsigned wire) {
    return pw_varint(w, ((cf_u64)number << 3) | (cf_u64)wire);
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

/* The value of a field that is no message and no string, as its wire type has it. */
static const char* pw_number(const pw_out* w, const pb_field* f, const cf_value* v,
                             cf_u64* u) {
    *u = 0u;
    switch ((int)f->kind) {
    case PB_DOUBLE:
    case PB_FLOAT:
        return cfi_te_point((f->kind == PB_FLOAT) ? CF_TRUE : CF_FALSE, v, u);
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
            const unsigned       i = cfi_te_find(&w->d, f->type, v->u.t.p, v->u.t.n);

            return (i == CFI_TREE_NONE)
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
    cf_type as = CF_TYPE_INT;

    if ((f->kind == PB_STRING) || (f->kind == PB_BYTES)) {
        return;
    }
    if (f->kind == PB_BOOL) {
        as = CF_TYPE_BOOL;
    } else if ((f->kind == PB_ENUM) &&
               (cfi_te_find(&w->d, f->type, v->u.t.p, v->u.t.n) != CFI_TREE_NONE)) {
        return;
    } else {
#if CF_WITH_REAL
        if ((f->kind == PB_DOUBLE) || (f->kind == PB_FLOAT)) {
            as = CF_TYPE_REAL;
        }
#endif
    }
    cfi_te_typed(node, as, v);
}

/* The value of `node` as the wire type of `f` has it, for a field that is no text. */
static cf_bool pw_told(pw_out* w, const pb_field* f, const cf_dom_node* node,
                       cf_u64* u) {
    cf_value    v;
    const char* bad;

    if (dom_is(node, CF_DOM_SCALAR) && (node->u.value.type == CF_TYPE_INT) &&
        (f->kind == PB_INT64)) {
        const cf_i64 i = node->u.value.u.i;

        (void)memcpy(u, &i, sizeof *u);
        return CF_TRUE;
    }
    if (!dom_is(node, CF_DOM_SCALAR)) {
        return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                           "a table or a list, and its type is a single value");
    }
    v = node->u.value;
    if (v.type == CF_TYPE_TEXT) {
        pw_typed(w, f, node, &v);
    }
    bad = pw_number(w, f, &v, u);
    return (bad == NULL) ? CF_TRUE : cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE, bad);
}

/* A value, its tag before it where `tagged`; `*none` instead, where the field is one
   that is not written with its type's own value. */
static cf_bool pw_scalar(pw_out* w, const pb_field* f, const cf_dom_node* node,
                         cf_bool tagged, cf_bool leave) {
    const unsigned wire = cfi_protobuf_wire(f->kind);
    cf_u64         u    = 0u;

    if (f->kind != PB_STRING) {
        if (!pw_told(w, f, node, &u)) {
            return CF_FALSE;
        }
        if ((leave != CF_FALSE) && (u == 0u)) {
            return CF_TRUE;
        }
        if (!pw_put(w, wire, u)) {
            return CF_FALSE;
        }
    } else {
        const cf_text* const t = &node->u.value.u.t;

        if (!dom_is(node, CF_DOM_SCALAR)) {
            return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                               "a table or a list, and its type is a single value");
        }
        if (node->u.value.type != CF_TYPE_TEXT) {
            return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE, "its type is a text");
        }
        if ((leave != CF_FALSE) && (t->n == 0u)) {
            return CF_TRUE;
        }
        if (!pw_bytes(w, t->p, t->n) || !pw_varint(w, (cf_u64)t->n)) {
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

    if (p == NULL) {
        return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                           "a map's value without a name");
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
    } else if (cfi_te_whole(p, n, &i)) {
        bad = pw_integer(f->kind, i, &u);
    } else {
        bad = "a map's key that is no whole number";
    }
    if (bad != NULL) {
        return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE, bad);
    }
    return (pw_put(w, wire, u) && pw_tag(w, f->number, wire)) ? CF_TRUE : CF_FALSE;
}

/* ---- what holds others ----------------------------------------------------------- */

static pw_open* pw_push(pw_out* w, pw_state state, const cf_dom_node* node,
                        unsigned field) {
    pw_open* const to =
        (pw_open*)cfi_schema_room(&w->d.b, w->open, w->nopen, &w->copen, sizeof *to);

    if (to == NULL) {
        return NULL;
    }
    w->open            = to;
    to[w->nopen].state = state;
    to[w->nopen].node  = node;
    to[w->nopen].type  = 0u;
    to[w->nopen].field = field;
    to[w->nopen].base  = w->d.nnotes;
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
        if (!cfi_te_note_add(&w->d, in, 0u)) {
            return CF_FALSE;
        }
        in = cf_dom_next(in);
    }
    to->left = w->d.nnotes - to->base;
    return CF_TRUE;
}

/* Whether what the message has may be together: one member of a oneof, and every
   required field. */
static cf_bool pw_whole(pw_out* w, const pw_open* in) {
    const pb_type* const t    = &w->t.types[in->type];
    unsigned             need = t->required;
    unsigned             i;

    ++w->turn;
    for (i = in->base; i < w->d.nnotes; ++i) {
        const cfi_te_note* const x = &w->d.notes[i];
        const pb_field* const    f = &w->t.fields[t->first + x->field];

        if (f->oneof != 0u) {
            pb_oneof* const of = &w->t.oneofs[f->oneof - 1u];

            if (of->turn == w->turn) {
                return cfi_te_fail(&w->d, x->node, CF_REASON_STRUCTURE,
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

            if ((at < w->d.nnotes) && (w->d.notes[at].field == i)) {
                ++at;
            } else if (f->required != CF_FALSE) {
                return cfi_te_lacks(&w->d, in->node, f->name.p, f->name.n);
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
    unsigned top;

    if (cf_dom_kind(node) != CF_DOM_TABLE) {
        return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                           "its type is a message, a table here");
    }
    if (pw_push(w, PW_MESSAGE, node, field) == NULL) {
        return CF_FALSE;
    }
    top               = w->nopen - 1u;
    w->open[top].type = type;
    if (!cfi_te_members(&w->d, node, type)) {
        return CF_FALSE;
    }
    w->open[top].left = w->d.nnotes - w->open[top].base;
    return pw_whole(w, &w->open[top]);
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

/* The numbers of a packed list, in one value. No number has a length before it, so they
   are written from the first to the last, at the free start of the buffer, and then
   moved to where they belong: nothing is noted of each. */
static cf_bool pw_packed(pw_out* w, unsigned field, const cf_dom_node* node) {
    const pb_field* const f    = &w->t.fields[field];
    const unsigned        wire = cfi_protobuf_wire(f->kind);
    const size_t          each = (wire == PB_FIXED64) ? 8u : 4u;
    const cf_dom_node*    in   = dom_first(node);
    size_t                n;

    w->front = 0u;
    for (; in != NULL; in = in->next) {
        cf_u64 u = 0u;

        if (((w->cap - w->n) - w->front) < 10u) {
            if (!pw_grow(w, 10u)) {
                return CF_FALSE;
            }
        }
        if (!pw_told(w, f, in, &u)) {
            return CF_FALSE;
        }
        if (wire == PB_VARINT) {
            w->front += cfi_te_varint(&w->buf[w->front], u);
        } else {
            cfi_te_fixed(&w->buf[w->front], u, each);
            w->front += each;
        }
    }
    n        = w->front;
    w->front = 0u;
    if (n == 0u) {
        return CF_TRUE; /* an empty list is not written */
    }
    w->n += n;
    (void)memmove(&w->buf[w->cap - w->n], w->buf, n);
    return (pw_varint(w, (cf_u64)n) && pw_tag(w, f->number, PB_LEN)) ? CF_TRUE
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
        if (cf_dom_kind(node) != CF_DOM_TABLE) {
            return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                               "its type is a map, a table here");
        }
        return (cfi_te_apart(&w->d, node) && pw_list(w, PW_MAP, node, field))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    if (cf_dom_kind(node) != CF_DOM_ARRAY) {
        return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE, "its type is a list");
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
    w->d.nnotes = in.base;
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
    cfi_te_note    x;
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
    x = w->d.notes[in->base + in->left];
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

/* Each field and each symbol under its type and its name. */
static cf_bool pw_names(pw_out* w) {
    unsigned i;
    unsigned k;

    if (!cfi_te_names(&w->d, w->t.nfields + w->t.nsymbols)) {
        return CF_FALSE;
    }
    for (i = 0u; i < w->t.ntypes; ++i) {
        const pb_type* const t = &w->t.types[i];

        for (k = 0u; k < t->n; ++k) {
            const pb_str* const s = (t->symbols != CF_FALSE)
                                        ? &w->t.symbols[t->first + k].name
                                        : &w->t.fields[t->first + k].name;

            cfi_te_named(&w->d, i, k, s->p, s->n);
        }
    }
    return CF_TRUE;
}

cf_bool cfi_protobuf_encode(const cf_codec* self, const cf_dom* tree, size_t max_depth,
                            cf_sink* out, cf_error* err) {
    const cf_codec_schema* const schema = (const cf_codec_schema*)self->data;
    pw_out                       w;
    unsigned char*               own = NULL;
    cf_bool                      ok;

    (void)max_depth; /* cf_dom_write_within holds the tree to it */
    (void)memset(&w, 0, sizeof w);
    if (!cfi_te_open(&w.d, self, "Protobuf", err)) {
        return CF_FALSE;
    }
    if ((out->buf != NULL) && (out->cap > (out->len + 1u))) {
        /* The sink's own room, which nothing has read: most messages fit in it, and
           then no other is taken and no byte of it is new to the processor. */
        own   = (unsigned char*)&out->buf[out->len];
        w.buf = own;
        w.cap = out->cap - out->len - 1u;
    }
    ok = (cfi_protobuf_tables(schema, &w.d.lend, &w.t, err) && pw_names(&w) &&
          pw_message(&w, cf_dom_root(tree), 0u, 0u))
             ? CF_TRUE
             : CF_FALSE;
    while ((ok != CF_FALSE) && (w.nopen != 0u)) {
        ok = pw_step(&w);
    }
    if ((ok != CF_FALSE) && (w.n != 0u) && (own != NULL) && (w.buf == own)) {
        (void)memmove(own, &own[w.cap - w.n], w.n);
        out->len += w.n;
    } else if ((ok != CF_FALSE) && (w.n != 0u)) {
        cf_sink_write(out, (const char*)&w.buf[w.cap - w.n], w.n);
    } else {
        /* nothing to write */
    }
    cf_arena_free(w.d.ar);
    return ok;
}

#endif /* CF_WITH_PROTOBUF && CF_WITH_EMIT && CF_WITH_DOM */
