/*
 * protobuf.c - a Protocol Buffers message, read by a FileDescriptorSet that the
 * program holds (protobuf.dev/programming-guides/encoding, D-262). C89.
 *
 * The descriptor set is itself a message, so the one reader of the wire format below
 * reads it and the data. Of the set, only the messages and the enums that the top
 * message reaches are made into tables.
 *
 * A message's fields may come in any order: those of a repeated field apart, a
 * message's in several pieces that are merged, one member of a oneof after another. So
 * each message is gone through once, its fields gathered by their numbers, and then
 * given on. Nested messages are kept on a stack of our own, and what is gathered on
 * two more, which hold no more than the bytes of the messages that are open.
 *
 * A value is placed by its byte, "<name>, byte <n>", counted from 0.
 */

#include "binscan_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "protobuf_internal.h"
#include "schema_internal.h"
#include "window_internal.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

#if CF_WITH_PROTOBUF

/* The set, a file and the messages in one another. */
#define PB_SCHEMA_DEPTH 24
#define PB_NUMBER_MAX 536870911u
/* ------------------------------------------------------------------ *
 * The wire format
 * ------------------------------------------------------------------ */

/* The bytes of a message; after a refusal, the reason. */
typedef struct pb_cur {
    const unsigned char* p;
    const unsigned char* end;
    int                  reason;
} pb_cur;

/* A field: its number, and its value or, for PB_LEN and PB_START, its bytes. */
typedef struct pb_rec {
    unsigned             number;
    unsigned             wire;
    cf_u64               u; /* the value, or how many bytes */
    const unsigned char* p; /* where the value is */
} pb_rec;

/* Each of these returns NULL, or what is wrong. */

static const char* pb_wrong(pb_cur* c, int reason, const char* what) {
    c->reason = reason;
    return what;
}

static const char* pb_cut(pb_cur* c) {
    return pb_wrong(c, CF_REASON_TRUNCATED, "the message ends inside a value");
}

/* Seven bits in each byte, the low ones first. */
static CF_NOINLINE const char* pb_longer(pb_cur* c, cf_u64* u) {
    cf_u64   x     = 0u;
    unsigned shift = 0u;
    unsigned b     = 0x80u;

    while (b >= 0x80u) {
        if (c->p == c->end) {
            return pb_cut(c);
        }
        b = (unsigned)*c->p;
        ++c->p;
        if ((shift == 63u) && (b > 1u)) {
            return pb_wrong(c, CF_REASON_NUMBER_RANGE, "a number past 64 bits");
        }
        x |= (cf_u64)(b & 0x7Fu) << shift;
        shift += 7u;
    }
    *u = x;
    return NULL;
}

/* One byte, as most of them are, without the loop. */
CF_INLINE const char* pb_varint(pb_cur* c, cf_u64* u) {
    if ((c->p != c->end) && (*c->p < 0x80u)) {
        *u = (cf_u64)*c->p;
        ++c->p;
        return NULL;
    }
    if ((size_t)(c->end - c->p) >= 8u) {
        const size_t n = cfi_varint_near(c->p, u);

        if (n != 0u) {
            c->p = &c->p[n];
            return NULL;
        }
    }
    return pb_longer(c, u);
}

static const char* pb_fixed(pb_cur* c, size_t n, cf_u64* u) {
    cf_u64 x = 0u;
    size_t i;

    if ((size_t)(c->end - c->p) < n) {
        return pb_cut(c);
    }
    for (i = n; i != 0u; --i) {
        x = (x << 8) | (cf_u64)c->p[i - 1u];
    }
    c->p = &c->p[n];
    *u   = x;
    return NULL;
}

static const char* pb_tag(pb_cur* c, pb_rec* r) {
    cf_u64      u   = 0u;
    const char* bad = pb_varint(c, &u);

    if ((bad == NULL) && ((u > (cf_u64)PB_U32_MAX) || (u < 8u))) {
        bad = pb_wrong(c, CF_REASON_SYNTAX,
                       "a field numbered 0, or past the most there is");
    }
    if (bad != NULL) {
        (void)memset(r, 0, sizeof *r);
        return bad;
    }
    r->u      = 0u;
    r->number = (unsigned)(u >> 3);
    r->wire   = (unsigned)(u & 7u);
    r->p      = c->p;
    return NULL;
}

/* The value of a field that is no group. */
static const char* pb_plain(pb_cur* c, pb_rec* r) {
    const char* bad = NULL;

    switch (r->wire) {
    case PB_VARINT:
        bad = pb_varint(c, &r->u);
        break;
    case PB_FIXED64:
        bad = pb_fixed(c, 8u, &r->u);
        break;
    case PB_FIXED32:
        bad = pb_fixed(c, 4u, &r->u);
        break;
    case PB_LEN:
        bad = pb_varint(c, &r->u);
        if (bad == NULL) {
            r->p = c->p;
            if (r->u > (cf_u64)(size_t)(c->end - c->p)) {
                bad = pb_wrong(c, CF_REASON_TRUNCATED,
                               "a length past the end of its message");
            } else {
                c->p = &c->p[(size_t)r->u];
            }
        }
        break;
    case PB_END:
        bad = pb_wrong(c, CF_REASON_SYNTAX, "the end of a group that is not open");
        break;
    default:
        bad = pb_wrong(c, CF_REASON_SYNTAX, "a wire type that there is not");
        break;
    }
    return bad;
}

/* A group, whose fields are before the end of the same number. */
static const char* pb_group(pb_cur* c, pb_rec* r) {
    unsigned    open[CF_MAX_DEPTH];
    int         depth = 0;
    const char* bad   = NULL;

    open[0] = r->number;
    while ((bad == NULL) && (depth >= 0)) {
        const unsigned char* const before = c->p;
        pb_rec                     in;

        bad = pb_tag(c, &in);
        if (bad != NULL) {
            /* the reason is said */
        } else if (in.wire == PB_END) {
            if (in.number != open[depth]) {
                bad =
                    pb_wrong(c, CF_REASON_SYNTAX, "a group that another's end closes");
            }
            r->u = (cf_u64)(size_t)(before - r->p);
            --depth;
        } else if (in.wire != PB_START) {
            bad = pb_plain(c, &in);
        } else if ((depth + 1) >= CF_MAX_DEPTH) {
            bad = pb_wrong(c, CF_REASON_DEPTH, "groups nested deeper than the limit");
        } else {
            ++depth;
            open[depth] = in.number;
        }
    }
    return bad;
}

/* The field at the cursor, which is not at the end. */
static const char* pb_next(pb_cur* c, pb_rec* r) {
    const char* bad = pb_tag(c, r);

    if (bad != NULL) {
        return bad;
    }
    return (r->wire == PB_START) ? pb_group(c, r) : pb_plain(c, r);
}

/* The same for a field whose number is under 16, of a length or a number that is short,
   with nine bytes in hand: most are. False, with nothing done, for any other. */
CF_INLINE cf_bool pb_near(pb_cur* c, pb_rec* r) {
    const unsigned char* const p = c->p;
    size_t                     n = 1u;
    unsigned                   wire;

    if (((size_t)(c->end - p) < 9u) || (p[0] < 8u) || (p[0] >= 0x80u)) {
        return CF_FALSE;
    }
    wire      = (unsigned)p[0] & 7u;
    r->number = (unsigned)p[0] >> 3;
    r->wire   = wire;
    r->p      = &p[1];
    if (wire == PB_FIXED64) {
        r->u = cfi_little_at(&p[1]);
        n    = 8u;
    } else if ((wire == PB_VARINT) || (wire == PB_LEN)) {
        r->u = (cf_u64)p[1];
        if (r->u >= 0x80u) {
            n = cfi_varint_near(&p[1], &r->u);
            if (n == 0u) {
                return CF_FALSE;
            }
        }
        if (wire == PB_LEN) {
            r->p = &p[1u + n];
            if (r->u > (cf_u64)(size_t)(c->end - r->p)) {
                return CF_FALSE;
            }
            n += (size_t)r->u;
        }
    } else {
        return CF_FALSE;
    }
    c->p = &p[1u + n];
    return CF_TRUE;
}

static pb_cur pb_over(const unsigned char* p, size_t n) {
    pb_cur c;

    c.p      = p;
    c.end    = &p[n];
    c.reason = 0;
    return c;
}

static cf_bool pb_same(const pb_str* a, const char* p, size_t n) {
    return ((a->n == n) && ((n == 0u) || (memcmp(a->p, p, n) == 0))) ? CF_TRUE
                                                                     : CF_FALSE;
}

static pb_str pb_text(const pb_rec* r) {
    pb_str s;

    s.p = (const char*)r->p;
    s.n = (size_t)r->u;
    return s;
}

/* The text of the field `number`, the last of them; empty when there is none, or when
   the bytes are not a message, which whoever reads them all says. */
static pb_str pb_named(pb_cur c, unsigned number) {
    pb_str s;
    pb_rec r;

    s.p = "";
    s.n = 0u;
    while ((c.p != c.end) && (pb_next(&c, &r) == NULL)) {
        if ((r.number == number) && (r.wire == PB_LEN)) {
            s = pb_text(&r);
        }
    }
    return s;
}

/* ------------------------------------------------------------------ *
 * The definitions of a descriptor set
 * ------------------------------------------------------------------ */

/* A message or an enum that a file defines. */
typedef struct pb_def {
    const unsigned char* p; /* its descriptor */
    size_t               n;
    pb_rec               file; /* that it is defined in */
    pb_str               package;
    pb_str               name;
    unsigned             up;      /* the message it is in, from 1; 0 is none */
    cf_u32               hash;    /* of its full name */
    cf_bool              symbols; /* an enum */
    unsigned             type;    /* its table, from 1; 0 is none yet */
} pb_def;

/* An extension, where the program asks for them (D-282). */
typedef struct pb_ext {
    pb_rec   of; /* its descriptor */
    pb_rec   file;
    pb_str   package;
    unsigned up;   /* the message that it is declared in, from 1; 0 is none */
    unsigned next; /* of the same message; 0 is none */
} pb_ext;

/* What is open: the set, a file, a message. What is in it begins where the one before
   ended, so one cursor goes through them all. */
typedef struct pb_level {
    const unsigned char* end;
    unsigned             up;
    cf_u32               hash;
    size_t               met; /* how much of the wanted name this is; PB_APART, none */
} pb_level;

#define PB_APART ((size_t)-1)

typedef struct pb_scan pb_scan;

typedef struct pb_walk {
    const cf_codec_schema* schema;
    pb_str                 want;
    unsigned               n;     /* the definitions so far */
    unsigned               found; /* the wanted one, from 1 */
    pb_scan*               s;     /* where they are kept; NULL, nowhere */
    pb_cur                 c;     /* in the level that is open */
    pb_rec                 file;
    pb_str                 package; /* the file's */
    int                    depth;
    pb_level               open[PB_SCHEMA_DEPTH];
} pb_walk;

/* The hash of `up`'s full name, a dot, and `s`. */
static cf_u32 pb_hash_in(cf_u32 up, const pb_str* s) {
    return cfi_schema_hash(cfi_schema_hash(up, ".", 1u), s->p, s->n);
}

/* How much of the wanted name `met`, a dot where one is due, and `s` are. */
static size_t pb_meets(const pb_str* want, size_t met, const pb_str* s) {
    size_t at = met;

    if (at == PB_APART) {
        return PB_APART;
    }
    if (at != 0u) {
        if ((at >= want->n) || (want->p[at] != '.')) {
            return PB_APART;
        }
        ++at;
    }
    return (((want->n - at) >= s->n) && (memcmp(&want->p[at], s->p, s->n) == 0))
               ? (at + s->n)
               : PB_APART;
}

static cf_bool pb_keep(pb_scan* s, const pb_def* d, unsigned n);
static cf_bool pb_extend(const pb_walk* w, const pb_rec* r, unsigned up);

static const char pb_not_utf8[] = "a name that is not UTF-8";

/* A message or an enum met in the level that is open: kept, and a message opened. */
static cf_bool pb_define(pb_walk* w, const pb_rec* r, cf_bool symbols, cf_error* err) {
    const pb_level* const in = &w->open[w->depth];
    pb_level*             to;
    pb_def                d;
    size_t                met;

    d.p       = r->p;
    d.n       = (size_t)r->u;
    d.file    = w->file;
    d.package = w->package;
    d.name    = pb_named(pb_over(d.p, d.n), 1u);
    d.up      = in->up;
    d.symbols = symbols;
    d.type    = 0u;
    d.hash    = pb_hash_in(in->hash, &d.name);
    met       = pb_meets(&w->want, in->met, &d.name);
    if (d.name.n == 0u) {
        return cfi_schema_bad(w->schema, r->p, CF_REASON_SYNTAX,
                              "a message or an enum without a name", err);
    }
    if (!cf_text_is_utf8(d.name.p, d.name.n)) {
        return cfi_schema_bad(w->schema, r->p, CF_REASON_UTF8, pb_not_utf8, err);
    }
    if ((w->s != NULL) && !pb_keep(w->s, &d, w->n)) {
        return CF_FALSE;
    }
    ++w->n;
    if ((met == w->want.n) && (symbols == CF_FALSE) && (w->found == 0u)) {
        w->found = w->n;
    }
    if (symbols != CF_FALSE) {
        return CF_TRUE;
    }
    if ((w->depth + 1) >= PB_SCHEMA_DEPTH) {
        return cfi_schema_bad(w->schema, r->p, CF_REASON_DEPTH,
                              "messages defined in one another past the limit", err);
    }
    ++w->depth;
    to       = &w->open[w->depth];
    w->c     = pb_over(d.p, d.n);
    to->end  = w->c.end;
    to->up   = w->n;
    to->hash = d.hash;
    to->met  = met;
    return CF_TRUE;
}

/* A file of the set. */
static void pb_file(pb_walk* w, const pb_rec* r) {
    pb_level* const to = &w->open[1];

    w->depth   = 1;
    w->file    = *r;
    w->c       = pb_over(r->p, (size_t)r->u);
    w->package = pb_named(w->c, 2u);
    to->end    = w->c.end;
    to->up     = 0u;
    to->hash   = 2166136261u;
    to->met    = 0u;
    if (w->package.n != 0u) {
        to->hash = pb_hash_in(to->hash, &w->package);
        to->met  = pb_meets(&w->want, 0u, &w->package);
    }
}

/* Every message and enum that the set defines, each kept by pb_keep when `s` is not
   NULL; `*found` is the wanted one, from 1. */
static cf_bool pb_index(const cf_codec_schema* schema, pb_scan* s, unsigned* found,
                        cf_error* err) {
    const cf_bool extends =
        ((s != NULL) && cfi_schema_extends(schema)) ? CF_TRUE : CF_FALSE;
    pb_walk w;

    (void)memset(&w, 0, sizeof w);
    w.schema = schema;
    w.want.p = schema->message;
    if (w.want.p[0] == '.') {
        ++w.want.p;
    }
    w.want.n      = strlen(w.want.p);
    w.s           = s;
    w.c           = pb_over((const unsigned char*)schema->bytes, schema->n);
    w.open[0].end = w.c.end;
    while (w.depth >= 0) {
        pb_rec      r;
        const char* bad;
        cf_bool     ok = CF_TRUE;

        if (w.c.p == w.c.end) {
            --w.depth;
            if (w.depth >= 0) {
                w.c.end = w.open[w.depth].end;
            }
            continue;
        }
        bad = pb_next(&w.c, &r);
        if (bad != NULL) {
            return cfi_schema_bad(schema, w.c.p, w.c.reason, bad, err);
        }
        if (r.wire != PB_LEN) {
            continue;
        }
        if (w.depth == 0) {
            if (r.number != 1u) {
                return cfi_schema_bad(schema, r.p, CF_REASON_SYNTAX,
                                      "this is no FileDescriptorSet, which protoc "
                                      "--descriptor_set_out writes",
                                      err);
            }
            pb_file(&w, &r);
        } else if (r.number == ((w.depth == 1) ? 4u : 3u)) {
            ok = pb_define(&w, &r, CF_FALSE, err);
        } else if (r.number == ((w.depth == 1) ? 5u : 4u)) {
            ok = pb_define(&w, &r, CF_TRUE, err);
        } else if ((extends != CF_FALSE) && (r.number == ((w.depth == 1) ? 7u : 6u))) {
            ok = pb_extend(&w, &r, w.open[w.depth].up);
        } else {
            /* a default, the options and what else no value needs */
        }
        if (!ok) {
            return CF_FALSE;
        }
    }
    if (w.found == 0u) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, schema->name,
                            "schema '%s': it does not define the message '%s'",
                            schema->name, schema->message);
    }
    *found = w.found;
    return CF_TRUE;
}

cf_bool cfi_protobuf_check(const cf_codec_schema* schema, cf_error* err) {
    unsigned found = 0u;

    return pb_index(schema, NULL, &found, err);
}

/* ------------------------------------------------------------------ *
 * The tables of the types that the message reaches
 * ------------------------------------------------------------------ */

/* ------------------------------------------------------------------ *
 * What is gathered of a message
 * ------------------------------------------------------------------ */

/* A value: of a field, in the order they came. */
typedef struct pb_item {
    cf_u64   u;
    size_t   at; /* in the document */
    unsigned wire;
    unsigned next; /* of the same field; 0 is none, and number 0 is not used */
} pb_item;

/* A field that the message has. */
typedef struct pb_have {
    unsigned field;
    unsigned first; /* 0 for a oneof's member that a later one took the place of */
    unsigned last;
} pb_have;

typedef enum pb_state { PB_IN_MESSAGE = 0, PB_IN_ARRAY, PB_IN_MAP } pb_state;

typedef struct pb_open {
    pb_state state;
    /* a message */
    unsigned have; /* the next of what it has */
    unsigned haves;
    unsigned to_have; /* what the two stacks go back to */
    unsigned to_item;
    /* an array and a map */
    unsigned             field;
    unsigned             item; /* the next */
    const unsigned char* p;    /* and in a packed one */
    const unsigned char* end;
} pb_open;

struct pb_scan {
    cfi_bin                b;
    const cf_codec_schema* schema;
    pb_def*                defs;
    unsigned               ndefs;
    unsigned               cdefs;
    pb_ext*                exts;
    unsigned               nexts;
    unsigned               cexts;
    unsigned*              heads;  /* the first of each definition, from 1; 0 is none */
    cfi_schema_order*      ranges; /* the numbers a message opens, each from... */
    unsigned               nranges;
    unsigned               cranges;
    pb_type*               types;
    unsigned               ntypes;
    unsigned               ctypes;
    pb_field*              fields;
    unsigned               nfields;
    unsigned               cfields;
    pb_symbol*             symbols;
    unsigned               nsymbols;
    unsigned               csymbols;
    pb_oneof*              oneofs;
    unsigned               noneofs;
    unsigned               coneofs;
    pb_item*               items;
    unsigned               nitems;
    unsigned               citems;
    pb_have*               haves;
    unsigned               nhaves;
    unsigned               chaves;
    pb_open*               stack;
    int                    depth;
    cf_u64                 turn;
    unsigned*              marks; /* a table by a hash, for as long as it is asked */
    unsigned               cmarks;
    struct pb_keyed*       keys; /* the entries of a map, as long */
    unsigned               ckeys;
    unsigned*              names; /* and the definitions' by their full names */
    unsigned               cnames;
    char                   key[32]; /* a map's, when it is a number */
    const cf_doc_sink*     out;     /* the document's, while `mute` is in its place */
    cf_doc_sink            mute;
    int                    muted; /* the map in which that is so */
};

/* Slots for `n` by a hash, all of them 0 and more than half of them to stay so: in
   `*cap` how many, a power of two. NULL with the error. */
static unsigned* pb_slots(pb_scan* s, unsigned* old, unsigned n, unsigned* cap) {
    unsigned  want = 16u;
    unsigned* p    = old;

    while (((want / 2u) <= n) && (want <= ((unsigned)(UINT_MAX) / 4u))) {
        want *= 2u;
    }
    if ((p == NULL) || (want > *cap)) {
        unsigned got = 0u;

        p = (unsigned*)cfi_schema_room(&s->b, NULL, 0u, &got,
                                       (size_t)(want / 16u) * sizeof *p);
        if (p == NULL) {
            return NULL;
        }
    }
    *cap = want;
    (void)memset(p, 0, (size_t)want * sizeof *p);
    return p;
}

static cf_bool pb_keep(pb_scan* s, const pb_def* d, unsigned n) {
    pb_def* const to =
        (pb_def*)cfi_schema_room(&s->b, s->defs, n, &s->cdefs, sizeof *to);

    if (to == NULL) {
        return CF_FALSE;
    }
    s->defs  = to;
    to[n]    = *d;
    s->ndefs = n + 1u;
    return CF_TRUE;
}

static cf_bool pb_extend(const pb_walk* w, const pb_rec* r, unsigned up) {
    pb_scan* const s = w->s;
    pb_ext* const  to =
        (pb_ext*)cfi_schema_room(&s->b, s->exts, s->nexts, &s->cexts, sizeof *to);

    if (to == NULL) {
        return CF_FALSE;
    }
    s->exts              = to;
    to[s->nexts].of      = *r;
    to[s->nexts].file    = w->file;
    to[s->nexts].package = w->package;
    to[s->nexts].up      = up;
    to[s->nexts].next    = 0u;
    ++s->nexts;
    return CF_TRUE;
}

/* The schema does not make sense, found by the document that needs it. */
static cf_bool pb_senseless(const pb_scan* s, const unsigned char* p,
                            const char* what) {
    return cfi_schema_bad(s->schema, p, CF_REASON_SYNTAX, what, s->b.err);
}

/* Whether the full name of the definition `d` is `want`, which has no dot before it. */
static cf_bool pb_called(const pb_scan* s, unsigned d, const pb_str* want) {
    const pb_def* def  = &s->defs[d];
    size_t        left = want->n;

    for (;;) {
        const cf_bool last =
            ((def->up == 0u) && (def->package.n == 0u)) ? CF_TRUE : CF_FALSE;

        if ((left < def->name.n) ||
            (memcmp(&want->p[left - def->name.n], def->name.p, def->name.n) != 0)) {
            return CF_FALSE;
        }
        left -= def->name.n;
        if (last != CF_FALSE) {
            return (left == 0u) ? CF_TRUE : CF_FALSE;
        }
        if ((left == 0u) || (want->p[left - 1u] != '.')) {
            return CF_FALSE;
        }
        --left;
        if (def->up == 0u) {
            return pb_same(&def->package, want->p, left);
        }
        def = &s->defs[def->up - 1u];
    }
}

/* The table of the definition `d`: a new one, whose turn comes, or the one it has. */
static cf_bool pb_table(pb_scan* s, unsigned d, unsigned* type) {
    if (s->defs[d].type == 0u) {
        pb_type* const to = (pb_type*)cfi_schema_room(&s->b, s->types, s->ntypes,
                                                      &s->ctypes, sizeof *to);

        if (to == NULL) {
            return CF_FALSE;
        }
        s->types = to;
        (void)memset(&to[s->ntypes], 0, sizeof to[s->ntypes]);
        to[s->ntypes].def     = d;
        to[s->ntypes].symbols = s->defs[d].symbols;
        ++s->ntypes;
        s->defs[d].type = s->ntypes;
    }
    *type = s->defs[d].type - 1u;
    return CF_TRUE;
}

/* The table of the definitions by their names; of two with one, the first is met. */
static cf_bool pb_names(pb_scan* s) {
    unsigned d;

    s->names = pb_slots(s, NULL, s->ndefs, &s->cnames);
    if (s->names == NULL) {
        return CF_FALSE;
    }
    for (d = 0u; d < s->ndefs; ++d) {
        unsigned at = (unsigned)s->defs[d].hash & (s->cnames - 1u);

        while (s->names[at] != 0u) {
            at = (at + 1u) & (s->cnames - 1u);
        }
        s->names[at] = d + 1u;
    }
    return CF_TRUE;
}

/* The definition of a full name, which has its dot before it, from 1; 0 is none. */
static unsigned pb_defined(const pb_scan* s, const pb_str* name) {
    const cf_u32 hash = cfi_schema_hash(CFI_SCHEMA_HASH, name->p, name->n);
    unsigned     at   = (unsigned)hash & (s->cnames - 1u);
    pb_str       want;

    want.p = &name->p[1];
    want.n = name->n - 1u;
    while ((s->names[at] != 0u) && ((s->defs[s->names[at] - 1u].hash != hash) ||
                                    !pb_called(s, s->names[at] - 1u, &want))) {
        at = (at + 1u) & (s->cnames - 1u);
    }
    return s->names[at];
}

/* Each extension put to the message that it extends; no document reaches one of a
   message that the set does not define. */
static cf_bool pb_extended(pb_scan* s) {
    unsigned cap = 0u;
    unsigned i;

    if (s->nexts == 0u) {
        return CF_TRUE;
    }
    s->heads = pb_slots(s, NULL, s->ndefs, &cap);
    if (s->heads == NULL) {
        return CF_FALSE;
    }
    for (i = 0u; i < s->nexts; ++i) {
        const pb_rec* const of   = &s->exts[i].of;
        const pb_str        whom = pb_named(pb_over(of->p, (size_t)of->u), 2u);
        unsigned            d;

        if ((whom.n < 2u) || (whom.p[0] != '.')) {
            return pb_senseless(s, of->p,
                                "an extension that does not give the full name of the "
                                "message it extends");
        }
        d = pb_defined(s, &whom);
        if ((d != 0u) && (s->defs[d - 1u].symbols == CF_FALSE)) {
            s->exts[i].next  = s->heads[d - 1u];
            s->heads[d - 1u] = i + 1u;
        }
    }
    return CF_TRUE;
}

/* The type that a field names, ".pkg.Name", as protoc writes it. */
static cf_bool pb_refer(pb_scan* s, const pb_str* name, pb_field* f) {
    const unsigned char* const said = (const unsigned char*)name->p;
    unsigned                   d;

    if ((name->n < 2u) || (name->p[0] != '.')) {
        return pb_senseless(s, said, "the type of a field by less than its full name");
    }
    d = pb_defined(s, name);
    if (d == 0u) {
        return pb_senseless(s, said,
                            "a type that the set does not define; protoc "
                            "--include_imports puts what is imported in it");
    }
    --d;
    if (s->defs[d].symbols != CF_FALSE) {
        f->kind = PB_ENUM;
    } else if (f->kind != PB_GROUP) {
        f->kind = PB_MESSAGE;
    } else {
        /* a group is a message with another beginning */
    }
    return pb_table(s, d, &f->type);
}

/* What a FeatureSet says of how a field is written, over what was said before. */
static void pb_features(const pb_rec* set, pb_says* says) {
    pb_cur c = pb_over(set->p, (size_t)set->u);
    pb_rec r;

    while ((c.p != c.end) && (pb_next(&c, &r) == NULL)) {
        if ((r.wire != PB_VARINT) || (r.u == 0u) || (r.u > 3u)) {
            continue;
        }
        if (r.number == 1u) {
            says->presence = (unsigned char)r.u;
        } else if (r.number == 3u) {
            says->lists = (unsigned char)r.u;
        } else if (r.number == 5u) {
            says->messages = (unsigned char)r.u;
        } else {
            /* what the bytes do not show */
        }
    }
}

/* A field's options: what they say, and whether by an edition's feature it is
   required. */
static cf_bool pb_legacy(const pb_rec* options, pb_says* says) {
    pb_cur c = pb_over(options->p, (size_t)options->u);
    pb_rec r;

    while ((c.p != c.end) && (pb_next(&c, &r) == NULL)) {
        if ((r.number == 21u) && (r.wire == PB_LEN)) {
            pb_features(&r, says);
        } else if ((r.number == 2u) && (r.wire == PB_VARINT)) {
            says->lists = (r.u != 0u) ? 1u : 2u; /* [packed = true] */
        } else {
            /* what the bytes do not show */
        }
    }
    return (says->presence == 3u) ? CF_TRUE : CF_FALSE;
}

/* A kind that is told apart by the type that the field names. */
static cf_bool pb_typed(cf_u64 kind) {
    return ((kind == (cf_u64)PB_NONE) || (kind == (cf_u64)PB_ENUM) ||
            (kind == (cf_u64)PB_MESSAGE) || (kind == (cf_u64)PB_GROUP))
               ? CF_TRUE
               : CF_FALSE;
}

/* A field of the message whose table is `type`, by its descriptor. */
static cf_bool pb_field_of(pb_scan* s, const pb_rec* of, cf_bool* chosen,
                           unsigned* oneof) {
    pb_cur    c = pb_over(of->p, (size_t)of->u);
    pb_field  f;
    pb_str    type;
    pb_field* to;
    cf_u64    kind     = 0u;
    cf_u64    num      = 0u;
    cf_bool   legacy   = CF_FALSE;
    cf_bool   optional = CF_FALSE;

    (void)memset(&f, 0, sizeof f);
    type.p  = "";
    type.n  = 0u;
    *chosen = CF_FALSE;
    while (c.p != c.end) {
        pb_rec            r;
        const char* const bad = pb_next(&c, &r);

        if (bad != NULL) {
            return pb_senseless(s, c.p, bad);
        }
        if ((r.wire == PB_LEN) && (r.number == 1u)) {
            f.name = pb_text(&r);
        } else if ((r.wire == PB_LEN) && (r.number == 6u)) {
            type = pb_text(&r);
        } else if ((r.wire == PB_LEN) && (r.number == 8u)) {
            legacy = pb_legacy(&r, &f.says);
        } else if ((r.wire == PB_VARINT) && (r.number == 3u)) {
            num = r.u;
        } else if ((r.wire == PB_VARINT) && (r.number == 4u)) {
            f.required = (r.u == 2u) ? CF_TRUE : CF_FALSE;
            f.repeated = (r.u == 3u) ? CF_TRUE : CF_FALSE;
        } else if ((r.wire == PB_VARINT) && (r.number == 5u)) {
            kind = r.u;
        } else if ((r.wire == PB_VARINT) && (r.number == 17u) && (r.u != 0u)) {
            optional = CF_TRUE; /* `optional` of a proto3 file */
        } else if ((r.wire == PB_VARINT) && (r.number == 9u)) {
            if (r.u > (cf_u64)PB_NUMBER_MAX) {
                return pb_senseless(s, r.p, "a oneof that the message does not have");
            }
            *chosen = CF_TRUE;
            *oneof  = (unsigned)r.u;
        } else {
            /* a default, the options and what else no value needs */
        }
    }
    if ((f.name.n == 0u) || (num == 0u) || (num > (cf_u64)PB_NUMBER_MAX)) {
        return pb_senseless(s, of->p, "a field without a name or a number");
    }
    if (!cf_text_is_utf8(f.name.p, f.name.n)) {
        return pb_senseless(s, of->p, pb_not_utf8);
    }
    if ((kind > (cf_u64)PB_SINT64) || (pb_typed(kind) && (type.n == 0u))) {
        return pb_senseless(s, of->p, "a field without a type");
    }
    if (legacy != CF_FALSE) {
        f.required = CF_TRUE;
    }
    if (optional != CF_FALSE) {
        f.says.presence = 1u;
    }
    f.number = (unsigned)num;
    f.kind   = (pb_kind)kind;
    if (pb_typed(kind) && !pb_refer(s, &type, &f)) {
        return CF_FALSE;
    }
    to = (pb_field*)cfi_schema_room(&s->b, s->fields, s->nfields, &s->cfields,
                                    sizeof *to);
    if (to == NULL) {
        return CF_FALSE;
    }
    s->fields      = to;
    to[s->nfields] = f;
    ++s->nfields;
    return CF_TRUE;
}

/* The oneofs of a message, `n` of them. */
static cf_bool pb_choices(pb_scan* s, unsigned n) {
    unsigned i;

    for (i = 0u; i < n; ++i) {
        pb_oneof* const to = (pb_oneof*)cfi_schema_room(&s->b, s->oneofs, s->noneofs,
                                                        &s->coneofs, sizeof *to);

        if (to == NULL) {
            return CF_FALSE;
        }
        s->oneofs = to;
        (void)memset(&to[s->noneofs], 0, sizeof to[s->noneofs]);
        ++s->noneofs;
    }
    return CF_TRUE;
}

/* The fields from `first` in the order of their numbers. */
static cf_bool pb_sorted(pb_scan* s, unsigned first) {
    const unsigned          n = s->nfields - first;
    pb_field* const         f = (n != 0u) ? &s->fields[first] : NULL;
    const cfi_schema_order* by;
    cfi_schema_order*       order;
    pb_field*               was;
    unsigned                i = 1u;

    while ((i < n) && (f[i - 1u].number <= f[i].number)) {
        ++i;
    }
    if (i >= n) {
        return CF_TRUE;
    }
    order = (cfi_schema_order*)cfi_schema_again(&s->b, n, 2u * sizeof *order);
    was   = (pb_field*)cfi_schema_again(&s->b, n, sizeof *was);
    if ((order == NULL) || (was == NULL)) {
        return CF_FALSE;
    }
    (void)memcpy(was, f, (size_t)n * sizeof *was);
    for (i = 0u; i < n; ++i) {
        order[i].number = (cf_i64)f[i].number;
        order[i].at     = i;
    }
    by = cfi_schema_merge(order, n);
    for (i = 0u; i < n; ++i) {
        f[i] = was[by[i].at];
    }
    return CF_TRUE;
}

/* The fields from `first`, in the order of their numbers, are each of its own number
   and name. */
static cf_bool pb_apart(pb_scan* s, unsigned first, const unsigned char* at) {
    unsigned i;

    s->marks = pb_slots(s, s->marks, s->nfields - first, &s->cmarks);
    if (s->marks == NULL) {
        return CF_FALSE;
    }
    for (i = first; i < s->nfields; ++i) {
        const pb_field* const f = &s->fields[i];
        unsigned k = (unsigned)cfi_schema_hash(CFI_SCHEMA_HASH, f->name.p, f->name.n) &
                     (s->cmarks - 1u);

        if ((i != first) && (s->fields[i - 1u].number == f->number)) {
            return pb_senseless(s, at, "a message with two fields of one number");
        }
        while (s->marks[k] != 0u) {
            if (pb_same(&s->fields[s->marks[k] - 1u].name, f->name.p, f->name.n) !=
                CF_FALSE) {
                return pb_senseless(s, at, "a message with two fields of one name");
            }
            k = (k + 1u) & (s->cmarks - 1u);
        }
        s->marks[k] = i + 1u;
    }
    return CF_TRUE;
}

/* Whether a message's options say yes to the one of `number`. */
static cf_bool pb_option(const pb_rec* of, unsigned number) {
    pb_cur  c   = pb_over(of->p, (size_t)of->u);
    cf_bool yes = CF_FALSE;
    pb_rec  r;

    while ((c.p != c.end) && (pb_next(&c, &r) == NULL)) {
        if ((r.number == number) && (r.wire == PB_VARINT)) {
            yes = (r.u != 0u) ? CF_TRUE : CF_FALSE;
        }
    }
    return yes;
}

/* ------------------------------------------------------------------ *
 * The extensions of a message (D-282)
 * ------------------------------------------------------------------ */

/* The numbers that a message opens for them, from `start` to the one before `end`. */
static cf_bool pb_range(pb_scan* s, const pb_rec* of) {
    pb_cur                  c     = pb_over(of->p, (size_t)of->u);
    cf_u64                  start = 0u;
    cf_u64                  end   = 0u;
    cfi_schema_order* const to    = (cfi_schema_order*)cfi_schema_room(
        &s->b, s->ranges, s->nranges, &s->cranges, sizeof *to);

    if (to == NULL) {
        return CF_FALSE;
    }
    s->ranges = to;
    while (c.p != c.end) {
        pb_rec            r;
        const char* const bad = pb_next(&c, &r);

        if (bad != NULL) {
            return pb_senseless(s, c.p, bad);
        }
        if ((r.number == 1u) && (r.wire == PB_VARINT)) {
            start = r.u;
        } else if ((r.number == 2u) && (r.wire == PB_VARINT)) {
            end = r.u;
        } else {
            /* the options and what else no value needs */
        }
    }
    if ((start > ((cf_u64)PB_NUMBER_MAX + 1u)) ||
        (end > ((cf_u64)PB_NUMBER_MAX + 1u))) {
        return pb_senseless(s, of->p, "a range of extensions past the most there is");
    }
    to[s->nranges].number = (cf_i64)start;
    to[s->nranges].at     = (unsigned)end;
    ++s->nranges;
    return CF_TRUE;
}

/* The ranges by where they start, each with the furthest end so far, so that one look
   says whether a number is in any. */
static cf_bool pb_opened(pb_scan* s, const cfi_schema_order** by) {
    cfi_schema_order* order;
    cfi_schema_order* in;
    const unsigned    n        = s->nranges;
    unsigned          furthest = 0u;
    unsigned          i;

    *by = NULL;
    if (n == 0u) {
        return CF_TRUE;
    }
    order = (cfi_schema_order*)cfi_schema_again(&s->b, n, 2u * sizeof *order);
    if (order == NULL) {
        return CF_FALSE;
    }
    (void)memcpy(order, s->ranges, (size_t)n * sizeof *order);
    in = &s->ranges[0];
    (void)memcpy(in, cfi_schema_merge(order, n), (size_t)n * sizeof *in);
    for (i = 0u; i < n; ++i) {
        CF_ANALYZER_COUNTED; /* in holds n, which the copy above wrote */
        if (in[i].at < furthest) {
            in[i].at = furthest;
        }
        furthest = in[i].at;
    }
    *by = in;
    return CF_TRUE;
}

static cf_bool pb_open_to(const cfi_schema_order* by, unsigned n, unsigned number) {
    unsigned lo = 0u;
    unsigned hi = n;

    while (lo < hi) { /* the first that starts after the number */
        const unsigned mid = lo + ((hi - lo) / 2u);

        if (by[mid].number <= (cf_i64)number) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return ((lo != 0u) && (number < by[lo - 1u].at)) ? CF_TRUE : CF_FALSE;
}

/* The most bytes that an extension's name may have with all that it is in: each has
   them all in its own, so without an end a small schema would ask for a large room. */
#define PB_BRACKET_MAX 1024u

/* How many bytes `[pkg.Outer.name]` is, for a name of `n` bytes: past the most, any
   number that is too. */
static size_t pb_bracketed(const pb_scan* s, const pb_ext* x, size_t n) {
    size_t   all = 2u;
    unsigned up;

    if (n > PB_BRACKET_MAX) {
        return n;
    }
    all += n;
    if (x->package.n != 0u) {
        if (x->package.n > PB_BRACKET_MAX) {
            return x->package.n;
        }
        all += x->package.n + 1u;
    }
    for (up = x->up; up != 0u; up = s->defs[up - 1u].up) {
        if (s->defs[up - 1u].name.n > PB_BRACKET_MAX) {
            return s->defs[up - 1u].name.n;
        }
        all += s->defs[up - 1u].name.n + 1u;
    }
    return all;
}

/* `in` and a dot before p[at]; where they begin. */
static size_t pb_before(char* p, size_t at, const pb_str* in) {
    const size_t to = at - in->n - 1u;

    (void)memcpy(&p[to], in->p, in->n);
    p[at - 1u] = '.';
    return to;
}

/* `[pkg.Outer.name]` at `p`, as protobuf's own text and JSON write an extension's name;
   `n` is pb_bracketed's. */
static cf_bool pb_bracket(const pb_scan* s, const pb_ext* x, char* p, size_t n,
                          pb_str* name) {
    size_t   at = n - 1u - name->n;
    unsigned up;

    p[n - 1u] = ']';
    (void)memcpy(&p[at], name->p, name->n);
    for (up = x->up; up != 0u; up = s->defs[up - 1u].up) {
        at = pb_before(p, at, &s->defs[up - 1u].name);
    }
    if (x->package.n != 0u) {
        at = pb_before(p, at, &x->package);
    }
    p[at - 1u] = '[';
    name->p    = p;
    name->n    = n;
    return cf_text_is_utf8(p, n) ? CF_TRUE : pb_senseless(s, x->of.p, pb_not_utf8);
}

/* Room for the names of the extensions from `first`, and what the message opens to
   them. */
static cf_bool pb_extends(pb_scan* s, unsigned first, char** names,
                          const cfi_schema_order** by) {
    size_t   all = 0u;
    unsigned i;

    for (i = first; i != 0u; i = s->exts[i - 1u].next) {
        const pb_ext* const x = &s->exts[i - 1u];
        const size_t        n =
            pb_bracketed(s, x, pb_named(pb_over(x->of.p, (size_t)x->of.u), 1u).n);

        if (n > PB_BRACKET_MAX) {
            return pb_senseless(s, x->of.p, "an extension's name past 1024 bytes");
        }
        all += n;
    }
    *names = (char*)cfi_schema_again(&s->b, 1u, (all / 16u) + 1u);
    return ((*names != NULL) && pb_opened(s, by)) ? CF_TRUE : CF_FALSE;
}

/* The last field is the extension `x`: its number is open to it, and its name is put
   at `*names`, which goes past it. */
static cf_bool pb_extension(pb_scan* s, const pb_ext* x, const cfi_schema_order* by,
                            char** names) {
    pb_field* const f = &s->fields[s->nfields - 1u];
    const size_t    n = pb_bracketed(s, x, f->name.n);
    char* const     p = *names;

    if ((by == NULL) || !pb_open_to(by, s->nranges, f->number)) {
        return pb_senseless(s, x->of.p,
                            "an extension outside the ranges that its message opens");
    }
    *names = &p[n];
    return pb_bracket(s, x, p, n, &f->name);
}

static cf_bool pb_load_message(pb_scan* s, unsigned type) {
    const pb_def* const def     = &s->defs[s->types[type].def];
    pb_cur              c       = pb_over(def->p, def->n);
    const unsigned      first   = s->nfields;
    const unsigned      oneofs  = s->noneofs;
    unsigned            choices = 0u;
    unsigned            need    = 0u;
    cf_bool             map     = CF_FALSE;
    cf_bool             old     = CF_FALSE;
    /* its extensions, after what is its own */
    unsigned                ext = (s->nexts != 0u) ? s->heads[s->types[type].def] : 0u;
    const cf_bool           extended = (ext != 0u) ? CF_TRUE : CF_FALSE;
    unsigned                from     = 0u;
    char*                   names    = NULL;
    const cfi_schema_order* by       = NULL;
    unsigned                i;

    s->nranges = 0u;
    while ((c.p != c.end) || (ext != 0u)) {
        const pb_ext* x = NULL;
        pb_rec        r;

        if (c.p != c.end) {
            const char* const bad = pb_next(&c, &r);

            if (bad != NULL) {
                return pb_senseless(s, c.p, bad);
            }
        } else {
            if (old != CF_FALSE) {
                return pb_senseless(s, def->p,
                                    "a MessageSet, whose extensions have a form of "
                                    "their own");
            }
            if ((names == NULL) && !pb_extends(s, ext, &names, &by)) {
                return CF_FALSE;
            }
            x        = &s->exts[ext - 1u];
            from     = ext;
            ext      = x->next;
            r        = x->of;
            r.number = 2u; /* one more field */
        }
        if ((r.wire == PB_LEN) && (r.number == 2u)) {
            cf_bool  chosen = CF_FALSE;
            unsigned one    = 0u;

            if (!pb_field_of(s, &r, &chosen, &one)) {
                return CF_FALSE;
            }
            if (x != NULL) {
                if (!pb_extension(s, x, by, &names)) {
                    return CF_FALSE;
                }
                s->fields[s->nfields - 1u].ext = from;
            } else if (chosen != CF_FALSE) {
                s->fields[s->nfields - 1u].oneof = oneofs + one + 1u;
            } else {
                /* a field of no oneof */
            }
        } else if ((r.wire == PB_LEN) && (r.number == 7u)) {
            map = pb_option(&r, 7u);
            old = pb_option(&r, 1u);
        } else if ((r.wire == PB_LEN) && (r.number == 5u) && (extended != CF_FALSE)) {
            if (!pb_range(s, &r)) {
                return CF_FALSE;
            }
        } else if ((r.wire == PB_LEN) && (r.number == 8u)) {
            ++choices;
        } else {
            /* definitions, which pb_index has, and what no value needs */
        }
    }
    if (!pb_choices(s, choices)) {
        return CF_FALSE;
    }
    for (i = first; i < s->nfields; ++i) {
        if (s->fields[i].oneof > s->noneofs) {
            return pb_senseless(s, (const unsigned char*)s->fields[i].name.p,
                                "a oneof that the message does not have");
        }
        if (s->fields[i].required != CF_FALSE) {
            ++need;
        }
    }
    if (!pb_sorted(s, first) || !pb_apart(s, first, s->defs[s->types[type].def].p)) {
        return CF_FALSE;
    }
    s->types[type].first    = first;
    s->types[type].n        = s->nfields - first;
    s->types[type].required = need;
    s->types[type].map      = map;
    if ((map != CF_FALSE) &&
        ((s->types[type].n != 2u) || (s->fields[first].number != 1u) ||
         (s->fields[first + 1u].number != 2u) ||
         (s->fields[first].repeated != CF_FALSE) ||
         (s->fields[first + 1u].repeated != CF_FALSE))) {
        return pb_senseless(s, s->defs[s->types[type].def].p,
                            "the entry of a map that is no key and value");
    }
    return CF_TRUE;
}

/* A 32-bit number that a varint holds with its sign over all the 64. */
static cf_bool pb_narrow(cf_u64 u, cf_i64* i) {
    if (u <= 2147483647u) {
        *i = (cf_i64)u;
        return CF_TRUE;
    }
    *i = -(cf_i64)(~u & (cf_u64)CF_I64_MAX) - 1;
    return ((u > (cf_u64)CF_I64_MAX) && (*i >= (-(cf_i64)2147483647 - 1))) ? CF_TRUE
                                                                           : CF_FALSE;
}

/* One symbol of an enum; the first of those that share a number is its name. */
static cf_bool pb_symbol_of(pb_scan* s, unsigned type, unsigned first,
                            const pb_rec* of) {
    pb_cur     c = pb_over(of->p, (size_t)of->u);
    pb_symbol  sym;
    pb_symbol* to;

    sym.name   = pb_named(c, 1u);
    sym.number = 0;
    while (c.p != c.end) {
        pb_rec            r;
        const char* const bad = pb_next(&c, &r);

        if (bad != NULL) {
            return pb_senseless(s, c.p, bad);
        }
        if ((r.number == 2u) && (r.wire == PB_VARINT) && !pb_narrow(r.u, &sym.number)) {
            return pb_senseless(s, r.p, "an enum's number past 32 bits");
        }
    }
    if (sym.name.n == 0u) {
        return pb_senseless(s, of->p, "an enum's value without a name");
    }
    if (!cf_text_is_utf8(sym.name.p, sym.name.n)) {
        return pb_senseless(s, of->p, pb_not_utf8);
    }
    to = (pb_symbol*)cfi_schema_room(&s->b, s->symbols, s->nsymbols, &s->csymbols,
                                     sizeof *to);
    if (to == NULL) {
        return CF_FALSE;
    }
    s->symbols = to;
    if (s->nsymbols == first) {
        s->types[type].normal = sym.number;
    }
    to[s->nsymbols] = sym;
    ++s->nsymbols;
    return CF_TRUE;
}

/* The symbols from `first` in the order of their numbers. */
static cf_bool pb_ranked(pb_scan* s, unsigned first) {
    const unsigned          n = s->nsymbols - first;
    pb_symbol* const        y = (n != 0u) ? &s->symbols[first] : NULL;
    const cfi_schema_order* by;
    cfi_schema_order*       order;
    pb_symbol*              was;
    unsigned                i = 1u;

    while ((i < n) && (y[i - 1u].number <= y[i].number)) {
        ++i;
    }
    if (i >= n) {
        return CF_TRUE;
    }
    order = (cfi_schema_order*)cfi_schema_again(&s->b, n, 2u * sizeof *order);
    was   = (pb_symbol*)cfi_schema_again(&s->b, n, sizeof *was);
    if ((order == NULL) || (was == NULL)) {
        return CF_FALSE;
    }
    (void)memcpy(was, y, (size_t)n * sizeof *was);
    for (i = 0u; i < n; ++i) {
        order[i].number = y[i].number;
        order[i].at     = i;
    }
    by = cfi_schema_merge(order, n);
    for (i = 0u; i < n; ++i) {
        y[i] = was[by[i].at];
    }
    return CF_TRUE;
}

static cf_bool pb_load_enum(pb_scan* s, unsigned type) {
    const pb_def* const def   = &s->defs[s->types[type].def];
    pb_cur              c     = pb_over(def->p, def->n);
    const unsigned      first = s->nsymbols;

    while (c.p != c.end) {
        pb_rec            r;
        const char* const bad = pb_next(&c, &r);

        if (bad != NULL) {
            return pb_senseless(s, c.p, bad);
        }
        if ((r.number == 2u) && (r.wire == PB_LEN) &&
            !pb_symbol_of(s, type, first, &r)) {
            return CF_FALSE;
        }
    }
    if (s->nsymbols == first) {
        return pb_senseless(s, def->p, "an enum without a value");
    }
    if (!pb_ranked(s, first)) {
        return CF_FALSE;
    }
    s->types[type].first = first;
    s->types[type].n     = s->nsymbols - first;
    return CF_TRUE;
}

/* The tables of the wanted message, which is number 0, and of all it reaches. */
static cf_bool pb_load(pb_scan* s) {
    unsigned found = 0u;
    unsigned top   = 0u;
    unsigned i;

    if (!pb_index(s->schema, s, &found, s->b.err) || !pb_names(s) || !pb_extended(s) ||
        !pb_table(s, found - 1u, &top)) {
        return CF_FALSE;
    }
    for (i = 0u; i < s->ntypes; ++i) { /* which grows as they are met */
        if (!((s->defs[s->types[i].def].symbols != CF_FALSE) ? pb_load_enum(s, i)
                                                             : pb_load_message(s, i))) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

#if CF_WITH_EMIT && CF_WITH_DOM
/* The features in the options that are number `options` of a descriptor, number
   `features` of them, over what was said before. */
static void pb_said(const unsigned char* p, size_t n, unsigned options,
                    unsigned features, pb_says* says) {
    pb_cur c = pb_over(p, n);
    pb_rec r;

    while ((c.p != c.end) && (pb_next(&c, &r) == NULL)) {
        if ((r.number == options) && (r.wire == PB_LEN)) {
            pb_cur in = pb_over(r.p, (size_t)r.u);
            pb_rec of;

            while ((in.p != in.end) && (pb_next(&in, &of) == NULL)) {
                if ((of.number == features) && (of.wire == PB_LEN)) {
                    pb_features(&of, says);
                }
            }
        }
    }
}

/* What a file says: by its syntax, and in an edition by its features. */
static pb_says pb_file_says(const pb_rec* file) {
    const pb_str syntax = pb_named(pb_over(file->p, (size_t)file->u), 12u);
    pb_says      says;

    says.presence = 1u;
    says.lists    = 1u;
    says.messages = 1u;
    if (pb_same(&syntax, "proto3", 6u)) {
        says.presence = 2u;
    } else if ((syntax.n == 0u) || pb_same(&syntax, "proto2", 6u)) {
        says.lists = 2u;
    } else {
        pb_said(file->p, (size_t)file->u, 8u, 50u, &says);
    }
    return says;
}

/* What the file and the messages around say to what is in the message `up`, from 1;
   0 is the file itself. */
static pb_says pb_around(const pb_scan* s, const pb_rec* file, unsigned up) {
    pb_says  says = pb_file_says(file);
    unsigned chain[PB_SCHEMA_DEPTH];
    unsigned n  = 0u;
    unsigned at = up;

    while ((at != 0u) && (n < (unsigned)PB_SCHEMA_DEPTH)) {
        chain[n] = at - 1u;
        ++n;
        at = s->defs[at - 1u].up;
    }
    while (n != 0u) {
        const pb_def* d;

        --n;
        d = &s->defs[chain[n]];
        pb_said(d->p, d->n, 7u, 12u, &says);
    }
    return says;
}

/* A field's own over what is around it, and what no schema can ask of its type. */
static void pb_settle(const pb_scan* s, pb_field* f, const pb_says* around,
                      cf_bool map) {
    const unsigned wire = cfi_protobuf_wire(f->kind);
    const cf_bool  entry =
        ((f->kind == PB_MESSAGE) && (s->types[f->type].map != CF_FALSE)) ? CF_TRUE
                                                                         : CF_FALSE;

    if (f->says.presence == 0u) {
        f->says.presence = around->presence;
    }
    if (f->says.lists == 0u) {
        f->says.lists = around->lists;
    }
    if (f->says.messages == 0u) {
        f->says.messages = around->messages;
    }
    if ((f->oneof != 0u) || (f->ext != 0u) || (wire == PB_START) ||
        (f->kind == PB_MESSAGE)) {
        f->says.presence = 1u;
    }
    if ((wire == PB_LEN) || (wire == PB_START)) {
        f->says.lists = 2u;
    }
    if (f->kind == PB_GROUP) {
        f->says.messages = 2u;
    } else if ((f->kind != PB_MESSAGE) || entry || map) {
        f->says.messages = 1u;
    } else {
        /* as the schema says */
    }
}

cf_bool cfi_protobuf_tables(const cf_codec_schema* schema, const cf_doc_sink* lend,
                            cfi_pb_tables* to, cf_error* err) {
    cf_blob  none;
    pb_scan  s;
    unsigned i;

    (void)memset(&none, 0, sizeof none);
    (void)memset(&s, 0, sizeof s);
    cfi_bin_blob(&s.b, &none, lend, "Protobuf", "<protobuf>", err);
    s.schema = schema;
    if (!pb_load(&s)) {
        return CF_FALSE;
    }
    for (i = 0u; i < s.ntypes; ++i) {
        const pb_type* const t = &s.types[i];
        pb_says              around;
        unsigned             k;

        if (t->symbols != CF_FALSE) {
            continue;
        }
        around = pb_around(&s, &s.defs[t->def].file, t->def + 1u);
        for (k = t->first; k < (t->first + t->n); ++k) {
            pb_field* const f = &s.fields[k];

            if (f->ext != 0u) {
                const pb_ext* const x    = &s.exts[f->ext - 1u];
                const pb_says       says = pb_around(&s, &x->file, x->up);

                pb_settle(&s, f, &says, CF_FALSE);
            } else {
                pb_settle(&s, f, &around, t->map);
            }
        }
    }
    to->types    = s.types;
    to->ntypes   = s.ntypes;
    to->fields   = s.fields;
    to->nfields  = s.nfields;
    to->symbols  = s.symbols;
    to->nsymbols = s.nsymbols;
    to->oneofs   = s.oneofs;
    return CF_TRUE;
}
#endif

/* ------------------------------------------------------------------ *
 * Values
 * ------------------------------------------------------------------ */

static cf_bool pb_fail(pb_scan* s, size_t at, int reason, const char* what) {
    return cfi_bin_fail(&s->b, at, reason, what);
}

/* The wire type of a field's value. */
unsigned cfi_protobuf_wire(pb_kind k) {
    static const unsigned char wires[] = {
        PB_VARINT,  PB_FIXED64, PB_FIXED32, PB_VARINT, PB_VARINT, PB_VARINT, PB_FIXED64,
        PB_FIXED32, PB_VARINT,  PB_LEN,     PB_LEN,    PB_LEN,    PB_LEN,    PB_VARINT,
        PB_VARINT,  PB_FIXED32, PB_FIXED64, PB_VARINT, PB_VARINT};

    return (unsigned)wires[(int)k];
}

/* The integer that `u` is, of a field of an integer's kind or an enum's. */
static cf_bool pb_integer(pb_scan* s, pb_kind k, cf_u64 u, size_t at, cf_i64* i) {
    cf_u64  x  = u;
    cf_bool ok = CF_TRUE;

    switch ((int)k) {
    case PB_INT32:
    case PB_ENUM:
        return pb_narrow(u, i)
                   ? CF_TRUE
                   : pb_fail(s, at, CF_REASON_NUMBER_RANGE, "a number past 32 bits");
    case PB_UINT32:
    case PB_F32:
        ok = (u <= (cf_u64)PB_U32_MAX) ? CF_TRUE : CF_FALSE;
        break;
    case PB_SF32:
        if (u > 2147483647u) {
            x = u | ((cf_u64)PB_U32_MAX << 32);
        }
        break;
    case PB_SINT32:
        ok = (u <= (cf_u64)PB_U32_MAX) ? CF_TRUE : CF_FALSE;
        x  = ((u & 1u) != 0u) ? ~(u >> 1) : (u >> 1);
        break;
    case PB_SINT64:
        x = ((u & 1u) != 0u) ? ~(u >> 1) : (u >> 1);
        break;
    default: /* int64, sfixed64, and the unsigned of 64 bits */
        if (((k == PB_UINT64) || (k == PB_F64)) && (u > (cf_u64)CF_I64_MAX)) {
            return pb_fail(s, at, CF_REASON_NUMBER_RANGE,
                           "an integer past 64 bits signed, which a configuration does "
                           "not hold");
        }
        break;
    }
    if (ok == CF_FALSE) {
        return pb_fail(s, at, CF_REASON_NUMBER_RANGE, "a number past 32 bits");
    }
    *i = (x > (cf_u64)CF_I64_MAX) ? (-(cf_i64)(~x) - 1) : (cf_i64)x;
    return CF_TRUE;
}

/* The bytes of a string, which are UTF-8. */
static cf_bool pb_string(pb_scan* s, const pb_item* v, const char** p, size_t* n) {
    s->b.v.p = &s->b.v.base[v->at];
    return cfi_bin_text(&s->b, v->at, v->u, &s->b.text, CF_FALSE, p, n);
}

/* An enum's value as its symbol, or as the number that no symbol has. */
static void pb_enum(const pb_scan* s, unsigned type, cf_i64 number, cf_value* v) {
    const pb_type* const t  = &s->types[type];
    unsigned             lo = t->first;
    unsigned             hi = t->first + t->n;

    while (lo < hi) {
        const unsigned mid = lo + ((hi - lo) / 2u);

        if (s->symbols[mid].number < number) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    if ((lo < (t->first + t->n)) && (s->symbols[lo].number == number)) {
        cf_value_text(v, s->symbols[lo].name.p, s->symbols[lo].name.n);
    } else {
        cf_value_int(v, number);
    }
}

static cf_bool pb_boolean(pb_scan* s, const pb_item* v, cf_bool* yes) {
    if (v->u > 1u) {
        return cfi_bin_fail_u(&s->b, v->at, CF_REASON_SYNTAX, "a boolean of", v->u);
    }
    *yes = (v->u == 1u) ? CF_TRUE : CF_FALSE;
    return CF_TRUE;
}

/* A value that is no message, to the sink. */
static cf_bool pb_emit(pb_scan* s, const pb_field* f, const pb_item* item,
                       const char* name, size_t nlen) {
    const char* p   = NULL;
    size_t      n   = 0u;
    cf_i64      i   = 0;
    cf_bool     yes = CF_FALSE;
    cf_value    v;

    switch ((int)f->kind) {
    case PB_DOUBLE:
    case PB_FLOAT:
#if CF_WITH_REAL
        return cfi_bin_real(&s->b, item->at,
                            (f->kind == PB_FLOAT)
                                ? cf_f64_from_f32_bits((cf_u32)item->u)
                                : cf_f64_from_bits(item->u),
                            name, nlen);
#else
        return pb_fail(s, item->at, CF_REASON_UNSUPPORTED,
                       "this build has no floating point support");
#endif
    case PB_BYTES:
        return pb_fail(s, item->at, CF_REASON_UNSUPPORTED,
                       "bytes, which a configuration has no type for");
    case PB_STRING:
        if (!pb_string(s, item, &p, &n)) {
            return CF_FALSE;
        }
        cf_value_text(&v, p, n);
        break;
    case PB_BOOL:
        if (!pb_boolean(s, item, &yes)) {
            return CF_FALSE;
        }
        cf_value_bool(&v, yes);
        break;
    default:
        if (!pb_integer(s, f->kind, item->u, item->at, &i)) {
            return CF_FALSE;
        }
        if (f->kind == PB_ENUM) {
            pb_enum(s, f->type, i, &v);
        } else {
            cf_value_int(&v, i);
        }
        break;
    }
    return cfi_bin_emit(&s->b, item->at, name, nlen, &v, CF_FALSE);
}

/* ------------------------------------------------------------------ *
 * A message
 * ------------------------------------------------------------------ */

/* The field of that number; `*hint` is where the last one was, and the next is
   mostly the same or after it. NULL when there is none. */
static pb_field* pb_find(const pb_scan* s, const pb_type* t, unsigned number,
                         unsigned* hint) {
    unsigned at = *hint;

    if ((at < t->n) && (s->fields[t->first + at].number < number)) {
        ++at;
    }
    if ((at >= t->n) || (s->fields[t->first + at].number != number)) {
        unsigned lo = 0u;
        unsigned hi = t->n;

        while (lo < hi) {
            const unsigned mid = lo + ((hi - lo) / 2u);

            if (s->fields[t->first + mid].number < number) {
                lo = mid + 1u;
            } else {
                hi = mid;
            }
        }
        at = lo;
    }
    if ((at >= t->n) || (s->fields[t->first + at].number != number)) {
        return NULL;
    }
    *hint = at;
    return &s->fields[t->first + at];
}

static cf_bool pb_message_kind(const pb_field* f) {
    return ((f->kind == PB_MESSAGE) || (f->kind == PB_GROUP)) ? CF_TRUE : CF_FALSE;
}

/* A field's value has the wire type of its kind, or many of them are packed in one;
   what a message is in, a length or a group, the editions let the schema say. */
static cf_bool pb_fits(const pb_field* f, unsigned wire) {
    const unsigned own = cfi_protobuf_wire(f->kind);

    if ((wire == own) || ((wire == PB_START) && pb_message_kind(f))) {
        return CF_TRUE;
    }
    return ((wire == PB_LEN) && (f->repeated != CF_FALSE)) ? CF_TRUE : CF_FALSE;
}

/* The message has the field `f` (once more): where its values are gathered. */
static pb_have* pb_has(pb_scan* s, pb_field* f, unsigned* required) {
    const unsigned index = (unsigned)(f - s->fields);

    if (f->oneof != 0u) {
        pb_oneof* const o = &s->oneofs[f->oneof - 1u];

        if ((o->turn == s->turn) && (o->field != index)) {
            s->haves[s->fields[o->field].group].first = 0u;
        }
        o->turn  = s->turn;
        o->field = index;
    }
    if (f->turn != s->turn) {
        pb_have* const to = (s->nhaves < s->chaves)
                                ? s->haves
                                : (pb_have*)cfi_schema_room(&s->b, s->haves, s->nhaves,
                                                            &s->chaves, sizeof *to);

        if (to == NULL) {
            return NULL;
        }
        s->haves            = to;
        to[s->nhaves].field = index;
        to[s->nhaves].first = 0u;
        to[s->nhaves].last  = 0u;
        f->turn             = s->turn;
        f->group            = s->nhaves;
        ++s->nhaves;
        if (f->required != CF_FALSE) {
            ++*required;
        }
    }
    return &s->haves[f->group];
}

static cf_bool pb_unknown(pb_scan* s, const pb_type* t, size_t at, unsigned number) {
    const pb_str* const name = &s->defs[t->def].name;

    (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                       "%s, byte %zu: a field numbered %U, which the message '%S' does "
                       "not have",
                       s->b.name, at, (cf_u64)number, name->p, name->n);
    cf_error_place_at(s->b.err, CF_REASON_STRUCTURE, 0, 0, at);
    return CF_FALSE;
}

/* A value of `f` joins what the message has of it. */
static cf_bool pb_join(pb_scan* s, pb_field* f, const pb_rec* r, size_t at,
                       unsigned* required) {
    pb_have* const h = pb_has(s, f, required);
    pb_item*       to;
    unsigned       i;

    if (h == NULL) {
        return CF_FALSE;
    }
    if ((h->first != 0u) && (f->repeated == CF_FALSE) && !pb_message_kind(f)) {
        i  = h->first; /* the last of them is the value */
        to = s->items;
    } else {
        to = (s->nitems < s->citems)
                 ? s->items
                 : (pb_item*)cfi_schema_room(&s->b, s->items, s->nitems, &s->citems,
                                             sizeof *to);
        if (to == NULL) {
            return CF_FALSE;
        }
        s->items = to;
        i        = s->nitems;
        ++s->nitems;
        if (h->first == 0u) {
            h->first = i;
        } else {
            to[h->last].next = i;
        }
        h->last = i;
    }
    to[i].u    = r->u;
    to[i].at   = at;
    to[i].wire = r->wire;
    to[i].next = 0u;
    return CF_TRUE;
}

/* A field that a message has to have is not there. */
static cf_bool pb_missing(pb_scan* s, const pb_type* t, size_t at) {
    const pb_field* f = &s->fields[t->first];

    while ((f->required == CF_FALSE) || (f->turn == s->turn)) {
        ++f;
    }
    (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                       "%s, byte %zu: a message without '%S', which it has to have",
                       s->b.name, at, f->name.p, f->name.n);
    cf_error_place_at(s->b.err, CF_REASON_STRUCTURE, 0, 0, at);
    return CF_FALSE;
}

/* The fields of a message, whose bytes are the item `first` and, unless it is the
   `one`, those after it, onto the two stacks. */
static cf_bool pb_gather(pb_scan* s, unsigned type, unsigned first, cf_bool one) {
    const pb_type* const t        = &s->types[type];
    unsigned             required = 0u;
    unsigned             hint     = 0u;
    unsigned             i        = first;

    ++s->turn;
    while (i != 0u) {
        const pb_item in = s->items[i];
        pb_cur        c  = pb_over(&s->b.v.base[in.at], (size_t)in.u);

        while (c.p != c.end) {
            const size_t      start = (size_t)(c.p - s->b.v.base);
            pb_rec            r;
            const char* const bad = pb_near(&c, &r) ? NULL : pb_next(&c, &r);
            pb_field*         f;

            if (bad != NULL) {
                return pb_fail(s, start, c.reason, bad);
            }
            f = pb_find(s, t, r.number, &hint);
            if (f == NULL) {
                if (s->schema->unknown != CF_SCHEMA_UNKNOWN_SKIP) {
                    return pb_unknown(s, t, start, r.number);
                }
            } else if (!pb_fits(f, r.wire)) {
                return pb_fail(s, start, CF_REASON_STRUCTURE,
                               "a field whose bytes are of another type than the "
                               "schema's");
            } else if (!pb_join(s, f, &r, (size_t)(r.p - s->b.v.base), &required)) {
                return CF_FALSE;
            } else {
                /* gathered */
            }
        }
        i = (one != CF_FALSE) ? 0u : in.next;
    }
    return (required == t->required) ? CF_TRUE : pb_missing(s, t, s->items[first].at);
}

/* A sink that takes everything and keeps nothing, for an entry of a map that a later
   one replaces: it is read as any other, so that what is wrong with it is said. */
static cf_bool pb_mute_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                              cf_bool textual, const cf_loc* at) {
    (void)ctx;
    (void)name;
    (void)n;
    (void)v;
    (void)textual;
    (void)at;
    return CF_TRUE;
}

static cf_bool pb_mute_begin(void* ctx, const char* name, size_t n) {
    (void)ctx;
    (void)name;
    (void)n;
    return CF_TRUE;
}

static cf_bool pb_mute_end(void* ctx) {
    (void)ctx;
    return CF_TRUE;
}

/* The map that is open gives an entry to nobody. */
static void pb_mute(pb_scan* s) {
    if (s->out == NULL) {
        const size_t has  = s->b.out->size;
        const size_t size = (has < sizeof s->mute) ? has : sizeof s->mute;

        (void)memset(&s->mute, 0, sizeof s->mute);
        (void)memcpy(&s->mute, s->b.out, size);
        s->mute.size        = size;
        s->mute.scalar      = pb_mute_scalar;
        s->mute.begin_table = pb_mute_begin;
        s->mute.begin_array = pb_mute_begin;
        s->mute.end         = pb_mute_end;
        s->out              = s->b.out;
        s->b.out            = &s->mute;
        s->muted            = s->depth;
    }
}

/* A container more, at the byte `at`. */
static pb_open* pb_push(pb_scan* s, pb_state state, size_t at, const char* name,
                        size_t nlen) {
    const cf_doc_sink* out = s->b.out;
    pb_open*           o;
    cf_bool            opened;

    if ((s->depth + 1) >= CF_MAX_DEPTH) {
        (void)cfi_bin_deep(&s->b, at);
        return NULL;
    }
    opened = (state == PB_IN_ARRAY) ? out->begin_array(out->ctx, name, nlen)
                                    : out->begin_table(out->ctx, name, nlen);
    if (!opened) {
        (void)cfi_bin_refused(&s->b, at, name, nlen);
        return NULL;
    }
    ++s->depth;
    o = &s->stack[s->depth];
    (void)memset(o, 0, sizeof *o);
    o->state = state;
    return o;
}

/* The message of the item `first`, opened; what it gathers goes when it closes, down
   to `to_have` and `to_item`. */
static cf_bool pb_enter(pb_scan* s, unsigned type, unsigned first, cf_bool one,
                        unsigned to_have, unsigned to_item, const char* name,
                        size_t nlen) {
    pb_open* const o    = pb_push(s, PB_IN_MESSAGE, s->items[first].at, name, nlen);
    const unsigned have = s->nhaves;

    if ((o == NULL) || !pb_gather(s, type, first, one)) {
        return CF_FALSE;
    }
    o->have    = have;
    o->haves   = s->nhaves;
    o->to_have = to_have;
    o->to_item = to_item;
    return CF_TRUE;
}

/* The key of the entry whose bytes are the item `i`, as they are in the document. */
static pb_rec pb_raw_key(const pb_scan* s, unsigned i) {
    const pb_item* const in = &s->items[i];
    pb_cur               c  = pb_over(&s->b.v.base[in->at], (size_t)in->u);
    pb_rec               key;
    pb_rec               r;

    (void)memset(&key, 0, sizeof key);
    while ((c.p != c.end) && (pb_next(&c, &r) == NULL)) {
        if (r.number == 1u) {
            key = r;
        }
    }
    if (key.wire != PB_LEN) {
        key.p = NULL;
    }
    return key;
}

/* An entry of a map by its key. */
typedef struct pb_keyed {
    const unsigned char* p; /* the key, a text's; of a number NULL */
    cf_u64               u; /* its length, or the number */
    unsigned             item;
} pb_keyed;

/* Below 0, 0 or above it, as `a`'s key is before, is, or is after `b`'s. One that is
   not there is 0, and the empty text. */
static int pb_key_order(const pb_keyed* a, const pb_keyed* b) {
    if (a->u != b->u) {
        return (a->u < b->u) ? -1 : 1;
    }
    return ((a->u == 0u) || (a->p == NULL) || (b->p == NULL))
               ? 0
               : memcmp(a->p, b->p, (size_t)a->u);
}

/* The `n` entries of `of` by their keys, those of one in the order they came, as
   cfi_schema_merge has numbers. */
static const pb_keyed* pb_key_merge(pb_keyed* of, unsigned n) {
    pb_keyed* from = of;
    pb_keyed* to   = &of[n];
    unsigned  run  = 1u;

    while (run < n) {
        pb_keyed* const was = from;
        unsigned        i   = 0u;

        while (i < n) {
            const unsigned mid = ((n - i) > run) ? (i + run) : n;
            const unsigned end = ((n - mid) > run) ? (mid + run) : n;
            unsigned       a   = i;
            unsigned       b   = mid;

            while (i < end) {
                if ((b == end) ||
                    ((a < mid) && (pb_key_order(&from[a], &from[b]) <= 0))) {
                    to[i] = from[a];
                    ++a;
                } else {
                    to[i] = from[b];
                    ++b;
                }
                ++i;
            }
        }
        from = to;
        to   = was;
        run  = (run > (n / 2u)) ? n : (run * 2u);
    }
    return from;
}

/* Of the entries of a map from the item `first` that have one key, all but the last are
   marked as given to nobody: it is not joined to them, as two pieces of a message are.
   Each key is read once, and they are put in order, not in a table by a hash: the
   document chooses them. */
static cf_bool pb_latest(pb_scan* s, unsigned first) {
    const pb_keyed* by;
    unsigned        n     = 0u;
    cf_bool         apart = CF_TRUE; /* each after the one before it, as most are */
    unsigned        i;

    for (i = first; i != 0u; i = s->items[i].next) {
        ++n;
    }
    if (n < 2u) {
        return CF_TRUE;
    }
    if ((s->keys == NULL) || (n > s->ckeys)) {
        s->keys = (pb_keyed*)cfi_schema_again(&s->b, n, 2u * sizeof *s->keys);
        if (s->keys == NULL) {
            return CF_FALSE;
        }
        s->ckeys = n;
    }
    n = 0u;
    for (i = first; i != 0u; i = s->items[i].next) {
        const pb_rec key = pb_raw_key(s, i);

        s->keys[n].p    = key.p;
        s->keys[n].u    = key.u;
        s->keys[n].item = i;
        if ((n != 0u) && (pb_key_order(&s->keys[n - 1u], &s->keys[n]) >= 0)) {
            apart = CF_FALSE;
        }
        ++n;
    }
    if (apart != CF_FALSE) {
        return CF_TRUE;
    }
    by = pb_key_merge(s->keys, n);
    for (i = 1u; i < n; ++i) {
        if (pb_key_order(&by[i - 1u], &by[i]) == 0) {
            s->items[by[i - 1u].item].wire = PB_END; /* as no entry has */
        }
    }
    return CF_TRUE;
}

/* The number that `u` is, of the kind `k`; false for what pb_emit refuses, or gives as
   something else than a number. */
CF_INLINE cf_bool pb_number(pb_kind k, cf_u64 u, cf_value* v) {
    cf_u64  x = u;
    cf_bool ok;

    switch ((int)k) {
#if CF_WITH_REAL
    case PB_DOUBLE:
        if (((u >> 52) & 0x7FFu) == 0x7FFu) {
            return CF_FALSE; /* not finite */
        }
        cfi_value_bits(v, u);
        return CF_TRUE;
#endif
    case PB_INT64:
    case PB_SF64:
        ok = CF_TRUE;
        break;
    case PB_UINT64:
    case PB_F64:
        ok = (u <= (cf_u64)CF_I64_MAX) ? CF_TRUE : CF_FALSE;
        break;
    case PB_UINT32:
    case PB_F32:
        ok = (u <= (cf_u64)PB_U32_MAX) ? CF_TRUE : CF_FALSE;
        break;
    case PB_INT32: /* its sign is over all the 64 */
        ok = ((u + 2147483648u) <= (cf_u64)PB_U32_MAX) ? CF_TRUE : CF_FALSE;
        break;
    case PB_SINT32:
        ok = (u <= (cf_u64)PB_U32_MAX) ? CF_TRUE : CF_FALSE;
        x  = (u >> 1) ^ ((cf_u64)0 - (u & 1u));
        break;
    case PB_SINT64:
        ok = CF_TRUE;
        x  = (u >> 1) ^ ((cf_u64)0 - (u & 1u));
        break;
    default:
        ok = CF_FALSE;
        break;
    }
    v->type = CF_TYPE_INT;
    (void)memcpy(&v->u.i, &x, sizeof x);
    return ok;
}

/* What a message has of one field, to the sink. */
static cf_bool pb_give(pb_scan* s, const pb_have* h) {
    const pb_field* const f     = &s->fields[h->field];
    const unsigned        first = h->first;
    const cf_bool map = (pb_message_kind(f) && (s->types[f->type].map != CF_FALSE))
                            ? CF_TRUE
                            : CF_FALSE;
    pb_open*      o;
    cf_value      v;

    if (f->repeated == CF_FALSE) {
        if (pb_number(f->kind, s->items[first].u, &v)) {
            return cfi_bin_give(&s->b, s->items[first].at, f->name.p, f->name.n, &v,
                                CF_FALSE);
        }
        return pb_message_kind(f)
                   ? pb_enter(s, f->type, first, CF_FALSE, s->nhaves, s->nitems,
                              f->name.p, f->name.n)
                   : pb_emit(s, f, &s->items[first], f->name.p, f->name.n);
    }
    if ((map != CF_FALSE) &&
        pb_message_kind(&s->fields[s->types[f->type].first + 1u]) &&
        !pb_latest(s, first)) {
        return CF_FALSE;
    }
    o = pb_push(s, (map != CF_FALSE) ? PB_IN_MAP : PB_IN_ARRAY, s->items[first].at,
                f->name.p, f->name.n);
    if (o == NULL) {
        return CF_FALSE;
    }
    o->field = h->field;
    o->item  = first;
    return CF_TRUE;
}

#if CF_WITH_REAL
/* The same of doubles, up to one that is not finite: nothing of theirs is asked for a
   value but that. */
static cf_bool pb_doubles(pb_scan* s, pb_open* o) {
    const unsigned char* p  = o->p;
    cf_bool              ok = CF_TRUE;
    cf_value             v;

    while ((ok != CF_FALSE) && ((size_t)(o->end - p) >= 8u)) {
        const cf_u64 u = cfi_little_at(p);

        if (((u >> 52) & 0x7FFu) == 0x7FFu) {
            break;
        }
        cfi_value_bits(&v, u);
        ok = cfi_bin_give(&s->b, (size_t)(p - s->b.v.base), NULL, 0u, &v, CF_FALSE);
        p  = &p[8];
    }
    o->p = p;
    return ok;
}
#endif

/* The numbers that are packed at the cursor of `o`, as far as they are plain ones with
   eight bytes in hand: pb_element reads what is left, and says what is wrong. */
static cf_bool pb_packed(pb_scan* s, pb_open* o, pb_kind k) {
    const unsigned wire = cfi_protobuf_wire(k);
    cf_value       v;

#if CF_WITH_REAL
    if (k == PB_DOUBLE) {
        return pb_doubles(s, o);
    }
#endif
    while ((size_t)(o->end - o->p) >= 8u) {
        const size_t at = (size_t)(o->p - s->b.v.base);
        cf_u64       u  = (cf_u64)*o->p;
        size_t       n  = 1u;

        if (wire == PB_FIXED64) {
            u = cfi_little_at(o->p);
            n = 8u;
        } else if (wire == PB_FIXED32) {
            u = cfi_little_at(o->p) & PB_U32_MAX;
            n = 4u;
        } else if (u >= 0x80u) {
            n = cfi_varint_near(o->p, &u);
        } else {
            /* the byte */
        }
        if ((n == 0u) || !pb_number(k, u, &v)) {
            return CF_TRUE;
        }
        o->p = &o->p[n];
        if (!cfi_bin_give(&s->b, at, NULL, 0u, &v, CF_FALSE)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The next item of an array; at its end, `*done`. */
static cf_bool pb_element(pb_scan* s, pb_open* o, cf_bool* done) {
    const pb_field* const f = &s->fields[o->field];
    pb_item               v;

    while (o->p == o->end) { /* past those that are packed in nothing */
        const unsigned i = o->item;

        if (i == 0u) {
            *done = CF_TRUE;
            return CF_TRUE;
        }
        v       = s->items[i];
        o->item = v.next;
        if (pb_message_kind(f) != CF_FALSE) {
            return pb_enter(s, f->type, i, CF_TRUE, s->nhaves, s->nitems, NULL, 0u);
        }
        if (v.wire == cfi_protobuf_wire(f->kind)) {
            return pb_emit(s, f, &v, NULL, 0u);
        }
        o->p   = &s->b.v.base[v.at];
        o->end = &o->p[(size_t)v.u];
    }
    if ((size_t)(o->end - o->p) >= 8u) {
        const unsigned char* const from = o->p;

        if (!pb_packed(s, o, f->kind)) {
            return CF_FALSE;
        }
        if (o->p != from) {
            return CF_TRUE;
        }
    }
    {
        pb_cur      c = pb_over(o->p, (size_t)(o->end - o->p));
        pb_rec      r;
        const char* bad;

        r.wire = cfi_protobuf_wire(f->kind);
        r.u    = 0u;
        v.at   = (size_t)(o->p - s->b.v.base);
        bad    = pb_plain(&c, &r);
        if (bad != NULL) {
            return pb_fail(s, v.at, c.reason, bad);
        }
        v.u    = r.u;
        v.wire = r.wire;
        v.next = 0u;
        o->p   = c.p;
        return pb_emit(s, f, &v, NULL, 0u);
    }
}

/* The key of a map's entry as a name. */
static cf_bool pb_key(pb_scan* s, const pb_field* f, const pb_item* v, const char** p,
                      size_t* n) {
    cf_i64  i   = 0;
    cf_bool yes = CF_FALSE;

    if (f->kind == PB_STRING) {
        return pb_string(s, v, p, n);
    }
    if (f->kind == PB_BOOL) {
        if (!pb_boolean(s, v, &yes)) {
            return CF_FALSE;
        }
        *p = (yes != CF_FALSE) ? "true" : "false";
        *n = (yes != CF_FALSE) ? 4u : 5u;
        return CF_TRUE;
    }
    if ((f->kind == PB_DOUBLE) || (f->kind == PB_FLOAT) || (f->kind == PB_BYTES) ||
        (f->kind == PB_ENUM) || pb_message_kind(f)) {
        return pb_senseless(s, (const unsigned char*)f->name.p,
                            "a map whose key is no integer, boolean or string");
    }
    if (!pb_integer(s, f->kind, v->u, v->at, &i)) {
        return CF_FALSE;
    }
    *n = cf_fmt(s->key, sizeof s->key, "%I", i);
    *p = s->key;
    return CF_TRUE;
}

/* The next entry of a map: a message of a key and a value. One that is not there is
   its type's own: 0, "", false, an enum's first, an empty message. */
static cf_bool pb_entry(pb_scan* s, pb_open* o, cf_bool* done) {
    const unsigned  to_have = s->nhaves;
    const unsigned  to_item = s->nitems;
    const unsigned  type    = s->fields[o->field].type;
    const pb_field* key;
    const pb_field* value;
    pb_item         k;
    pb_item         v;
    unsigned        first = 0u;
    const char*     name  = NULL;
    size_t          nlen  = 0u;
    unsigned        i     = o->item;

    if (i == 0u) {
        *done = CF_TRUE;
        return CF_TRUE;
    }
    if (s->items[i].wire == PB_END) { /* a later one has its key */
        pb_mute(s);
    }
    o->item = s->items[i].next;
    key     = &s->fields[s->types[type].first];
    value   = &key[1];
    (void)memset(&k, 0, sizeof k);
    k.at = s->items[i].at;
    v    = k;
    if (value->kind == PB_ENUM) {
        v.u = (cf_u64)s->types[value->type].normal;
    }
    if (!pb_gather(s, type, i, CF_TRUE)) {
        return CF_FALSE;
    }
    for (i = to_have; i < s->nhaves; ++i) {
        if (s->haves[i].field == s->types[type].first) {
            k = s->items[s->haves[i].first];
        } else {
            first = s->haves[i].first;
            v     = s->items[first];
        }
    }
    if (!pb_key(s, key, &k, &name, &nlen)) {
        return CF_FALSE;
    }
    if (pb_message_kind(value) != CF_FALSE) {
        if (first == 0u) { /* an empty message, where its entry is */
            pb_item* const to = (pb_item*)cfi_schema_room(&s->b, s->items, s->nitems,
                                                          &s->citems, sizeof *to);

            if (to == NULL) {
                return CF_FALSE;
            }
            s->items      = to;
            to[s->nitems] = v;
            first         = s->nitems;
            ++s->nitems;
        }
        return pb_enter(s, value->type, first, CF_FALSE, to_have, to_item, name, nlen);
    }
    s->nhaves = to_have;
    s->nitems = to_item;
    return pb_emit(s, value, &v, name, nlen);
}

/* One step in the container that is open. */
static cf_bool pb_step(pb_scan* s) {
    pb_open* const o    = &s->stack[s->depth];
    cf_bool        done = CF_FALSE;
    cf_bool        ok   = CF_TRUE;

    if (o->state == PB_IN_ARRAY) {
        ok = pb_element(s, o, &done);
    } else if (o->state == PB_IN_MAP) {
        ok = pb_entry(s, o, &done);
    } else if (o->have != o->haves) {
        const int depth = s->depth;

        do { /* as long as none opens another container */
            const pb_have h = s->haves[o->have];

            ++o->have;
            if (h.first != 0u) {
                ok = pb_give(s, &h);
            }
        } while ((ok != CF_FALSE) && (s->depth == depth) && (o->have != o->haves));
    } else {
        s->nhaves = o->to_have;
        s->nitems = o->to_item;
        done      = CF_TRUE;
    }
    if (!ok) {
        return CF_FALSE;
    }
    if (done != CF_FALSE) {
        --s->depth;
        if (!s->b.out->end(s->b.out->ctx)) {
            return cfi_bin_unrecorded(&s->b);
        }
        if ((s->out != NULL) && (s->depth == s->muted)) {
            s->b.out = s->out;
            s->out   = NULL;
        }
    }
    return CF_TRUE;
}

cf_bool cfi_protobuf_decode(const cf_codec* self, const cf_blob* in,
                            const cf_doc_sink* out, cf_error* err) {
    pb_scan s;

    (void)memset(&s, 0, sizeof s);
    cfi_bin_blob(&s.b, in, out, "Protobuf", "<protobuf>", err);
    if (in->p == NULL) {
        s.b.v.base = (const unsigned char*)"";
        s.b.v.p    = s.b.v.base;
        s.b.v.end  = s.b.v.base;
    }
    s.schema = (const cf_codec_schema*)self->data;
    s.depth  = -1;
    s.stack  = (pb_open*)cfi_bin_work(&s.b, (size_t)CF_MAX_DEPTH * sizeof *s.stack);
    s.items  = (pb_item*)cfi_schema_room(&s.b, NULL, 0u, &s.citems, sizeof *s.items);
    if (s.items == NULL) {
        return CF_FALSE;
    }
    if (s.stack == NULL) {
        return pb_fail(&s, 0u, CF_REASON_STORAGE,
                       "a Protobuf message needs work storage of its sink, which lends "
                       "none");
    }
    if (!pb_load(&s)) {
        return CF_FALSE;
    }
    /* The document is one message without its length; of no bytes, one that has
       nothing. Number 0 stays unused. */
    (void)memset(s.items, 0, 2u * sizeof *s.items);
    s.nitems     = 2u;
    s.items[1].u = (cf_u64)cfi_view_left(&s.b.v);
    if (!pb_enter(&s, 0u, 1u, CF_TRUE, 0u, 2u, NULL, 0u)) {
        return CF_FALSE;
    }
    while (s.depth >= 0) {
        if (!pb_step(&s)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

#endif /* CF_WITH_PROTOBUF */
