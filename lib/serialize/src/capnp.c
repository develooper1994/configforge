/*
 * capnp.c - a Cap'n Proto message, read by the compiled schema that the program holds:
 * the CodeGeneratorRequest that `capnp compile -o-` writes (D-266). C89.
 *
 * Both are the same format: segments of 8-byte words, with pointers from the first word
 * of the first segment on. The first part here reads that, over any bytes, and answers
 * with what is wrong with them; the second reads a schema by it, and the last the
 * document.
 *
 * Pointers may meet, and a list may be of elements that have no bytes. All that is
 * walked is counted, and held to the document's size.
 *
 * Every value is placed by the byte it starts at, "<name>, byte <n>", counted from 0;
 * in a packed message, by the byte of what it is unpacked to.
 */

#include "binscan_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "schema_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_CAPNP

/* ------------------------------------------------------------------ *
 * The format
 * ------------------------------------------------------------------ */

/* As the format's own reader has it. */
#define CP_SEGMENTS 512u

/* A message: its bytes, and its table of segments, which begins with their number. */
typedef struct cp_msg {
    const unsigned char* p;
    size_t               n;
    unsigned             segments;
    const size_t*        starts; /* of each segment, and the end of the last; or NULL */
} cp_msg;

typedef struct cp_str {
    const char* p;
    size_t      n;
} cp_str;

/* The bytes of a segment. */
typedef struct cp_seg {
    size_t lo;
    size_t hi;
} cp_seg;

/* A struct where it is: its numbers from `at` on, `bits` of them, and then its
   pointers. An element of a list is one too, of one number or of one pointer. */
typedef struct cp_struct {
    size_t   at;
    cf_u32   bits;
    unsigned ptrs;
    cp_seg   seg;
} cp_struct;

typedef struct cp_list {
    size_t    at; /* where its pointer leads */
    cf_u64    n;
    cf_u32    step;  /* the bits from one element to the next */
    cf_bool   whole; /* its elements are structs, and may be read as such */
    cp_struct first;
} cp_list;

typedef enum cp_kind { CP_NULL = 0, CP_STRUCT, CP_LIST, CP_OTHER } cp_kind;

/* What a pointer leads to: its word, whose low half has no meaning after a far one. */
typedef struct cp_ref {
    cp_kind kind;
    size_t  at;
    cp_seg  seg;
    cf_u32  high;
} cp_ref;

/* `width` bytes, the low one first. They are there. */
static cf_u64 cp_number(const cp_msg* m, size_t at, unsigned width) {
    cf_u64   x = 0u;
    unsigned i = width;

    while (i != 0u) {
        --i;
        x = (x << 8) | (cf_u64)m->p[at + i];
    }
    return x;
}

/* The number that 64 bits are with a sign. */
static cf_i64 cp_signed(cf_u64 bits) {
    return (bits > (cf_u64)CF_I64_MAX) ? (-(cf_i64)(CF_U64_MAX - bits) - 1)
                                       : (cf_i64)bits;
}

static cf_u32 cp_half(const cp_msg* m, size_t at) {
    return (cf_u32)cp_number(m, at, 4u);
}

/* The bytes before the first segment: how many segments, how long each is, and room to
   a whole word. */
static size_t cp_head(unsigned segments) {
    return (((size_t)segments / 2u) + 1u) * 8u;
}

/* The segment numbered `i`, which there is. */
static cp_seg cp_segment(const cp_msg* m, unsigned i) {
    cp_seg   s;
    unsigned k;

    if (m->starts != NULL) {
        s.lo = m->starts[i];
        s.hi = m->starts[i + 1u];
        return s;
    }
    s.lo = cp_head(m->segments);
    for (k = 0u; k < i; ++k) {
        s.lo += (size_t)cp_half(m, 4u + ((size_t)k * 4u)) * 8u;
    }
    s.hi = s.lo + ((size_t)cp_half(m, 4u + ((size_t)i * 4u)) * 8u);
    return s;
}

/* The table of segments, which is the whole of `n` bytes with them. */
static const char* cp_open(cp_msg* m, const unsigned char* p, size_t n, size_t* at) {
    cf_u64   sum = 0u;
    cf_u64   count;
    unsigned i;

    m->p        = p;
    m->n        = n;
    m->segments = 0u;
    m->starts   = NULL;
    *at         = 0u;
    if (n < 8u) {
        return "a message that is not whole";
    }
    count = cp_number(m, 0u, 4u) + 1u;
    if (count > (cf_u64)CP_SEGMENTS) {
        return "a message of more than 512 segments";
    }
    if (cp_head((unsigned)count) > n) {
        return "a message that is not whole";
    }
    for (i = 0u; i < (unsigned)count; ++i) {
        sum += cp_number(m, 4u + ((size_t)i * 4u), 4u);
    }
    sum = (sum * 8u) + (cf_u64)cp_head((unsigned)count);
    if (sum > (cf_u64)n) {
        return "a message that is not whole";
    }
    if (sum < (cf_u64)n) {
        *at = (size_t)sum;
        return "more bytes after the message";
    }
    *at = cp_head((unsigned)count);
    if (cp_half(m, 4u) == 0u) {
        return "a message without a root";
    }
    m->segments = (unsigned)count;
    return NULL;
}

/* The place that the pointer `low`, whose next word is at `from`, says: words after it,
   or before it, in its segment. The end of the segment is a place too. */
static cf_bool cp_place(cp_seg seg, size_t from, cf_u32 low, size_t* to) {
    const cf_u64 by = ((cf_u64)(low >> 2)) * 8u;

    if ((low >> 31) == 0u) {
        if (by > (cf_u64)(seg.hi - from)) {
            return CF_FALSE;
        }
        *to = from + (size_t)by;
    } else {
        const cf_u64 back = ((cf_u64)1 << 33) - by;

        if (back > (cf_u64)(from - seg.lo)) {
            return CF_FALSE;
        }
        *to = from - (size_t)back;
    }
    return CF_TRUE;
}

/* What the pointer at `at`, a word of `seg`, leads to. NULL, or what is wrong. */
static const char* cp_follow(const cp_msg* m, cp_seg seg, size_t at, cp_ref* r) {
    static const char* const outside = "a pointer to no place in it";
    cf_u32                   low     = cp_half(m, at);
    cf_u32                   high    = cp_half(m, at + 4u);
    size_t                   from    = at + 8u;

    (void)memset(r, 0, sizeof *r);
    r->seg = seg;
    if ((low == 0u) && (high == 0u)) {
        return NULL;
    }
    if ((low & 3u) == 2u) {
        /* A far pointer: to a pointer in another segment, or to two of them, the first
           a far one to the thing itself and the second its size. */
        const cf_bool two = ((low & 4u) != 0u) ? CF_TRUE : CF_FALSE;
        const size_t  pad = (size_t)(low >> 3) * 8u;

        if (high >= m->segments) {
            return outside;
        }
        r->seg = cp_segment(m, (unsigned)high);
        if ((pad >= (r->seg.hi - r->seg.lo)) ||
            ((two != CF_FALSE) && ((r->seg.hi - r->seg.lo - pad) < 16u))) {
            return outside;
        }
        from = r->seg.lo + pad;
        low  = cp_half(m, from);
        high = cp_half(m, from + 4u);
        if (two != CF_FALSE) {
            const cf_u32 tag = cp_half(m, from + 8u);

            if (((low & 7u) != 2u) || (high >= m->segments) || ((tag >> 2) != 0u) ||
                (tag > 1u)) {
                return outside;
            }
            r->seg = cp_segment(m, (unsigned)high);
            if (((size_t)(low >> 3) * 8u) > (r->seg.hi - r->seg.lo)) {
                return outside;
            }
            r->kind = (tag == 0u) ? CP_STRUCT : CP_LIST;
            r->high = cp_half(m, from + 12u);
            r->at   = r->seg.lo + ((size_t)(low >> 3) * 8u);
            return NULL;
        }
        from += 8u;
        if ((low & 3u) == 2u) {
            return outside;
        }
        if ((low == 0u) && (high == 0u)) {
            return NULL;
        }
    }
    r->high = high;
    if ((low & 3u) == 3u) {
        r->kind = CP_OTHER;
        return NULL;
    }
    r->kind = ((low & 3u) == 0u) ? CP_STRUCT : CP_LIST;
    return cp_place(r->seg, from, low, &r->at) ? NULL : outside;
}

/* The sizes that a struct's pointer has in its high half. */
static cf_u64 cp_sized(cp_struct* t, cf_u32 high) {
    t->bits = (high & 0xFFFFu) * 64u;
    t->ptrs = (unsigned)(high >> 16);
    return (((cf_u64)(high & 0xFFFFu)) + (cf_u64)t->ptrs) * 8u;
}

static const char* cp_struct_at(const cp_ref* r, cp_struct* t) {
    t->at  = r->at;
    t->seg = r->seg;
    return (cp_sized(t, r->high) <= (cf_u64)(r->seg.hi - r->at))
               ? NULL
               : "a struct that is not whole in it";
}

static const char* cp_list_at(const cp_msg* m, const cp_ref* r, cp_list* l) {
    static const char* const outside = "a list that is not whole in it";
    static const unsigned    width[] = {0u, 1u, 8u, 16u, 32u, 64u, 64u};
    const unsigned           size    = (unsigned)(r->high & 7u);
    const cf_u64             n       = (cf_u64)(r->high >> 3);
    const cf_u64             left    = (cf_u64)(r->seg.hi - r->at);

    (void)memset(l, 0, sizeof *l);
    l->at        = r->at;
    l->first.at  = r->at;
    l->first.seg = r->seg;
    if (size != 7u) {
        l->n          = n;
        l->step       = (cf_u32)width[size];
        l->first.bits = (size == 6u) ? 0u : l->step;
        l->first.ptrs = (size == 6u) ? 1u : 0u;
        return ((((n * (cf_u64)l->step) + 7u) / 8u) <= left) ? NULL : outside;
    }
    /* Structs, whose number and sizes are the word before the first. */
    if ((((n + 1u) * 8u) > left) || ((cp_half(m, r->at) & 3u) != 0u)) {
        return outside;
    }
    l->n     = (cf_u64)(cp_half(m, r->at) >> 2);
    l->step  = (cf_u32)(cp_sized(&l->first, cp_half(m, r->at + 4u)) * 8u);
    l->whole = CF_TRUE;
    l->first.at += 8u;
    return ((l->n * (cf_u64)(l->step / 64u)) <= n)
               ? NULL
               : "a list of more elements than there are words for";
}

/* The element numbered `i`, of whole bytes. */
static cp_struct cp_element(const cp_list* l, cf_u64 i) {
    cp_struct t = l->first;

    t.at += (size_t)((i * (cf_u64)l->step) / 8u);
    return t;
}

/* Where a struct's pointer numbered `i` is. */
static size_t cp_ptr_at(const cp_struct* t, unsigned i) {
    return t->at + (size_t)(t->bits / 8u) + ((size_t)i * 8u);
}

/* The number of `width` bits that is `i` such numbers after the first: 0 when the
   struct has none there, as an older writer's has not. */
static cf_u64 cp_bits(const cp_msg* m, const cp_struct* t, cf_u32 i, unsigned width) {
    const cf_u64 from = (cf_u64)i * (cf_u64)width;

    if ((from + (cf_u64)width) > (cf_u64)t->bits) {
        return 0u;
    }
    if (width == 1u) {
        return ((cf_u64)m->p[t->at + (size_t)(from / 8u)] >> (unsigned)(from % 8u)) &
               1u;
    }
    return cp_number(m, t->at + (size_t)(from / 8u), width / 8u);
}

/* A text: bytes with a zero after them, which its length counts. */
static const char* cp_text_at(const cp_msg* m, const cp_ref* r, cp_str* s) {
    cp_list     l;
    const char* wrong = cp_list_at(m, r, &l);

    s->p = "";
    s->n = 0u;
    if (wrong != NULL) {
        return "a text that is not whole in it";
    }
    if ((l.whole != CF_FALSE) || (l.first.bits != 8u) || (l.n == 0u) ||
        (m->p[l.at + (size_t)l.n - 1u] != 0u)) {
        return "a text without the zero after it";
    }
    s->p = (const char*)&m->p[l.at];
    s->n = (size_t)l.n - 1u;
    return NULL;
}

/* How many of a word's bytes a packed one has: the bits of its tag. */
CF_INLINE size_t cp_tagged(unsigned tag) {
    const size_t bits  = (size_t)tag;
    const size_t twos  = bits - ((bits >> 1) & 0x55u);
    const size_t fours = (twos & 0x33u) + ((twos >> 2) & 0x33u);

    return (fours + (fours >> 4)) & 0x0Fu;
}

/* How many bytes a packed message has unpacked, 0 for one that ends inside a word. Each
   word is a byte that says which of its bytes are not 0, and those; after one of no
   such bytes, how many more there are; after one of eight, how many words follow as
   they are. */
static cf_u64 cp_unpacked(const unsigned char* p, size_t n) {
    cf_u64 to = 0u;
    size_t at = 0u;

    while (at < n) {
        const unsigned tag = (unsigned)p[at];
        size_t         more;

        ++at;
        if (cp_tagged(tag) > (n - at)) {
            return 0u;
        }
        at += cp_tagged(tag);
        to += 8u;
        if ((tag == 0u) || (tag == 0xFFu)) {
            if (at >= n) {
                return 0u;
            }
            more = (size_t)p[at] * 8u;
            ++at;
            if (tag != 0u) {
                if (more > (n - at)) {
                    return 0u;
                }
                at += more;
            }
            to += (cf_u64)more;
        }
    }
    return to;
}

/* The same message unpacked to `out`, which has cp_unpacked's bytes. */
static void cp_unpack(const unsigned char* p, size_t n, unsigned char* out) {
    size_t to = 0u;
    size_t at = 0u;

    while (at < n) {
        const unsigned tag = (unsigned)p[at];
        unsigned       i;

        ++at;
        if (tag == 0xFFu) {
            const size_t more = (size_t)p[at + 8u] * 8u;

            (void)memcpy(&out[to], &p[at], 8u);
            (void)memcpy(&out[to + 8u], &p[at + 9u], more);
            at += 9u + more;
            to += 8u + more;
        } else if (tag == 0u) {
            const size_t more = 8u + ((size_t)p[at] * 8u);

            (void)memset(&out[to], 0, more);
            ++at;
            to += more;
        } else if ((n - at) >= 8u) {
            /* No byte is asked about: each is taken, and kept by its bit. */
            for (i = 0u; i < 8u; ++i) {
                const unsigned is = (tag >> i) & 1u;

                out[to + i] = (unsigned char)((unsigned)p[at] & (0u - is));
                at += (size_t)is;
            }
            to += 8u;
        } else {
            for (i = 0u; i < 8u; ++i) {
                const unsigned is = (tag >> i) & 1u;

                out[to + i] = (is != 0u) ? p[at] : (unsigned char)0;
                at += (size_t)is;
            }
            to += 8u;
        }
    }
}

/* ------------------------------------------------------------------ *
 * The schema: schema.capnp, by the places of its fields
 * ------------------------------------------------------------------ */

/* schema.capnp's Type, by the tag of its union */
typedef enum cp_base {
    CP_VOID = 0,
    CP_BOOL,
    CP_INT8,
    CP_INT16,
    CP_INT32,
    CP_INT64,
    CP_UINT8,
    CP_UINT16,
    CP_UINT32,
    CP_UINT64,
    CP_FLOAT32,
    CP_FLOAT64,
    CP_TEXT,
    CP_DATA,
    CP_OF_LIST,
    CP_ENUM,
    CP_OF_STRUCT,
    CP_INTERFACE,
    CP_ANY,
    CP_GROUP /* of a field, which is not a type there */
} cp_base;

#define CP_BASES 19u

/* Its Node, by the tag of its union */
#define CP_NODE_STRUCT 1u
#define CP_NODE_ENUM 2u

#define CP_NO_TAG 0xFFFFu

typedef struct cp_type {
    cp_base   base;
    unsigned  of;   /* a struct's, a group's and an enum's node */
    cp_struct elem; /* a list's element: its Type */
} cp_type;

typedef struct cp_field {
    cp_str    name;
    cp_type   type;
    cf_u32    at;     /* a number's place, in its own width; a pointer's number */
    unsigned  tag;    /* of a union's member; CP_NO_TAG of another field */
    cf_u64    none;   /* the bits of its default */
    cp_struct unless; /* its default as the schema has it */
} cp_field;

/* A node: a struct, a group, an enum or what no document has. */
typedef struct cp_def {
    cp_str    name; /* without its file */
    cp_str    path; /* with it */
    cf_u64    id;
    unsigned  kind;
    cf_bool   is_group;
    unsigned  words; /* the struct's, as the schema has them */
    unsigned  ptrs;
    unsigned  tags; /* the members of its union, and where the tag is */
    cf_u32    tag_at;
    cp_list   list;   /* its fields, or its enumerants */
    cp_field* fields; /* NULL until they are needed */
} cp_def;

/* The schema, with what is wrong with it and where when something is. */
typedef struct cp_schema {
    cp_msg                  m;
    const char*             wrong;
    size_t                  at;
    cp_list                 nodes;
    const cfi_schema_order* order; /* of the nodes, by their ids; NULL in the check */
    cf_u64                  walked;
} cp_schema;

static cf_bool cp_bad(cp_schema* c, size_t at, const char* wrong) {
    if (c->wrong == NULL) {
        c->wrong = wrong;
        c->at    = at;
    }
    return CF_FALSE;
}

/* The pointer numbered `i` of a struct: CP_NULL when the struct has none. */
static cf_bool cp_get(cp_schema* c, const cp_struct* t, unsigned i, cp_ref* r) {
    const char* wrong = NULL;

    (void)memset(r, 0, sizeof *r);
    if (i < t->ptrs) {
        wrong = cp_follow(&c->m, t->seg, cp_ptr_at(t, i), r);
    }
    return (wrong == NULL) ? CF_TRUE : cp_bad(c, t->at, wrong);
}

static cf_bool cp_get_struct(cp_schema* c, const cp_struct* t, unsigned i,
                             cp_struct* to) {
    const char* wrong = "a struct that is not there";
    cp_ref      r;

    (void)memset(to, 0, sizeof *to);
    if (!cp_get(c, t, i, &r)) {
        return CF_FALSE;
    }
    if (r.kind == CP_STRUCT) {
        wrong = cp_struct_at(&r, to);
    }
    return (wrong == NULL) ? CF_TRUE : cp_bad(c, t->at, wrong);
}

/* A list of structs; none is one of no elements. */
static cf_bool cp_get_list(cp_schema* c, const cp_struct* t, unsigned i, cp_list* l) {
    const char* wrong = NULL;
    cp_ref      r;

    (void)memset(l, 0, sizeof *l);
    if (!cp_get(c, t, i, &r)) {
        return CF_FALSE;
    }
    if (r.kind == CP_LIST) {
        wrong = cp_list_at(&c->m, &r, l);
        if ((wrong == NULL) && (l->whole == CF_FALSE)) {
            wrong = "a list of no structs";
        }
    } else if (r.kind != CP_NULL) {
        wrong = "a list that is not there";
    } else {
        /* none */
    }
    return (wrong == NULL) ? CF_TRUE : cp_bad(c, t->at, wrong);
}

static cf_bool cp_get_name(cp_schema* c, const cp_struct* t, cp_str* s) {
    const char* wrong = "a name that is not there";
    cp_ref      r;

    s->p = "";
    s->n = 0u;
    if (!cp_get(c, t, 0u, &r)) {
        return CF_FALSE;
    }
    if (r.kind == CP_LIST) {
        wrong = cp_text_at(&c->m, &r, s);
    }
    return (wrong == NULL) ? CF_TRUE : cp_bad(c, t->at, wrong);
}

/* The bits that a value of a type has where it is; 0 for one that is a pointer, and for
   nothing. */
static unsigned cp_width(cp_base base) {
    static const unsigned char width[] = {0u,  1u,  8u,  16u, 32u, 64u, 8u,
                                          16u, 32u, 64u, 32u, 64u, 0u,  0u,
                                          0u,  16u, 0u,  0u,  0u,  0u};

    return (unsigned)width[(unsigned)base];
}

/* The node of the id: its number, or past them all. */
static unsigned cp_find(const cp_schema* c, cf_u64 id) {
    cf_u64 lo = 0u;
    cf_u64 hi = c->nodes.n;

    while (lo < hi) {
        const cf_u64            mid = lo + ((hi - lo) / 2u);
        const cfi_schema_order* o   = &c->order[(size_t)mid];

        if (o->number == cp_signed(id)) {
            return o->at;
        }
        if (o->number < cp_signed(id)) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return (unsigned)c->nodes.n;
}

/* The type that the struct `t` is; with its node when the nodes are in order. */
static cf_bool cp_get_type(cp_schema* c, const cp_struct* t, cp_type* type) {
    const cf_u64 base = cp_bits(&c->m, t, 0u, 16u);

    (void)memset(type, 0, sizeof *type);
    if (base >= (cf_u64)CP_BASES) {
        return cp_bad(c, t->at, "a type that this version does not know");
    }
    type->base = (cp_base)base;
    if (type->base == CP_OF_LIST) {
        return cp_get_struct(c, t, 0u, &type->elem);
    }
    if (((type->base == CP_OF_STRUCT) || (type->base == CP_ENUM)) &&
        (c->order != NULL)) {
        type->of = cp_find(c, cp_bits(&c->m, t, 1u, 64u));
        if (type->of >= (unsigned)c->nodes.n) {
            return cp_bad(c, t->at, "a type that is not in it");
        }
    }
    return CF_TRUE;
}

/* A field, from its struct in the schema. */
static cf_bool cp_get_field(cp_schema* c, const cp_struct* t, cp_field* f) {
    const cp_msg* const m    = &c->m;
    const unsigned      kind = (unsigned)cp_bits(m, t, 4u, 16u);
    cp_struct           type;
    unsigned            width;

    (void)memset(f, 0, sizeof *f);
    if (!cp_get_name(c, t, &f->name)) {
        return CF_FALSE;
    }
    f->tag = (unsigned)cp_bits(m, t, 1u, 16u) ^ CP_NO_TAG;
    if (kind == 1u) {
        f->type.base = CP_GROUP;
        if (c->order != NULL) {
            f->type.of = cp_find(c, cp_bits(m, t, 2u, 64u));
            if (f->type.of >= (unsigned)c->nodes.n) {
                return cp_bad(c, t->at, "a group that is not in it");
            }
        }
        return CF_TRUE;
    }
    if (kind != 0u) {
        return cp_bad(c, t->at, "a field of a kind that this version does not know");
    }
    f->at = (cf_u32)cp_bits(m, t, 1u, 32u);
    if (!cp_get_struct(c, t, 2u, &type) || !cp_get_type(c, &type, &f->type) ||
        !cp_get_struct(c, t, 3u, &f->unless)) {
        return CF_FALSE;
    }
    width = cp_width(f->type.base);
    if (width != 0u) {
        /* The default is in the first place of its width after the union's tag. */
        f->none = cp_bits(m, &f->unless, (width < 16u) ? (16u / width) : 1u, width);
    }
    return CF_TRUE;
}

/* A node's names, kind, sizes and list, and nothing of its fields. */
static cf_bool cp_get_node(cp_schema* c, cf_u64 i, cp_def* d) {
    const cp_msg* const m = &c->m;
    const cp_struct     t = cp_element(&c->nodes, i);
    size_t              k;
    size_t              own = 0u; /* where its own name begins, past the file's */

    (void)memset(d, 0, sizeof *d);
    d->id   = cp_bits(m, &t, 0u, 64u);
    d->kind = (unsigned)cp_bits(m, &t, 6u, 16u);
    if (!cp_get_name(c, &t, &d->path)) {
        return CF_FALSE;
    }
    d->name = d->path;
    for (k = 0u; k < d->path.n; ++k) {
        if (d->path.p[k] == ':') {
            own = k + 1u;
        }
    }
    if (own < d->path.n) {
        d->name.p = &d->path.p[own];
        d->name.n = d->path.n - own;
    }
    if (d->kind == CP_NODE_STRUCT) {
        d->words    = (unsigned)cp_bits(m, &t, 7u, 16u);
        d->ptrs     = (unsigned)cp_bits(m, &t, 12u, 16u);
        d->is_group = (cp_bits(m, &t, 224u, 1u) != 0u) ? CF_TRUE : CF_FALSE;
        d->tags     = (unsigned)cp_bits(m, &t, 15u, 16u);
        d->tag_at   = (cf_u32)cp_bits(m, &t, 8u, 32u);
    }
    if ((d->kind == CP_NODE_STRUCT) || (d->kind == CP_NODE_ENUM)) {
        return cp_get_list(c, &t, 3u, &d->list);
    }
    return CF_TRUE;
}

/* `n` bytes more of the schema are looked at: a whole one has each once, so that one
   whose pointers meet is told by the sum. */
static cf_bool cp_get_each(cp_schema* c, size_t at, cf_u64 n) {
    c->walked += n;
    return (c->walked <= (cf_u64)c->m.n)
               ? CF_TRUE
               : cp_bad(c, at, "more in it than it has bytes for");
}

/* The schema's root and its nodes. */
static cf_bool cp_open_schema(cp_schema* c, const cf_codec_schema* schema) {
    static const char* const none =
        "not a compiled schema, which `capnp compile -o-` writes";
    size_t      at = 0u;
    cp_ref      r;
    cp_struct   root;
    const char* wrong;

    (void)memset(c, 0, sizeof *c);
    (void)memset(&root, 0, sizeof root);
    wrong = cp_open(&c->m, (const unsigned char*)schema->bytes, schema->n, &at);
    if (wrong != NULL) {
        return cp_bad(c, 0u, none);
    }
    wrong = cp_follow(&c->m, cp_segment(&c->m, 0u), at, &r);
    if ((wrong == NULL) && (r.kind == CP_STRUCT)) {
        wrong = cp_struct_at(&r, &root);
    } else if (wrong == NULL) {
        wrong = none;
    } else {
        /* the pointer's */
    }
    if (wrong != NULL) {
        return cp_bad(c, at, wrong);
    }
    if (!cp_get_list(c, &root, 0u, &c->nodes)) {
        return CF_FALSE;
    }
    if ((c->nodes.n == 0u) || (c->nodes.step == 0u)) {
        return cp_bad(c, at, none);
    }
    return CF_TRUE;
}

static cf_bool cp_is(const cp_str* s, const char* name) {
    return ((strlen(name) == s->n) && (memcmp(s->p, name, s->n) == 0)) ? CF_TRUE
                                                                       : CF_FALSE;
}

/* Whether a node is the struct that the program names: with its file or without. */
static cf_bool cp_named(const cp_def* d, const char* message) {
    return ((d->kind == CP_NODE_STRUCT) && (d->is_group == CF_FALSE) &&
            (cp_is(&d->name, message) || cp_is(&d->path, message)))
               ? CF_TRUE
               : CF_FALSE;
}

/* A field's name, type and place. */
static cf_bool cp_check_field(cp_schema* c, const cp_def* d, const cp_struct* t) {
    cp_field f;
    cp_type  type;
    int      depth = 0;

    if (!cp_get_field(c, t, &f) || !cp_get_each(c, t->at, (cf_u64)f.name.n)) {
        return CF_FALSE;
    }
    if (!cf_text_is_utf8(f.name.p, f.name.n)) {
        return cp_bad(c, t->at, "a name that is not UTF-8");
    }
    if ((f.tag != CP_NO_TAG) && (f.tag >= d->tags)) {
        return cp_bad(c, t->at, "a member of a union that is not there");
    }
    type = f.type;
    while (type.base == CP_OF_LIST) {
        const cp_struct elem = type.elem;

        ++depth;
        if (depth >= CF_MAX_DEPTH) {
            return cp_bad(c, t->at, "a list nested deeper than CF_MAX_DEPTH");
        }
        if (!cp_get_each(c, elem.at, 8u) || !cp_get_type(c, &elem, &type)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* Every part of the schema that a document may be read by. `found` is how many structs
   have the name. */
static cf_bool cp_check(cp_schema* c, const cf_codec_schema* schema, unsigned* found) {
    cf_u64 i;

    *found = 0u;
    if (!cp_open_schema(c, schema) || !cp_get_each(c, c->nodes.at, c->nodes.n * 8u)) {
        return CF_FALSE;
    }
    for (i = 0u; i < c->nodes.n; ++i) {
        cp_def d;
        cf_u64 k;

        if (!cp_get_node(c, i, &d) ||
            !cp_get_each(c, d.list.at, (d.list.n * 8u) + (cf_u64)d.path.n)) {
            return CF_FALSE;
        }
        for (k = 0u; k < d.list.n; ++k) {
            const cp_struct t = cp_element(&d.list, k);
            cp_str          name;

            if (d.kind == CP_NODE_STRUCT) {
                if (!cp_check_field(c, &d, &t)) {
                    return CF_FALSE;
                }
                continue;
            }
            if (!cp_get_name(c, &t, &name) || !cp_get_each(c, t.at, (cf_u64)name.n)) {
                return CF_FALSE;
            }
            if (!cf_text_is_utf8(name.p, name.n)) {
                return cp_bad(c, t.at, "a name that is not UTF-8");
            }
        }
        *found += cp_named(&d, schema->message) ? 1u : 0u;
    }
    return CF_TRUE;
}

cf_bool cfi_capnp_check(const cf_codec_schema* schema, cf_error* err) {
    unsigned  found = 0u;
    cp_schema c;

    if (!cp_check(&c, schema, &found)) {
        return cfi_schema_bad(schema, (const unsigned char*)schema->bytes + c.at,
                              CF_REASON_STRUCTURE, c.wrong, err);
    }
    if (found != 1u) {
        (void)cf_error_set(err, CF_E_DEFINITION, NULL, schema->name,
                           (found == 0u) ? "schema '%s': it has no struct '%s'"
                                         : "schema '%s': it has more than one struct "
                                           "'%s'; name it with its file",
                           schema->name, schema->message);
        cf_error_place(err, CF_REASON_STRUCTURE, 0, 0);
        return CF_FALSE;
    }
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * The document
 * ------------------------------------------------------------------ */

/* What is open: a struct, a group of one, or a list. */
typedef struct cp_frame {
    const cp_msg* m;  /* the message that it is in: the schema's for a default */
    unsigned      of; /* a struct's and a group's node */
    cf_bool       is_list;
    cf_bool       told; /* the sink has been told of it */
    cp_str        name;
    cp_struct     is;
    unsigned      tag; /* of its union */
    cp_list       list;
    cp_type       type; /* of an element */
    cf_u64        next; /* the field, or the element, that is next */
    cf_u64        n;    /* how many there are */
    cfi_row_next  row;
} cp_frame;

typedef struct cp_scan {
    cfi_bin                b;
    cp_msg                 doc;
    const cp_msg*          m;     /* the message that is read from: `doc` or `c.m` */
    size_t                 shown; /* where in `doc` what is read from `c.m` stands */
    cp_schema              c;
    const cf_codec_schema* schema;
    cp_def*                defs;
    cp_frame*              stack;
    int                    depth;
    int                    told; /* how many of what is open the sink knows of */
    cf_u64                 walked;
} cp_scan;

/* The place of the document that `at`, a place of the message read from, is told by. */
static size_t cp_where(const cp_scan* s, const cp_msg* m, size_t at) {
    return (m == &s->doc) ? at : s->shown;
}

static cf_bool cp_wrong(cp_scan* s, size_t at, const char* wrong) {
    return cfi_bin_fail(&s->b, cp_where(s, s->m, at), CF_REASON_STRUCTURE, wrong);
}

/* The schema does not say what it has to: the program's fault, not the document's. */
static cf_bool cp_senseless(cp_scan* s) {
    return cfi_schema_bad(s->schema, (const unsigned char*)s->schema->bytes + s->c.at,
                          CF_REASON_STRUCTURE, s->c.wrong, s->b.err);
}

/* `n` bytes more are walked. What one pointer leads to is walked once: 64 times the
   document's bytes, and 1 MiB. */
static cf_bool cp_walk(cp_scan* s, size_t at, cf_u64 n) {
    const cf_u64 most = ((cf_u64)s->doc.n * 64u) + ((cf_u64)1 << 20);

    s->walked += n;
    return (s->walked <= most)
               ? CF_TRUE
               : cfi_bin_fail_u(&s->b, cp_where(s, s->m, at), CF_REASON_BUDGET,
                                "parts that pointers share, to more bytes than", most);
}

/* The sink is told of all that is open: a group's table is there when something in it
   is. */
static cf_bool cp_tell(cp_scan* s) {
    const cf_doc_sink* const out = s->b.out;

    while (s->told <= s->depth) {
        cp_frame* const o = &s->stack[s->told];

        if (!((o->is_list != CF_FALSE)
                  ? out->begin_array(out->ctx, o->name.p, o->name.n)
                  : out->begin_table(out->ctx, o->name.p, o->name.n))) {
            return cfi_bin_refused(&s->b, cp_where(s, o->m, o->is.at), o->name.p,
                                   o->name.n);
        }
        o->told = CF_TRUE;
        ++s->told;
    }
    return CF_TRUE;
}

static cp_frame* cp_push(cp_scan* s, size_t at, const cp_str* name) {
    cp_frame* o;

    if ((s->depth + 1) >= CF_MAX_DEPTH) {
        (void)cfi_bin_deep(&s->b, cp_where(s, s->m, at));
        return NULL;
    }
    ++s->depth;
    o = &s->stack[s->depth];
    (void)memset(o, 0, sizeof *o);
    o->m     = s->m;
    o->name  = *name;
    o->is.at = at;
    return o;
}

/* The fields of a struct or a group. */
static cf_bool cp_ready(cp_scan* s, cp_def* d) {
    cf_u64 i;

    if (d->fields != NULL) {
        return CF_TRUE;
    }
    if (d->kind != CP_NODE_STRUCT) {
        (void)cp_bad(&s->c, d->list.at, "a struct's type that is no struct");
        return cp_senseless(s);
    }
    d->fields =
        (cp_field*)cfi_schema_again(&s->b, (unsigned)d->list.n + 1u, sizeof *d->fields);
    if (d->fields == NULL) {
        return CF_FALSE;
    }
    for (i = 0u; i < d->list.n; ++i) {
        const cp_struct t = cp_element(&d->list, i);

        if (!cp_get_field(&s->c, &t, &d->fields[(size_t)i])) {
            d->fields = NULL;
            return cp_senseless(s);
        }
    }
    return CF_TRUE;
}

/* A struct that has more than its schema says: whether any of it is not 0, and so a
   field of a later schema. */
static cf_bool cp_later(const cp_scan* s, const cp_struct* t, const cp_def* d) {
    const cf_u32 words = t->bits / 64u;
    cf_u32       i;

    for (i = (cf_u32)d->words; i < words; ++i) {
        if (cp_bits(s->m, t, i, 64u) != 0u) {
            return CF_TRUE;
        }
    }
    for (i = (cf_u32)d->ptrs; i < (cf_u32)t->ptrs; ++i) {
        if (cp_number(s->m, cp_ptr_at(t, (unsigned)i), 8u) != 0u) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* The struct `t`, or the group of it, of the node `of`. */
static cf_bool cp_enter(cp_scan* s, const cp_struct* t, unsigned of,
                        const cp_str* name) {
    cp_def* const d = &s->defs[of];
    cp_frame*     o;

    if (!cp_ready(s, d) || !cp_walk(s, t->at, 8u + d->list.n)) {
        return CF_FALSE;
    }
    if ((s->schema->unknown != CF_SCHEMA_UNKNOWN_SKIP) && (d->is_group == CF_FALSE) &&
        cp_later(s, t, d)) {
        (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                           "%s, byte %zu: a field that the struct '%S' does not have, "
                           "past its last",
                           s->b.name, t->at, d->name.p, d->name.n);
        cf_error_place_at(s->b.err, CF_REASON_STRUCTURE, 0, 0, t->at);
        return CF_FALSE;
    }
    o = cp_push(s, t->at, name);
    if (o == NULL) {
        return CF_FALSE;
    }
    o->of  = of;
    o->is  = *t;
    o->n   = d->list.n;
    o->tag = (d->tags != 0u) ? (unsigned)cp_bits(s->m, t, d->tag_at, 16u) : 0u;
    if ((o->tag >= d->tags) && (o->tag != 0u) &&
        (s->schema->unknown != CF_SCHEMA_UNKNOWN_SKIP)) {
        return cfi_bin_fail_u(&s->b, t->at, CF_REASON_STRUCTURE,
                              "a union of a member that the schema does not have, "
                              "number",
                              (cf_u64)o->tag);
    }
    return (d->is_group != CF_FALSE) ? CF_TRUE : cp_tell(s);
}

static cf_bool cp_emit(cp_scan* s, size_t at, const cp_str* name, const cf_value* v) {
    return (cp_tell(s) &&
            cfi_bin_emit(&s->b, cp_where(s, s->m, at), name->p, name->n, v, CF_FALSE))
               ? CF_TRUE
               : CF_FALSE;
}

/* The name of an enum's value, "" when it has none. */
static cf_bool cp_symbol(cp_scan* s, unsigned of, cf_u64 bits, cp_str* name) {
    const cp_def* const d = &s->defs[of];

    name->p = "";
    name->n = 0u;
    if (d->kind != CP_NODE_ENUM) {
        (void)cp_bad(&s->c, d->list.at, "an enum's type that is no enum");
        return cp_senseless(s);
    }
    if (bits < d->list.n) {
        const cp_struct t = cp_element(&d->list, bits);

        if (!cp_get_name(&s->c, &t, name)) {
            return cp_senseless(s);
        }
    }
    return CF_TRUE;
}

/* A value that is no pointer, of the bits that it has after its default. */
static cf_bool cp_scalar(cp_scan* s, size_t at, const cp_type* type, cf_u64 bits,
                         const cp_str* name) {
    const unsigned width = cp_width(type->base);
    cp_str         symbol;
    cf_value       v;

    symbol.p = "";
    symbol.n = 0u;
    if ((type->base == CP_FLOAT32) || (type->base == CP_FLOAT64)) {
#if CF_WITH_REAL
        const double d = (width == 32u) ? cf_f64_from_f32_bits((cf_u32)bits)
                                        : cf_f64_from_bits(bits);

        return (cp_tell(s) &&
                cfi_bin_real(&s->b, cp_where(s, s->m, at), d, name->p, name->n))
                   ? CF_TRUE
                   : CF_FALSE;
#else
        return cfi_bin_fail(&s->b, at, CF_REASON_UNSUPPORTED,
                            "this build has no floating point support");
#endif
    }
    if ((type->base == CP_ENUM) && !cp_symbol(s, type->of, bits, &symbol)) {
        return CF_FALSE;
    }
    if (type->base == CP_VOID) {
        cf_value_null(&v);
    } else if (type->base == CP_BOOL) {
        cf_value_bool(&v, (bits != 0u) ? CF_TRUE : CF_FALSE);
    } else if (symbol.n != 0u) {
        if (!cp_walk(s, at, (cf_u64)symbol.n)) {
            return CF_FALSE;
        }
        cf_value_text(&v, symbol.p, symbol.n);
    } else if ((type->base == CP_UINT64) && (bits > (cf_u64)CF_I64_MAX)) {
        return cfi_bin_fail_u(&s->b, cp_where(s, s->m, at), CF_REASON_NUMBER_RANGE,
                              "a number past 63 bits,", bits);
    } else {
        const unsigned top  = width - 1u;
        const cf_u64   sign = (cf_u64)1u << top;
        const cf_bool  less = ((type->base >= CP_INT8) && (type->base <= CP_INT64) &&
                               ((bits & sign) != 0u))
                                  ? CF_TRUE
                                  : CF_FALSE;

        cf_value_int(&v, (less != CF_FALSE) ? cp_signed(bits | ~(sign - 1u))
                                            : (cf_i64)bits);
    }
    return cp_emit(s, at, name, &v);
}

static cf_bool cp_text(cp_scan* s, size_t at, const cp_ref* r, const cp_str* name) {
    const char* wrong = NULL;
    cp_str      t;
    cf_value    v;

    t.p = "";
    t.n = 0u;
    if (r->kind != CP_NULL) {
        wrong = cp_text_at(s->m, r, &t);
    }
    if (wrong != NULL) {
        return cp_wrong(s, at, wrong);
    }
    if (!cp_walk(s, at, (cf_u64)t.n)) {
        return CF_FALSE;
    }
    if (!cf_text_is_utf8(t.p, t.n)) {
        return cfi_bin_fail(&s->b, cp_where(s, s->m, at), CF_REASON_UTF8,
                            "a text that is not UTF-8");
    }
    cf_value_text(&v, t.p, t.n);
    return cp_emit(s, at, name, &v);
}

/* Whether a list's elements may be read as a type's: a list of structs as the first
   field of each, and the other way round, as a schema may come to have it. */
static cf_bool cp_reads(const cp_list* l, cp_base elem) {
    const unsigned width = cp_width(elem);

    if (elem == CP_VOID) {
        return CF_TRUE;
    }
    if (elem == CP_OF_STRUCT) {
        return ((l->whole != CF_FALSE) || (l->first.bits != 1u)) ? CF_TRUE : CF_FALSE;
    }
    if (elem == CP_BOOL) {
        return ((l->whole == CF_FALSE) && (l->first.bits == 1u)) ? CF_TRUE : CF_FALSE;
    }
    return ((width != 0u) ? (l->first.bits >= (cf_u32)width) : (l->first.ptrs != 0u))
               ? CF_TRUE
               : CF_FALSE;
}

static cf_bool cp_enter_list(cp_scan* s, size_t at, const cp_type* type,
                             const cp_ref* r, const cp_str* name) {
    const char* wrong = NULL;
    cp_list     l;
    cp_type     elem;
    cp_frame*   o;
    cf_u64      cost;

    (void)memset(&l, 0, sizeof l);
    if (!cp_get_type(&s->c, &type->elem, &elem)) {
        return cp_senseless(s);
    }
    if (r->kind != CP_NULL) {
        wrong = cp_list_at(s->m, r, &l);
        if ((wrong == NULL) && !cp_reads(&l, elem.base)) {
            wrong = "a list of other elements than the schema's";
        }
    }
    if (wrong != NULL) {
        return cp_wrong(s, at, wrong);
    }
    /* A value is more work than its bytes; eight that share one are as much as one. */
    cost = ((l.n * (cf_u64)l.step) / 8u) + (l.n * ((elem.base == CP_BOOL) ? 4u : 16u));
    if (!cp_walk(s, l.at, 8u + cost)) {
        return CF_FALSE;
    }
    o = cp_push(s, at, name);
    if (o == NULL) {
        return CF_FALSE;
    }
    o->is_list = CF_TRUE;
    o->list    = l;
    o->type    = elem;
    o->n       = l.n;
    if ((elem.base >= CP_INT8) && (elem.base <= CP_FLOAT64) && (s->m == &s->doc)) {
        o->row = CFI_ROW_NEXT;
    }
    return cp_tell(s);
}

/* What the pointer at `at` of the document leads to; `said` when a null one is a value,
   which is then the type's empty one. */
static cf_bool cp_pointer(cp_scan* s, const cp_type* type, const cp_ref* r, size_t at,
                          const cp_str* name) {
    const char* wrong = NULL;
    cp_struct   t;

    if ((type->base == CP_DATA) || (type->base == CP_ANY) ||
        (type->base == CP_INTERFACE)) {
        return cfi_bin_fail(&s->b, at, CF_REASON_UNSUPPORTED,
                            (type->base == CP_DATA)
                                ? "bytes, which a configuration has no type for"
                                : "a pointer to what the schema does not say");
    }
    if ((r->kind != CP_NULL) &&
        (r->kind != ((type->base == CP_OF_STRUCT) ? CP_STRUCT : CP_LIST))) {
        return cp_wrong(s, at, "a pointer to another kind of thing than the schema's");
    }
    if (type->base == CP_TEXT) {
        return cp_text(s, at, r, name);
    }
    if (type->base == CP_OF_LIST) {
        return cp_enter_list(s, at, type, r, name);
    }
    (void)memset(&t, 0, sizeof t);
    t.at = at;
    if (r->kind != CP_NULL) {
        wrong = cp_struct_at(r, &t);
    }
    if (wrong != NULL) {
        return cp_wrong(s, at, wrong);
    }
    return (cp_walk(s, t.at, ((cf_u64)t.bits / 8u) + ((cf_u64)t.ptrs * 8u)) &&
            cp_enter(s, &t, type->of, name))
               ? CF_TRUE
               : CF_FALSE;
}

/* The next field of the struct `t` that is open. */
static cf_bool cp_member(cp_scan* s, const cp_struct* t, unsigned tag,
                         const cp_field* f) {
    const unsigned width = cp_width(f->type.base);
    /* The member that a union's tag names is a value whatever it has; the first, whose
       tag is 0, when it has something, since 0 is what an unwritten tag has. */
    const cf_bool said  = ((f->tag != CP_NO_TAG) && (tag != 0u)) ? CF_TRUE : CF_FALSE;
    const char*   wrong = NULL;
    size_t        at    = t->at;
    cf_u64        bits;
    cp_ref        r;

    if ((f->tag != CP_NO_TAG) && (f->tag != tag)) {
        return CF_TRUE;
    }
    if (!cp_walk(s, at, (cf_u64)f->name.n)) {
        return CF_FALSE;
    }
    if (f->type.base == CP_GROUP) {
        const cp_struct is = *t;

        return (cp_enter(s, &is, f->type.of, &f->name) &&
                ((said == CF_FALSE) || cp_tell(s)))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    if ((width != 0u) || (f->type.base == CP_VOID)) {
        const cf_u64 cost = (width == 1u) ? 4u : 16u;

        bits = (width != 0u) ? cp_bits(s->m, t, f->at, width) : 0u;
        if (((cf_u64)f->at * (cf_u64)width) < (cf_u64)t->bits) {
            at += ((size_t)f->at * width) / 8u;
        }
        if ((bits == 0u) && (said == CF_FALSE)) {
            return CF_TRUE;
        }
        /* As in a list, a value is more work than its bytes, or than a short name. */
        return ((((cf_u64)f->name.n >= cost) ||
                 cp_walk(s, at, cost - (cf_u64)f->name.n)) &&
                cp_scalar(s, at, &f->type, bits ^ f->none, &f->name))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    (void)memset(&r, 0, sizeof r);
    if (f->at < (cf_u32)t->ptrs) {
        at    = cp_ptr_at(t, (unsigned)f->at);
        wrong = cp_follow(s->m, t->seg, at, &r);
    }
    if (wrong != NULL) {
        return cp_wrong(s, at, wrong);
    }
    if (r.kind == CP_NULL) {
        if (said == CF_FALSE) {
            return CF_TRUE;
        }
        /* The value of a null one is the field's default, which the schema has. */
        if ((f->type.base == CP_TEXT) || (f->type.base == CP_OF_LIST) ||
            (f->type.base == CP_OF_STRUCT)) {
            if (!cp_get(&s->c, &f->unless, 0u, &r)) {
                return cp_senseless(s);
            }
            s->shown = cp_where(s, s->m, at);
            s->m     = &s->c.m;
        }
    }
    return cp_pointer(s, &f->type, &r, at, &f->name);
}

/* The numbers of a list from the next one on, in one loop; cp_item reads the one that
   it stops at. */
static CF_NOINLINE cf_bool cp_row(cp_scan* s, cp_frame* o) {
    const cp_base   base = o->type.base;
    const cp_struct t    = cp_element(&o->list, o->next);
    cfi_row         r;
    cf_bool         ok;

    r.p     = &s->m->p[t.at];
    r.at    = t.at;
    r.step  = (size_t)(o->list.step / 8u);
    r.left  = o->n - o->next;
    r.width = cp_width(base) / 8u;
    r.big   = CF_FALSE;
    r.of    = CFI_ROW_UNSIGNED;
    if ((base == CP_FLOAT32) || (base == CP_FLOAT64)) {
        r.of = CFI_ROW_REAL;
    } else if ((base >= CP_INT8) && (base <= CP_INT64)) {
        r.of = CFI_ROW_SIGNED;
    } else {
        /* as it is */
    }
    ok      = cfi_bin_row(&s->b, &r);
    o->next = o->n - r.left;
    return ok;
}

/* The next element of the list that is open. */
static cf_bool cp_item(cp_scan* s, const cp_frame* o, cf_u64 i) {
    const cp_type type  = o->type;
    const cp_str  none  = {NULL, 0u};
    const char*   wrong = NULL;
    cp_struct     t     = cp_element(&o->list, i);
    size_t        at    = t.at;
    cp_ref        r;

    if (type.base == CP_OF_STRUCT) {
        return cp_enter(s, &t, type.of, &none);
    }
    if (type.base == CP_BOOL) {
        t.bits = 8u;
        return cp_scalar(s, at, &type, cp_bits(s->m, &t, (cf_u32)(i % 8u), 1u), &none);
    }
    if ((type.base == CP_VOID) || (cp_width(type.base) != 0u)) {
        return cp_scalar(
            s, at, &type,
            (type.base == CP_VOID) ? 0u : cp_bits(s->m, &t, 0u, cp_width(type.base)),
            &none);
    }
    at    = cp_ptr_at(&t, 0u);
    wrong = cp_follow(s->m, t.seg, at, &r);
    return (wrong == NULL) ? cp_pointer(s, &type, &r, at, &none)
                           : cp_wrong(s, at, wrong);
}

/* One step in what is open: to the next value, or to the end. */
static cf_bool cp_step(cp_scan* s) {
    cp_frame* const o     = &s->stack[s->depth];
    const int       depth = s->depth;
    cf_bool         good  = CF_TRUE;

    s->m = o->m;
    if (o->next == o->n) {
        const cf_bool told = o->told;

        --s->depth;
        if (told == CF_FALSE) {
            return CF_TRUE;
        }
        --s->told;
        return s->b.out->end(s->b.out->ctx) ? CF_TRUE : cfi_bin_unrecorded(&s->b);
    }
    if (o->is_list != CF_FALSE) {
        if (o->row != CFI_ROW_NONE) {
            if (o->row == CFI_ROW_NEXT) {
                o->row = CFI_ROW_ALONE;
                return cp_row(s, o);
            }
            o->row = CFI_ROW_NEXT;
        }
        ++o->next;
        return cp_item(s, o, o->next - 1u);
    }
    while ((good != CF_FALSE) && (o->next < o->n) && (s->depth == depth)) {
        const cp_field* const f = &s->defs[o->of].fields[(size_t)o->next];

        ++o->next;
        s->m = o->m; /* a default was read from the schema's */
        good = cp_member(s, &o->is, o->tag, f);
    }
    return good;
}

/* The schema's nodes, in the order of their ids, and which of them the document is. */
static cf_bool cp_load(cp_scan* s, unsigned* which) {
    cp_schema* const  c = &s->c;
    cfi_schema_order* order;
    unsigned          n;
    unsigned          i;

    *which = 0u;
    if (!cp_open_schema(c, s->schema)) {
        return cp_senseless(s);
    }
    n       = (unsigned)c->nodes.n;
    s->defs = (cp_def*)cfi_schema_again(&s->b, n, sizeof *s->defs);
    if (s->defs == NULL) {
        return CF_FALSE;
    }
    order = (cfi_schema_order*)cfi_schema_again(&s->b, n, 2u * sizeof *order);
    if (order == NULL) {
        return CF_FALSE;
    }
    for (i = 0u; i < n; ++i) {
        cp_def* const d = &s->defs[i];

        if (!cp_get_node(c, (cf_u64)i, d)) {
            return cp_senseless(s);
        }
        order[i].number = cp_signed(d->id);
        order[i].at     = i;
        if (cp_named(d, s->schema->message) != CF_FALSE) {
            *which = i;
        }
    }
    c->order = cfi_schema_merge(order, n);
    return CF_TRUE;
}

/* The document's bytes: as they are, or unpacked in the work storage. */
static cf_bool cp_bytes(cp_scan* s, const cf_blob* in, const unsigned char** p,
                        size_t* n) {
    const cf_u64   most = ((cf_u64)in->n * 64u) + ((cf_u64)1 << 20);
    unsigned char* out;
    cf_u64         size;

    *p = (const unsigned char*)in->p;
    *n = in->n;
    if (s->schema->kind != CF_SCHEMA_CAPNP_PACKED) {
        return CF_TRUE;
    }
    size = cp_unpacked(*p, *n);
    if (size == 0u) {
        return cfi_bin_fail(&s->b, *n, CF_REASON_TRUNCATED,
                            "the document ends inside a packed word");
    }
    if (size > most) {
        return cfi_bin_fail_u(&s->b, 0u, CF_REASON_BUDGET,
                              "a packed message of more bytes than", most);
    }
    out = (unsigned char*)cfi_schema_again(&s->b, (unsigned)(size / 8u), 8u);
    if (out == NULL) {
        return CF_FALSE;
    }
    cp_unpack(*p, *n, out);
    *p = out;
    *n = (size_t)size;
    return CF_TRUE;
}

/* Where each segment begins, for a message with a pointer from one to another: a
   list of those would add the table up for each. */
static cf_bool cp_starts(cp_scan* s) {
    const unsigned count  = s->doc.segments;
    size_t*        starts = NULL;

    if (count > 1u) {
        size_t   at = cp_head(count);
        unsigned i;

        starts = (size_t*)cfi_schema_again(&s->b, count + 1u, sizeof *starts);
        if (starts == NULL) {
            return CF_FALSE;
        }
        for (i = 0u; i < count; ++i) {
            starts[i] = at;
            at += (size_t)cp_half(&s->doc, 4u + ((size_t)i * 4u)) * 8u;
        }
        starts[count] = at;
    }
    s->doc.starts = starts;
    return CF_TRUE;
}

cf_bool cfi_capnp_decode(const cf_codec* self, const cf_blob* in,
                         const cf_doc_sink* out, cf_error* err) {
    static const cp_str  none  = {NULL, 0u};
    const unsigned char* p     = NULL;
    const char*          wrong = NULL;
    size_t               n     = 0u;
    size_t               at    = 0u;
    unsigned             which = 0u;
    cp_type              type;
    cp_ref               r;
    cp_scan              s;

    (void)memset(&s, 0, sizeof s);
    cfi_bin_blob(&s.b, in, out, "Cap'n Proto", "<capnp>", err);
    s.schema = (const cf_codec_schema*)self->data;
    s.depth  = -1;
    if ((in->p == NULL) || (in->n == 0u)) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, s.b.name,
                           "%s: the document is empty", s.b.name);
        cf_error_place_at(err, CF_REASON_EMPTY, 0, 0, 0);
        return CF_FALSE;
    }
    s.stack =
        (cp_frame*)cfi_schema_again(&s.b, (unsigned)CF_MAX_DEPTH, sizeof *s.stack);
    if ((s.stack == NULL) || !cp_load(&s, &which) || !cp_bytes(&s, in, &p, &n)) {
        return CF_FALSE;
    }
    s.m   = &s.doc;
    wrong = cp_open(&s.doc, p, n, &at);
    if (wrong != NULL) {
        return cfi_bin_fail(
            &s.b, at, (at == 0u) ? CF_REASON_TRUNCATED : CF_REASON_STRUCTURE, wrong);
    }
    if (!cp_starts(&s)) {
        return CF_FALSE;
    }
    wrong = cp_follow(&s.doc, cp_segment(&s.doc, 0u), at, &r);
    if (wrong != NULL) {
        return cp_wrong(&s, at, wrong);
    }
    (void)memset(&type, 0, sizeof type);
    type.base = CP_OF_STRUCT;
    type.of   = which;
    if (!cp_pointer(&s, &type, &r, at, &none)) {
        return CF_FALSE;
    }
    while (s.depth >= 0) {
        if (!cp_step(&s)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

#endif /* CF_WITH_CAPNP */
