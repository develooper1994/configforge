/*
 * thrift_emit.c - the writer of Thrift's binary and compact protocols by its compiler's
 * JSON (W-7), linked only where CF_WITH_EMIT and CF_WITH_DOM are on. The schema's
 * tables are thrift.c's. C89.
 *
 * A struct is its fields in the order of their numbers and a mark at its end; a list, a
 * set and a map have how many they hold before them, which a tree knows. So the
 * document is written from its start to its end, in one pass.
 */

#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_dom.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "schema_internal.h"
#include "thrift_internal.h"
#include "tree_emit_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_THRIFT && CF_WITH_EMIT && CF_WITH_DOM

/* What is open. */
typedef struct tw_open {
    th_kind            kind;
    unsigned           of;   /* the struct, or the type of a list, a set and a map */
    const cf_dom_node* next; /* of the others: what is to be written */
    unsigned           base; /* of a struct: its members are the notes from here */
    unsigned           at;
    cf_i64             id; /* the last field's */
} tw_open;

typedef struct tw_out {
    cfi_te    d;
    th_scan   s; /* the schema; no document is read */
    tw_open*  open;
    unsigned  nopen;
    unsigned  copen;
    unsigned* listed; /* whether the names of a struct or an enum are among the names */
} tw_out;

/* ---- the bytes ------------------------------------------------------------------- */

CF_INLINE cf_bool tw_byte(tw_out* w, unsigned c) {
    unsigned char* const to = cfi_te_room(&w->d, 1u);

    if (to == NULL) {
        return CF_FALSE;
    }
    to[0] = (unsigned char)c;
    return CF_TRUE;
}

/* The `n` low bytes of `u`, the highest first. */
CF_INLINE cf_bool tw_big(tw_out* w, cf_u64 u, size_t n) {
    unsigned char* const to = cfi_te_room(&w->d, n);
    cf_u64               x  = u;
    size_t               i  = n;

    if (to == NULL) {
        return CF_FALSE;
    }
    while (i != 0u) {
        --i;
        to[i] = (unsigned char)(x & 0xFFu);
        x >>= 8;
    }
    return CF_TRUE;
}

CF_INLINE cf_bool tw_varint(tw_out* w, cf_u64 u) {
    unsigned char  part[10];
    size_t         n = 0u;
    cf_u64         x = u;
    unsigned char* to;

    while (x > 0x7Fu) {
        part[n] = (unsigned char)((x & 0x7Fu) | 0x80u);
        x >>= 7;
        ++n;
    }
    part[n] = (unsigned char)x;
    ++n;
    to = cfi_te_room(&w->d, n);
    if (to == NULL) {
        return CF_FALSE;
    }
    (void)memcpy(to, part, n);
    return CF_TRUE;
}

/* An integer of TH_BYTE to TH_I64, which is in its range. */
static cf_bool tw_integer(tw_out* w, th_kind kind, cf_i64 i) {
    cf_u64 u;
    size_t n = 8u;

    (void)memcpy(&u, &i, sizeof u);
    if (kind == TH_BYTE) {
        return tw_byte(w, (unsigned)(u & 0xFFu));
    }
    if (w->s.compact != CF_FALSE) {
        /* 0, -1, 1, -2: the sign is the lowest bit. */
        return tw_varint(w, (i < 0) ? ((~u << 1) | 1u) : (u << 1));
    }
    if (kind == TH_I16) {
        n = 2u;
    } else if (kind == TH_I32) {
        n = 4u;
    } else {
        /* 64 bits */
    }
    return tw_big(w, u, n);
}

/* How many, which a reader holds to 31 bits. */
static cf_bool tw_count(tw_out* w, const cf_dom_node* node, size_t n) {
    if (n > (size_t)0x7FFFFFFFu) {
        return cfi_te_fail(&w->d, node, CF_REASON_BUDGET,
                           "more than 31 bits can count");
    }
    return (w->s.compact != CF_FALSE) ? tw_varint(w, (cf_u64)n)
                                      : tw_big(w, (cf_u64)n, 4u);
}

/* The protocol's number of a kind. */
static unsigned tw_code(const tw_out* w, th_kind kind) {
    /* By th_kind: a binary is a string on the wire, and an enum an i32. */
    static const unsigned char binary[]  = {0u,  2u,  3u,  6u,  8u,  10u, 4u, 11u,
                                            16u, 12u, 15u, 14u, 13u, 11u, 8u};
    static const unsigned char compact[] = {0u,  1u,  3u, 4u,  5u,  6u, 7u, 8u,
                                            13u, 12u, 9u, 10u, 11u, 8u, 5u};

    return (w->s.compact != CF_FALSE) ? (unsigned)compact[(unsigned)kind]
                                      : (unsigned)binary[(unsigned)kind];
}

/* ---- a value --------------------------------------------------------------------- */

/* The names of `n` things from `first` on, once; `of` is their number among the names.
 */
static void tw_list_names(tw_out* w, unsigned of, const th_def* d, cf_bool symbols) {
    if (w->listed[of] == 0u) {
        unsigned i;

        w->listed[of] = 1u;
        for (i = 0u; i < d->n; ++i) {
            const th_str* const s = (symbols != CF_FALSE)
                                        ? &w->s.symbols[d->first + i].name
                                        : &w->s.fields[d->first + i].name;

            cfi_te_named(&w->d, of, i, s->p, s->n);
        }
    }
}

/* An enum's value by the name; `*found` when it has one. */
static cf_bool tw_symbol(tw_out* w, unsigned type, const char* p, size_t n,
                         cf_bool* found, cf_i64* i) {
    unsigned      which = 0u;
    unsigned      at;
    const th_def* d;

    *found = CF_FALSE;
    if (!cfi_thrift_enum(&w->s, type, &which)) {
        return CF_FALSE;
    }
    d = &w->s.enums.is[which];
    tw_list_names(w, w->s.structs.n + which, d, CF_TRUE);
    at = cfi_te_find(&w->d, w->s.structs.n + which, p, n);
    if (at != CFI_TREE_NONE) {
        *i     = w->s.symbols[d->first + at].number;
        *found = CF_TRUE;
    }
    return CF_TRUE;
}

static cf_bool tw_ranged(tw_out* w, const cf_dom_node* node, th_kind kind, cf_i64 i) {
    cf_i64 most = 0;

    if (kind == TH_BYTE) {
        most = 127;
    } else if (kind == TH_I16) {
        most = 32767;
    } else if (kind == TH_I32) {
        most = (cf_i64)2147483647;
    } else {
        /* as wide as a value is */
    }
    if ((most != 0) && ((i > most) || (i < (-most - 1)))) {
        return cfi_te_fail(&w->d, node, CF_REASON_NUMBER_RANGE,
                           "a number past the bits of its type");
    }
    return tw_integer(w, kind, i);
}

static cf_bool tw_double(tw_out* w, const cf_dom_node* node, const cf_value* v) {
#if CF_WITH_REAL
    double            d   = 0.0;
    const char* const bad = cfi_te_real(v, &d);
    cf_u64            u;
    cf_u64            turned = 0u;
    unsigned          i;

    if (bad != NULL) {
        return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE, bad);
    }
    u = cf_f64_bits(d);
    if (w->s.compact == CF_FALSE) {
        return tw_big(w, u, 8u);
    }
    for (i = 0u; i < 8u; ++i) { /* which has the low byte first */
        turned = (turned << 8) | (u & 0xFFu);
        u >>= 8;
    }
    return tw_big(w, turned, 8u);
#else
    (void)v;
    return cfi_te_fail(&w->d, node, CF_REASON_UNSUPPORTED,
                       "this build has no floating point support");
#endif
}

static unsigned tw_hex(char c) {
    unsigned x = 16u;

    if ((c >= '0') && (c <= '9')) {
        x = (unsigned)(c - '0');
    } else if ((c >= 'a') && (c <= 'f')) {
        x = (unsigned)(c - 'a') + 10u;
    } else if ((c >= 'A') && (c <= 'F')) {
        x = (unsigned)(c - 'A') + 10u;
    } else {
        /* none */
    }
    return x;
}

/* 00112233-4455-6677-8899-aabbccddeeff as sixteen bytes. */
static cf_bool tw_uuid(tw_out* w, const cf_dom_node* node, const char* p, size_t n) {
    unsigned char part[16];
    size_t        to = 0u;
    size_t        i  = 0u;
    cf_bool       ok = (n == 36u) ? CF_TRUE : CF_FALSE;

    while ((ok != CF_FALSE) && (i < n)) {
        if ((i == 8u) || (i == 13u) || (i == 18u) || (i == 23u)) {
            ok = (p[i] == '-') ? CF_TRUE : CF_FALSE;
            ++i;
        } else {
            const unsigned high = tw_hex(p[i]);
            const unsigned low  = tw_hex(p[i + 1u]);

            ok       = ((high < 16u) && (low < 16u)) ? CF_TRUE : CF_FALSE;
            part[to] = (unsigned char)(((high << 4) | low) & 0xFFu);
            ++to;
            i += 2u;
        }
    }
    if (ok != CF_FALSE) {
        unsigned char* const at = cfi_te_room(&w->d, 16u);

        if (at == NULL) {
            return CF_FALSE;
        }
        (void)memcpy(at, part, 16u);
        return CF_TRUE;
    }
    return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                       "its type is a UUID, 00112233-4455-6677-8899-aabbccddeeff");
}

static cf_bool tw_string(tw_out* w, const cf_dom_node* node, const char* p, size_t n) {
    unsigned char* to;

    if (!tw_count(w, node, n)) {
        return CF_FALSE;
    }
    to = cfi_te_room(&w->d, n);
    if (to == NULL) {
        return CF_FALSE;
    }
    if (n != 0u) {
        (void)memcpy(to, p, n);
    }
    return CF_TRUE;
}

/* A boolean out of a field's head, which the compact protocol has it in. */
static cf_bool tw_yes(tw_out* w, cf_bool yes) {
    const unsigned no = (w->s.compact != CF_FALSE) ? 2u : 0u;

    return tw_byte(w, (yes != CF_FALSE) ? 1u : no);
}

/* A value that holds no others. */
static cf_bool tw_scalar(tw_out* w, unsigned type, const cf_dom_node* node) {
    const th_kind kind  = w->s.types[type].kind;
    cf_bool       found = CF_FALSE;
    cf_i64        i     = 0;
    cf_value      v;

    if (!cf_dom_value(node, &v)) {
        return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                           "a table or a list, and its type is a single value");
    }
    switch ((int)kind) {
    case TH_BOOL:
        cfi_te_typed(node, CF_TYPE_BOOL, &v);
        return (v.type == CF_TYPE_BOOL) ? tw_yes(w, v.u.b)
                                        : cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                                                      "its type is a boolean");
    case TH_DOUBLE:
#if CF_WITH_REAL
        cfi_te_typed(node, CF_TYPE_REAL, &v);
#endif
        return tw_double(w, node, &v);
    case TH_BINARY:
        return cfi_te_fail(&w->d, node, CF_REASON_UNSUPPORTED,
                           "bytes, which a configuration has no type for");
    case TH_STRING:
        return (v.type == CF_TYPE_TEXT) ? tw_string(w, node, v.u.t.p, v.u.t.n)
                                        : cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                                                      "its type is a text");
    case TH_UUID:
        return tw_uuid(w, node, (v.type == CF_TYPE_TEXT) ? v.u.t.p : "",
                       (v.type == CF_TYPE_TEXT) ? v.u.t.n : 0u);
    case TH_ENUM:
        if (v.type == CF_TYPE_TEXT) {
            if (!tw_symbol(w, type, v.u.t.p, v.u.t.n, &found, &i)) {
                return CF_FALSE;
            }
            if (found != CF_FALSE) {
                return tw_ranged(w, node, TH_I32, i);
            }
        }
        cfi_te_typed(node, CF_TYPE_INT, &v);
        if (v.type == CF_TYPE_TEXT) {
            return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                               "no value of its enum has that name");
        }
        break;
    default:
        cfi_te_typed(node, CF_TYPE_INT, &v);
        break;
    }
    return (v.type == CF_TYPE_INT)
               ? tw_ranged(w, node, (kind == TH_ENUM) ? TH_I32 : kind, v.u.i)
               : cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                             "its type is a whole number");
}

/* A map's key, which is the name of its value. */
static cf_bool tw_key(tw_out* w, unsigned type, const cf_dom_node* node) {
    const th_kind     kind  = w->s.types[type].kind;
    size_t            n     = 0u;
    const char* const p     = cf_dom_name(node, &n);
    cf_bool           found = CF_FALSE;
    cf_i64            i     = 0;

    switch ((int)kind) {
    case TH_STRING:
        return tw_string(w, node, p, n);
    case TH_UUID:
        return tw_uuid(w, node, p, n);
    case TH_BOOL:
        if ((n == 4u) && (memcmp(p, "true", 4u) == 0)) {
            return tw_yes(w, CF_TRUE);
        }
        return ((n == 5u) && (memcmp(p, "false", 5u) == 0))
                   ? tw_yes(w, CF_FALSE)
                   : cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                                 "a map's key that is neither true nor false");
    case TH_ENUM:
        if (!tw_symbol(w, type, p, n, &found, &i)) {
            return CF_FALSE;
        }
        break;
    case TH_BYTE:
    case TH_I16:
    case TH_I32:
    case TH_I64:
        break;
    default:
        return cfi_te_fail(&w->d, node, CF_REASON_UNSUPPORTED,
                           "a map's key that is no text, integer, boolean, enum or "
                           "UUID, which a configuration has no name for");
    }
    return ((found != CF_FALSE) || cfi_te_whole(p, n, &i))
               ? tw_ranged(w, node, (kind == TH_ENUM) ? TH_I32 : kind, i)
               : cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                             "a map's key that is no whole number");
}

/* ---- what holds others ----------------------------------------------------------- */

static tw_open* tw_push(tw_out* w, th_kind kind, unsigned of) {
    tw_open* const to =
        (tw_open*)cfi_schema_room(&w->d.b, w->open, w->nopen, &w->copen, sizeof *to);

    if (to == NULL) {
        return NULL;
    }
    w->open           = to;
    to[w->nopen].kind = kind;
    to[w->nopen].of   = of;
    to[w->nopen].next = NULL;
    to[w->nopen].base = w->d.nnotes;
    to[w->nopen].at   = w->d.nnotes;
    to[w->nopen].id   = 0;
    ++w->nopen;
    return &to[w->nopen - 1u];
}

/* Whether the members from `base` on may be a struct: one of a union, and every
   required one. */
static cf_bool tw_whole(const tw_out* w, const cf_dom_node* node, const th_def* d,
                        unsigned base) {
    unsigned at = base;
    unsigned i;

    if ((d->one != CF_FALSE) && ((w->d.nnotes - base) != 1u)) {
        return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                           "a union has one field and no other");
    }
    for (i = 0u; (d->required != 0u) && (i < d->n); ++i) {
        const th_field* const f = &w->s.fields[d->first + i];

        if ((at < w->d.nnotes) && (w->d.notes[at].field == i)) {
            ++at;
        } else if (f->required != CF_FALSE) {
            return cfi_te_lacks(&w->d, node, f->name.p, f->name.n);
        } else {
            /* it may be left out */
        }
    }
    return CF_TRUE;
}

static cf_bool tw_struct(tw_out* w, unsigned which, const cf_dom_node* node) {
    const th_def* const d    = &w->s.structs.is[which];
    const unsigned      base = w->d.nnotes;

    if (cf_dom_kind(node) != CF_DOM_TABLE) {
        return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                           "its type is a struct, a table here");
    }
    tw_list_names(w, which, d, CF_FALSE);
    return ((tw_push(w, TH_STRUCT, which) != NULL) &&
            cfi_te_members(&w->d, node, which) && tw_whole(w, node, d, base))
               ? CF_TRUE
               : CF_FALSE;
}

/* A list, a set or a map: what is in it, and how many. */
static cf_bool tw_container(tw_out* w, unsigned type, const cf_dom_node* node) {
    const th_type* const t   = &w->s.types[type];
    const cf_bool        map = (t->kind == TH_MAP) ? CF_TRUE : CF_FALSE;
    const cf_dom_node*   in  = cf_dom_first(node);
    size_t               n   = 0u;
    unsigned             key = 0u;
    unsigned             elem;
    tw_open*             o;

    if (cf_dom_kind(node) != ((map != CF_FALSE) ? CF_DOM_TABLE : CF_DOM_ARRAY)) {
        return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                           (map != CF_FALSE) ? "its type is a map, a table here"
                                             : "its type is a list");
    }
    if ((t->elem == 0u) || ((map != CF_FALSE) && (t->key == 0u))) {
        return cfi_thrift_senseless(&w->s, &t->name,
                                    "a list, a set or a map of no type");
    }
    o = tw_push(w, t->kind, type);
    if (o == NULL) {
        return CF_FALSE;
    }
    o->next = in;
    while (in != NULL) {
        ++n;
        in = cf_dom_next(in);
    }
    elem = tw_code(w, w->s.types[t->elem].kind);
    if (map != CF_FALSE) {
        key = tw_code(w, w->s.types[t->key].kind);
    }
    if (w->s.compact == CF_FALSE) {
        return (((map == CF_FALSE) || tw_byte(w, key)) && tw_byte(w, elem) &&
                tw_count(w, node, n))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    if (map != CF_FALSE) { /* an empty one does not say of what */
        return (tw_count(w, node, n) && ((n == 0u) || tw_byte(w, (key << 4) | elem)))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    if (n < 15u) {
        return tw_byte(w, ((unsigned)n << 4) | elem);
    }
    return (tw_byte(w, 0xF0u | elem) && tw_count(w, node, n)) ? CF_TRUE : CF_FALSE;
}

static cf_bool tw_value(tw_out* w, unsigned type, const cf_dom_node* node) {
    unsigned which = 0u;

    switch ((int)w->s.types[type].kind) {
    case TH_STRUCT:
        return (cfi_thrift_struct(&w->s, type, &which) && tw_struct(w, which, node))
                   ? CF_TRUE
                   : CF_FALSE;
    case TH_LIST:
    case TH_SET:
    case TH_MAP:
        return tw_container(w, type, node);
    default:
        return tw_scalar(w, type, node);
    }
}

/* The next field of the struct on top, its head before it; the mark of the end when
   there is none. */
static cf_bool tw_member(tw_out* w) {
    tw_open* const      o = &w->open[w->nopen - 1u];
    const th_def* const d = &w->s.structs.is[o->of];
    const th_field*     f;
    const cf_dom_node*  node;
    cf_i64              step;
    unsigned            code;
    cf_value            v;

    if (o->at == w->d.nnotes) {
        w->d.nnotes = o->base;
        --w->nopen;
        return tw_byte(w, 0u);
    }
    f    = &w->s.fields[d->first + w->d.notes[o->at].field];
    node = w->d.notes[o->at].node;
    step = f->id - o->id;
    ++o->at;
    o->id = f->id;
    if (w->s.types[f->type].kind == TH_NONE) {
        return cfi_thrift_senseless(&w->s, &d->name, "a field without a type");
    }
    if ((f->id > (cf_i64)32767) || (f->id < (cf_i64)-32768)) {
        return cfi_thrift_senseless(&w->s, &d->name, "a field's number past 16 bits");
    }
    code = tw_code(w, w->s.types[f->type].kind);
    if (w->s.compact == CF_FALSE) {
        return (tw_byte(w, code) && tw_integer(w, TH_I16, f->id) &&
                tw_value(w, f->type, node))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    if (w->s.types[f->type].kind == TH_BOOL) { /* which the head says */
        if (!cf_dom_value(node, &v)) {
            return tw_scalar(w, f->type, node); /* and it says what is wrong */
        }
        cfi_te_typed(node, CF_TYPE_BOOL, &v);
        if (v.type != CF_TYPE_BOOL) {
            return tw_scalar(w, f->type, node);
        }
        code = (v.u.b != CF_FALSE) ? 1u : 2u;
    }
    if ((step > 0) && (step < 16)) {
        code |= (unsigned)step << 4;
        if (!tw_byte(w, code)) {
            return CF_FALSE;
        }
    } else if (!tw_byte(w, code) || !tw_integer(w, TH_I16, f->id)) {
        return CF_FALSE;
    } else {
        /* the number is said whole */
    }
    return ((w->s.types[f->type].kind == TH_BOOL) || tw_value(w, f->type, node))
               ? CF_TRUE
               : CF_FALSE;
}

/* The next of a list, a set or a map. */
static cf_bool tw_element(tw_out* w) {
    tw_open* const       o    = &w->open[w->nopen - 1u];
    const th_type* const t    = &w->s.types[o->of];
    const cf_dom_node*   node = o->next;

    if (node == NULL) {
        --w->nopen;
        return CF_TRUE;
    }
    o->next = cf_dom_next(node);
    return (((o->kind != TH_MAP) || tw_key(w, t->key, node)) &&
            tw_value(w, t->elem, node))
               ? CF_TRUE
               : CF_FALSE;
}

/* Room for what the writer keeps of the schema. */
static cf_bool tw_ready(tw_out* w) {
    const unsigned n = w->s.structs.n + w->s.enums.n;

    w->listed = (unsigned*)cfi_schema_again(&w->d.b, n, sizeof *w->listed);
    if (w->listed == NULL) {
        return CF_FALSE;
    }
    (void)memset(w->listed, 0, (size_t)n * sizeof *w->listed);
    return cfi_te_names(&w->d, w->s.nfields + w->s.nsymbols);
}

cf_bool cfi_thrift_encode(const cf_codec* self, const cf_dom* tree, size_t max_depth,
                          cf_sink* out, cf_error* err) {
    unsigned top = 0u;
    cfi_te   d;
    tw_out*  w;
    cf_bool  ok = CF_FALSE;

    (void)max_depth; /* cf_dom_write_within holds the tree to it */
    if (!cfi_te_open(&d, self, "Thrift", err)) {
        return CF_FALSE;
    }
    w = (tw_out*)cf_arena_calloc(d.ar, sizeof *w); /* too large for a small stack */
    if (w == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, self->name,
                           "no memory for the '%s' message", self->name);
    } else {
        w->d        = d;
        w->d.b.out  = &w->d.lend;
        w->s.b      = w->d.b;
        w->s.schema = (const cf_codec_schema*)self->data;
        w->s.compact =
            (w->s.schema->kind == CF_SCHEMA_THRIFT_COMPACT) ? CF_TRUE : CF_FALSE;
        ok = (cfi_thrift_load(&w->s, &top) && tw_ready(w) &&
              cfi_thrift_ready(&w->s, top) && tw_struct(w, top, cf_dom_root(tree)))
                 ? CF_TRUE
                 : CF_FALSE;
        while ((ok != CF_FALSE) && (w->nopen != 0u)) {
            ok = (w->open[w->nopen - 1u].kind == TH_STRUCT) ? tw_member(w)
                                                            : tw_element(w);
        }
        if (ok != CF_FALSE) {
            cf_sink_write(out, (const char*)w->d.buf, w->d.n);
        }
    }
    cf_arena_free(d.ar);
    return ok;
}

#endif /* CF_WITH_THRIFT && CF_WITH_EMIT && CF_WITH_DOM */
