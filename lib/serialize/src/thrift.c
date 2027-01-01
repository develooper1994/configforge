/*
 * thrift.c - Apache Thrift's binary and compact protocols, read by a schema that the
 * program holds: what `thrift --gen json:merge` writes of its .thrift files (D-264).
 * C89.
 *
 * The schema is read with each document, by the library's own JSON reader, into tables
 * in the sink's work storage; a struct and an enum are put in order when a value needs
 * them. The document is one struct, as Thrift's serializers write it, without a
 * message's header. It is read as it comes: a field to the sink when its bytes are met,
 * a stack of what is open and no call stack.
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

#if CF_WITH_THRIFT

typedef enum th_kind {
    TH_NONE = 0,
    TH_BOOL,
    TH_BYTE,
    TH_I16,
    TH_I32,
    TH_I64,
    TH_DOUBLE,
    TH_STRING,
    TH_UUID,
    TH_STRUCT,
    TH_LIST,
    TH_SET,
    TH_MAP,
    TH_BINARY, /* a string's bytes on the wire, */
    TH_ENUM    /* and an i32's: only a schema says these */
} th_kind;

typedef struct th_str {
    const char* p;
    size_t      n;
} th_str;

/* A type. Number 0 is none. */
typedef struct th_type {
    th_kind  kind;
    unsigned key;  /* of a map */
    unsigned elem; /* of a map, a list and a set */
    th_str   name; /* of a struct and an enum */
    unsigned is;   /* and which it is, from 1 when it was found */
} th_type;

typedef struct th_field {
    th_str   name;
    cf_i64   id;
    cf_bool  numbered; /* the schema said the id */
    cf_bool  required;
    unsigned type;
} th_field;

typedef struct th_symbol {
    th_str name;
    cf_i64 number;
} th_symbol;

/* A struct and its fields, or an enum and its symbols. */
typedef struct th_def {
    th_str   name;
    unsigned first;
    unsigned n;
    unsigned required;
    cf_bool  one;    /* a union, which has one field */
    cf_bool  sorted; /* by their numbers, and looked over */
} th_def;

/* A list that grows. */
typedef struct th_defs {
    th_def*                 is;
    unsigned                n;
    unsigned                cap;
    const cfi_schema_order* by; /* the hash of the name */
} th_defs;

/* What is open in the document. */
typedef struct th_open {
    th_kind  kind;
    cf_bool  past; /* passed over, and nothing of it to the sink */
    unsigned of;   /* the struct, or the type of a list, a set and a map */
    size_t   at;
    /* a struct */
    cf_i64   id;   /* the last field's */
    unsigned next; /* the field that is most likely the next */
    unsigned seen; /* where its bits are in `seen` */
    unsigned had;
    unsigned required;
    /* the others */
    cf_u64       left; /* elements, and entries of a map */
    cf_bool      value;
    th_kind      key; /* what the document says they are */
    th_kind      elem;
    cfi_row_next row;
} th_open;

typedef struct th_scan {
    cfi_bin                b;
    const cf_codec_schema* schema;
    cf_bool                compact;
    th_type*               types;
    unsigned               ntypes;
    unsigned               ctypes;
    th_field*              fields;
    unsigned               nfields;
    unsigned               cfields;
    th_symbol*             symbols;
    unsigned               nsymbols;
    unsigned               csymbols;
    th_defs                structs;
    th_defs                enums;
    th_open*               stack;
    int                    depth;
    unsigned*              seen; /* a bit for each field of each open struct */
    unsigned               nseen;
    unsigned               cseen;
    unsigned               bare;     /* a boolean that its field's head has: 1 or 2 */
    char                   key[40];  /* a map's, when it is a number or a UUID */
    char                   text[40]; /* a UUID */
} th_scan;

static size_t th_at(const th_scan* s) {
    return cfi_view_at(&s->b.v);
}

static cf_bool th_is(const th_str* a, const char* p, size_t n) {
    return ((a->n == n) && ((n == 0u) || (memcmp(a->p, p, n) == 0))) ? CF_TRUE
                                                                     : CF_FALSE;
}

static cf_bool th_same(const char* p, size_t n, const char* word) {
    return ((strlen(word) == n) && ((n == 0u) || (memcmp(p, word, n) == 0))) ? CF_TRUE
                                                                             : CF_FALSE;
}

/* ------------------------------------------------------------------ *
 * The schema looked over, when its codec is made: no storage for more
 * ------------------------------------------------------------------ */

/* Past the string at `*p`, which is what is between its quotes. */
static cf_bool th_quoted(const char** p, const char* end, th_str* s) {
    const char* c = &(*p)[1];

    s->p = c;
    while ((c != end) && (*c != '"')) {
        if (*c == '\\') {
            ++c;
            if (c == end) {
                return CF_FALSE;
            }
        }
        ++c;
    }
    if (c == end) {
        return CF_FALSE;
    }
    s->n = (size_t)(c - s->p);
    *p   = &c[1];
    return CF_TRUE;
}

static cf_bool th_blank(char c) {
    return ((c == ' ') || (c == '\n') || (c == '\t') || (c == '\r')) ? CF_TRUE
                                                                     : CF_FALSE;
}

cf_bool cfi_thrift_check(const cf_codec_schema* schema, cf_error* err) {
    const char* const text  = (const char*)schema->bytes;
    const char* const end   = &text[schema->n];
    const char*       p     = text;
    size_t            deep  = 0u;
    cf_bool           list  = CF_FALSE; /* in "structs" */
    cf_bool           name  = CF_FALSE; /* after the "name" of one */
    cf_bool           found = CF_FALSE;
    cf_bool           ok    = CF_FALSE;
    th_str            s     = {NULL, 0u};

    while ((p != end) && th_blank(*p)) {
        ++p;
    }
    if ((p != end) && (*p == '{')) {
        ok = CF_TRUE;
    }
    while (ok && (p != end)) {
        const char c = *p;

        if (c == '"') {
            ok = th_quoted(&p, end, &s);
            while (ok && (p != end) && th_blank(*p)) {
                ++p;
            }
            if (ok && (p != end) && (*p == ':')) { /* a key */
                if (deep == 1u) {
                    list = th_is(&s, "structs", 7u);
                }
                name = ((deep == 3u) && list && th_is(&s, "name", 4u)) ? CF_TRUE
                                                                       : CF_FALSE;
            } else if (ok && name && th_same(s.p, s.n, schema->message)) {
                found = CF_TRUE;
            } else {
                /* a text that nothing here asks for */
            }
        } else {
            if ((c == '{') || (c == '[')) {
                ++deep;
                name = CF_FALSE;
            } else if ((c == '}') || (c == ']')) {
                if (deep == 0u) {
                    ok = CF_FALSE;
                } else {
                    --deep;
                }
            } else {
                /* a number, a comma, a word */
            }
            ++p;
        }
    }
    if (!ok || (deep != 0u)) {
        return cfi_schema_bad(
            schema, (const unsigned char*)p, CF_REASON_SYNTAX,
            "this is no JSON object, whole, as `thrift --gen json:merge` writes it",
            err);
    }
    if (found == CF_FALSE) {
        (void)cf_error_set(err, CF_E_DEFINITION, NULL, schema->name,
                           "schema '%s': it does not define the struct '%s'",
                           schema->name, schema->message);
        cf_error_place(err, CF_REASON_STRUCTURE, 0, 0);
        return CF_FALSE;
    }
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * The schema's tables, from the events of its JSON
 * ------------------------------------------------------------------ */

/* What an open JSON container is. */
typedef enum th_place {
    TH_SKIP = 0, /* nothing here reads it */
    TH_TOP,
    TH_ENUMS,
    TH_IN_ENUM,
    TH_MEMBERS,
    TH_MEMBER,
    TH_STRUCTS,
    TH_IN_STRUCT,
    TH_FIELDS,
    TH_FIELD,
    TH_OF_TYPE
} th_place;

typedef struct th_level {
    th_place in;
    unsigned type; /* that a field or a type's object says */
} th_level;

typedef struct th_build {
    th_scan*    s;
    th_level*   stack;
    int         depth;
    char*       pool; /* the names: no more than the JSON's own bytes */
    size_t      used;
    cfi_gather  text; /* a string with an escape in it, decoded */
    const char* bad;  /* why it was refused; NULL when it is not this */
} th_build;

static cf_bool th_wrong(th_build* b, const char* what) {
    b->bad = what;
    return CF_FALSE;
}

static void th_copy(th_build* b, th_str* to, const cf_text* t) {
    to->p = &b->pool[b->used];
    to->n = t->n;
    if (t->n != 0u) {
        (void)memcpy(&b->pool[b->used], t->p, t->n);
        b->used += t->n;
    }
}

/* One type more; 0 with the error. */
static unsigned th_more_type(th_scan* s) {
    th_type* const to =
        (th_type*)cfi_schema_room(&s->b, s->types, s->ntypes, &s->ctypes, sizeof *to);

    if (to == NULL) {
        return 0u;
    }
    s->types = to;
    (void)memset(&to[s->ntypes], 0, sizeof *to);
    ++s->ntypes;
    return s->ntypes - 1u;
}

static cf_bool th_more_def(th_scan* s, th_defs* d, unsigned first) {
    th_def* const to =
        (th_def*)cfi_schema_room(&s->b, d->is, d->n, &d->cap, sizeof *to);

    if (to == NULL) {
        return CF_FALSE;
    }
    d->is = to;
    (void)memset(&to[d->n], 0, sizeof *to);
    to[d->n].first = first;
    ++d->n;
    return CF_TRUE;
}

static cf_bool th_more_field(th_scan* s, unsigned* type) {
    th_field* const to = (th_field*)cfi_schema_room(&s->b, s->fields, s->nfields,
                                                    &s->cfields, sizeof *to);

    *type = (to != NULL) ? th_more_type(s) : 0u;
    if (*type == 0u) {
        return CF_FALSE;
    }
    s->fields = to;
    (void)memset(&to[s->nfields], 0, sizeof *to);
    to[s->nfields].type = *type;
    ++s->nfields;
    ++s->structs.is[s->structs.n - 1u].n;
    return CF_TRUE;
}

static cf_bool th_more_symbol(th_scan* s) {
    th_symbol* const to = (th_symbol*)cfi_schema_room(&s->b, s->symbols, s->nsymbols,
                                                      &s->csymbols, sizeof *to);

    if (to == NULL) {
        return CF_FALSE;
    }
    s->symbols = to;
    (void)memset(&to[s->nsymbols], 0, sizeof *to);
    ++s->nsymbols;
    ++s->enums.is[s->enums.n - 1u].n;
    return CF_TRUE;
}

/* The type of the elements of `type`, or of a map's keys: made when it is asked for
   first, since the schema says it by its name and by its object. 0 with the error. */
static unsigned th_part(th_scan* s, unsigned type, cf_bool key) {
    unsigned part = (key != CF_FALSE) ? s->types[type].key : s->types[type].elem;

    if (part == 0u) {
        part = th_more_type(s);
        if (key != CF_FALSE) {
            s->types[type].key = part;
        } else {
            s->types[type].elem = part;
        }
    }
    return part;
}

static cf_bool th_push_place(th_build* b, th_place in, unsigned type) {
    if ((b->depth + 1) >= CF_MAX_DEPTH) {
        return th_wrong(b, "it nests deeper than the limit");
    }
    ++b->depth;
    b->stack[b->depth].in   = in;
    b->stack[b->depth].type = type;
    return CF_TRUE;
}

static cf_bool th_begin_table(void* ctx, const char* name, size_t n) {
    th_build*      b    = (th_build*)ctx;
    th_scan*       s    = b->s;
    const th_place in   = (b->depth < 0) ? TH_SKIP : b->stack[b->depth].in;
    unsigned       type = (b->depth < 0) ? 0u : b->stack[b->depth].type;
    th_place       to   = (b->depth < 0) ? TH_TOP : TH_SKIP;
    cf_bool        ok   = CF_TRUE;

    switch ((int)in) {
    case TH_ENUMS:
        ok = th_more_def(s, &s->enums, s->nsymbols);
        to = TH_IN_ENUM;
        break;
    case TH_MEMBERS:
        ok = th_more_symbol(s);
        to = TH_MEMBER;
        break;
    case TH_STRUCTS:
        ok = th_more_def(s, &s->structs, s->nfields);
        to = TH_IN_STRUCT;
        break;
    case TH_FIELDS:
        ok = th_more_field(s, &type);
        to = TH_FIELD;
        break;
    case TH_FIELD:
        to = th_same(name, n, "type") ? TH_OF_TYPE : TH_SKIP;
        break;
    case TH_OF_TYPE:
        if (th_same(name, n, "elemType") || th_same(name, n, "valueType") ||
            th_same(name, n, "keyType")) {
            type = th_part(s, type, th_same(name, n, "keyType"));
            ok   = (type != 0u) ? CF_TRUE : CF_FALSE;
            to   = TH_OF_TYPE;
        }
        break;
    default:
        /* of the top, which is TH_TOP; and what nothing here reads */
        break;
    }
    return (ok && th_push_place(b, to, type)) ? CF_TRUE : CF_FALSE;
}

static cf_bool th_begin_array(void* ctx, const char* name, size_t n) {
    th_build*      b  = (th_build*)ctx;
    const th_place in = (b->depth < 0) ? TH_SKIP : b->stack[b->depth].in;
    th_place       to = TH_SKIP;

    if ((in == TH_TOP) && th_same(name, n, "enums")) {
        to = TH_ENUMS;
    } else if ((in == TH_TOP) && th_same(name, n, "structs")) {
        to = TH_STRUCTS;
    } else if ((in == TH_IN_ENUM) && th_same(name, n, "members")) {
        to = TH_MEMBERS;
    } else if ((in == TH_IN_STRUCT) && th_same(name, n, "fields")) {
        to = TH_FIELDS;
    } else {
        to = TH_SKIP;
    }
    return th_push_place(b, to, 0u);
}

static cf_bool th_end(void* ctx) {
    th_build* b = (th_build*)ctx;

    --b->depth;
    return CF_TRUE;
}

/* A type by its word. One that is said twice is said the same. */
static cf_bool th_word(th_build* b, unsigned type, const cf_value* v) {
    static const struct {
        const char* word;
        th_kind     kind;
    } words[] = {{"bool", TH_BOOL},     {"byte", TH_BYTE},     {"i8", TH_BYTE},
                 {"i16", TH_I16},       {"i32", TH_I32},       {"i64", TH_I64},
                 {"double", TH_DOUBLE}, {"string", TH_STRING}, {"binary", TH_BINARY},
                 {"uuid", TH_UUID},     {"enum", TH_ENUM},     {"struct", TH_STRUCT},
                 {"union", TH_STRUCT},  {"list", TH_LIST},     {"exception", TH_STRUCT},
                 {"set", TH_SET},       {"map", TH_MAP}};
    th_kind kind = TH_NONE;

    if (type == 0u) {
        return CF_FALSE;
    }
    if (v->type == CF_TYPE_TEXT) {
        size_t i;

        for (i = 0u; i < (sizeof(words) / sizeof(words[0])); ++i) {
            if (th_same(v->u.t.p, v->u.t.n, words[i].word) != CF_FALSE) {
                kind = words[i].kind;
            }
        }
    }
    if ((kind == TH_NONE) ||
        ((b->s->types[type].kind != TH_NONE) && (b->s->types[type].kind != kind))) {
        return th_wrong(b, "a type that Thrift does not have, or that is two");
    }
    b->s->types[type].kind = kind;
    return CF_TRUE;
}

static cf_bool th_name(th_build* b, th_str* to, const cf_value* v) {
    if ((v->type != CF_TYPE_TEXT) || (to->p != NULL)) {
        return th_wrong(b, "a name that is no text, or that is said twice");
    }
    th_copy(b, to, &v->u.t);
    return CF_TRUE;
}

static cf_bool th_number(th_build* b, cf_i64* to, const cf_value* v) {
    if (v->type != CF_TYPE_INT) {
        return th_wrong(b,
                        "the number of a field or an enum's value that is no integer");
    }
    *to = v->u.i;
    return CF_TRUE;
}

/* What a field's object says. */
static cf_bool th_of_field(th_build* b, unsigned type, const char* name, size_t n,
                           const cf_value* v) {
    th_field* const f  = &b->s->fields[b->s->nfields - 1u];
    cf_bool         ok = CF_TRUE;

    if (th_same(name, n, "key") != CF_FALSE) {
        ok          = th_number(b, &f->id, v);
        f->numbered = CF_TRUE;
    } else if (th_same(name, n, "name") != CF_FALSE) {
        ok = th_name(b, &f->name, v);
    } else if (th_same(name, n, "typeId") != CF_FALSE) {
        ok = th_word(b, type, v);
    } else if (th_same(name, n, "required") != CF_FALSE) {
        if ((v->type == CF_TYPE_TEXT) && th_same(v->u.t.p, v->u.t.n, "required") &&
            (f->required == CF_FALSE)) {
            f->required = CF_TRUE;
            ++b->s->structs.is[b->s->structs.n - 1u].required;
        }
    } else {
        /* its default, which the program's contract has; its documentation */
    }
    return ok;
}

/* And a type's. */
static cf_bool th_of_type(th_build* b, unsigned type, const char* name, size_t n,
                          const cf_value* v) {
    cf_bool ok = CF_TRUE;

    if (th_same(name, n, "typeId") != CF_FALSE) {
        ok = th_word(b, type, v);
    } else if (th_same(name, n, "class") != CF_FALSE) {
        ok = th_name(b, &b->s->types[type].name, v);
    } else if (th_same(name, n, "elemTypeId") || th_same(name, n, "valueTypeId")) {
        ok = th_word(b, th_part(b->s, type, CF_FALSE), v);
    } else if (th_same(name, n, "keyTypeId") != CF_FALSE) {
        ok = th_word(b, th_part(b->s, type, CF_TRUE), v);
    } else {
        /* nothing that a reader needs */
    }
    return ok;
}

static cf_bool th_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* where) {
    th_build*      b  = (th_build*)ctx;
    th_scan*       s  = b->s;
    const th_place in = (b->depth < 0) ? TH_SKIP : b->stack[b->depth].in;
    cf_bool        ok = CF_TRUE;

    (void)textual;
    (void)where;
    switch ((int)in) {
    case TH_IN_ENUM:
        if (th_same(name, n, "name") != CF_FALSE) {
            ok = th_name(b, &s->enums.is[s->enums.n - 1u].name, v);
        }
        break;
    case TH_MEMBER:
        if (th_same(name, n, "name") != CF_FALSE) {
            ok = th_name(b, &s->symbols[s->nsymbols - 1u].name, v);
        } else if (th_same(name, n, "value") != CF_FALSE) {
            ok = th_number(b, &s->symbols[s->nsymbols - 1u].number, v);
        } else {
            /* its documentation */
        }
        break;
    case TH_IN_STRUCT:
        if (th_same(name, n, "name") != CF_FALSE) {
            ok = th_name(b, &s->structs.is[s->structs.n - 1u].name, v);
        } else if (th_same(name, n, "isUnion") != CF_FALSE) {
            s->structs.is[s->structs.n - 1u].one =
                ((v->type == CF_TYPE_BOOL) && v->u.b) ? CF_TRUE : CF_FALSE;
        } else {
            /* its documentation, and whether it is an exception */
        }
        break;
    case TH_FIELD:
        ok = th_of_field(b, b->stack[b->depth].type, name, n, v);
        break;
    case TH_OF_TYPE:
        ok = th_of_type(b, b->stack[b->depth].type, name, n, v);
        break;
    default:
        /* what nothing here reads */
        break;
    }
    return ok;
}

static char* th_reserve_text(void* ctx, size_t n) {
    th_build* b = (th_build*)ctx;

    if (b->text.cap < n) {
        char* more = (char*)cfi_bin_work(&b->s->b, n * 2u);

        if (more == NULL) {
            return NULL;
        }
        b->text.p   = more;
        b->text.cap = n * 2u;
    }
    return b->text.p;
}

static void* th_reserve_work(void* ctx, size_t n) {
    return cfi_bin_work(&((th_build*)ctx)->s->b, n);
}

/* The schema makes no sense, found by the document that needs it: the program's
   mistake, with the name of what it is in. */
static cf_bool th_senseless(const th_scan* s, const th_str* in, const char* what) {
    (void)cf_error_set(s->b.err, CF_E_DEFINITION, NULL, s->schema->name,
                       "schema '%s', '%S': %s", s->schema->name,
                       (in->p != NULL) ? in->p : "", in->n, what);
    cf_error_place(s->b.err, CF_REASON_STRUCTURE, 0, 0);
    return CF_FALSE;
}

/* The definitions by the hashes of their names. */
static cf_bool th_index(th_scan* s, th_defs* d) {
    cfi_schema_order* const order =
        (cfi_schema_order*)cfi_schema_again(&s->b, d->n, 2u * sizeof *order);
    unsigned i;

    if (order == NULL) {
        return CF_FALSE;
    }
    for (i = 0u; i < d->n; ++i) {
        const th_str* const name = &d->is[i].name;

        if (name->n == 0u) {
            return th_senseless(s, name, "a struct or an enum without a name");
        }
        order[i].number = (cf_i64)cfi_schema_hash(CFI_SCHEMA_HASH, name->p, name->n);
        order[i].at     = i;
    }
    d->by = cfi_schema_merge(order, d->n);
    return CF_TRUE;
}

static cf_bool th_load(th_scan* s) {
    const cf_codec* json = cf_codec_by_name("json");
    char            name[128];
    cf_doc_sink     sink;
    cf_blob         in;
    th_build        b;

    (void)memset(&b, 0, sizeof b);
    (void)memset(&sink, 0, sizeof sink);
    b.s     = s;
    b.depth = -1;
    b.stack =
        (th_level*)cfi_schema_again(&s->b, (unsigned)CF_MAX_DEPTH, sizeof *b.stack);
    b.pool = (b.stack != NULL) ? (char*)cfi_bin_work(&s->b, s->schema->n + 1u) : NULL;
    if (b.pool == NULL) {
        return cfi_bin_fail(&s->b, 0u, CF_REASON_STORAGE,
                            "a Thrift message needs work storage of its sink, which "
                            "lends none");
    }
    (void)th_more_type(s); /* 0, which is none */
    sink.size         = sizeof sink;
    sink.begin_table  = th_begin_table;
    sink.begin_array  = th_begin_array;
    sink.scalar       = th_scalar;
    sink.end          = th_end;
    sink.ctx          = &b;
    sink.reserve_text = th_reserve_text;
    sink.reserve_work = th_reserve_work;
    sink.numbers      = CF_SINK_TEXT_LENT;
    (void)cf_fmt(name, sizeof name, "schema '%s'", s->schema->name);
    cf_blob_mem(&in, s->schema->bytes, s->schema->n, name);
    if ((json == NULL) || (s->types == NULL) || !json->decode(&in, &sink, s->b.err)) {
        if (b.bad != NULL) {
            (void)cf_error_set(s->b.err, CF_E_DEFINITION, NULL, s->schema->name,
                               "schema '%s': %s", s->schema->name, b.bad);
            cf_error_place(s->b.err, CF_REASON_STRUCTURE, 0, 0);
        } else if ((s->b.err != NULL) && (s->b.err->code == (int)CF_E_SOURCE)) {
            s->b.err->code = CF_E_DEFINITION; /* the program's, as the schema is */
        } else {
            /* no storage, or nowhere to say it */
        }
        return CF_FALSE;
    }
    return (th_index(s, &s->structs) && th_index(s, &s->enums)) ? CF_TRUE : CF_FALSE;
}

/* ------------------------------------------------------------------ *
 * The schema asked
 * ------------------------------------------------------------------ */

/* The first of `n` numbers in order that is not less than `number`; `n` when each is.
 */
static unsigned th_least(const cfi_schema_order* by, unsigned n, cf_i64 number) {
    unsigned lo = 0u;
    unsigned hi = n;

    while (lo < hi) {
        const unsigned mid = lo + ((hi - lo) / 2u);

        if (by[mid].number < number) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

/* Which definition has the name, in `*at`. */
static cf_bool th_find(const th_scan* s, const th_defs* d, const th_str* name,
                       unsigned* at) {
    const cf_i64 hash = (cf_i64)cfi_schema_hash(CFI_SCHEMA_HASH, name->p, name->n);
    unsigned     met  = 0u;
    unsigned     i;

    for (i = th_least(d->by, d->n, hash); (i < d->n) && (d->by[i].number == hash);
         ++i) {
        if (th_is(&d->is[d->by[i].at].name, name->p, name->n) != CF_FALSE) {
            *at = d->by[i].at;
            ++met;
        }
    }
    if (met != 1u) {
        return th_senseless(s, name,
                            (met == 0u)
                                ? "a type that the schema does not define; `thrift "
                                  "--gen json:merge` writes those of the files that "
                                  "it includes"
                                : "a name that the schema defines twice");
    }
    return CF_TRUE;
}

/* The fields of a struct are each of its own name. */
static cf_bool th_apart(th_scan* s, const th_def* d) {
    const th_field* const   f = &s->fields[d->first];
    cfi_schema_order* const order =
        (cfi_schema_order*)cfi_schema_again(&s->b, d->n, 2u * sizeof *order);
    const cfi_schema_order* by;
    unsigned                i;
    unsigned                k;

    if (order == NULL) {
        return CF_FALSE;
    }
    for (i = 0u; i < d->n; ++i) {
        order[i].number =
            (cf_i64)cfi_schema_hash(CFI_SCHEMA_HASH, f[i].name.p, f[i].name.n);
        order[i].at = i;
    }
    by = cfi_schema_merge(order, d->n);
    for (i = 1u; i < d->n; ++i) {
        for (k = i; (k != 0u) && (by[k - 1u].number == by[i].number); --k) {
            const th_str* const name = &f[by[i].at].name;

            if (th_is(&f[by[k - 1u].at].name, name->p, name->n) != CF_FALSE) {
                return th_senseless(s, &d->name, "two fields of one name");
            }
        }
    }
    return CF_TRUE;
}

/* The fields of the struct `which` in the order of their numbers, looked over. */
static cf_bool th_ready(th_scan* s, unsigned which) {
    th_def* const           d = &s->structs.is[which];
    th_field*               f;
    th_field*               was;
    cfi_schema_order*       order;
    const cfi_schema_order* by;
    unsigned                i;

    if ((d->sorted != CF_FALSE) || (d->n == 0u)) {
        return CF_TRUE;
    }
    f     = &s->fields[d->first];
    order = (cfi_schema_order*)cfi_schema_again(&s->b, d->n, 2u * sizeof *order);
    was =
        (order != NULL) ? (th_field*)cfi_schema_again(&s->b, d->n, sizeof *was) : NULL;
    if (was == NULL) {
        return CF_FALSE;
    }
    (void)memcpy(was, f, (size_t)d->n * sizeof *was);
    for (i = 0u; i < d->n; ++i) {
        if ((f[i].numbered == CF_FALSE) || (f[i].name.n == 0u)) {
            return th_senseless(s, &d->name, "a field without a name or a number");
        }
        order[i].number = f[i].id;
        order[i].at     = i;
    }
    by = cfi_schema_merge(order, d->n);
    for (i = 0u; i < d->n; ++i) {
        f[i] = was[by[i].at];
        if ((i != 0u) && (f[i].id == f[i - 1u].id)) {
            return th_senseless(s, &d->name, "two fields of one number");
        }
    }
    if (!th_apart(s, d)) {
        return CF_FALSE;
    }
    d->sorted = CF_TRUE;
    return CF_TRUE;
}

/* The field of the number `id`; d->n when the struct has none. */
static unsigned th_field_of(const th_scan* s, const th_def* d, unsigned next,
                            cf_i64 id) {
    const th_field* const f  = &s->fields[d->first];
    unsigned              lo = 0u;
    unsigned              hi = d->n;

    if ((next < d->n) && (f[next].id == id)) {
        return next;
    }
    while (lo < hi) {
        const unsigned mid = lo + ((hi - lo) / 2u);

        if (f[mid].id < id) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return ((lo < d->n) && (f[lo].id == id)) ? lo : d->n;
}

/* The name of an enum's number; NULL when it has none. */
static cf_bool th_symbol_of(th_scan* s, unsigned type, cf_i64 number,
                            const th_symbol** symbol) {
    th_type* const t = &s->types[type];
    th_def*        d;
    th_symbol*     of;
    unsigned       lo = 0u;
    unsigned       hi;

    *symbol = NULL;
    if (t->is == 0u) {
        if (!th_find(s, &s->enums, &t->name, &t->is)) {
            return CF_FALSE;
        }
        ++t->is;
    }
    d = &s->enums.is[t->is - 1u];
    if (d->n == 0u) {
        return CF_TRUE;
    }
    of = &s->symbols[d->first];
    if (d->sorted == CF_FALSE) {
        cfi_schema_order* const order =
            (cfi_schema_order*)cfi_schema_again(&s->b, d->n, 2u * sizeof *order);
        th_symbol* const was =
            (order != NULL) ? (th_symbol*)cfi_schema_again(&s->b, d->n, sizeof *was)
                            : NULL;
        const cfi_schema_order* by;
        unsigned                i;

        if (was == NULL) {
            return CF_FALSE;
        }
        (void)memcpy(was, of, (size_t)d->n * sizeof *was);
        for (i = 0u; i < d->n; ++i) {
            order[i].number = of[i].number;
            order[i].at     = i;
        }
        by = cfi_schema_merge(order, d->n);
        for (i = 0u; i < d->n; ++i) {
            of[i] = was[by[i].at];
        }
        d->sorted = CF_TRUE;
    }
    hi = d->n;
    while (lo < hi) {
        const unsigned mid = lo + ((hi - lo) / 2u);

        if (of[mid].number < number) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    if ((lo < d->n) && (of[lo].number == number)) {
        *symbol = &of[lo];
    }
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * The two protocols
 * ------------------------------------------------------------------ */

/* The kind that a protocol's number for a type is. */
static cf_bool th_code(th_scan* s, size_t start, unsigned code, th_kind* kind) {
    static const th_kind binary[]  = {TH_NONE, TH_NONE,   TH_BOOL,   TH_BYTE, TH_DOUBLE,
                                      TH_NONE, TH_I16,    TH_NONE,   TH_I32,  TH_NONE,
                                      TH_I64,  TH_STRING, TH_STRUCT, TH_MAP,  TH_SET,
                                      TH_LIST, TH_UUID};
    static const th_kind compact[] = {TH_NONE, TH_BOOL, TH_BOOL,   TH_BYTE,   TH_I16,
                                      TH_I32,  TH_I64,  TH_DOUBLE, TH_STRING, TH_LIST,
                                      TH_SET,  TH_MAP,  TH_STRUCT, TH_UUID};

    *kind = TH_NONE;
    if (s->compact != CF_FALSE) {
        if (code < (unsigned)(sizeof(compact) / sizeof(compact[0]))) {
            *kind = compact[code];
        }
    } else if (code < (unsigned)(sizeof(binary) / sizeof(binary[0]))) {
        *kind = binary[code];
    } else {
        *kind = TH_NONE;
    }
    return (*kind != TH_NONE)
               ? CF_TRUE
               : cfi_bin_fail_u(&s->b, start, CF_REASON_SYNTAX,
                                "Thrift has no type numbered", (cf_u64)code);
}

/* Seven bits in each byte, the low ones first. */
static cf_bool th_varint(th_scan* s, size_t start, cf_u64* u) {
    cf_u64   x     = 0u;
    unsigned shift = 0u;
    unsigned c     = 0x80u;

    if (cfi_view_left(&s->b.v) >= 8u) {
        const size_t n = cfi_varint_near(s->b.v.p, &x);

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
        x |= (cf_u64)(c & 0x7Fu) << shift;
        shift += 7u;
    }
    *u = x;
    return CF_TRUE;
}

/* The bytes of an integer of `kind`; of the compact protocol, the most it has. */
static size_t th_wide(th_kind kind) {
    size_t n;

    if (kind == TH_BYTE) {
        n = 1u;
    } else if (kind == TH_I16) {
        n = 2u;
    } else if (kind == TH_I32) {
        n = 4u;
    } else {
        n = 8u;
    }
    return n;
}

/* An integer of TH_BYTE to TH_I64. */
static cf_bool th_integer(th_scan* s, size_t start, th_kind kind, cf_i64* i) {
    const unsigned bits = (unsigned)th_wide(kind) * 8u;
    const unsigned top  = bits - 1u;
    const cf_u64   most = ((cf_u64)1u << top) - 1u; /* the largest of the kind */
    cf_u64         u    = 0u;
    cf_bool        less;

    if ((s->compact != CF_FALSE) && (kind != TH_BYTE)) {
        if (!th_varint(s, start, &u)) {
            return CF_FALSE;
        }
        less = ((u & 1u) != 0u) ? CF_TRUE : CF_FALSE;
        u >>= 1;
        if (u > most) {
            return cfi_bin_fail_u(&s->b, start, CF_REASON_NUMBER_RANGE,
                                  "an integer past the bits of its type, which are",
                                  (cf_u64)bits);
        }
    } else {
        if (!cfi_bin_big(&s->b, start, th_wide(kind), &u)) {
            return CF_FALSE;
        }
        less = (u > most) ? CF_TRUE : CF_FALSE;
        if (less != CF_FALSE) {
            u = ~u & most;
        }
    }
    *i = (less != CF_FALSE) ? (-(cf_i64)u - 1) : (cf_i64)u;
    return CF_TRUE;
}

/* How many bytes, elements or entries: 31 bits. */
static cf_bool th_count(th_scan* s, size_t start, cf_u64* n) {
    if (!((s->compact != CF_FALSE) ? th_varint(s, start, n)
                                   : cfi_bin_big(&s->b, start, 4u, n))) {
        return CF_FALSE;
    }
    return (*n <= (cf_u64)0x7FFFFFFFu)
               ? CF_TRUE
               : cfi_bin_fail(&s->b, start, CF_REASON_NUMBER_RANGE,
                              "a size that is negative, or past 31 bits");
}

static cf_bool th_boolean(th_scan* s, size_t start, cf_bool* yes) {
    unsigned c = s->bare;

    if (c != 0u) {
        s->bare = 0u;
    } else if (!cfi_bin_next(&s->b, start, &c)) {
        return CF_FALSE;
    } else {
        /* the byte is the value */
    }
    /* The compact protocol has 2 for false; older writers have 0 in a list, and
       Apache's readers take it. */
    *yes = (c == 1u) ? CF_TRUE : CF_FALSE;
    return ((c <= 1u) || ((c == 2u) && (s->compact != CF_FALSE)))
               ? CF_TRUE
               : cfi_bin_fail_u(&s->b, start, CF_REASON_SYNTAX, "a boolean of",
                                (cf_u64)c);
}

static cf_bool th_string(th_scan* s, size_t start, const char** p, size_t* n) {
    cf_u64 size = 0u;

    return (th_count(s, start, &size) &&
            cfi_bin_text(&s->b, start, size, &s->b.text, CF_FALSE, p, n))
               ? CF_TRUE
               : CF_FALSE;
}

/* Past `n` bytes. */
static cf_bool th_past(th_scan* s, size_t start, cf_u64 n) {
    if (!cfi_bin_fits(&s->b, start, n, 1u, "bytes")) {
        return CF_FALSE;
    }
    s->b.v.p = &s->b.v.p[(size_t)n];
    return CF_TRUE;
}

/* The head of a list, a set or a map: what is in it, and how much, into `o`. An element
   has a byte at least, so that a size is held to what is left. */
static cf_bool th_sized(th_scan* s, size_t start, th_open* o) {
    unsigned c    = 0u;
    unsigned key  = 0u;
    unsigned elem = 0u;

    if (s->compact == CF_FALSE) {
        if (((o->kind == TH_MAP) && !cfi_bin_next(&s->b, start, &key)) ||
            !cfi_bin_next(&s->b, start, &elem) || !th_count(s, start, &o->left)) {
            return CF_FALSE;
        }
    } else if (o->kind == TH_MAP) {
        if (!th_count(s, start, &o->left)) {
            return CF_FALSE;
        }
        if (o->left == 0u) {
            return CF_TRUE; /* and the types are not said */
        }
        if (!cfi_bin_next(&s->b, start, &c)) {
            return CF_FALSE;
        }
        key  = c >> 4;
        elem = c & 0x0Fu;
    } else {
        if (!cfi_bin_next(&s->b, start, &c)) {
            return CF_FALSE;
        }
        elem    = c & 0x0Fu;
        o->left = (cf_u64)(c >> 4);
        if ((o->left == 15u) && !th_count(s, start, &o->left)) {
            return CF_FALSE;
        }
    }
    return (((o->kind != TH_MAP) || th_code(s, start, key, &o->key)) &&
            th_code(s, start, elem, &o->elem) &&
            cfi_bin_fits(&s->b, start, o->left, (o->kind == TH_MAP) ? 2u : 1u,
                         (o->kind == TH_MAP) ? "entries" : "elements"))
               ? CF_TRUE
               : CF_FALSE;
}

/* ------------------------------------------------------------------ *
 * The document
 * ------------------------------------------------------------------ */

/* What a kind of the schema's is on the wire. */
static th_kind th_wire(th_kind kind) {
    th_kind wire;

    if (kind == TH_ENUM) {
        wire = TH_I32;
    } else if (kind == TH_BINARY) {
        wire = TH_STRING;
    } else {
        wire = kind;
    }
    return wire;
}

/* A container more, at the byte `start`, `past` when nothing of it is asked for. */
static th_open* th_push(th_scan* s, size_t start, th_kind kind, cf_bool past,
                        const char* name, size_t nlen) {
    const cf_doc_sink* out = s->b.out;
    th_open*           o;

    if ((s->depth + 1) >= CF_MAX_DEPTH) {
        (void)cfi_bin_deep(&s->b, start);
        return NULL;
    }
    if (past == CF_FALSE) {
        const cf_bool opened = ((kind == TH_LIST) || (kind == TH_SET))
                                   ? out->begin_array(out->ctx, name, nlen)
                                   : out->begin_table(out->ctx, name, nlen);

        if (!opened) {
            (void)cfi_bin_refused(&s->b, start, name, nlen);
            return NULL;
        }
    }
    ++s->depth;
    o = &s->stack[s->depth];
    (void)memset(o, 0, sizeof *o);
    o->kind = kind;
    o->past = past;
    o->at   = start;
    return o;
}

/* The struct `which`, whose fields are next. */
static cf_bool th_enter(th_scan* s, size_t start, unsigned which, const char* name,
                        size_t nlen) {
    const unsigned words = (s->structs.is[which].n + 31u) / 32u;
    th_open*       o;
    unsigned       i;

    if (!th_ready(s, which)) {
        return CF_FALSE;
    }
    o = th_push(s, start, TH_STRUCT, CF_FALSE, name, nlen);
    if (o == NULL) {
        return CF_FALSE;
    }
    o->of   = which;
    o->seen = s->nseen;
    for (i = 0u; i < words; ++i) {
        s->seen = (unsigned*)cfi_schema_room(&s->b, s->seen, s->nseen, &s->cseen,
                                             sizeof *s->seen);
        if (s->seen == NULL) {
            return CF_FALSE;
        }
        s->seen[s->nseen] = 0u;
        ++s->nseen;
    }
    return CF_TRUE;
}

/* A value that the schema does not have: past it. */
static cf_bool th_ignore(th_scan* s, th_kind kind) {
    const size_t start = th_at(s);
    cf_u64       n     = 0u;
    cf_i64       i     = 0;
    cf_bool      yes   = CF_FALSE;
    th_open*     o;

    switch ((int)kind) {
    case TH_BOOL:
        return th_boolean(s, start, &yes);
    case TH_BYTE:
    case TH_I16:
    case TH_I32:
    case TH_I64:
        return th_integer(s, start, kind, &i);
    case TH_DOUBLE:
        return th_past(s, start, 8u);
    case TH_UUID:
        return th_past(s, start, 16u);
    case TH_STRING:
        return (th_count(s, start, &n) && th_past(s, start, n)) ? CF_TRUE : CF_FALSE;
    default: /* what has others in it */
        o = th_push(s, start, kind, CF_TRUE, NULL, 0u);
        return ((o != NULL) && ((kind == TH_STRUCT) || th_sized(s, start, o)))
                   ? CF_TRUE
                   : CF_FALSE;
    }
}

/* An enum's value: its name, or its number when the schema has no name for it. */
static cf_bool th_enum(th_scan* s, size_t start, unsigned type, cf_value* v) {
    const th_symbol* symbol = NULL;
    cf_i64           i      = 0;

    if (!th_integer(s, start, TH_I32, &i) || !th_symbol_of(s, type, i, &symbol)) {
        return CF_FALSE;
    }
    if (symbol == NULL) {
        cf_value_int(v, i);
        return CF_TRUE;
    }
    cf_value_text(v, symbol->name.p, symbol->name.n);
    return cfi_bin_share(&s->b, start, symbol->name.n);
}

/* Sixteen bytes as 00112233-4455-6677-8899-aabbccddeeff, in the 36 at `text`. */
static cf_bool th_uuid(th_scan* s, size_t start, char* text, cf_value* v) {
    static const char hex[] = "0123456789abcdef";
    size_t            to    = 0u;
    size_t            i;

    if (!cfi_bin_fits(&s->b, start, 16u, 1u, "bytes")) {
        return CF_FALSE;
    }
    for (i = 0u; i < 16u; ++i) {
        const unsigned c = (unsigned)s->b.v.p[i];

        if ((i == 4u) || (i == 6u) || (i == 8u) || (i == 10u)) {
            text[to] = '-';
            ++to;
        }
        text[to]      = hex[c >> 4];
        text[to + 1u] = hex[c & 0x0Fu];
        to += 2u;
    }
    s->b.v.p = &s->b.v.p[16];
    cf_value_text(v, text, to);
    return CF_TRUE;
}

static cf_bool th_double(th_scan* s, size_t start, const char* name, size_t nlen) {
#if CF_WITH_REAL
    cf_u64 bits = 0u;

    if (!cfi_bin_big(&s->b, start, 8u, &bits)) {
        return CF_FALSE;
    }
    if (s->compact != CF_FALSE) { /* which has the low byte first */
        cf_u64   from = bits;
        unsigned i;

        bits = 0u;
        for (i = 0u; i < 8u; ++i) {
            bits = (bits << 8) | (from & 0xFFu);
            from >>= 8;
        }
    }
    return cfi_bin_bits(&s->b, start, bits, name, nlen);
#else
    (void)name;
    (void)nlen;
    return cfi_bin_fail(&s->b, start, CF_REASON_UNSUPPORTED,
                        "this build has no floating point support");
#endif
}

/* A list, a set or a map of the type `type`: its head is read, and what is in it is
   what the schema says. */
static cf_bool th_container(th_scan* s, size_t start, unsigned type, const char* name,
                            size_t nlen) {
    const th_type* const t = &s->types[type];
    th_open* const       o = th_push(s, start, t->kind, CF_FALSE, name, nlen);

    if ((o == NULL) || !th_sized(s, start, o)) {
        return CF_FALSE;
    }
    o->of = type;
    if ((t->elem == 0u) || ((t->kind == TH_MAP) && (t->key == 0u))) {
        return th_senseless(s, &t->name, "a list, a set or a map of no type");
    }
    if ((o->elem != TH_NONE) &&
        ((o->elem != th_wire(s->types[t->elem].kind)) ||
         ((t->kind == TH_MAP) && (o->key != th_wire(s->types[t->key].kind))))) {
        return cfi_bin_fail(&s->b, start, CF_REASON_STRUCTURE,
                            "elements of another type than the schema's");
    }
    if ((t->kind != TH_MAP) && (s->types[t->elem].kind >= TH_BYTE) &&
        (s->types[t->elem].kind <= TH_DOUBLE)) {
        o->row = CFI_ROW_NEXT;
    }
    return CF_TRUE;
}

/* The value at the cursor, of the type numbered `type`. */
static cf_bool th_value(th_scan* s, unsigned type, const char* name, size_t nlen) {
    const size_t   start = th_at(s);
    th_type* const t     = &s->types[type];
    const char*    p     = NULL;
    size_t         n     = 0u;
    cf_i64         i     = 0;
    cf_bool        yes   = CF_FALSE;
    cf_value       v;

    switch ((int)t->kind) {
    case TH_BOOL:
        if (!th_boolean(s, start, &yes)) {
            return CF_FALSE;
        }
        cf_value_bool(&v, yes);
        break;
    case TH_BYTE:
    case TH_I16:
    case TH_I32:
    case TH_I64:
        if (!th_integer(s, start, t->kind, &i)) {
            return CF_FALSE;
        }
        cf_value_int(&v, i);
        break;
    case TH_DOUBLE:
        return th_double(s, start, name, nlen);
    case TH_STRING:
        if (!th_string(s, start, &p, &n)) {
            return CF_FALSE;
        }
        cf_value_text(&v, p, n);
        break;
    case TH_BINARY:
        return cfi_bin_fail(&s->b, start, CF_REASON_UNSUPPORTED,
                            "bytes, which a configuration has no type for");
    case TH_UUID:
        if (!th_uuid(s, start, s->text, &v)) {
            return CF_FALSE;
        }
        break;
    case TH_ENUM:
        if (!th_enum(s, start, type, &v)) {
            return CF_FALSE;
        }
        break;
    case TH_STRUCT:
        if (t->is == 0u) {
            if (!th_find(s, &s->structs, &t->name, &t->is)) {
                return CF_FALSE;
            }
            ++t->is;
        }
        return th_enter(s, start, t->is - 1u, name, nlen);
    default: /* a list, a set and a map */
        return th_container(s, start, type, name, nlen);
    }
    return cfi_bin_give(&s->b, start, name, nlen, &v, CF_FALSE);
}

/* A map's key as a name. */
static cf_bool th_key(th_scan* s, unsigned type, const char** p, size_t* n) {
    const size_t  start = th_at(s);
    const th_kind kind  = s->types[type].kind;
    cf_bool       yes   = CF_FALSE;
    cf_value      v;

    switch ((int)kind) {
    case TH_STRING:
        return th_string(s, start, p, n);
    case TH_BOOL:
        if (!th_boolean(s, start, &yes)) {
            return CF_FALSE;
        }
        *p = (yes != CF_FALSE) ? "true" : "false";
        *n = (yes != CF_FALSE) ? 4u : 5u;
        return CF_TRUE;
    case TH_UUID:
        if (!th_uuid(s, start, s->key, &v)) {
            return CF_FALSE;
        }
        break;
    case TH_ENUM:
        if (!th_enum(s, start, type, &v)) {
            return CF_FALSE;
        }
        break;
    case TH_BYTE:
    case TH_I16:
    case TH_I32:
    case TH_I64:
        cf_value_int(&v, 0);
        if (!th_integer(s, start, kind, &v.u.i)) {
            return CF_FALSE;
        }
        break;
    default:
        return cfi_bin_fail(&s->b, start, CF_REASON_UNSUPPORTED,
                            "a map's key that is no text, integer, boolean, enum or "
                            "UUID, which a configuration has no name for");
    }
    if (v.type == CF_TYPE_TEXT) {
        *p = v.u.t.p;
        *n = v.u.t.n;
    } else {
        *n = cf_fmt(s->key, sizeof s->key, "%I", v.u.i);
        *p = s->key;
    }
    return CF_TRUE;
}

/* The numbers of a list or a set, as far as they are plain ones with their bytes in
   hand: th_value reads what is left, and says what is wrong. */
static CF_NOINLINE cf_bool th_row(th_scan* s, th_open* o) {
    const th_kind kind = s->types[s->types[o->of].elem].kind;

    cfi_row r;
    cf_u64  n;
    cf_bool ok = CF_TRUE;

    if ((s->compact != CF_FALSE) && (kind != TH_DOUBLE) && (kind != TH_BYTE)) {
        const unsigned top = ((unsigned)th_wide(kind) * 8u) - 1u;
        cf_value       v;

        while ((ok != CF_FALSE) && (o->left != 0u) && (cfi_view_left(&s->b.v) >= 8u)) {
            const size_t start = th_at(s);
            cf_u64       u     = (cf_u64)*s->b.v.p;
            size_t       took  = 1u;

            if (u >= 0x80u) {
                took = cfi_varint_near(s->b.v.p, &u);
            }
            if ((took == 0u) || ((u >> 1) >> top) != 0u) {
                break;
            }
            u      = (u >> 1) ^ ((cf_u64)0u - (u & 1u));
            v.type = CF_TYPE_INT;
            (void)memcpy(&v.u.i, &u, sizeof u);
            s->b.v.p = &s->b.v.p[took];
            --o->left;
            ok = cfi_bin_give(&s->b, start, NULL, 0u, &v, CF_FALSE);
        }
        return ok;
    }
    r.p     = s->b.v.p;
    r.at    = th_at(s);
    r.width = (kind == TH_DOUBLE) ? 8u : (unsigned)th_wide(kind);
    r.step  = (size_t)r.width;
    r.big   = (s->compact == CF_FALSE) ? CF_TRUE : CF_FALSE;
    r.of    = (kind == TH_DOUBLE) ? CFI_ROW_REAL : CFI_ROW_SIGNED;
    n       = (cf_u64)(cfi_view_left(&s->b.v) / r.step);
    n       = (o->left < n) ? o->left : n;
    r.left  = n;
    ok      = cfi_bin_row(&s->b, &r);
    n -= r.left;
    s->b.v.p = &s->b.v.p[(size_t)n * r.step];
    o->left -= n;
    return ok;
}

/* The next element of a list, a set or a map; at its end, `*done`. */
static cf_bool th_element(th_scan* s, th_open* o, cf_bool* done) {
    const char* key  = NULL;
    size_t      klen = 0u;

    if (o->left == 0u) {
        *done = CF_TRUE;
        return CF_TRUE;
    }
    if (o->past != CF_FALSE) {
        if ((o->kind == TH_MAP) && (o->value == CF_FALSE)) {
            o->value = CF_TRUE;
            return th_ignore(s, o->key);
        }
        o->value = CF_FALSE;
        --o->left;
        return th_ignore(s, o->elem);
    }
    if (o->row != CFI_ROW_NONE) {
        if (o->row == CFI_ROW_NEXT) {
            o->row = CFI_ROW_ALONE;
            return th_row(s, o);
        }
        o->row = CFI_ROW_NEXT;
    }
    --o->left;
    if ((o->kind == TH_MAP) && !th_key(s, s->types[o->of].key, &key, &klen)) {
        return CF_FALSE;
    }
    return th_value(s, s->types[o->of].elem, key, klen);
}

/* The head of a field: its kind, TH_NONE for the end of the struct, and its number. */
static cf_bool th_head(th_scan* s, th_open* o, size_t start, th_kind* kind) {
    unsigned c = 0u;

    *kind = TH_NONE;
    if (!cfi_bin_next(&s->b, start, &c)) {
        return CF_FALSE;
    }
    if (c == 0u) {
        return CF_TRUE;
    }
    if (s->compact == CF_FALSE) {
        return (th_code(s, start, c, kind) && th_integer(s, start, TH_I16, &o->id))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    if (!th_code(s, start, c & 0x0Fu, kind)) {
        return CF_FALSE;
    }
    if (*kind == TH_BOOL) {
        s->bare = c & 0x0Fu;
    }
    if ((c >> 4) == 0u) {
        return th_integer(s, start, TH_I16, &o->id);
    }
    o->id += (cf_i64)(c >> 4);
    return (o->id <= (cf_i64)32767) ? CF_TRUE
                                    : cfi_bin_fail(&s->b, start, CF_REASON_NUMBER_RANGE,
                                                   "a field's number past 16 bits");
}

static cf_bool th_no_field(th_scan* s, size_t start, cf_i64 id, const th_str* in) {
    (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                       "%s, byte %zu: a field numbered %I, which the struct '%S' does "
                       "not have",
                       s->b.name, start, id, in->p, in->n);
    cf_error_place_at(s->b.err, CF_REASON_STRUCTURE, 0, 0, start);
    return CF_FALSE;
}

static cf_bool th_named(th_scan* s, size_t start, int reason, const char* before,
                        const th_str* name, const char* after) {
    (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                       "%s, byte %zu: %s '%S'%s", s->b.name, start, before, name->p,
                       name->n, after);
    cf_error_place_at(s->b.err, reason, 0, 0, start);
    return CF_FALSE;
}

/* The struct that is open is at its end: it has what it has to have. */
static cf_bool th_whole(th_scan* s, const th_open* o) {
    const th_def* const d = &s->structs.is[o->of];

    if ((d->one != CF_FALSE) && (o->had != 1u)) {
        return th_named(s, o->at, CF_REASON_STRUCTURE, "the union", &d->name,
                        ", which has one field and no other, with none or more");
    }
    if (o->required != d->required) {
        unsigned i = 0u;

        while ((i < d->n) &&
               ((s->fields[d->first + i].required == CF_FALSE) ||
                ((s->seen[o->seen + (i / 32u)] & (1u << (i % 32u))) != 0u))) {
            ++i;
        }
        if (i < d->n) {
            return th_named(s, o->at, CF_REASON_STRUCTURE, "a struct without",
                            &s->fields[d->first + i].name, ", which it has to have");
        }
    }
    s->nseen = o->seen;
    return CF_TRUE;
}

/* The next field of a struct; at its end, `*done`. */
static cf_bool th_member(th_scan* s, th_open* o, cf_bool* done) {
    const size_t    start = th_at(s);
    th_kind         kind  = TH_NONE;
    const th_def*   d;
    const th_field* f;
    unsigned        i;
    unsigned*       seen;
    unsigned        bit;

    if (!th_head(s, o, start, &kind)) {
        return CF_FALSE;
    }
    if (kind == TH_NONE) {
        *done = CF_TRUE;
        return (o->past != CF_FALSE) ? CF_TRUE : th_whole(s, o);
    }
    if (o->past != CF_FALSE) {
        return th_ignore(s, kind);
    }
    d = &s->structs.is[o->of];
    /* a schema with no field at all has no table of them */
    i = (d->n != 0u) ? th_field_of(s, d, o->next, o->id) : 0u;
    if (o->had < 2u) {
        ++o->had;
    }
    if (i == d->n) {
        return (s->schema->unknown == CF_SCHEMA_UNKNOWN_SKIP)
                   ? th_ignore(s, kind)
                   : th_no_field(s, start, o->id, &d->name);
    }
    o->next = i + 1u;
    f       = &s->fields[d->first + i];
    seen    = &s->seen[o->seen + (i / 32u)];
    bit     = 1u << (i % 32u);
    if ((*seen & bit) != 0u) {
        return th_named(s, start, CF_REASON_DUPLICATE_KEY, "the field", &f->name,
                        " a second time");
    }
    *seen |= bit;
    if (f->required != CF_FALSE) {
        ++o->required;
    }
    if (s->types[f->type].kind == TH_NONE) {
        return th_senseless(s, &d->name, "a field without a type");
    }
    if (kind != th_wire(s->types[f->type].kind)) {
        return th_named(s, start, CF_REASON_STRUCTURE, "the field", &f->name,
                        " of another type than the schema's");
    }
    return (cfi_bin_share(&s->b, start, f->name.n) &&
            th_value(s, f->type, f->name.p, f->name.n))
               ? CF_TRUE
               : CF_FALSE;
}

/* One step in what is open. */
static cf_bool th_step(th_scan* s) {
    th_open* const o    = &s->stack[s->depth];
    const cf_bool  past = o->past;
    cf_bool        done = CF_FALSE;

    if (!((o->kind == TH_STRUCT) ? th_member(s, o, &done) : th_element(s, o, &done))) {
        return CF_FALSE;
    }
    if (done != CF_FALSE) {
        --s->depth;
        if ((past == CF_FALSE) && !s->b.out->end(s->b.out->ctx)) {
            return cfi_bin_unrecorded(&s->b);
        }
    }
    return CF_TRUE;
}

cf_bool cfi_thrift_decode(const cf_codec* self, const cf_blob* in,
                          const cf_doc_sink* out, cf_error* err) {
    unsigned which = 0u;
    th_str   name;
    th_scan  s;

    (void)memset(&s, 0, sizeof s);
    cfi_bin_blob(&s.b, in, out, "Thrift", "<thrift>", err);
    if (in->p == NULL) {
        s.b.v.base = (const unsigned char*)"";
        s.b.v.p    = s.b.v.base;
        s.b.v.end  = s.b.v.base;
    }
    s.schema  = (const cf_codec_schema*)self->data;
    s.compact = (s.schema->kind == CF_SCHEMA_THRIFT_COMPACT) ? CF_TRUE : CF_FALSE;
    s.depth   = -1;
    s.stack = (th_open*)cfi_schema_again(&s.b, (unsigned)CF_MAX_DEPTH, sizeof *s.stack);
    name.p  = s.schema->message;
    name.n  = strlen(name.p);
    if ((s.stack == NULL) || !th_load(&s) || !th_find(&s, &s.structs, &name, &which)) {
        return CF_FALSE;
    }
    if (cfi_view_left(&s.b.v) == 0u) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, s.b.name,
                           "%s: the document is empty", s.b.name);
        cf_error_place_at(err, CF_REASON_EMPTY, 0, 0, 0);
        return CF_FALSE;
    }
    if (!th_enter(&s, 0u, which, NULL, 0u)) {
        return CF_FALSE;
    }
    while (s.depth >= 0) {
        if (!th_step(&s)) {
            return CF_FALSE;
        }
    }
    return cfi_bin_end(&s.b);
}

#endif /* CF_WITH_THRIFT */
