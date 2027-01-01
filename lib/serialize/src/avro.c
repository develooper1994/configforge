/*
 * avro.c - Avro's object container file (the Apache Avro specification, 1.11), read:
 * one record, no compression. C89.
 *
 * The header carries the schema as JSON, which the library's own JSON reader reads
 * into a table of types (D-148). A type may be named and used again by its name, so
 * the table is a graph; its data is walked by a stack of open containers and not on
 * the call stack. `bytes` and `fixed` are refused by their names where a value of
 * one is met. A logical type is read as what is under it. Infinity and NaN are text
 * (D-62). A later duplicate key of a map wins.
 *
 * Every value is placed by the byte it starts at, "<name>, byte <n>", counted from 0.
 * The schema's names and symbols are copied once; the data's texts are slices of the
 * document.
 */

#include "codecs_internal.h"
#include "binscan_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "window_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_AVRO

#define AV_TYPES_MAX 1024u
#define AV_SYNC 16u
/* The levels of the schema's JSON: an object, its list, an object of that and a union
   for each of the document's. */
#if CF_MAX_DEPTH > 255
static const int av_json_depth = CF_DEPTH_CEILING;
#else
static const int av_json_depth = (4 * CF_MAX_DEPTH) + 4;
#endif
/* Values that take no byte, over the bytes read: past it they are a bomb. */
#define AV_HOLLOW_MAX 4096u

/* The kinds from AV_NULL to AV_FIXED are in the order of av_kinds. */
typedef enum av_kind {
    AV_NONE = 0,
    AV_NULL,
    AV_BOOLEAN,
    AV_INT,
    AV_LONG,
    AV_FLOAT,
    AV_DOUBLE,
    AV_BYTES,
    AV_STRING,
    AV_RECORD, /* from here a name that only an object may say */
    AV_ENUM,
    AV_ARRAY,
    AV_MAP,
    AV_FIXED,
    AV_UNION,
    AV_REF /* a type by its name, until it is found */
} av_kind;

typedef struct av_str {
    const char* p;
    size_t      n;
} av_str;

/* What a type's object said, each once. */
#define AV_HAS_TYPE 1u
#define AV_HAS_NAME 2u
#define AV_HAS_SPACE 4u
#define AV_HAS_FIELDS 8u
#define AV_HAS_SYMBOLS 16u
#define AV_HAS_ITEM 32u
#define AV_HAS_LABEL 64u
#define AV_HAS_INTO 128u

/* A type. Number 0 is the top, which is no part of another: 0 is none. */
typedef struct av_type {
    av_kind  kind;
    unsigned has;
    unsigned up;    /* the type it is in, whose number is lower */
    unsigned item;  /* of an array and a map */
    unsigned first; /* of a record's fields and a union's branches */
    unsigned last;
    unsigned next;
    size_t   n;     /* fields, branches or symbols, of which a type has one */
    size_t   base;  /* the first of them in `kids`, or in `symbols` */
    av_str   label; /* the field's name */
    av_str   name;  /* the type's, or the one it refers to */
    av_str   space; /* its namespace, or the one it is in */
} av_type;

typedef struct av_schema {
    av_type*  is;
    unsigned  n;
    unsigned  cap;
    unsigned* kids;
    av_str*   symbols;
    size_t    nsymbols;
    size_t    csymbols;
} av_schema;

/* An open container of the data. */
typedef struct av_open {
    unsigned type;
    size_t   i;     /* a record's next field */
    cf_u64   left;  /* values left in an array's block */
    size_t   ends;  /* where the block ends, when it said its size */
    cf_bool  sized; /* and whether it did */
} av_open;

typedef struct av_scan {
    cfi_bin       b;
    av_schema     s;
    av_open*      stack;
    int           depth;
    cf_bool       known; /* the schema was read */
    size_t        hollow;
    unsigned char sync[AV_SYNC];
} av_scan;

static size_t av_at(const av_scan* s) {
    return cfi_view_at(&s->b.v);
}

static cf_bool av_syntax(av_scan* s, size_t start, const char* what) {
    return cfi_bin_fail(&s->b, start, CF_REASON_SYNTAX, what);
}

static cf_bool av_is(const av_str* a, const char* p, size_t n) {
    return ((a->n == n) && ((n == 0u) || (memcmp(a->p, p, n) == 0))) ? CF_TRUE
                                                                     : CF_FALSE;
}

/* ------------------------------------------------------------------ *
 * The schema, from the events of its JSON
 * ------------------------------------------------------------------ */

/* What a JSON value is for, and what an open JSON container is. */
typedef enum av_place {
    AV_SKIP = 0, /* nothing here reads it */
    AV_TOP,
    AV_TYPE, /* the "type" of a type's object */
    AV_NAME,
    AV_SPACE,
    AV_FIELDS,
    AV_SYMBOLS,
    AV_ITEM,
    AV_LABEL, /* the "name" and the "type" of a field's object */
    AV_INTO,
    AV_FIELD, /* one of the fields, the branches, the symbols */
    AV_BRANCH,
    AV_SYMBOL,
    AV_OF_TYPE, /* containers: a type's object, */
    AV_OF_FIELD /* and a field's; the others are what their place is */
} av_place;

typedef struct av_level {
    av_place in;
    unsigned type;
} av_level;

typedef struct av_build {
    const cfi_bin* b;
    av_schema*     s;
    av_level*      stack;
    int            depth;
    char*          pool; /* the texts: no more than the JSON's own bytes */
    size_t         used;
    cfi_gather     text; /* a string with an escape in it, decoded */
    const char*    bad;  /* why it was refused; NULL when it is not this */
    int            reason;
} av_build;

static cf_bool av_bad(av_build* b, int reason, const char* what) {
    b->bad    = what;
    b->reason = reason;
    return CF_FALSE;
}

static cf_bool av_no_room(av_build* b) {
    return av_bad(b, CF_REASON_STORAGE,
                  "an Avro schema needs work storage of its sink, which lends none");
}

static void av_copy(av_build* b, av_str* to, const char* p, size_t n) {
    to->p = &b->pool[b->used];
    to->n = n;
    if (n != 0u) {
        (void)memcpy(&b->pool[b->used], p, n);
        b->used += n;
    }
}

/* One type more. */
static cf_bool av_more(av_build* b, unsigned up, unsigned* id) {
    av_schema* s = b->s;

    if (s->n == s->cap) {
        const unsigned cap = (s->cap == 0u) ? 16u : (s->cap * 2u);
        av_type*       more;

        if (cap > AV_TYPES_MAX) {
            return av_bad(b, CF_REASON_BUDGET, "a schema with more than 1024 types");
        }
        more = (av_type*)cfi_bin_work(b->b, (size_t)cap * sizeof *more);
        if (more == NULL) {
            return av_no_room(b);
        }
        if (s->n != 0u) {
            (void)memcpy(more, s->is, (size_t)s->n * sizeof *more);
        }
        s->is  = more;
        s->cap = cap;
    }
    (void)memset(&s->is[s->n], 0, sizeof s->is[s->n]);
    s->is[s->n].up = up;
    *id            = s->n;
    ++s->n;
    return CF_TRUE;
}

/* An attribute is said once. */
static cf_bool av_once(av_build* b, unsigned type, unsigned bit) {
    av_type* t = &b->s->is[type];

    if ((t->has & bit) != 0u) {
        return av_bad(b, CF_REASON_SYNTAX,
                      "an Avro schema that says an attribute of a type twice");
    }
    t->has |= bit;
    return CF_TRUE;
}

/* A field's or a branch's type, the last of its parent's; or an item's. */
static cf_bool av_child(av_build* b, unsigned up, av_place at, unsigned* id) {
    av_type* parent;

    if ((at == AV_ITEM) && !av_once(b, up, AV_HAS_ITEM)) {
        return CF_FALSE;
    }
    if (!av_more(b, up, id)) {
        return CF_FALSE;
    }
    parent = &b->s->is[up];
    if (at == AV_ITEM) {
        parent->item = *id;
    } else {
        if (parent->last == 0u) {
            parent->first = *id;
        } else {
            b->s->is[parent->last].next = *id;
        }
        parent->last = *id;
        ++parent->n;
    }
    return CF_TRUE;
}

static cf_bool av_symbol(av_build* b, unsigned type, const char* p, size_t n) {
    av_schema* s = b->s;

    if (s->nsymbols == s->csymbols) {
        const size_t cap  = (s->csymbols == 0u) ? 16u : (s->csymbols * 2u);
        av_str*      more = (av_str*)cfi_bin_work(b->b, cap * sizeof *more);

        if (more == NULL) {
            return av_no_room(b);
        }
        if (s->nsymbols != 0u) {
            (void)memcpy(more, s->symbols, s->nsymbols * sizeof *more);
        }
        s->symbols  = more;
        s->csymbols = cap;
    }
    av_copy(b, &s->symbols[s->nsymbols], p, n);
    ++s->nsymbols;
    ++s->is[type].n;
    return CF_TRUE;
}

/* What the next value is for. */
static av_place av_where(const av_build* b, const char* name, size_t n) {
    static const struct {
        const char* name;
        av_place    place;
    } attributes[] = {{"type", AV_TYPE},       {"name", AV_NAME},
                      {"namespace", AV_SPACE}, {"fields", AV_FIELDS},
                      {"symbols", AV_SYMBOLS}, {"items", AV_ITEM},
                      {"values", AV_ITEM}};
    av_place place = AV_SKIP;
    av_str   key;
    size_t   i;

    if (b->depth < 0) {
        return AV_TOP;
    }
    key.p = name;
    key.n = n;
    switch ((int)b->stack[b->depth].in) {
    case AV_OF_TYPE:
        for (i = 0u; i < (sizeof(attributes) / sizeof(attributes[0])); ++i) {
            if (av_is(&key, attributes[i].name, strlen(attributes[i].name)) !=
                CF_FALSE) {
                place = attributes[i].place;
            }
        }
        break;
    case AV_OF_FIELD:
        if (av_is(&key, "name", 4u) != CF_FALSE) {
            place = AV_LABEL;
        } else if (av_is(&key, "type", 4u) != CF_FALSE) {
            place = AV_INTO;
        } else {
            place = AV_SKIP;
        }
        break;
    case AV_FIELDS:
        place = AV_FIELD;
        break;
    case AV_BRANCH:
        place = AV_BRANCH;
        break;
    case AV_SYMBOLS:
        place = AV_SYMBOL;
        break;
    default:
        place = AV_SKIP;
        break;
    }
    return place;
}

static cf_bool av_push(av_build* b, av_place in, unsigned type) {
    if ((b->depth + 1) >= av_json_depth) {
        return av_bad(b, CF_REASON_DEPTH,
                      "an Avro schema nested deeper than the limit");
    }
    ++b->depth;
    b->stack[b->depth].in   = in;
    b->stack[b->depth].type = type;
    return CF_TRUE;
}

static cf_bool av_wrong(av_build* b) {
    return av_bad(b, CF_REASON_SYNTAX,
                  "an Avro schema with an attribute of the wrong kind");
}

/* The type that a value in the place `at` describes: a new one, or a field's own. */
static cf_bool av_described(av_build* b, av_place at, unsigned in, unsigned* type) {
    if (at == AV_TOP) {
        return av_more(b, 0u, type);
    }
    if (at == AV_INTO) {
        *type = in;
        return av_once(b, in, AV_HAS_INTO);
    }
    return av_child(b, in, at, type);
}

static cf_bool av_begin_table(void* ctx, const char* name, size_t n) {
    av_build*      b    = (av_build*)ctx;
    const av_place at   = av_where(b, name, n);
    const unsigned in   = (b->depth < 0) ? 0u : b->stack[b->depth].type;
    unsigned       type = 0u;

    switch ((int)at) {
    case AV_SKIP:
        return av_push(b, AV_SKIP, in);
    case AV_TOP:
    case AV_ITEM:
    case AV_INTO:
    case AV_BRANCH:
        return (av_described(b, at, in, &type) && av_push(b, AV_OF_TYPE, type))
                   ? CF_TRUE
                   : CF_FALSE;
    case AV_FIELD:
        return (av_child(b, in, at, &type) && av_push(b, AV_OF_FIELD, type)) ? CF_TRUE
                                                                             : CF_FALSE;
    default:
        return av_wrong(b);
    }
}

static cf_bool av_begin_array(void* ctx, const char* name, size_t n) {
    av_build*      b    = (av_build*)ctx;
    const av_place at   = av_where(b, name, n);
    const unsigned in   = (b->depth < 0) ? 0u : b->stack[b->depth].type;
    unsigned       type = 0u;

    switch ((int)at) {
    case AV_SKIP:
        return av_push(b, AV_SKIP, in);
    case AV_BRANCH:
        return av_bad(b, CF_REASON_SYNTAX, "a union immediately inside a union");
    case AV_ITEM:
    case AV_INTO:
        if (!av_described(b, at, in, &type)) {
            return CF_FALSE;
        }
        b->s->is[type].kind = AV_UNION;
        return av_push(b, AV_BRANCH, type);
    case AV_FIELDS:
        return (av_once(b, in, AV_HAS_FIELDS) && av_push(b, AV_FIELDS, in)) ? CF_TRUE
                                                                            : CF_FALSE;
    case AV_SYMBOLS:
        b->s->is[in].base = b->s->nsymbols;
        return (av_once(b, in, AV_HAS_SYMBOLS) && av_push(b, AV_SYMBOLS, in))
                   ? CF_TRUE
                   : CF_FALSE;
    default:
        return av_wrong(b);
    }
}

static cf_bool av_end(void* ctx) {
    av_build* b = (av_build*)ctx;

    --b->depth;
    return CF_TRUE;
}

/* A type by one word: a kind, or the name of a type. */
static void av_word(av_build* b, unsigned type, const cf_text* w, cf_bool object) {
    static const char* const av_kinds[] = {
        "null",   "boolean", "int",  "long",  "float", "double", "bytes",
        "string", "record",  "enum", "array", "map",   "fixed"};
    const size_t known = (object != CF_FALSE) ? (sizeof(av_kinds) / sizeof(av_kinds[0]))
                                              : ((size_t)AV_STRING);
    av_type*     t     = &b->s->is[type];
    av_str       word;
    size_t       i;

    word.p = w->p;
    word.n = w->n;
    for (i = 0u; i < known; ++i) {
        if (av_is(&word, av_kinds[i], strlen(av_kinds[i])) != CF_FALSE) {
            t->kind = (av_kind)(i + 1u);
            return;
        }
    }
    t->kind = AV_REF;
    av_copy(b, &t->name, w->p, w->n);
}

static cf_bool av_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* where) {
    av_build*      b    = (av_build*)ctx;
    const av_place at   = av_where(b, name, n);
    const unsigned in   = (b->depth < 0) ? 0u : b->stack[b->depth].type;
    unsigned       type = 0u;

    (void)textual;
    (void)where;
    if (at == AV_SKIP) {
        return CF_TRUE;
    }
    if (v->type != CF_TYPE_TEXT) {
        return av_wrong(b);
    }
    switch ((int)at) {
    case AV_TYPE:
        if (!av_once(b, in, AV_HAS_TYPE)) {
            return CF_FALSE;
        }
        av_word(b, in, &v->u.t, CF_TRUE);
        return CF_TRUE;
    case AV_NAME:
        if (!av_once(b, in, AV_HAS_NAME)) {
            return CF_FALSE;
        }
        if (b->s->is[in].kind != AV_REF) { /* whose name is the other type's */
            av_copy(b, &b->s->is[in].name, v->u.t.p, v->u.t.n);
        }
        return CF_TRUE;
    case AV_SPACE:
        if (!av_once(b, in, AV_HAS_SPACE)) {
            return CF_FALSE;
        }
        av_copy(b, &b->s->is[in].space, v->u.t.p, v->u.t.n);
        return CF_TRUE;
    case AV_LABEL:
        if (!av_once(b, in, AV_HAS_LABEL)) {
            return CF_FALSE;
        }
        av_copy(b, &b->s->is[in].label, v->u.t.p, v->u.t.n);
        return CF_TRUE;
    case AV_ITEM:
    case AV_INTO:
    case AV_BRANCH:
        if (!av_described(b, at, in, &type)) {
            return CF_FALSE;
        }
        av_word(b, type, &v->u.t, CF_FALSE);
        return CF_TRUE;
    case AV_SYMBOL:
        return av_symbol(b, in, v->u.t.p, v->u.t.n);
    default:
        return av_wrong(b);
    }
}

static char* av_reserve_text(void* ctx, size_t n) {
    av_build* b = (av_build*)ctx;

    if (b->text.cap < n) {
        char* more = (char*)cfi_bin_work(b->b, n * 2u);

        if (more == NULL) {
            return NULL;
        }
        b->text.p   = more;
        b->text.cap = n * 2u;
    }
    return b->text.p;
}

static void* av_reserve_work(void* ctx, size_t n) {
    return cfi_bin_work(((av_build*)ctx)->b, n);
}

/* ------------------------------------------------------------------ *
 * The names of the schema, found
 * ------------------------------------------------------------------ */

static cf_bool av_named(const av_type* t) {
    return ((t->kind == AV_RECORD) || (t->kind == AV_ENUM) || (t->kind == AV_FIXED))
               ? CF_TRUE
               : CF_FALSE;
}

/* A name with a dot has its namespace in it; one without is in the namespace that it
   says, or in the one around it. */
static void av_full(const av_schema* s, unsigned id) {
    av_type* t = &s->is[id];
    size_t   dot;

    if (((av_named(t) == CF_FALSE) || ((t->has & AV_HAS_SPACE) == 0u)) && (id != 0u)) {
        t->space = s->is[t->up].space;
    }
    if ((av_named(t) == CF_FALSE) && (t->kind != AV_REF)) {
        return;
    }
    for (dot = t->name.n; dot != 0u; --dot) {
        if (t->name.p[dot - 1u] == '.') {
            t->space.p = t->name.p;
            t->space.n = dot - 1u;
            t->name.p  = &t->name.p[dot];
            t->name.n -= dot;
            break;
        }
    }
}

/* The type of the name of `id` before `upto`; `upto` when there is none. */
static unsigned av_find(const av_schema* s, unsigned id, unsigned upto) {
    const av_type* want = &s->is[id];
    unsigned       i;

    for (i = 0u; i < upto; ++i) {
        const av_type* t = &s->is[i];

        if (av_named(t) && av_is(&t->name, want->name.p, want->name.n) &&
            av_is(&t->space, want->space.p, want->space.n)) {
            break;
        }
    }
    return i;
}

/* A type has what its kind needs, and no list of another kind's. */
static cf_bool av_whole(const av_type* t) {
    const unsigned lists = AV_HAS_FIELDS | AV_HAS_SYMBOLS | AV_HAS_ITEM;
    unsigned       needs = 0u;

    switch ((int)t->kind) {
    case AV_RECORD:
        needs = AV_HAS_NAME | AV_HAS_FIELDS;
        break;
    case AV_ENUM:
        needs = AV_HAS_NAME | AV_HAS_SYMBOLS;
        break;
    case AV_FIXED:
        needs = AV_HAS_NAME;
        break;
    case AV_ARRAY:
    case AV_MAP:
        needs = AV_HAS_ITEM;
        break;
    default:
        needs = 0u;
        break;
    }
    return (((t->has & needs) == needs) && ((t->has & lists & ~needs) == 0u))
               ? CF_TRUE
               : CF_FALSE;
}

/* No field of the record before `k` has its name; a schema has 1024 types at most. */
static cf_bool av_apart(const av_schema* a, const av_type* t, unsigned k) {
    const av_str* const label = &a->is[k].label;
    unsigned            i     = t->first;

    while ((i != k) && !av_is(&a->is[i].label, label->p, label->n)) {
        i = a->is[i].next;
    }
    return (i == k) ? CF_TRUE : CF_FALSE;
}

/* The table is whole: every type has what it needs, every name is found, and the
   fields and the branches have numbers. */
static cf_bool av_link(av_scan* s, size_t start) {
    av_schema* a    = &s->s;
    size_t     kids = 0u;
    unsigned   i;

    a->kids = (unsigned*)cfi_bin_work(&s->b, ((size_t)a->n + 1u) * sizeof *a->kids);
    if (a->kids == NULL) {
        return cfi_bin_fail(&s->b, start, CF_REASON_STORAGE,
                            "an Avro schema needs work storage of its sink, which "
                            "lends none");
    }
    for (i = 0u; i < a->n; ++i) {
        av_type*      t = &a->is[i];
        const cf_bool field =
            ((i != 0u) && (a->is[t->up].kind == AV_RECORD) && (a->is[t->up].item != i))
                ? CF_TRUE
                : CF_FALSE;

        if (t->kind == AV_NONE) {
            return av_syntax(s, start,
                             "an Avro schema with no type where one has to be");
        }
        if (!av_whole(t) || ((field != CF_FALSE) && ((t->has & AV_HAS_LABEL) == 0u))) {
            return av_syntax(s, start,
                             "an Avro type without its name, fields, symbols, items or "
                             "values, or with another kind's");
        }
        av_full(a, i);
        if (av_named(t) && (av_find(a, i, i) != i)) {
            return av_syntax(s, start, "an Avro schema that defines a name twice");
        }
        if ((t->kind == AV_RECORD) || (t->kind == AV_UNION)) {
            unsigned k;

            t->base = kids;
            for (k = t->first; k != 0u; k = a->is[k].next) {
                if ((t->kind == AV_RECORD) && !av_apart(a, t, k)) {
                    return av_syntax(s, start,
                                     "an Avro record with two fields of one "
                                     "name");
                }
                a->kids[kids] = k;
                ++kids;
            }
        }
    }
    for (i = 0u; i < a->n; ++i) {
        av_type* t = &a->is[i];

        if (t->kind == AV_REF) {
            t->item = av_find(a, i, a->n);
            if (t->item == a->n) {
                (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                                   "%s, byte %zu: an Avro schema that does not define "
                                   "'%S'",
                                   s->b.name, start, t->name.p, t->name.n);
                cf_error_place_at(s->b.err, CF_REASON_SYNTAX, 0, 0, start);
                return CF_FALSE;
            }
        }
    }
    return CF_TRUE;
}

/* The schema, the `n` bytes of JSON at `p`, which are not kept. */
static cf_bool av_read_schema(av_scan* s, size_t start, const char* p, size_t n) {
    const cf_codec* json = cf_codec_by_name("json");
    char            name[128];
    cf_doc_sink     sink;
    cf_blob         in;
    av_build        b;

    (void)memset(&b, 0, sizeof b);
    (void)memset(&sink, 0, sizeof sink);
    b.b     = &s->b;
    b.s     = &s->s;
    b.depth = -1;
    b.pool  = (char*)cfi_bin_work(&s->b, n + 1u);
    b.stack = (av_level*)cfi_bin_work(&s->b, (size_t)av_json_depth * sizeof *b.stack);
    if ((b.pool == NULL) || (b.stack == NULL)) {
        return cfi_bin_fail(&s->b, start, CF_REASON_STORAGE,
                            "an Avro schema needs work storage of its sink, which "
                            "lends none");
    }
    sink.size         = sizeof sink;
    sink.begin_table  = av_begin_table;
    sink.begin_array  = av_begin_array;
    sink.scalar       = av_scalar;
    sink.end          = av_end;
    sink.ctx          = &b;
    sink.reserve_text = av_reserve_text;
    sink.reserve_work = av_reserve_work;
    sink.max_depth    = (size_t)av_json_depth;
    (void)cf_fmt(name, sizeof name, "%s, the schema", s->b.name);
    cf_blob_mem(&in, p, n, name);
    if ((json == NULL) || !json->decode(&in, &sink, s->b.err)) {
        if (b.bad != NULL) {
            return cfi_bin_fail(&s->b, start, b.reason, b.bad);
        }
        return CF_FALSE;
    }
    if ((s->s.n == 0u) || (s->s.is[0].kind != AV_RECORD)) {
        return cfi_bin_fail(&s->b, start, CF_REASON_TOP_LEVEL,
                            "an Avro file whose top is not a record");
    }
    s->known = CF_TRUE;
    return av_link(s, start);
}

/* ------------------------------------------------------------------ *
 * Numbers and strings
 * ------------------------------------------------------------------ */

/* A zigzag number, seven bits in each byte, the low ones first. */
static cf_bool av_long(av_scan* s, size_t start, cf_i64* i) {
    cf_u64   z     = 0u;
    unsigned shift = 0u;
    unsigned c     = 0x80u;
    cf_u64   half;

    if (cfi_view_left(&s->b.v) >= 8u) {
        const size_t n = cfi_varint_near(s->b.v.p, &z);

        if (n != 0u) {
            s->b.v.p = &s->b.v.p[n];
            c        = 0u;
        }
    }
    while (c >= 0x80u) {
        if (!cfi_bin_next(&s->b, start, &c)) {
            return CF_FALSE;
        }
        if ((shift == 63u) && (c > 1u)) {
            return cfi_bin_fail(&s->b, start, CF_REASON_NUMBER_RANGE,
                                "a number past 64 bits");
        }
        z |= (cf_u64)(c & 0x7Fu) << shift;
        shift += 7u;
    }
    half = z >> 1;
    *i   = ((z & 1u) != 0u) ? (-(cf_i64)half - 1) : (cf_i64)half;
    return CF_TRUE;
}

static cf_bool av_size(av_scan* s, size_t start, cf_u64* n) {
    cf_i64 i = 0;

    if (!av_long(s, start, &i)) {
        return CF_FALSE;
    }
    if (i < 0) {
        return av_syntax(s, start, "a negative size");
    }
    *n = (cf_u64)i;
    return CF_TRUE;
}

static cf_bool av_text(av_scan* s, size_t start, cfi_gather* g, cf_bool kept,
                       const char** p, size_t* len) {
    cf_u64 n = 0u;

    return (av_size(s, start, &n) && cfi_bin_text(&s->b, start, n, g, kept, p, len))
               ? CF_TRUE
               : CF_FALSE;
}

/* The count of a block, 0 for the last; `*ends` where one that says its size ends. */
static cf_bool av_block(av_scan* s, cf_u64* n, cf_bool* sized, size_t* ends) {
    const size_t start = av_at(s);
    cf_i64       count = 0;
    cf_u64       size  = 0u;

    if (!av_long(s, start, &count)) {
        return CF_FALSE;
    }
    *sized = CF_FALSE;
    if (count >= 0) {
        *n = (cf_u64)count;
        return CF_TRUE;
    }
    if (!av_size(s, start, &size)) {
        return CF_FALSE;
    }
    if (size > (cf_u64)((size_t)-1 - av_at(s))) {
        return av_syntax(s, start, "a block past the end of memory");
    }
    *n     = (cf_u64)(-(count + 1)) + 1u;
    *sized = CF_TRUE;
    *ends  = av_at(s) + (size_t)size;
    return CF_TRUE;
}

/* A block that said its size had it. */
static cf_bool av_measured(av_scan* s, cf_bool sized, size_t ends) {
    return ((sized == CF_FALSE) || (av_at(s) == ends))
               ? CF_TRUE
               : av_syntax(s, av_at(s),
                           "a block whose values do not end where it says");
}

/* ------------------------------------------------------------------ *
 * The header
 * ------------------------------------------------------------------ */

/* Past `n` bytes that nothing here reads. */
static cf_bool av_past(av_scan* s, size_t start, cf_u64 n) {
    cf_u64 left = n;

    while (left != 0u) {
        size_t part;

        if (!cfi_view_has(&s->b.v, 1u)) {
            return cfi_bin_fail(&s->b, start, CF_REASON_TRUNCATED,
                                "the document ends inside a value");
        }
        part = cfi_view_left(&s->b.v);
        if ((cf_u64)part > left) {
            part = (size_t)left;
        }
        s->b.v.p = &s->b.v.p[part];
        left -= (cf_u64)part;
    }
    return CF_TRUE;
}

/* One entry of the header's map. */
static cf_bool av_meta(av_scan* s) {
    const size_t start = av_at(s);
    const char*  p     = NULL;
    size_t       n     = 0u;
    size_t       at;
    av_str       key;

    key.p = NULL;
    key.n = 0u;
    if (!av_text(s, start, &s->b.key, CF_TRUE, &key.p, &key.n)) {
        return CF_FALSE;
    }
    at = av_at(s);
    if (av_is(&key, "avro.schema", 11u) != CF_FALSE) {
        if (s->known != CF_FALSE) {
            return av_syntax(s, start, "a second schema");
        }
        return (av_text(s, at, &s->b.text, CF_TRUE, &p, &n) &&
                av_read_schema(s, at, p, n))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    if (av_is(&key, "avro.codec", 10u) != CF_FALSE) {
        if (!av_text(s, at, &s->b.text, CF_TRUE, &p, &n)) {
            return CF_FALSE;
        }
        if ((n != 4u) || (memcmp(p, "null", 4u) != 0)) {
            (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                               "%s, byte %zu: the codec '%S', which needs a "
                               "decompressor this library does not carry",
                               s->b.name, at, p, n);
            cf_error_place_at(s->b.err, CF_REASON_UNSUPPORTED, 0, 0, at);
            return CF_FALSE;
        }
        return CF_TRUE;
    }
    {
        cf_u64 size = 0u;

        return (av_size(s, at, &size) && av_past(s, at, size)) ? CF_TRUE : CF_FALSE;
    }
}

/* The four bytes a container begins with. */
static cf_bool av_magic(av_scan* s) {
    if (!cfi_view_has(&s->b.v, 1u)) {
        if (!cfi_view_ended(&s->b.v)) {
            return CF_FALSE;
        }
        (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                           "%s: the document is empty", s->b.name);
        cf_error_place_at(s->b.err, CF_REASON_EMPTY, 0, 0, 0);
        return CF_FALSE;
    }
    if (!cfi_view_has(&s->b.v, 4u) && !cfi_view_ended(&s->b.v)) {
        return CF_FALSE;
    }
    if ((cfi_view_left(&s->b.v) < 4u) || (memcmp(s->b.v.p, "Obj\1", 4u) != 0)) {
        return av_syntax(s, 0u, "an Avro container begins with Obj and the version 1");
    }
    s->b.v.p = &s->b.v.p[4];
    return CF_TRUE;
}

static cf_bool av_header(av_scan* s) {
    cf_u64  n     = 0u;
    size_t  ends  = 0u;
    cf_bool sized = CF_FALSE;

    if (!av_magic(s)) {
        return CF_FALSE;
    }
    do {
        cf_u64 left;

        if (!av_block(s, &n, &sized, &ends)) {
            return CF_FALSE;
        }
        for (left = n; left != 0u; --left) {
            if (!av_meta(s)) {
                return CF_FALSE;
            }
        }
        if (!av_measured(s, sized, ends)) {
            return CF_FALSE;
        }
    } while (n != 0u);
    if (s->known == CF_FALSE) {
        return av_syntax(s, av_at(s), "an Avro header without a schema");
    }
    if (!cfi_view_has(&s->b.v, AV_SYNC)) {
        return cfi_bin_fail(&s->b, av_at(s), CF_REASON_TRUNCATED,
                            "the document ends inside its sync marker");
    }
    (void)memcpy(s->sync, s->b.v.p, AV_SYNC);
    s->b.v.p = &s->b.v.p[AV_SYNC];
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * The data
 * ------------------------------------------------------------------ */

/* A value that took no byte: a few are a schema's, a great many are a bomb. */
static cf_bool av_hollow(av_scan* s, size_t start) {
    if (av_at(s) != start) {
        return CF_TRUE;
    }
    ++s->hollow;
    return ((s->hollow < AV_HOLLOW_MAX) || ((s->hollow - AV_HOLLOW_MAX) <= start))
               ? CF_TRUE
               : cfi_bin_fail(&s->b, start, CF_REASON_BUDGET,
                              "more values that take no byte than the document has "
                              "bytes");
}

static cf_bool av_open_one(av_scan* s, size_t start, unsigned type, const char* name,
                           size_t nlen) {
    const cf_doc_sink* out   = s->b.out;
    const cf_bool      array = (s->s.is[type].kind == AV_ARRAY) ? CF_TRUE : CF_FALSE;
    cf_bool            opened;

    if ((s->depth + 1) >= CF_MAX_DEPTH) {
        return cfi_bin_deep(&s->b, start);
    }
    opened = (array != CF_FALSE) ? out->begin_array(out->ctx, name, nlen)
                                 : out->begin_table(out->ctx, name, nlen);
    if (!opened) {
        return cfi_bin_refused(&s->b, start, name, nlen);
    }
    ++s->depth;
    (void)memset(&s->stack[s->depth], 0, sizeof s->stack[s->depth]);
    s->stack[s->depth].type = type;
    return CF_TRUE;
}

static cf_bool av_boolean(av_scan* s, size_t start, const char* name, size_t nlen) {
    unsigned c = 0u;
    cf_value v;

    if (!cfi_bin_next(&s->b, start, &c)) {
        return CF_FALSE;
    }
    if (c > 1u) {
        return cfi_bin_fail_u(&s->b, start, CF_REASON_SYNTAX, "a boolean of", c);
    }
    cf_value_bool(&v, (c == 1u) ? CF_TRUE : CF_FALSE);
    return cfi_bin_emit(&s->b, start, name, nlen, &v, CF_FALSE);
}

static cf_bool av_number(av_scan* s, size_t start, cf_bool narrow, const char* name,
                         size_t nlen) {
    cf_i64   i = 0;
    cf_value v;

    if (!av_long(s, start, &i)) {
        return CF_FALSE;
    }
    if ((narrow != CF_FALSE) &&
        ((i > (cf_i64)2147483647) || (i < (-(cf_i64)2147483647 - 1)))) {
        return cfi_bin_fail(&s->b, start, CF_REASON_NUMBER_RANGE,
                            "an int past 32 bits");
    }
    cf_value_int(&v, i);
    return cfi_bin_give(&s->b, start, name, nlen, &v, CF_FALSE);
}

#if CF_WITH_REAL
/* `n` bytes, the low ones first. */
static cf_bool av_real(av_scan* s, size_t start, size_t n, const char* name,
                       size_t nlen) {
    cf_u64 bits = 0u;
    size_t i;

    if (!cfi_view_has(&s->b.v, n)) {
        return cfi_bin_fail(&s->b, start, CF_REASON_TRUNCATED,
                            "the document ends inside a value");
    }
    for (i = n; i != 0u; --i) {
        bits = (bits << 8) | (cf_u64)s->b.v.p[i - 1u];
    }
    s->b.v.p = &s->b.v.p[n];
    if (n == 8u) {
        return cfi_bin_bits(&s->b, start, bits, name, nlen);
    }
    return cfi_bin_real(&s->b, start,
                        cf_f64_from_f32_bits((cf_u32)(bits & 0xFFFFFFFFu)), name, nlen);
}
#endif

static cf_bool av_enum(av_scan* s, size_t start, const av_type* t, const char* name,
                       size_t nlen) {
    cf_i64        i = 0;
    cf_value      v;
    const av_str* symbol;

    if (!av_long(s, start, &i)) {
        return CF_FALSE;
    }
    if ((i < 0) || ((cf_u64)i >= (cf_u64)t->n)) {
        return cfi_bin_fail_u(&s->b, start, CF_REASON_SYNTAX,
                              "an enum's number past its symbols, which are",
                              (cf_u64)t->n);
    }
    symbol = &s->s.symbols[t->base + (size_t)i];
    if (!cfi_bin_share(&s->b, start, symbol->n)) {
        return CF_FALSE;
    }
    cf_value_text(&v, symbol->p, symbol->n);
    return cfi_bin_emit(&s->b, start, name, nlen, &v, CF_FALSE);
}

/* The branch that a union's value is of. */
static cf_bool av_branch(av_scan* s, size_t start, unsigned* type) {
    const av_type* t = &s->s.is[*type];
    cf_i64         i = 0;

    if (!av_long(s, start, &i)) {
        return CF_FALSE;
    }
    if ((i < 0) || ((cf_u64)i >= (cf_u64)t->n)) {
        return cfi_bin_fail_u(&s->b, start, CF_REASON_SYNTAX,
                              "a union's number past its branches, which are",
                              (cf_u64)t->n);
    }
    *type = s->s.kids[t->base + (size_t)i];
    return CF_TRUE;
}

static cf_bool av_unsupported(av_scan* s, size_t start, const char* what) {
    return cfi_bin_fail(&s->b, start, CF_REASON_UNSUPPORTED, what);
}

/* The value at the cursor, of the type numbered `of`. */
static cf_bool av_value(av_scan* s, unsigned of, const char* name, size_t nlen) {
    const size_t   start = av_at(s);
    unsigned       type  = of;
    const char*    p     = NULL;
    size_t         n     = 0u;
    const av_type* t;
    cf_value       v;

    if ((s->s.is[type].kind == AV_UNION) && !av_branch(s, start, &type)) {
        return CF_FALSE;
    }
    if (s->s.is[type].kind == AV_REF) {
        type = s->s.is[type].item;
    }
    t = &s->s.is[type];
    switch ((int)t->kind) {
    case AV_NULL:
        cf_value_null(&v);
        return (av_hollow(s, start) &&
                cfi_bin_emit(&s->b, start, name, nlen, &v, CF_FALSE))
                   ? CF_TRUE
                   : CF_FALSE;
    case AV_BOOLEAN:
        return av_boolean(s, start, name, nlen);
    case AV_INT:
    case AV_LONG:
        return av_number(s, start, (t->kind == AV_INT) ? CF_TRUE : CF_FALSE, name,
                         nlen);
    case AV_FLOAT:
    case AV_DOUBLE:
#if CF_WITH_REAL
        return av_real(s, start, (t->kind == AV_FLOAT) ? 4u : 8u, name, nlen);
#else
        return av_unsupported(s, start, "this build has no floating point support");
#endif
    case AV_STRING:
        if (!av_text(s, start, &s->b.text, CF_FALSE, &p, &n)) {
            return CF_FALSE;
        }
        cf_value_text(&v, p, n);
        return cfi_bin_emit(&s->b, start, name, nlen, &v, CF_FALSE);
    case AV_ENUM:
        return av_enum(s, start, t, name, nlen);
    case AV_BYTES:
        return av_unsupported(s, start, "bytes, which a configuration has no type for");
    case AV_FIXED:
        return av_unsupported(s, start,
                              "a fixed, which a configuration has no type for");
    default: /* a record, an array and a map */
        return (((t->kind != AV_RECORD) || (t->n != 0u) || av_hollow(s, start)) &&
                av_open_one(s, start, type, name, nlen))
                   ? CF_TRUE
                   : CF_FALSE;
    }
}

/* The next item of an array or a map, or its end, which sets `*done`. */
static cf_bool av_item(av_scan* s, av_open* o, cf_bool* done) {
    const av_type* t    = &s->s.is[o->type];
    const char*    key  = NULL;
    size_t         klen = 0u;

    if (o->left == 0u) {
        if (!av_measured(s, o->sized, o->ends) ||
            !av_block(s, &o->left, &o->sized, &o->ends)) {
            return CF_FALSE;
        }
        if (o->left == 0u) {
            *done = CF_TRUE;
            return av_measured(s, o->sized, o->ends);
        }
    }
    --o->left;
    if ((t->kind == AV_MAP) && !av_text(s, av_at(s), &s->b.key, CF_TRUE, &key, &klen)) {
        return CF_FALSE;
    }
    return av_value(s, t->item, key, klen);
}

/* The record at the cursor. */
static cf_bool av_datum(av_scan* s) {
    if (!av_open_one(s, av_at(s), 0u, NULL, 0u)) {
        return CF_FALSE;
    }
    while (s->depth >= 0) {
        av_open*       o    = &s->stack[s->depth];
        const av_type* t    = &s->s.is[o->type];
        cf_bool        done = CF_FALSE;

        if (t->kind != AV_RECORD) {
            if (!av_item(s, o, &done)) {
                return CF_FALSE;
            }
        } else if (o->i < t->n) {
            const unsigned field = s->s.kids[t->base + o->i];
            const av_str*  label = &s->s.is[field].label;

            ++o->i;
            if (!cfi_bin_share(&s->b, av_at(s), label->n) ||
                !av_value(s, field, label->p, label->n)) {
                return CF_FALSE;
            }
        } else {
            done = CF_TRUE;
        }
        if (done != CF_FALSE) {
            --s->depth;
            if (!s->b.out->end(s->b.out->ctx)) {
                return cfi_bin_unrecorded(&s->b);
            }
        }
    }
    return CF_TRUE;
}

/* A block of records: how many it has, 0 or 1. */
static cf_bool av_records(av_scan* s, cf_bool* had) {
    const size_t start = av_at(s);
    cf_u64       n     = 0u;
    cf_u64       size  = 0u;
    size_t       ends;

    if (!av_size(s, start, &n) || !av_size(s, av_at(s), &size)) {
        return CF_FALSE;
    }
    if (size > (cf_u64)((size_t)-1 - av_at(s))) {
        return av_syntax(s, start, "a block past the end of memory");
    }
    ends = av_at(s) + (size_t)size;
    if (n > 1u) {
        return cfi_bin_fail_u(&s->b, start, CF_REASON_STRUCTURE,
                              "a configuration is one record, and this block has", n);
    }
    if (n == 1u) {
        if (*had != CF_FALSE) {
            return cfi_bin_fail(&s->b, start, CF_REASON_STRUCTURE,
                                "a configuration is one record, and this is a second");
        }
        *had = CF_TRUE;
        if (!av_datum(s)) {
            return CF_FALSE;
        }
    }
    if (!av_measured(s, CF_TRUE, ends)) {
        return CF_FALSE;
    }
    if (!cfi_view_has(&s->b.v, AV_SYNC)) {
        return cfi_bin_fail(&s->b, ends, CF_REASON_TRUNCATED,
                            "the document ends inside its sync marker");
    }
    if (memcmp(s->b.v.p, s->sync, AV_SYNC) != 0) {
        return av_syntax(s, ends, "a block whose sync marker is not the file's");
    }
    s->b.v.p = &s->b.v.p[AV_SYNC];
    return CF_TRUE;
}

static cf_bool av_document(av_scan* s) {
    cf_bool had = CF_FALSE;

    s->depth  = -1;
    s->known  = CF_FALSE;
    s->hollow = 0u;
    (void)memset(&s->s, 0, sizeof s->s);
    s->stack = (av_open*)cfi_bin_work(&s->b, (size_t)CF_MAX_DEPTH * sizeof *s->stack);
    if (s->stack == NULL) {
        return cfi_bin_fail(&s->b, 0u, CF_REASON_STORAGE,
                            "an Avro file needs work storage of its sink, which lends "
                            "none");
    }
    if (!av_header(s)) {
        return CF_FALSE;
    }
    while (cfi_view_has(&s->b.v, 1u) != CF_FALSE) {
        if (!av_records(s, &had)) {
            return CF_FALSE;
        }
    }
    if ((had == CF_FALSE) && cfi_view_ended(&s->b.v)) {
        return cfi_bin_fail(&s->b, av_at(s), CF_REASON_EMPTY,
                            "a container of no record: a configuration is one");
    }
    return cfi_bin_end(&s->b);
}

#if CF_WITH_STREAM
/* The same document from a feed. */
static cf_bool av_decode_stream(const cf_codec* self, cf_feed* in,
                                const cf_doc_sink* out, cf_error* err) {
    cfi_window w;
    av_scan    s;

    (void)self;
    if (!cfi_bin_feed(&s.b, &w, in, out, "Avro", err)) {
        return CF_FALSE;
    }
    return av_document(&s);
}
#define AV_STREAM av_decode_stream
#else
#define AV_STREAM NULL
#endif

static cf_bool av_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    av_scan s;

    cfi_bin_blob(&s.b, in, out, "Avro", "<avro>", err);
    return av_document(&s);
}

#if CF_WITH_EMIT && CF_WITH_DOM
#define AV_WRITES CF_CODEC_WRITE
#define AV_TREE cfi_avro_encode
#else
#define AV_WRITES 0u
#define AV_TREE NULL
#endif

const cf_codec cf_codec_avro = {sizeof(cf_codec),
                                "avro",
                                ".avro",
                                CF_CODEC_READ | CF_CODEC_TYPED | CF_CODEC_ARRAYS |
                                    CF_CODEC_BINARY | AV_WRITES,
                                av_decode,
                                NULL,
                                0,
                                NULL,
                                NULL,
                                AV_STREAM,
                                AV_TREE};

#endif /* CF_WITH_AVRO */
