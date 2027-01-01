/*
 * flatbuffers.c - a FlatBuffers buffer, read by the binary schema that the program
 * holds: what `flatc --binary --schema` writes (D-265). C89.
 *
 * Both are the same format: tables that say where their fields are, found by offsets
 * from the root on. The first half here reads that, over any bytes, and answers with
 * what is wrong with them; the second reads a schema by it, and the last the document.
 *
 * Offsets may meet. A document in which many of them do is small and what it says is
 * not, so that all that is walked is counted, and held to the document's size.
 *
 * Every value is placed by the byte it starts at, "<name>, byte <n>", counted from 0.
 */

#include "binscan_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "schema_internal.h"
#include "window_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_FLATBUFFERS

/* ------------------------------------------------------------------ *
 * The format
 * ------------------------------------------------------------------ */

typedef struct fb_bytes {
    const unsigned char* p;
    size_t               n;
} fb_bytes;

typedef struct fb_str {
    const char* p;
    size_t      n;
} fb_str;

/* A table: where it is and where its list of fields is, which the two bytes at each
   place of are a field's distance from the table, or 0. */
typedef struct fb_table {
    size_t   at;
    size_t   list;
    unsigned fields; /* how many the list has */
    unsigned size;
} fb_table;

/* `width` bytes, the low one first. They are there. */
static cf_u64 fb_number(const fb_bytes* b, size_t at, unsigned width) {
    cf_u64   x = 0u;
    unsigned i = width;

    while (i != 0u) {
        --i;
        x = (x << 8) | (cf_u64)b->p[at + i];
    }
    return x;
}

static cf_bool fb_fits(const fb_bytes* b, size_t at, cf_u64 n) {
    return ((at <= b->n) && (n <= (cf_u64)(b->n - at))) ? CF_TRUE : CF_FALSE;
}

/* What the offset at `at` leads to. The four bytes there are there. NULL, or what is
   wrong. */
static const char* fb_follow(const fb_bytes* b, size_t at, size_t* to) {
    const cf_u64 by = fb_number(b, at, 4u);

    *to = 0u;
    if ((by == 0u) || (by >= (cf_u64)(b->n - at))) {
        return "an offset to no place in it";
    }
    *to = at + (size_t)by;
    return NULL;
}

static const char* fb_table_at(const fb_bytes* b, size_t at, fb_table* t) {
    static const char* const outside = "a table that is not whole in it";
    cf_u64                   back;
    size_t                   list;
    unsigned                 bytes;

    (void)memset(t, 0, sizeof *t);
    if (!fb_fits(b, at, 4u)) {
        return outside;
    }
    /* The list is before the table, or after it when the number is negative. */
    back = fb_number(b, at, 4u);
    if (back <= (cf_u64)0x7FFFFFFFu) {
        if (back > (cf_u64)at) {
            return outside;
        }
        list = at - (size_t)back;
    } else {
        back = ((cf_u64)1u << 32) - back;
        if (back >= (cf_u64)(b->n - at)) {
            return outside;
        }
        list = at + (size_t)back;
    }
    if (!fb_fits(b, list, 4u)) {
        return outside;
    }
    bytes   = (unsigned)fb_number(b, list, 2u);
    t->size = (unsigned)fb_number(b, list + 2u, 2u);
    if ((bytes < 4u) || ((bytes % 2u) != 0u) || (t->size < 4u) ||
        !fb_fits(b, list, (cf_u64)bytes) || !fb_fits(b, at, (cf_u64)t->size)) {
        return outside;
    }
    t->at     = at;
    t->list   = list;
    t->fields = (bytes - 4u) / 2u;
    return NULL;
}

/* Where the field numbered `id`, of `width` bytes, is: 0 when the table has none. */
static const char* fb_field_at(const fb_bytes* b, const fb_table* t, unsigned id,
                               cf_u64 width, size_t* at) {
    unsigned by = 0u;

    *at = 0u;
    if (id < t->fields) {
        by = (unsigned)fb_number(b, t->list + 4u + ((size_t)id * 2u), 2u);
    }
    if (by == 0u) {
        return NULL;
    }
    if ((by < 4u) || (by > t->size) || (width > (cf_u64)(t->size - by))) {
        return "a field that is not in its table";
    }
    *at = t->at + by;
    return NULL;
}

/* A vector of elements of `width` bytes: how many, and where the first is. */
static const char* fb_vector_at(const fb_bytes* b, size_t at, cf_u64 width, cf_u64* n,
                                size_t* first) {
    *n     = 0u;
    *first = 0u;
    if (!fb_fits(b, at, 4u)) {
        return "a vector that is not whole in it";
    }
    *n     = fb_number(b, at, 4u);
    *first = at + 4u;
    return ((width != 0u) && (*n <= ((cf_u64)(b->n - *first) / width)))
               ? NULL
               : "a vector of more elements than there are bytes for";
}

/* A string, which has a zero after it that its length does not count. */
static const char* fb_text_at(const fb_bytes* b, size_t at, fb_str* s) {
    cf_u64      n     = 0u;
    size_t      first = 0u;
    const char* wrong = fb_vector_at(b, at, 1u, &n, &first);

    s->p = "";
    s->n = 0u;
    if (wrong != NULL) {
        return "a string that is not whole in it";
    }
    if (!fb_fits(b, first, n + 1u) || (b->p[first + (size_t)n] != 0u)) {
        return "a string without the zero after it";
    }
    s->p = (const char*)&b->p[first];
    s->n = (size_t)n;
    return NULL;
}

/* ------------------------------------------------------------------ *
 * The schema: reflection.fbs, by the numbers of its fields
 * ------------------------------------------------------------------ */

/* reflection.BaseType */
typedef enum fb_base {
    FB_NONE = 0,
    FB_UTYPE,
    FB_BOOL,
    FB_BYTE,
    FB_UBYTE,
    FB_SHORT,
    FB_USHORT,
    FB_INT,
    FB_UINT,
    FB_LONG,
    FB_ULONG,
    FB_FLOAT,
    FB_DOUBLE,
    FB_STRING,
    FB_VECTOR,
    FB_OBJECT,
    FB_UNION,
    FB_ARRAY,
    FB_VECTOR64
} fb_base;

#define FB_BASES 19u

/* reflection.Schema */
#define FB_SCHEMA_OBJECTS 0u
#define FB_SCHEMA_ENUMS 1u
#define FB_SCHEMA_IDENT 2u
#define FB_SCHEMA_ROOT 4u
/* reflection.Object and reflection.Enum */
#define FB_NAME 0u
#define FB_MEMBERS 1u /* the fields of an object, the values of an enum */
#define FB_OBJECT_IS_STRUCT 2u
#define FB_OBJECT_BYTES 4u
#define FB_ENUM_UNDERLYING 3u
/* reflection.Field */
#define FB_FIELD_TYPE 1u
#define FB_FIELD_ID 2u
#define FB_FIELD_OFFSET 3u
#define FB_FIELD_REQUIRED 7u
#define FB_FIELD_OFFSET64 13u
/* reflection.EnumVal */
#define FB_VALUE_NUMBER 1u
#define FB_VALUE_TYPE 3u
/* reflection.Type */
#define FB_TYPE_BASE 0u
#define FB_TYPE_ELEMENT 1u
#define FB_TYPE_INDEX 2u
#define FB_TYPE_FIXED 3u

/* A type. */
typedef struct fb_type {
    fb_base  base;
    fb_base  elem;  /* of a vector and an array */
    unsigned index; /* of the object or the enum, from 1; 0 for none */
    unsigned fixed; /* how many an array has */
} fb_type;

/* An object: a table or a struct. */
typedef struct fb_def {
    fb_str           name;
    size_t           list; /* the first of the offsets to its fields */
    unsigned         n;
    cf_bool          is_struct;
    unsigned         bytes;  /* of a struct */
    struct fb_field* fields; /* by their numbers; NULL until it is needed */
    unsigned         most;   /* past the last field that has to be there */
} fb_def;

typedef struct fb_field {
    fb_str   name;
    fb_type  type;
    unsigned at; /* in a struct */
    cf_bool  required;
    cf_bool  wide; /* by an offset of 64 bits */
    cf_bool  is;
} fb_field;

/* The schema, with what is wrong with it and where when something is. */
typedef struct fb_schema {
    fb_bytes    b;
    const char* wrong;
    size_t      at;
    cf_u64      objects;
    size_t      object; /* the first of the offsets to them */
    cf_u64      enums;
    size_t      enumeration;
    fb_table    root;
    cf_u64      walked; /* by the check */
} fb_schema;

static cf_bool fb_bad(fb_schema* c, size_t at, const char* wrong) {
    if (c->wrong == NULL) {
        c->wrong = wrong;
        c->at    = at;
    }
    return CF_FALSE;
}

/* The number in field `id`, `none` when it is not there. */
static cf_u64 fb_get(fb_schema* c, const fb_table* t, unsigned id, unsigned width,
                     cf_u64 none) {
    size_t      at    = 0u;
    const char* wrong = fb_field_at(&c->b, t, id, (cf_u64)width, &at);

    if (wrong != NULL) {
        (void)fb_bad(c, t->at, wrong);
    }
    return (at != 0u) ? fb_number(&c->b, at, width) : none;
}

/* Where the field `id`, an offset, leads: 0 when it is not there. */
static size_t fb_get_offset(fb_schema* c, const fb_table* t, unsigned id) {
    size_t      at    = 0u;
    size_t      to    = 0u;
    const char* wrong = fb_field_at(&c->b, t, id, 4u, &at);

    if ((wrong == NULL) && (at != 0u)) {
        wrong = fb_follow(&c->b, at, &to);
    }
    if (wrong != NULL) {
        (void)fb_bad(c, t->at, wrong);
    }
    return to;
}

static cf_bool fb_get_table(fb_schema* c, size_t at, fb_table* t) {
    const char* const wrong = fb_table_at(&c->b, at, t);

    return (wrong == NULL) ? CF_TRUE : fb_bad(c, at, wrong);
}

/* The table that the `i`th of the offsets from `first` on leads to. */
static cf_bool fb_get_nth(fb_schema* c, size_t first, cf_u64 i, fb_table* t) {
    const size_t      from  = first + ((size_t)i * 4u);
    size_t            to    = 0u;
    const char* const wrong = fb_follow(&c->b, from, &to);

    (void)memset(t, 0, sizeof *t);
    return (wrong == NULL) ? fb_get_table(c, to, t) : fb_bad(c, from, wrong);
}

/* The string and the vector of offsets that a table has to have. */
static cf_bool fb_get_name(fb_schema* c, const fb_table* t, unsigned id, fb_str* s) {
    const size_t at    = fb_get_offset(c, t, id);
    const char*  wrong = "a name that is not there";

    s->p = "";
    s->n = 0u;
    if (at != 0u) {
        wrong = fb_text_at(&c->b, at, s);
    }
    return (wrong == NULL) ? CF_TRUE : fb_bad(c, t->at, wrong);
}

static cf_bool fb_get_list(fb_schema* c, const fb_table* t, unsigned id, cf_u64* n,
                           size_t* first) {
    const size_t at    = fb_get_offset(c, t, id);
    const char*  wrong = "a list that is not there";

    *n     = 0u;
    *first = 0u;
    if (at != 0u) {
        wrong = fb_vector_at(&c->b, at, 4u, n, first);
    }
    return (wrong == NULL) ? CF_TRUE : fb_bad(c, t->at, wrong);
}

/* The type that the table `from` has as its field `id`. */
static cf_bool fb_get_type(fb_schema* c, const fb_table* from, unsigned id,
                           fb_type* type) {
    const size_t at = fb_get_offset(c, from, id);
    fb_table     t;
    cf_u64       base;
    cf_u64       elem;
    cf_u64       index;

    (void)memset(type, 0, sizeof *type);
    if (at == 0u) {
        return CF_TRUE; /* none, which the caller looks at */
    }
    if (!fb_get_table(c, at, &t)) {
        return CF_FALSE;
    }
    base        = fb_get(c, &t, FB_TYPE_BASE, 1u, 0u);
    elem        = fb_get(c, &t, FB_TYPE_ELEMENT, 1u, 0u);
    index       = fb_get(c, &t, FB_TYPE_INDEX, 4u, (cf_u64)0xFFFFFFFFu);
    type->fixed = (unsigned)fb_get(c, &t, FB_TYPE_FIXED, 2u, 0u);
    if ((base >= FB_BASES) || (elem >= FB_BASES)) {
        return fb_bad(c, at, "a type that this version does not know");
    }
    type->base = (fb_base)base;
    type->elem = (fb_base)elem;
    if (index != (cf_u64)0xFFFFFFFFu) {
        const fb_base of = ((type->base == FB_VECTOR) || (type->base == FB_ARRAY) ||
                            (type->base == FB_VECTOR64))
                               ? type->elem
                               : type->base;

        if (index >= ((of == FB_OBJECT) ? c->objects : c->enums)) {
            return fb_bad(c, at, "a type of a number that nothing has");
        }
        type->index = (unsigned)index + 1u;
    }
    return (c->wrong == NULL) ? CF_TRUE : CF_FALSE;
}

/* The bytes that a value of a type has where it is, 0 for one that is no value. */
static unsigned fb_width(fb_base base) {
    static const unsigned char width[] = {0u, 1u, 1u, 1u, 1u, 2u, 2u, 4u, 4u, 8u,
                                          8u, 4u, 8u, 4u, 4u, 0u, 4u, 0u, 0u};

    return (unsigned)width[(unsigned)base];
}

/* Whether a type is one that a field can have. */
static cf_bool fb_sound(const fb_type* t) {
    const cf_bool lists =
        ((t->base == FB_VECTOR) || (t->base == FB_ARRAY) || (t->base == FB_VECTOR64))
            ? CF_TRUE
            : CF_FALSE;
    const fb_base of = (lists != CF_FALSE) ? t->elem : t->base;

    if (((of == FB_OBJECT) || (of == FB_UNION) || (of == FB_UTYPE)) &&
        (t->index == 0u)) {
        return CF_FALSE;
    }
    if ((t->base == FB_ARRAY) &&
        ((t->fixed == 0u) || (of == FB_STRING) || (of == FB_UNION))) {
        return CF_FALSE;
    }
    return (((of == FB_OBJECT) || (fb_width(of) != 0u)) &&
            ((lists == CF_FALSE) || (of != FB_VECTOR)))
               ? CF_TRUE
               : CF_FALSE;
}

/* What a table's list of `n` costs the check: a whole schema has each thing once, so
   that one whose offsets meet is told by the sum. */
static cf_bool fb_get_each(fb_schema* c, size_t at, cf_u64 n) {
    c->walked += n;
    return (c->walked <= (cf_u64)c->b.n)
               ? CF_TRUE
               : fb_bad(c, at, "more in it than it has bytes for");
}

static cf_bool fb_check_field(fb_schema* c, size_t list, cf_u64 i, cf_u64 n) {
    fb_table t;
    fb_str   name;
    fb_type  type;

    if (!fb_get_nth(c, list, i, &t) || !fb_get_name(c, &t, FB_NAME, &name) ||
        !fb_get_each(c, t.at, (cf_u64)name.n) ||
        !fb_get_type(c, &t, FB_FIELD_TYPE, &type)) {
        return CF_FALSE;
    }
    if (!cf_text_is_utf8(name.p, name.n)) {
        return fb_bad(c, t.at, "a name that is not UTF-8");
    }
    if (!fb_sound(&type)) {
        return fb_bad(c, t.at, "a field of a type that no field has");
    }
    if (fb_get(c, &t, FB_FIELD_ID, 2u, 0u) >= n) {
        return fb_bad(c, t.at, "a field numbered past the fields of its table");
    }
    (void)fb_get(c, &t, FB_FIELD_OFFSET, 2u, 0u);
    (void)fb_get(c, &t, FB_FIELD_REQUIRED, 1u, 0u);
    (void)fb_get(c, &t, FB_FIELD_OFFSET64, 1u, 0u);
    return (c->wrong == NULL) ? CF_TRUE : CF_FALSE;
}

/* An object's place, name, list and size, and nothing of its fields. */
static cf_bool fb_get_object(fb_schema* c, cf_u64 i, fb_def* d) {
    fb_table t;
    cf_u64   n = 0u;

    (void)memset(d, 0, sizeof *d);
    if (!fb_get_nth(c, c->object, i, &t) || !fb_get_name(c, &t, FB_NAME, &d->name) ||
        !fb_get_list(c, &t, FB_MEMBERS, &n, &d->list)) {
        return CF_FALSE;
    }
    if (!cf_text_is_utf8(d->name.p, d->name.n)) {
        return fb_bad(c, t.at, "a name that is not UTF-8");
    }
    d->is_struct =
        (fb_get(c, &t, FB_OBJECT_IS_STRUCT, 1u, 0u) != 0u) ? CF_TRUE : CF_FALSE;
    d->bytes = (unsigned)fb_get(c, &t, FB_OBJECT_BYTES, 4u, 0u);
    if (n > (cf_u64)0x7FFFu) {
        return fb_bad(c, t.at, "more fields than a table can have");
    }
    d->n = (unsigned)n;
    if ((d->is_struct != CF_FALSE) && ((d->bytes == 0u) || (d->bytes > 0x7FFFFFFFu))) {
        return fb_bad(c, t.at, "a struct of no size");
    }
    return (c->wrong == NULL) ? CF_TRUE : CF_FALSE;
}

static cf_bool fb_get_enum(fb_schema* c, cf_u64 i, fb_table* t, cf_u64* n,
                           size_t* list) {
    return (fb_get_nth(c, c->enumeration, i, t) &&
            fb_get_list(c, t, FB_MEMBERS, n, list))
               ? CF_TRUE
               : CF_FALSE;
}

/* The numbers of an enum as they are ordered: those of an unsigned one as they are,
   the others from the least. */
static cf_u64 fb_ordered(cf_u64 bits, cf_bool as_unsigned) {
    return (as_unsigned != CF_FALSE) ? bits : (bits ^ ((cf_u64)1 << 63));
}

static cf_bool fb_check_enum(fb_schema* c, cf_u64 i) {
    fb_table t;
    fb_str   name;
    fb_type  type;
    size_t   list = 0u;
    cf_u64   n    = 0u;
    cf_u64   last = 0u;
    cf_u64   k;
    cf_bool  big;

    if (!fb_get_enum(c, i, &t, &n, &list) || !fb_get_name(c, &t, FB_NAME, &name) ||
        !fb_get_type(c, &t, FB_ENUM_UNDERLYING, &type) ||
        !fb_get_each(c, t.at, (cf_u64)name.n + n)) {
        return CF_FALSE;
    }
    big = (type.base == FB_ULONG) ? CF_TRUE : CF_FALSE;
    for (k = 0u; k < n; ++k) {
        fb_table v;
        cf_u64   order;

        if (!fb_get_nth(c, list, k, &v) || !fb_get_name(c, &v, FB_NAME, &name) ||
            !fb_get_each(c, v.at, (cf_u64)name.n) ||
            !fb_get_type(c, &v, FB_VALUE_TYPE, &type)) {
            return CF_FALSE;
        }
        order = fb_ordered(fb_get(c, &v, FB_VALUE_NUMBER, 8u, 0u), big);
        if ((k != 0u) && (order <= last)) {
            return fb_bad(c, v.at, "an enum whose values are not in their order");
        }
        last = order;
        if (!cf_text_is_utf8(name.p, name.n)) {
            return fb_bad(c, v.at, "a name that is not UTF-8");
        }
        if ((type.base != FB_NONE) && (type.base != FB_STRING) &&
            ((type.base != FB_OBJECT) || (type.index == 0u))) {
            return fb_bad(c, v.at, "a union of what is no table, struct or string");
        }
    }
    return (c->wrong == NULL) ? CF_TRUE : CF_FALSE;
}

/* The schema's root, and where its objects and its enums are. */
static cf_bool fb_open_schema(fb_schema* c, const cf_codec_schema* schema) {
    size_t at = 0u;

    (void)memset(c, 0, sizeof *c);
    c->b.p = (const unsigned char*)schema->bytes;
    c->b.n = schema->n;
    if ((c->b.n < 8u) || (memcmp(&c->b.p[4], "BFBS", 4u) != 0)) {
        return fb_bad(c, 0u,
                      "not a binary schema, which `flatc --binary --schema` writes");
    }
    c->wrong = fb_follow(&c->b, 0u, &at);
    return ((c->wrong == NULL) && fb_get_table(c, at, &c->root) &&
            fb_get_list(c, &c->root, FB_SCHEMA_OBJECTS, &c->objects, &c->object) &&
            fb_get_list(c, &c->root, FB_SCHEMA_ENUMS, &c->enums, &c->enumeration))
               ? CF_TRUE
               : CF_FALSE;
}

static cf_bool fb_is(const fb_str* s, const char* name) {
    return ((strlen(name) == s->n) && (memcmp(s->p, name, s->n) == 0)) ? CF_TRUE
                                                                       : CF_FALSE;
}

/* Every part of the schema, so that a document is read by one that is whole. */
static cf_bool fb_check(fb_schema* c, const cf_codec_schema* schema, cf_bool* found) {
    cf_u64 i;

    *found = CF_FALSE;
    if (!fb_open_schema(c, schema) || !fb_get_each(c, 0u, c->objects + c->enums)) {
        return CF_FALSE;
    }
    for (i = 0u; i < c->objects; ++i) {
        fb_def d;
        cf_u64 k;

        if (!fb_get_object(c, i, &d) ||
            !fb_get_each(c, d.list, (cf_u64)d.n + (cf_u64)d.name.n)) {
            return CF_FALSE;
        }
        for (k = 0u; k < (cf_u64)d.n; ++k) {
            if (!fb_check_field(c, d.list, k, (cf_u64)d.n)) {
                return CF_FALSE;
            }
        }
        if ((d.is_struct == CF_FALSE) && fb_is(&d.name, schema->message)) {
            *found = CF_TRUE;
        }
    }
    for (i = 0u; i < c->enums; ++i) {
        if (!fb_check_enum(c, i)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

cf_bool cfi_flatbuffers_check(const cf_codec_schema* schema, cf_error* err) {
    cf_bool   found = CF_FALSE;
    fb_schema c;

    if (!fb_check(&c, schema, &found)) {
        return cfi_schema_bad(schema, &c.b.p[c.at], CF_REASON_STRUCTURE, c.wrong, err);
    }
    if (found == CF_FALSE) {
        (void)cf_error_set(err, CF_E_DEFINITION, NULL, schema->name,
                           "schema '%s': it has no table '%s'", schema->name,
                           schema->message);
        cf_error_place(err, CF_REASON_STRUCTURE, 0, 0);
        return CF_FALSE;
    }
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * The document
 * ------------------------------------------------------------------ */

typedef enum fb_in { FB_IN_TABLE = 0, FB_IN_STRUCT, FB_IN_LIST } fb_in;

/* What is open. */
typedef struct fb_open {
    fb_in        in;
    unsigned     of; /* a table's and a struct's object */
    fb_table     table;
    size_t       at;    /* of a struct; of a list, its first element */
    cf_u64       next;  /* the number of the field, or of the element, that is next */
    cf_u64       n;     /* how many there are */
    fb_type      type;  /* of an element */
    unsigned     each;  /* and its bytes */
    size_t       which; /* the types of a list of unions, a byte each */
    cfi_row_next row;
} fb_open;

typedef struct fb_scan {
    cfi_bin                b;
    fb_bytes               doc;
    fb_schema              c;
    const cf_codec_schema* schema;
    fb_def*                defs;
    fb_open*               stack;
    int                    depth;
    cf_u64                 walked;
} fb_scan;

static cf_bool fb_wrong(fb_scan* s, size_t at, const char* wrong) {
    return cfi_bin_fail(&s->b, at, CF_REASON_STRUCTURE, wrong);
}

/* The schema does not say what it has to: the program's fault, not the document's. */
static cf_bool fb_senseless(fb_scan* s, const char* what, const fb_str* in) {
    (void)cf_error_set(s->b.err, CF_E_DEFINITION, NULL, s->schema->name,
                       "schema '%s': %s '%S'", s->schema->name, what, in->p, in->n);
    cf_error_place(s->b.err, CF_REASON_STRUCTURE, 0, 0);
    return CF_FALSE;
}

/* `n` bytes more are walked. What is met by one offset only is walked once, and strings
   and lists of fields may be shared: 64 times the document's bytes, and 1 MiB. */
static cf_bool fb_walk(fb_scan* s, size_t at, cf_u64 n) {
    const cf_u64 most = ((cf_u64)s->doc.n * 64u) + ((cf_u64)1 << 20);

    s->walked += n;
    return (s->walked <= most)
               ? CF_TRUE
               : cfi_bin_fail_u(&s->b, at, CF_REASON_BUDGET,
                                "parts that offsets share, to more bytes than", most);
}

/* What a value called `name` costs: it is more work than its bytes. */
static cf_u64 fb_cost(const fb_str* name) {
    return (name->n < 16u) ? 16u : (cf_u64)name->n;
}

/* The bytes of a value of `type` where it is. */
static cf_u64 fb_each(const fb_scan* s, fb_base base, const fb_type* type) {
    /* A fixed array's elements are of no array (fb_sound). */
    const fb_base one = (base == FB_ARRAY) ? type->elem : base;
    cf_u64        n   = (cf_u64)fb_width(one);

    if (one == FB_OBJECT) {
        const fb_def* const d = &s->defs[type->index - 1u];

        n = (d->is_struct != CF_FALSE) ? (cf_u64)d->bytes : 4u;
    }
    return (base == FB_ARRAY) ? (n * (cf_u64)type->fixed) : n;
}

/* The fields of a struct follow one another inside it, so that it has no more in it
   than it has bytes, whatever a schema says. */
static cf_bool fb_check_struct(fb_scan* s, const fb_def* d) {
    cf_u64   end = 0u;
    unsigned i;

    for (i = 0u; i < d->n; ++i) {
        const fb_field* const f = &d->fields[i];

        if (((cf_u64)f->at < end) || (f->type.base == FB_STRING) ||
            (f->type.base == FB_VECTOR) || (f->type.base == FB_UNION) ||
            (((f->type.base == FB_OBJECT) || (f->type.elem == FB_OBJECT)) &&
             (s->defs[f->type.index - 1u].is_struct == CF_FALSE))) {
            return fb_senseless(s, "a struct that cannot be, ", &d->name);
        }
        end = (cf_u64)f->at + fb_each(s, f->type.base, &f->type);
    }
    return (end <= (cf_u64)d->bytes)
               ? CF_TRUE
               : fb_senseless(s, "a struct past its size, ", &d->name);
}

/* The fields of an object in the order of their numbers. */
static cf_bool fb_ready(fb_scan* s, fb_def* d) {
    fb_schema* const c = &s->c;
    unsigned         i;

    if (d->fields != NULL) {
        return CF_TRUE;
    }
    d->fields = (fb_field*)cfi_schema_again(&s->b, d->n + 1u, sizeof *d->fields);
    if (d->fields == NULL) {
        return CF_FALSE;
    }
    (void)memset(d->fields, 0, (size_t)d->n * sizeof *d->fields);
    for (i = 0u; i < d->n; ++i) {
        fb_table  t;
        fb_field* f;
        unsigned  id = 0u;

        if (fb_get_nth(c, d->list, (cf_u64)i, &t) != CF_FALSE) {
            id = (unsigned)fb_get(c, &t, FB_FIELD_ID, 2u, 0u);
        }
        if ((c->wrong != NULL) || (id >= d->n) || (d->fields[id].is != CF_FALSE)) {
            return fb_senseless(s, "two fields of one number in", &d->name);
        }
        f     = &d->fields[id];
        f->is = CF_TRUE;
        f->at = (unsigned)fb_get(c, &t, FB_FIELD_OFFSET, 2u, 0u);
        f->required =
            (fb_get(c, &t, FB_FIELD_REQUIRED, 1u, 0u) != 0u) ? CF_TRUE : CF_FALSE;
        f->wide = (fb_get(c, &t, FB_FIELD_OFFSET64, 1u, 0u) != 0u) ? CF_TRUE : CF_FALSE;
        if (!fb_get_name(c, &t, FB_NAME, &f->name) ||
            !fb_get_type(c, &t, FB_FIELD_TYPE, &f->type) || !fb_sound(&f->type)) {
            return fb_senseless(s, "a field that cannot be, in", &d->name);
        }
        if ((f->required != CF_FALSE) && (id >= d->most)) {
            d->most = id + 1u;
        }
    }
    return (d->is_struct != CF_FALSE) ? fb_check_struct(s, d) : CF_TRUE;
}

/* The value numbered `bits` of the enum `index`: its name, and its type of a union. */
static cf_bool fb_named(fb_scan* s, unsigned index, cf_u64 bits, fb_str* name,
                        fb_type* type) {
    fb_schema* const c    = &s->c;
    size_t           list = 0u;
    cf_u64           lo   = 0u;
    cf_u64           hi   = 0u;
    cf_u64           n    = 0u;
    cf_u64           want;
    cf_bool          big;
    fb_table         t;
    fb_type          under;

    if (!fb_get_enum(c, (cf_u64)index - 1u, &t, &n, &list) ||
        !fb_get_type(c, &t, FB_ENUM_UNDERLYING, &under)) {
        return CF_FALSE;
    }
    big  = (under.base == FB_ULONG) ? CF_TRUE : CF_FALSE;
    want = fb_ordered(bits, big);
    hi   = n;
    while (lo < hi) {
        const cf_u64 mid = lo + ((hi - lo) / 2u);
        cf_u64       is;

        if (!fb_get_nth(c, list, mid, &t)) {
            return CF_FALSE;
        }
        is = fb_ordered(fb_get(c, &t, FB_VALUE_NUMBER, 8u, 0u), big);
        if (is == want) {
            return (fb_get_name(c, &t, FB_NAME, name) &&
                    ((type == NULL) || fb_get_type(c, &t, FB_VALUE_TYPE, type)))
                       ? CF_TRUE
                       : CF_FALSE;
        }
        if (is < want) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return CF_FALSE;
}

/* A container more. */
static fb_open* fb_push(fb_scan* s, size_t at, fb_in in, const fb_str* name) {
    const cf_doc_sink* const out = s->b.out;
    const char* const        p   = (name != NULL) ? name->p : NULL;
    const size_t             n   = (name != NULL) ? name->n : 0u;
    fb_open*                 o;

    if ((s->depth + 1) >= CF_MAX_DEPTH) {
        (void)cfi_bin_deep(&s->b, at);
        return NULL;
    }
    if (!((in == FB_IN_LIST) ? out->begin_array(out->ctx, p, n)
                             : out->begin_table(out->ctx, p, n))) {
        (void)cfi_bin_refused(&s->b, at, p, n);
        return NULL;
    }
    ++s->depth;
    o = &s->stack[s->depth];
    (void)memset(o, 0, sizeof *o);
    o->in = in;
    return o;
}

/* The table or the struct at `at`, of the object `index`. */
static cf_bool fb_enter(fb_scan* s, size_t at, unsigned index, const fb_str* name) {
    fb_def* const d = &s->defs[index - 1u];
    fb_table      t;
    fb_open*      o;

    (void)memset(&t, 0, sizeof t);
    if (!fb_ready(s, d)) {
        return CF_FALSE;
    }
    if (d->is_struct == CF_FALSE) {
        const char* const wrong = fb_table_at(&s->doc, at, &t);

        if (wrong != NULL) {
            return fb_wrong(s, at, wrong);
        }
        /* A list of fields is looked over sixteen bytes at a time's cost. */
        if (!fb_walk(s, at,
                     (cf_u64)t.size + ((cf_u64)t.fields / 8u) +
                         ((cf_u64)d->most / 8u))) {
            return CF_FALSE;
        }
    } else if (!fb_fits(&s->doc, at, (cf_u64)d->bytes)) {
        return fb_wrong(s, at, "a struct that is not whole in it");
    } else {
        /* it is walked with what it is in */
    }
    o = fb_push(s, at, (d->is_struct != CF_FALSE) ? FB_IN_STRUCT : FB_IN_TABLE, name);
    if (o == NULL) {
        return CF_FALSE;
    }
    o->of    = index;
    o->table = t;
    o->at    = at;
    o->n     = (cf_u64)d->n;
    if (d->is_struct == CF_FALSE) {
        o->n = (t.fields > d->most) ? (cf_u64)t.fields : (cf_u64)d->most;
    }
    return CF_TRUE;
}

static cf_bool fb_text(fb_scan* s, size_t at, const fb_str* name) {
    fb_str            t;
    const char* const wrong = fb_text_at(&s->doc, at, &t);
    cf_value          v;

    if (wrong != NULL) {
        return fb_wrong(s, at, wrong);
    }
    if (!fb_walk(s, at, (cf_u64)t.n)) {
        return CF_FALSE;
    }
    if (!cf_text_is_utf8(t.p, t.n)) {
        return cfi_bin_fail(&s->b, at, CF_REASON_UTF8, "a string that is not UTF-8");
    }
    cf_value_text(&v, t.p, t.n);
    return cfi_bin_emit(&s->b, at, name->p, name->n, &v, CF_FALSE);
}

static cf_bool fb_real(fb_scan* s, size_t at, fb_base base, const fb_str* name) {
#if CF_WITH_REAL
    if (base == FB_DOUBLE) {
        return cfi_bin_bits(&s->b, at, cfi_little_at(&s->doc.p[at]), name->p, name->n);
    }
    return cfi_bin_real(&s->b, at,
                        cf_f64_from_f32_bits((cf_u32)fb_number(&s->doc, at, 4u)),
                        name->p, name->n);
#else
    (void)base;
    (void)name;
    return cfi_bin_fail(&s->b, at, CF_REASON_UNSUPPORTED,
                        "this build has no floating point support");
#endif
}

/* A number of `width` bytes in 64 bits, a negative one with its sign. */
static cf_u64 fb_widened(cf_u64 bits, unsigned width, cf_bool is_signed) {
    const unsigned top = (width * 8u) - 1u;

    return ((is_signed != CF_FALSE) && (width < 8u) && (((bits >> top) & 1u) != 0u))
               ? (bits | ~(((cf_u64)1u << top) - 1u))
               : bits;
}

/* An integer, a boolean or an enum's value. */
static cf_bool fb_scalar(fb_scan* s, size_t at, fb_base base, unsigned index,
                         const fb_str* name) {
    const unsigned width = fb_width(base);
    const cf_bool  minus = ((base == FB_BYTE) || (base == FB_SHORT) ||
                            (base == FB_INT) || (base == FB_LONG))
                               ? CF_TRUE
                               : CF_FALSE;
    const cf_u64   bits  = fb_widened(fb_number(&s->doc, at, width), width, minus);
    fb_str         symbol;
    cf_value       v;

    symbol.p = "";
    symbol.n = 0u;
    if (base == FB_BOOL) {
        if (bits > 1u) {
            return cfi_bin_fail_u(&s->b, at, CF_REASON_SYNTAX, "a boolean of", bits);
        }
        cf_value_bool(&v, (bits != 0u) ? CF_TRUE : CF_FALSE);
    } else if ((index != 0u) && fb_named(s, index, bits, &symbol, NULL)) {
        if (!fb_walk(s, at, (cf_u64)symbol.n)) {
            return CF_FALSE;
        }
        cf_value_text(&v, symbol.p, symbol.n);
    } else if ((base == FB_ULONG) && (bits > ((cf_u64)CF_I64_MAX))) {
        return cfi_bin_fail_u(&s->b, at, CF_REASON_NUMBER_RANGE,
                              "a number past 63 bits,", bits);
    } else {
        const cf_bool less = (bits > (cf_u64)CF_I64_MAX) ? CF_TRUE : CF_FALSE;
        const cf_u64  size = (less != CF_FALSE) ? (CF_U64_MAX - bits) : bits;

        cf_value_int(&v, (less != CF_FALSE) ? (-(cf_i64)size - 1) : (cf_i64)size);
    }
    return cfi_bin_emit(&s->b, at, name->p, name->n, &v, CF_FALSE);
}

/* A vector or an array, whose first element is at `at`. */
static cf_bool fb_list(fb_scan* s, size_t at, size_t first, cf_u64 n,
                       const fb_type* type, size_t which, const fb_str* name) {
    fb_open* const o = fb_push(s, at, FB_IN_LIST, name);

    if (o == NULL) {
        return CF_FALSE;
    }
    o->type      = *type;
    o->type.base = type->elem;
    o->type.elem = FB_NONE;
    o->at        = first;
    o->n         = n;
    o->each      = (unsigned)fb_each(s, type->elem, type);
    o->which     = which;
    if ((type->elem >= FB_BYTE) && (type->elem <= FB_DOUBLE) && (type->index == 0u)) {
        o->row = CFI_ROW_NEXT;
    }
    return CF_TRUE;
}

/* The member of the union `index` that the number at `which` names, at the offset at
   `at`. */
static cf_bool fb_union(fb_scan* s, size_t at, size_t which, unsigned index,
                        const fb_str* name) {
    const cf_u64 bits  = (which != 0u) ? fb_number(&s->doc, which, 1u) : 0u;
    size_t       to    = 0u;
    const char*  wrong = fb_follow(&s->doc, at, &to);
    fb_str       member;
    fb_type      type;

    (void)memset(&type, 0, sizeof type);
    if (wrong != NULL) {
        return fb_wrong(s, at, wrong);
    }
    if (bits == 0u) {
        return fb_wrong(s, at, "a union's value without its type");
    }
    if (!fb_named(s, index, bits, &member, &type)) {
        return (s->schema->unknown == CF_SCHEMA_UNKNOWN_SKIP)
                   ? CF_TRUE
                   : cfi_bin_fail_u(&s->b, at, CF_REASON_STRUCTURE,
                                    "a union of a type that the schema does not have, "
                                    "number",
                                    bits);
    }
    if (type.base == FB_OBJECT) {
        const fb_def* const d = &s->defs[type.index - 1u];

        return (((d->is_struct == CF_FALSE) || fb_walk(s, to, (cf_u64)d->bytes)) &&
                fb_enter(s, to, type.index, name))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    return (type.base == FB_STRING)
               ? fb_text(s, to, name)
               : fb_wrong(s, at, "a union's value of a type that has none");
}

/* The value at `at`, whose bytes are there. `which` is where a union's type is, or a
   list of them. */
static cf_bool fb_value(fb_scan* s, size_t at, const fb_type* type, size_t which,
                        const fb_str* name) {
    size_t      to    = 0u;
    size_t      first = 0u;
    cf_u64      n     = 0u;
    cf_u64      types = 0u;
    size_t      kinds = 0u;
    const char* wrong;

    switch ((int)type->base) {
    case FB_FLOAT:
    case FB_DOUBLE:
        return fb_real(s, at, type->base, name);
    case FB_ARRAY:
        return (fb_walk(s, at, (cf_u64)type->fixed * 16u) &&
                fb_list(s, at, at, (cf_u64)type->fixed, type, 0u, name))
                   ? CF_TRUE
                   : CF_FALSE;
    case FB_UNION:
        return fb_union(s, at, which, type->index, name);
    case FB_OBJECT:
        if (s->defs[type->index - 1u].is_struct != CF_FALSE) {
            return fb_enter(s, at, type->index, name);
        }
        break;
    case FB_STRING:
    case FB_VECTOR:
        break;
    default:
        return fb_scalar(s, at, type->base, type->index, name);
    }
    wrong = fb_follow(&s->doc, at, &to);
    if (wrong != NULL) {
        return fb_wrong(s, at, wrong);
    }
    if (type->base == FB_OBJECT) {
        return fb_enter(s, to, type->index, name);
    }
    if (type->base == FB_STRING) {
        return fb_text(s, to, name);
    }
    wrong = fb_vector_at(&s->doc, to, fb_each(s, type->elem, type), &n, &first);
    if ((wrong == NULL) && (type->elem == FB_UNION)) {
        if (which != 0u) {
            wrong = fb_follow(&s->doc, which, &kinds);
        }
        if ((wrong == NULL) && (kinds != 0u)) {
            wrong = fb_vector_at(&s->doc, kinds, 1u, &types, &kinds);
        }
        if ((wrong == NULL) && (types != n)) {
            wrong = "a vector of unions without a type for each";
        }
    }
    if (wrong != NULL) {
        return fb_wrong(s, to, wrong);
    }
    /* A value is more work than its bytes. */
    return (fb_walk(s, to, 4u + (n * (16u + fb_each(s, type->elem, type)))) &&
            fb_list(s, to, first, n, type, kinds, name))
               ? CF_TRUE
               : CF_FALSE;
}

/* The field numbered `id` of the table that is open, when it is there. */
static cf_bool fb_member(fb_scan* s, const fb_open* o, unsigned id) {
    const fb_def* const d = &s->defs[o->of - 1u];
    const fb_field*     f;
    size_t              at    = 0u;
    size_t              which = 0u;
    const char*         wrong;

    if (id >= d->n) {
        wrong = fb_field_at(&s->doc, &o->table, id, 0u, &at);
        if ((wrong == NULL) && (at == 0u)) {
            return CF_TRUE;
        }
        if (s->schema->unknown == CF_SCHEMA_UNKNOWN_SKIP) {
            return CF_TRUE;
        }
        (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                           "%s, byte %zu: a field numbered %u, which the table '%S' "
                           "does not have",
                           s->b.name, o->table.at, id, d->name.p, d->name.n);
        cf_error_place_at(s->b.err, CF_REASON_STRUCTURE, 0, 0, o->table.at);
        return CF_FALSE;
    }
    f = &d->fields[id];
    wrong =
        fb_field_at(&s->doc, &o->table, id, fb_each(s, f->type.base, &f->type), &at);
    if ((wrong == NULL) && (id != 0u) &&
        ((f->type.base == FB_UNION) || (f->type.elem == FB_UNION))) {
        /* The field before a union is its type. */
        const fb_type* const before = &d->fields[id - 1u].type;

        if ((before->base == FB_UTYPE) || (before->elem == FB_UTYPE)) {
            wrong = fb_field_at(&s->doc, &o->table, id - 1u,
                                (before->base == FB_UTYPE) ? 1u : 4u, &which);
        }
    }
    if (wrong != NULL) {
        return fb_wrong(s, o->table.at, wrong);
    }
    if (at == 0u) {
        if (f->required == CF_FALSE) {
            return CF_TRUE;
        }
        (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                           "%s, byte %zu: a table '%S' without '%S', which it has to "
                           "have",
                           s->b.name, o->table.at, d->name.p, d->name.n, f->name.p,
                           f->name.n);
        cf_error_place_at(s->b.err, CF_REASON_STRUCTURE, 0, 0, o->table.at);
        return CF_FALSE;
    }
    if ((f->wide != CF_FALSE) || (f->type.base == FB_VECTOR64)) {
        return cfi_bin_fail(&s->b, at, CF_REASON_UNSUPPORTED,
                            "a value past an offset of 64 bits, which is not read");
    }
    return (fb_walk(s, at, fb_cost(&f->name)) &&
            fb_value(s, at, &f->type, which, &f->name))
               ? CF_TRUE
               : CF_FALSE;
}

/* The numbers of a list from the next one on, in one loop; fb_value reads the one that
   it stops at. */
static CF_NOINLINE cf_bool fb_row(fb_scan* s, fb_open* o) {
    const fb_base base = o->type.base;
    const size_t  at   = o->at + ((size_t)o->next * o->each);
    cfi_row       r;
    cf_bool       ok;

    r.p     = &s->doc.p[at];
    r.at    = at;
    r.step  = (size_t)o->each;
    r.left  = o->n - o->next;
    r.width = o->each;
    r.big   = CF_FALSE;
    r.of    = CFI_ROW_UNSIGNED;
    if (base >= FB_FLOAT) {
        r.of = CFI_ROW_REAL;
    } else if ((base == FB_BYTE) || (base == FB_SHORT) || (base == FB_INT) ||
               (base == FB_LONG)) {
        r.of = CFI_ROW_SIGNED;
    } else {
        /* as it is */
    }
    ok      = cfi_bin_row(&s->b, &r);
    o->next = o->n - r.left;
    return ok;
}

/* One step in what is open: past the fields that a table does not have, to the next
   value, or to the end. */
static cf_bool fb_step(fb_scan* s) {
    fb_open* const o     = &s->stack[s->depth];
    const int      depth = s->depth;
    cf_bool        good  = CF_TRUE;
    fb_str         none;

    none.p = NULL;
    none.n = 0u;
    if (o->next == o->n) {
        --s->depth;
        return s->b.out->end(s->b.out->ctx) ? CF_TRUE : cfi_bin_unrecorded(&s->b);
    }
    if (o->in == FB_IN_TABLE) {
        while ((good != CF_FALSE) && (o->next < o->n) && (s->depth == depth)) {
            const unsigned id = (unsigned)o->next;

            ++o->next;
            good = fb_member(s, o, id);
        }
    } else if (o->in == FB_IN_STRUCT) {
        const fb_field* const f = &s->defs[o->of - 1u].fields[(size_t)o->next];

        ++o->next;
        good = (fb_walk(s, o->at, fb_cost(&f->name)) &&
                fb_value(s, o->at + f->at, &f->type, 0u, &f->name))
                   ? CF_TRUE
                   : CF_FALSE;
    } else if (o->row == CFI_ROW_NEXT) {
        o->row = CFI_ROW_ALONE;
        good   = fb_row(s, o);
    } else {
        const size_t i = (size_t)o->next;

        if (o->row != CFI_ROW_NONE) {
            o->row = CFI_ROW_NEXT;
        }
        ++o->next;
        good = fb_value(s, o->at + (i * o->each), &o->type,
                        (o->which != 0u) ? (o->which + i) : 0u, &none);
    }
    return good;
}

/* The four letters that say what a file is, when the schema names some for its root
   and the document is one. */
static cf_bool fb_identified(fb_scan* s) {
    fb_schema* const c    = &s->c;
    const size_t     root = fb_get_offset(c, &c->root, FB_SCHEMA_ROOT);
    const size_t     mark = fb_get_offset(c, &c->root, FB_SCHEMA_IDENT);
    fb_table         t;
    fb_str           name;
    fb_str           id;

    if ((root == 0u) || (mark == 0u) || !fb_get_table(c, root, &t) ||
        !fb_get_name(c, &t, FB_NAME, &name) || !fb_is(&name, s->schema->message) ||
        (fb_text_at(&c->b, mark, &id) != NULL) || (id.n != 4u) ||
        (fb_fits(&s->doc, 4u, 4u) && (memcmp(&s->doc.p[4], id.p, 4u) == 0))) {
        return CF_TRUE;
    }
    (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                       "%s, byte 4: without '%S', the identifier of the schema's files",
                       s->b.name, id.p, id.n);
    cf_error_place_at(s->b.err, CF_REASON_STRUCTURE, 0, 0, 4u);
    return CF_FALSE;
}

/* The schema's objects, and which of them the document is, from 1. */
static cf_bool fb_load(fb_scan* s, unsigned* which) {
    fb_schema* const c = &s->c;
    unsigned         i;

    *which = 0u;
    if (!fb_open_schema(c, s->schema)) {
        return cfi_schema_bad(s->schema, &c->b.p[c->at], CF_REASON_STRUCTURE, c->wrong,
                              s->b.err);
    }
    s->defs = (fb_def*)cfi_schema_again(&s->b, (unsigned)c->objects, sizeof *s->defs);
    if (s->defs == NULL) {
        return CF_FALSE;
    }
    for (i = 0u; (cf_u64)i < c->objects; ++i) {
        fb_def* const d = &s->defs[i];

        if (!fb_get_object(c, (cf_u64)i, d)) {
            return cfi_schema_bad(s->schema, &c->b.p[c->at], CF_REASON_STRUCTURE,
                                  c->wrong, s->b.err);
        }
        if ((d->is_struct == CF_FALSE) && fb_is(&d->name, s->schema->message)) {
            *which = i + 1u;
        }
    }
    return CF_TRUE;
}

cf_bool cfi_flatbuffers_decode(const cf_codec* self, const cf_blob* in,
                               const cf_doc_sink* out, cf_error* err) {
    const char* wrong = NULL;
    unsigned    which = 0u;
    size_t      at    = 0u;
    fb_scan     s;

    (void)memset(&s, 0, sizeof s);
    cfi_bin_blob(&s.b, in, out, "FlatBuffers", "<flatbuffers>", err);
    s.schema = (const cf_codec_schema*)self->data;
    s.depth  = -1;
    s.doc.p  = (const unsigned char*)in->p;
    s.doc.n  = (in->p != NULL) ? in->n : 0u;
    if (s.doc.n == 0u) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, s.b.name,
                           "%s: the document is empty", s.b.name);
        cf_error_place_at(err, CF_REASON_EMPTY, 0, 0, 0);
        return CF_FALSE;
    }
    s.stack = (fb_open*)cfi_schema_again(&s.b, (unsigned)CF_MAX_DEPTH, sizeof *s.stack);
    if ((s.stack == NULL) || !fb_load(&s, &which)) {
        return CF_FALSE;
    }
    if (s.doc.n < 4u) {
        return cfi_bin_fail(&s.b, 0u, CF_REASON_TRUNCATED,
                            "the document ends inside the offset to its root");
    }
    if (!fb_identified(&s)) {
        return CF_FALSE;
    }
    wrong = fb_follow(&s.doc, 0u, &at);
    if (wrong != NULL) {
        return fb_wrong(&s, 0u, wrong);
    }
    if (!fb_enter(&s, at, which, NULL)) {
        return CF_FALSE;
    }
    while (s.depth >= 0) {
        if (!fb_step(&s)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

#endif /* CF_WITH_FLATBUFFERS */
