/*
 * schema.c - definitions read from a JSON Schema (draft 2020-12), the
 * reverse of cf_schema_write. C89.
 *
 * A program that has its contract as a schema - for an editor, for a
 * service that validates the same file - declares it once, there, and
 * reads it here; the definitions are what cf_schema_write would write
 * back. Plan item 7, D-64.
 *
 * What is read, keyword by keyword (anything else is refused, by name
 * and place, rather than dropped: a constraint the program believes in
 * and the library does not enforce is worse than an error):
 *
 *   object    type "object", properties, required, additionalProperties
 *             (true opens the prefix, as cf_defset_open does; false and
 *             absent leave the global unknown-key policy to decide)
 *             and the relations between its keys (D-211): dependentRequired,
 *             if and then over a key's presence, const or enum, oneOf of
 *             schemas that each require one key, x-configforge-atleast, and
 *             an allOf of these
 *   any       description, title (the description when there is none),
 *             deprecated, writeOnly (CF_SENSITIVE), default, $comment,
 *             examples, format, readOnly (annotations: kept or ignored,
 *             never enforced by a schema reader either)
 *   integer   minimum, maximum, exclusiveMinimum, exclusiveMaximum, multipleOf,
 *             x-unit
 *   number    minimum, maximum
 *   string    minLength, maxLength, enum (of strings), const, pattern (D-218,
 *             in a build with CF_WITH_PATTERN)
 *   boolean   -
 *   array     items, one schema, of the scalar types above: a list, and
 *             uniqueItems; or an
 *             object, a contract for each table of a list, with minItems and
 *             maxItems (D-270)
 *   root      $schema (2020-12 or 2019-09), $id, title
 *   a part    $ref to a part of the same document, by $defs or any pointer; the
 *             words beside it apply too; in an allOf as well (D-289)
 *   or null   anyOf of a schema and {"type": "null"}, and a type of a name and
 *             "null": what need not be given, for a contract has no null
 *
 * The JSON is read by this library's own JSON reader (held to RFC 8259,
 * docs/Conformance.md) into a small tree in an arena, then walked.
 */

#include "configforge/cf_define.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include <string.h>

struct cf_schema_unit {
    struct cf_schema_unit* next;
    const cf_unit*         unit;
};

/* Compare a counted string with a terminated one without scanning the
   latter beyond its first terminator. A NUL in the counted string is data. */
static cf_bool schema_name_eq(const char* p, size_t n, const char* name) {
    size_t i = 0;

    while ((i < n) && (name[i] != '\0') && (p[i] == name[i])) {
        ++i;
    }
    return ((i == n) && (name[i] == '\0')) ? CF_TRUE : CF_FALSE;
}

static const cf_unit* schema_unit(const cf_defset* ds, const char* name, size_t n) {
    const cf_unit* found = cf_unit_duration_get();

    if (schema_name_eq(name, n, found->name) == CF_FALSE) {
        found = cf_unit_size_get();
        if (schema_name_eq(name, n, found->name) == CF_FALSE) {
            const struct cf_schema_unit* entry = ds->schema_units;

            found = NULL;
            while (entry != NULL) {
                const cf_unit* unit = entry->unit;
                if (schema_name_eq(name, n, unit->name) != CF_FALSE) {
                    found = unit;
                    break;
                }
                entry = entry->next;
            }
        }
    }
    return found;
}

cf_bool cf_defset_unit(cf_defset* ds, const cf_unit* unit) {
    cf_bool added = CF_FALSE;

    if ((ds != NULL) && (ds->arena != NULL) && (ds->sealed == CF_FALSE) &&
        (unit != NULL) && (unit->name != NULL) && (unit->name[0] != '\0') &&
        (unit->parse != NULL) &&
        (schema_unit(ds, unit->name, strlen(unit->name)) == NULL)) {
        struct cf_schema_unit* entry =
            (struct cf_schema_unit*)cf_arena_alloc(ds->arena, sizeof *entry);
        if (entry != NULL) {
            entry->next      = ds->schema_units;
            entry->unit      = unit;
            ds->schema_units = entry;
            added            = CF_TRUE;
        }
    }
    return added;
}

#if CF_WITH_SCHEMA

/* ------------------------------------------------------------------ *
 * The document as a tree
 * ------------------------------------------------------------------ */

enum { SN_OBJECT, SN_ARRAY, SN_SCALAR };

typedef struct snode {
    struct snode* parent;
    struct snode* first;
    struct snode* last;
    struct snode* next;
    const char*   name; /* NULL for an array element */
    size_t        nlen;
    int           kind;
    cf_bool       parted; /* a word of it may be one that sw_part is for (sn_plain) */
    cf_value      value;  /* SN_SCALAR; its text in the arena */
    cf_loc        at;     /* the first value at or inside the node */
    cf_bool       placed;
    cf_bool       nullable; /* of a schema put together by sw_part: or null */
} snode;

typedef struct stree {
    cf_arena* ar;
    snode*    root;
    snode*    cur;
    cf_bool   failed;
    char*     text;
    size_t    text_cap;
} stree;

static snode* st_add(stree* t, const char* name, size_t n, int kind) {
    snode* s = (snode*)cf_arena_calloc(t->ar, sizeof *s);
    if ((s != NULL) && (name != NULL)) {
        s->name = cf_arena_dup(t->ar, name, n);
    }
    if ((s == NULL) || ((name != NULL) && (s->name == NULL))) {
        t->failed = CF_TRUE;
        return NULL;
    }
    s->nlen   = (name != NULL) ? n : 0u;
    s->kind   = kind;
    s->parent = t->cur;
    if (t->cur != NULL) {
        if ((s->nlen > 3u) && ((s->name[0] == '$') || (s->name[0] == 'a') ||
                               ((kind == SN_ARRAY) && (s->name[0] == 't')))) {
            t->cur->parted = CF_TRUE;
        }
        if (t->cur->last != NULL) {
            t->cur->last->next = s;
        } else {
            t->cur->first = s;
        }
        t->cur->last = s;
    }
    return s;
}

static cf_bool st_open(stree* t, const char* name, size_t n, int kind) {
    snode* s = st_add(t, name, n, kind);
    if (s == NULL) {
        return CF_FALSE;
    }
    if (t->root == NULL) {
        t->root = s;
    }
    t->cur = s;
    return CF_TRUE;
}

/* The document sink passes back the stree installed as its context.
   Keep that pointer conversion at the single callback boundary. */
static stree* st_context(void* ctx) {
    return (stree*)ctx;
}

static cf_bool st_table(void* ctx, const char* name, size_t n) {
    return st_open(st_context(ctx), name, n, SN_OBJECT);
}
static cf_bool st_array(void* ctx, const char* name, size_t n) {
    return st_open(st_context(ctx), name, n, SN_ARRAY);
}
static cf_bool st_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* at) {
    stree* t = st_context(ctx);
    snode* s = st_add(t, name, n, SN_SCALAR);
    snode* up;
    (void)textual;
    if (s == NULL) {
        return CF_FALSE;
    }
    s->value = *v;
    if (v->type == CF_TYPE_TEXT) {
        const char* p = cf_arena_dup(t->ar, v->u.t.p, v->u.t.n);
        if (p == NULL) {
            t->failed = CF_TRUE;
            return CF_FALSE;
        }
        s->value.u.t.p = p;
    }
    if (at != NULL) {
        s->at     = *at;
        s->placed = CF_TRUE;
        /* A container has no place of its own in the events: it takes
           that of the first value inside it. */
        for (up = t->cur; (up != NULL) && !up->placed; up = up->parent) {
            up->at     = *at;
            up->placed = CF_TRUE;
        }
    }
    return CF_TRUE;
}
static cf_bool st_end(void* ctx) {
    stree* t = st_context(ctx);
    if (t->cur == NULL) {
        return CF_FALSE;
    }
    t->cur = t->cur->parent;
    return CF_TRUE;
}
static char* st_text(void* ctx, size_t n) {
    stree* t = st_context(ctx);
    if (n > t->text_cap) {
        size_t c = (t->text_cap == 0u) ? 256u : t->text_cap;
        while (c < n) {
            c *= 2u;
        }
        t->text = (char*)cf_arena_alloc(t->ar, c);
        if (t->text == NULL) {
            return NULL;
        }
        t->text_cap = c;
    }
    return t->text;
}

/* ------------------------------------------------------------------ *
 * The walk
 * ------------------------------------------------------------------ */

/* A part of the document that is being read in the place of a reference. */
typedef struct sw_frame {
    const struct sw_frame* up;
    const snode*           target;
    const snode*           ref; /* the text that names it; NULL for the document */
    int                    depth;
} sw_frame;

/* The references of one document: the parts inside which the walk is, and how
   much references have brought so far. */
typedef struct sw_refs {
    const snode*     root;
    const sw_frame*  top;
    size_t           brought;
    struct sw_terms* wanted; /* the required keys of a table that may be null, which
                                are required together; NULL outside of one */
} sw_refs;

typedef struct swalk {
    cf_defset*  ds;
    cf_arena*   ar;
    cf_error*   err;
    const char* file;
    sw_refs*    refs;
} swalk;

/* A refusal at the place of `at`, the name quoted first when there is
   one. cf_fmt has no precision for %s, so the name is copied, cut short
   where the message would not hold it. */
static cf_bool sw_fail(const swalk* w, const snode* at, const char* what,
                       const char* name, size_t n) {
    char text[CF_MESSAGE_MAX];
    if (name != NULL) {
        /* The name before what is said of it, where both do not fit. */
        const size_t room = sizeof text - 4u;
        size_t       wn   = strlen(what);
        if (n > (room / 2u)) {
            n = room / 2u;
        }
        if (wn > (room - n)) {
            wn = room - n;
        }
        text[0] = '\'';
        (void)memcpy(text + 1, name, n);
        text[1u + n] = '\'';
        text[2u + n] = ' ';
        (void)memcpy(text + 3u + n, what, wn);
        text[3u + n + wn] = '\0';
        what              = text;
    }
    if ((at != NULL) && at->placed) {
        return cf_text_fail(w->err, CF_E_DEFINITION, w->file, at->at.line, at->at.col,
                            CF_REASON_NONE, "%s", what);
    }
    return cf_error_set(w->err, CF_E_DEFINITION, NULL, w->file, "%s: %s", w->file,
                        what);
}

static cf_bool sn_is(const snode* s, const char* name) {
    return ((s->name != NULL) && (schema_name_eq(s->name, s->nlen, name) != CF_FALSE))
               ? CF_TRUE
               : CF_FALSE;
}

/* The child of the counted name, or NULL; an element of an array has none. */
static const snode* sn_named(const snode* s, const char* name, size_t n) {
    const snode* c = s->first;

    while ((c != NULL) &&
           ((c->nlen != n) || (c->name == NULL) || (memcmp(c->name, name, n) != 0))) {
        c = c->next;
    }
    return c;
}

/* The same, of a word of a schema: most differ in their first byte. */
static const snode* sn_child(const snode* s, const char* word) {
    const snode* c = s->first;

    while ((c != NULL) && ((c->name == NULL) || (c->name[0] != word[0]) ||
                           (sn_is(c, word) == CF_FALSE))) {
        c = c->next;
    }
    return c;
}

static cf_bool sn_text(const snode* s, const char* text) {
    return ((s != NULL) && (s->kind == SN_SCALAR) && (s->value.type == CF_TYPE_TEXT) &&
            (schema_name_eq(s->value.u.t.p, s->value.u.t.n, text) != CF_FALSE))
               ? CF_TRUE
               : CF_FALSE;
}

/* One of the names, or false. */
static cf_bool sn_among(const snode* s, const char* const* names) {
    size_t i;
    for (i = 0; names[i] != NULL; ++i) {
        if (sn_is(s, names[i]) != CF_FALSE) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* The keyword `name`, which is true or false: `flag` set in `flags` when it
   is true. Anything else is refused: "writeOnly": "true" read as false would
   make a secret an ordinary value. */
static cf_bool sw_flag(const swalk* w, const snode* s, const char* name,
                       const char* what, unsigned flag, unsigned* flags) {
    const snode* c = sn_child(s, name);

    if (c == NULL) {
        return CF_TRUE;
    }
    if ((c->kind != SN_SCALAR) || (c->value.type != CF_TYPE_BOOL)) {
        return sw_fail(w, c, what, NULL, 0);
    }
    if (c->value.u.b != CF_FALSE) {
        *flags |= flag;
    }
    return CF_TRUE;
}

/* Every keyword of a schema is one this reader knows, or the schema is
   refused: by name, at its place. */
static cf_bool sw_known(const swalk* w, const snode* s, const char* const* known) {
    const snode* c;
    /* "markdownDescription" is what `gen hover` writes (D-219): its file
       read back is the contract it came from. */
    static const char* const ann[] = {"description", "markdownDescription",
                                      "title",       "$comment",
                                      "examples",    "format",
                                      "readOnly",    NULL};
    /* "format" is one for another type than text and for a format that is not
       of the seven (D-288): "int32", "password". */
    for (c = s->first; c != NULL; c = c->next) {
        if (!sn_among(c, known) && !sn_among(c, ann)) {
            return sw_fail(
                w, c,
                "is a JSON Schema keyword this library does not read; a "
                "constraint it cannot enforce is refused rather than dropped",
                c->name, c->nlen);
        }
    }
    return CF_TRUE;
}

static char* sw_dup(const swalk* w, const snode* s) {
    return ((s != NULL) && (s->kind == SN_SCALAR) && (s->value.type == CF_TYPE_TEXT))
               ? cf_arena_dup(w->ar, s->value.u.t.p, s->value.u.t.n)
               : NULL;
}

static cf_bool sw_int(const snode* s, cf_i64* out) {
    if ((s == NULL) || (s->kind != SN_SCALAR) || (s->value.type != CF_TYPE_INT)) {
        return CF_FALSE;
    }
    *out = s->value.u.i;
    return CF_TRUE;
}

#if CF_WITH_REAL
static cf_bool sw_real(const snode* s, double* out) {
    if (s == NULL || s->kind != SN_SCALAR) {
        return CF_FALSE;
    }
    if (s->value.type == CF_TYPE_REAL) {
        *out = s->value.u.r;
        return CF_TRUE;
    }
    if (s->value.type == CF_TYPE_INT) {
        *out = (double)s->value.u.i;
        return CF_TRUE;
    }
    return CF_FALSE;
}
#endif

/* An array of strings as a NULL-terminated list in the arena; what is
   not one is refused as `array` or `texts` says. */
static cf_bool sw_texts(const swalk* w, const snode* c, const char* array,
                        const char* texts, const char* const** out) {
    const snode* e;
    size_t       n = 0;
    size_t       i = 0;
    const char** list;

    if (c->kind != SN_ARRAY) {
        return sw_fail(w, c, array, NULL, 0);
    }
    for (e = c->first; e != NULL; e = e->next) {
        if ((e->kind != SN_SCALAR) || (e->value.type != CF_TYPE_TEXT)) {
            return sw_fail(w, e, texts, NULL, 0);
        }
        ++n;
    }
    list = (const char**)cf_arena_alloc(w->ar, (n + 1u) * sizeof *list);
    if (list == NULL) {
        return cf_error_set(w->err, CF_E_MEMORY, NULL, w->file,
                            "no room for a list of texts");
    }
    for (e = c->first; e != NULL; e = e->next) {
        list[i++] = sw_dup(w, e);
    }
    list[n] = NULL;
    *out    = list;
    return CF_TRUE;
}

/* The const of a text: the one value there is. */
static cf_bool sw_only(const swalk* w, const snode* s, cf_def* d) {
    const snode* c = sn_child(s, "const");
    const char** one;

    if (c == NULL) {
        return CF_TRUE;
    }
    if ((c->kind != SN_SCALAR) || (c->value.type != CF_TYPE_TEXT) ||
        (d->allowed != NULL)) {
        return sw_fail(w, c, "a const of a string is one string, and has no enum", NULL,
                       0);
    }
    one = (const char**)cf_arena_calloc(w->ar, 2u * sizeof *one);
    if (one == NULL) {
        return cf_error_set(w->err, CF_E_MEMORY, NULL, w->file, "no room for a const");
    }
    one[0]     = sw_dup(w, c);
    d->allowed = one;
    return CF_TRUE;
}

/* The scalar part of a leaf - a property's, or its array's items' - its
   type and the constraints of that type, into d. */
static cf_bool sw_scalar(const swalk* w, const snode* s, cf_def* d) {
    enum {
        SCHEMA_INT_TYPE,
        SCHEMA_INT_MIN,
        SCHEMA_INT_EXCLUSIVE_MIN,
        SCHEMA_INT_MAX,
        SCHEMA_INT_EXCLUSIVE_MAX
    };
    static const char* const k_int[] = {
        "type",       "minimum",   "exclusiveMinimum", "maximum", "exclusiveMaximum",
        "multipleOf", "x-unit",    "x-counted",        "default", "x-hidden",
        "deprecated", "writeOnly", "x-sources",        "x-env",   "x-alias",
        "x-argument", NULL};
    static const char* const k_num[] = {
        "type",      "minimum", "maximum", "default",    "deprecated", "writeOnly",
        "x-sources", "x-env",   "x-alias", "x-argument", "x-hidden",   NULL};
    static const char* const k_str[] = {"type",
                                        "minLength",
                                        "maxLength",
                                        "enum",
                                        "const",
                                        "default",
                                        "deprecated",
                                        "writeOnly",
                                        "x-sources",
                                        "x-env",
                                        "x-alias",
                                        "x-argument",
                                        "x-file-relative",
                                        "x-command",
                                        "x-hidden",
                                        "enumDescriptions",
#if CF_WITH_PATTERN
                                        "pattern",
#endif
                                        NULL};
    static const char* const k_bool[] = {
        "type",  "default", "deprecated", "writeOnly", "x-sources",
        "x-env", "x-alias", "x-argument", "x-hidden",  NULL};
    /* Every keyword a leaf of any type may have: where the type is none, one
       outside these is refused by its own name first, so "$anchor" is called
       "$anchor" and not "no type". */
    static const char* const k_any[] = {"type",
                                        "items",
                                        "default",
                                        "deprecated",
                                        "writeOnly",
                                        "minimum",
                                        "maximum",
                                        "exclusiveMinimum",
                                        "exclusiveMaximum",
                                        "x-unit",
                                        "x-counted",
                                        "x-sources",
                                        "x-env",
                                        "x-alias",
                                        "x-argument",
                                        "minLength",
                                        "maxLength",
                                        "enum",
                                        "const",
                                        "multipleOf",
                                        "uniqueItems",
                                        "x-file-relative",
                                        "x-command",
                                        "x-hidden",
                                        "enumDescriptions",
#if CF_WITH_PATTERN
                                        "pattern",
#endif
                                        NULL};
    const snode* type = sn_child(s, "type");
    const snode* c;

    if (sn_text(type, "integer") != CF_FALSE) {
        cf_i64  lo = CF_I64_MIN;
        cf_i64  hi = CF_I64_MAX;
        cf_i64  v;
        cf_bool any = CF_FALSE;
        int     kind;
        d->type = CF_TYPE_INT;
        if (!sw_known(w, s, k_int)) {
            return CF_FALSE;
        }
        c = sn_child(s, "x-unit");
        if (c != NULL) {
            if ((c->kind == SN_SCALAR) && (c->value.type == CF_TYPE_TEXT)) {
                d->unit = schema_unit(w->ds, c->value.u.t.p, c->value.u.t.n);
            }
            if (d->unit == NULL) {
                return sw_fail(w, c, "an x-unit names a known unit", NULL, 0);
            }
        }
        for (kind = SCHEMA_INT_MIN; kind <= SCHEMA_INT_EXCLUSIVE_MAX; ++kind) {
            c = sn_child(s, k_int[kind]);
            if (c != NULL) {
                if ((!sw_int(c, &v)) ||
                    ((kind == SCHEMA_INT_EXCLUSIVE_MIN) && (v == CF_I64_MAX)) ||
                    ((kind == SCHEMA_INT_EXCLUSIVE_MAX) && (v == CF_I64_MIN))) {
                    char what[sizeof "exclusiveMinimum of an integer is an integer"];

                    (void)cf_fmt(what, sizeof what, "%s of an integer is an integer",
                                 k_int[kind]);
                    return sw_fail(w, c, what, NULL, 0);
                }
                switch (kind) {
                case SCHEMA_INT_MIN:
                    lo = v;
                    break;
                case SCHEMA_INT_EXCLUSIVE_MIN:
                    lo = ((v + 1) > lo) ? (v + 1) : lo;
                    break;
                case SCHEMA_INT_MAX:
                    hi = v;
                    break;
                case SCHEMA_INT_EXCLUSIVE_MAX:
                    hi = ((v - 1) < hi) ? (v - 1) : hi;
                    break;
                default:
                    break;
                }
                any = CF_TRUE;
            }
        }
        c = sn_child(s, "multipleOf");
        if ((c != NULL) && (!sw_int(c, &d->step) || (d->step < 1))) {
            return sw_fail(w, c, "multipleOf of an integer is an integer from 1", NULL,
                           0);
        }
        if (any != CF_FALSE) {
            d->has_range = CF_TRUE;
            d->imin      = lo;
            d->imax      = hi;
        }
        return CF_TRUE;
    }
    if (sn_text(type, "number") != CF_FALSE) {
#if CF_WITH_REAL
        double lo = -1.7976931348623157e308, hi = 1.7976931348623157e308;
        d->type = CF_TYPE_REAL;
        c       = sn_child(s, "multipleOf");
        if (c != NULL) {
            return sw_fail(w, c,
                           "multipleOf is for an integer; a real is not a multiple of "
                           "0.1, which has no exact value",
                           NULL, 0);
        }
        if (!sw_known(w, s, k_num)) {
            return CF_FALSE;
        }
        c = sn_child(s, "minimum");
        if (c != NULL && !sw_real(c, &lo)) {
            return sw_fail(w, c, "minimum of a number is a number", NULL, 0);
        }
        c = sn_child(s, "maximum");
        if (c != NULL && !sw_real(c, &hi)) {
            return sw_fail(w, c, "maximum of a number is a number", NULL, 0);
        }
        if (sn_child(s, "minimum") != NULL || sn_child(s, "maximum") != NULL) {
            d->has_range = CF_TRUE;
            d->rmin      = lo;
            d->rmax      = hi;
        }
        return CF_TRUE;
#else
        (void)k_num;
        return sw_fail(w, type, "a number needs a build with CF_WITH_REAL", NULL, 0);
#endif
    }
    if (sn_text(type, "string") != CF_FALSE) {
        cf_i64 v;
        d->type = CF_TYPE_TEXT;
        if (!sw_known(w, s, k_str)) {
            return CF_FALSE;
        }
        c = sn_child(s, "minLength");
        if (c != NULL) {
            if (!sw_int(c, &v) || (v < 0)) {
                return sw_fail(w, c, "minLength is a count", NULL, 0);
            }
            d->min_len = (size_t)v;
        }
        c = sn_child(s, "maxLength");
        if (c != NULL) {
            if (!sw_int(c, &v) || (v < 0)) {
                return sw_fail(w, c, "maxLength is a count", NULL, 0);
            }
            d->max_len = (size_t)v;
        }
        c = sn_child(s, "format");
        if ((c != NULL) && (c->kind == SN_SCALAR) && (c->value.type == CF_TYPE_TEXT)) {
            d->format = cfi_text_format_named(c->value.u.t.p, c->value.u.t.n);
        }
        c = sn_child(s, "enum");
        if ((c != NULL) && !sw_texts(w, c, "enum is an array",
                                     "enum of a string holds strings", &d->allowed)) {
            return CF_FALSE;
        }
        return sw_only(w, s, d);
    }
    if (sn_text(type, "boolean") != CF_FALSE) {
        d->type = CF_TYPE_BOOL;
        return sw_known(w, s, k_bool);
    }
    if (!sw_known(w, s, k_any)) {
        return CF_FALSE;
    }
    if (type == NULL) {
        return sw_fail(w, s, "has no type; a definition here has one", s->name,
                       s->nlen);
    }
    return sw_fail(
        w, type,
        "is not a type this library reads: string, integer, number, boolean, "
        "array or object",
        NULL, 0);
}

/* A default for the scalar type in d, from a schema's value. */
static cf_bool sw_value(const swalk* w, const snode* s, cf_type type, cf_value* out) {
    if (s->kind != SN_SCALAR) {
        return sw_fail(w, s, "the default is not a value of its type", NULL, 0);
    }
    switch (type) {
    case CF_TYPE_INT:
        if (s->value.type == CF_TYPE_INT) {
            *out = s->value;
            return CF_TRUE;
        }
        break;
    case CF_TYPE_REAL:
#if CF_WITH_REAL
        if (s->value.type == CF_TYPE_REAL || s->value.type == CF_TYPE_INT) {
            cf_value_real(out, s->value.type == CF_TYPE_INT ? (double)s->value.u.i
                                                            : s->value.u.r);
            return CF_TRUE;
        }
#endif
        break;
    case CF_TYPE_TEXT:
    case CF_TYPE_BOOL:
        if (s->value.type == type) {
            *out = s->value;
            return CF_TRUE;
        }
        break;
    case CF_TYPE_NULL:
    default:
        break;
    }
    return sw_fail(w, s, "the default is not a value of its type", NULL, 0);
}

/* ------------------------------------------------------------------ *
 * A part of the document in the place of a reference (D-289)
 *
 * sw_part gives a schema as the rest of the walk reads it: `$ref`, by itself or in
 * an allOf, is the part that it names with the words beside it added, and "or null"
 * is `nullable`. A schema without these is itself, and costs one look at its words.
 *
 * The tree is never changed. What is put together is new nodes whose children are the
 * tree's own, so such a node's children have a `parent` that is not it: a walk below
 * one counts its depth and does not look for its root.
 * ------------------------------------------------------------------ */

/* What references may bring in all, in bytes of names and texts and SW_NODE a node.
   A part of parts of parts doubles with each, and this is where that ends. */
#define SW_BROUGHT_MAX ((size_t)4u * 1024u * 1024u)
#define SW_NODE 64u

static cf_bool sw_spend(const swalk* w, const snode* at, size_t n) {
    if (n > (SW_BROUGHT_MAX - w->refs->brought)) {
        return sw_fail(w, at,
                       "the parts this schema's references bring are more than 4 MiB",
                       NULL, 0);
    }
    w->refs->brought += n;
    return CF_TRUE;
}

/* Everything in `s`, as sw_spend counts it, but no further than its limit. */
static size_t sn_weight(const snode* s) {
    const snode* c     = s;
    size_t       n     = 0u;
    size_t       depth = 0u;

    while (n <= SW_BROUGHT_MAX) {
        n += SW_NODE + c->nlen;
        if ((c->kind == SN_SCALAR) && (c->value.type == CF_TYPE_TEXT)) {
            n += c->value.u.t.n;
        }
        if (c->first != NULL) {
            c = c->first;
            ++depth;
            continue;
        }
        while ((depth > 0u) && (c->next == NULL)) {
            c = c->parent;
            --depth;
        }
        if (depth == 0u) {
            break;
        }
        c = c->next;
    }
    return n;
}

/* Whether two nodes hold the same, their own names aside. */
static cf_bool sn_same(const snode* a, const snode* b) {
    size_t depth = 0u;

    for (;;) {
        if ((a->kind != b->kind) || ((a->first == NULL) != (b->first == NULL)) ||
            ((a->kind == SN_SCALAR) && !cf_value_equal(&a->value, &b->value))) {
            return CF_FALSE;
        }
        if (a->first != NULL) {
            a = a->first;
            b = b->first;
            ++depth;
        } else {
            while ((depth > 0u) && (a->next == NULL) && (b->next == NULL)) {
                a = a->parent;
                b = b->parent;
                --depth;
            }
            if (depth == 0u) {
                return CF_TRUE;
            }
            a = a->next;
            b = b->next;
        }
        if ((a == NULL) || (b == NULL) || (a->nlen != b->nlen) ||
            ((a->nlen != 0u) && (memcmp(a->name, b->name, a->nlen) != 0))) {
            return CF_FALSE;
        }
    }
}

/* A node of its own with what `s` has; `whole` keeps its children, which stay the
   tree's. */
static snode* sw_copy(const swalk* w, const snode* s, cf_bool whole) {
    snode* c = NULL;

    if (sw_spend(w, s, SW_NODE) != CF_FALSE) {
        c = (snode*)cf_arena_alloc(w->ar, sizeof *c);
        if (c == NULL) {
            (void)cf_error_set(w->err, CF_E_MEMORY, NULL, w->file,
                               "no room for a part of the schema");
        } else {
            *c      = *s;
            c->next = NULL;
            if (!whole) {
                c->first = NULL;
                c->last  = NULL;
            }
        }
    }
    return c;
}

/* `c`, a node nothing else holds, as the last child of `to`. */
static void sn_append(snode* to, snode* c) {
    if (to->last != NULL) {
        to->last->next = c;
    } else {
        to->first = c;
    }
    to->last   = c;
    to->parted = CF_TRUE; /* c is not looked at */
}

/* `c`, a child of `to` that is a copy, out of it. */
static void sn_remove(snode* to, const snode* c) {
    snode* before = NULL;
    snode* at     = to->first;

    while (at != c) {
        before = at;
        at     = at->next;
    }
    if (before != NULL) {
        before->next = at->next;
    } else {
        to->first = at->next;
    }
    if (to->last == at) {
        to->last = before;
    }
}

static cf_bool sw_append_copy(const swalk* w, snode* to, const snode* s) {
    snode* c = sw_copy(w, s, CF_TRUE);

    if (c == NULL) {
        return CF_FALSE;
    }
    sn_append(to, c);
    return CF_TRUE;
}

/* The children of `more` after those of `to`: of an object, a name that both have
   says the same in both. */
static cf_bool sw_union(const swalk* w, snode* to, const snode* more) {
    const snode* c;

    if (to->kind != more->kind) {
        return sw_fail(w, more, "is of another kind than in the part it refers to",
                       more->name, more->nlen);
    }
    for (c = more->first; c != NULL; c = c->next) {
        const snode* had =
            (to->kind == SN_OBJECT) ? sn_named(to, c->name, c->nlen) : NULL;

        if (had == NULL) {
            if (!sw_append_copy(w, to, c)) {
                return CF_FALSE;
            }
        } else if (!sn_same(had, c)) {
            return sw_fail(w, had, "is said twice, and differently, across a reference",
                           c->name, c->nlen);
        } else {
            /* said twice, and the same */
        }
    }
    return CF_TRUE;
}

/* The words of `part` added to `to`. What only describes is said by the nearest; any
   other word that both have adds up or is the same. */
static cf_bool sw_add(const swalk* w, snode* to, const snode* part) {
    static const char* const k_nearest[] = {"description",
                                            "markdownDescription",
                                            "enumDescriptions",
                                            "title",
                                            "$comment",
                                            "examples",
                                            "readOnly",
                                            "deprecated",
                                            "default",
                                            "$defs",
                                            "definitions",
                                            "$schema",
                                            "$id",
                                            NULL};
    static const char* const k_adds[]    = {"properties", "required", "allOf", NULL};
    const snode*             c;

    if (part->nullable != CF_FALSE) {
        to->nullable = CF_TRUE;
    }
    for (c = part->first; c != NULL; c = c->next) {
        snode* had = to->first;

        while ((had != NULL) &&
               ((had->nlen != c->nlen) || (memcmp(had->name, c->name, c->nlen) != 0))) {
            had = had->next;
        }
        if (had == NULL) {
            if (!sw_append_copy(w, to, c)) {
                return CF_FALSE;
            }
        } else if (sn_among(c, k_adds) && (c->kind != SN_SCALAR)) {
            /* A list of its own, for `had` may be a copy that holds the tree's. */
            snode* sum = sw_copy(w, had, CF_FALSE);

            if ((sum == NULL) || !sw_union(w, sum, had) || !sw_union(w, sum, c)) {
                return CF_FALSE;
            }
            had->first = sum->first;
            had->last  = sum->last;
        } else if (!sn_among(c, k_nearest) && !sn_same(had, c)) {
            return sw_fail(w, had, "says another thing than the part it refers to",
                           c->name, c->nlen);
        } else {
            /* both say the same, or the nearest has said it */
        }
    }
    return CF_TRUE;
}

/* One byte of a pointer in a fragment: "%25" is a '%'. -1 at a malformed one. */
static int sw_hex(char c) {
    int v = -1;

    if ((c >= '0') && (c <= '9')) {
        v = c - '0';
    } else if ((c >= 'a') && (c <= 'f')) {
        v = (c - 'a') + 10;
    } else if ((c >= 'A') && (c <= 'F')) {
        v = (c - 'A') + 10;
    } else {
        /* no digit */
    }
    return v;
}

/* The text of a reference without its '#', each "%xx" the byte it is for; false for
   a '%' of another form. */
static cf_bool sw_unescape(char* to, const char* p, size_t n, size_t* len) {
    size_t i   = 0u;
    size_t out = 0u;

    while (i < n) {
        if (p[i] == '%') {
            const int hi = ((n - i) > 2u) ? sw_hex(p[i + 1u]) : -1;
            const int lo = ((n - i) > 2u) ? sw_hex(p[i + 2u]) : -1;

            if ((hi < 0) || (lo < 0)) {
                return CF_FALSE;
            }
            to[out] = (char)(unsigned char)((hi * 16) + lo);
            i += 3u;
        } else {
            to[out] = p[i];
            ++i;
        }
        ++out;
    }
    *len = out;
    return CF_TRUE;
}

/* The child of `s` that the token names: "~1" is a '/' and "~0" a '~' (RFC 6901);
   of an array, the element of that number. `token` is changed in its place. */
static const snode* sw_token(const snode* s, char* token, size_t n) {
    const snode* c   = NULL;
    size_t       i   = 0u;
    size_t       len = 0u;

    while (i < n) {
        char b = token[i];

        ++i;
        if (b == '~') {
            if ((i == n) || ((token[i] != '0') && (token[i] != '1'))) {
                return NULL;
            }
            b = (token[i] == '0') ? '~' : '/';
            ++i;
        }
        token[len] = b;
        ++len;
    }
    if (s->kind == SN_OBJECT) {
        c = sn_named(s, token, len);
    } else if ((s->kind == SN_ARRAY) && (len > 0u) && (len < 10u) &&
               ((token[0] != '0') || (len == 1u))) {
        size_t at = 0u;

        c = s->first;
        for (i = 0u; i < len; ++i) {
            if (!cf_is_digit((unsigned char)token[i])) {
                return NULL;
            }
            at = (at * 10u) + ((size_t)(unsigned char)token[i] - (size_t)'0');
        }
        for (; (c != NULL) && (at > 0u); --at) {
            c = c->next;
        }
    } else {
        /* a value has nothing in it */
    }
    return c;
}

/* The part of the document that `ref` names. */
static const snode* sw_target(const swalk* w, const snode* ref) {
    const snode* s = w->refs->root;
    const char*  p;
    char*        text;
    size_t       n;
    size_t       at = 0u;

    if ((ref->kind != SN_SCALAR) || (ref->value.type != CF_TYPE_TEXT)) {
        (void)sw_fail(w, ref, "$ref is a text", NULL, 0);
        return NULL;
    }
    p = ref->value.u.t.p;
    n = ref->value.u.t.n;
    if ((n == 0u) || (p[0] != '#')) {
        (void)sw_fail(w, ref,
                      "is a part of another document; a contract opens no other file",
                      p, n);
        return NULL;
    }
    text = (char*)cf_arena_alloc(w->ar, n);
    if (text == NULL) {
        (void)cf_error_set(w->err, CF_E_MEMORY, NULL, w->file,
                           "no room for a reference");
        return NULL;
    }
    if (!sw_unescape(text, &p[1], n - 1u, &n) || ((n > 0u) && (text[0] != '/'))) {
        (void)sw_fail(w, ref,
                      "is no JSON Pointer; a part is named as \"#/$defs/<name>\"", p,
                      ref->value.u.t.n);
        return NULL;
    }
    while ((s != NULL) && (at < n)) {
        size_t end = at + 1u;

        while ((end < n) && (text[end] != '/')) {
            ++end;
        }
        s  = sw_token(s, &text[at + 1u], end - (at + 1u));
        at = end;
    }
    if (s == NULL) {
        (void)sw_fail(w, ref,
                      "is a reference to nothing: the document has no such part", p,
                      ref->value.u.t.n);
    } else if (s->kind != SN_OBJECT) {
        (void)sw_fail(w, ref, "is a reference to what is no schema", p,
                      ref->value.u.t.n);
        s = NULL;
    } else {
        /* the part */
    }
    return s;
}

/* The way from a part back to itself, "#/$defs/a -> #/$defs/b -> #/$defs/a". */
static void sw_circle(const swalk* w, const snode* ref, const sw_frame* from) {
    char   path[CF_MESSAGE_MAX];
    size_t n = cf_fmt_append(path, sizeof path, 0u, "a part that has itself in it: ");
    int    depth;

    for (depth = from->depth; depth <= w->refs->top->depth; ++depth) {
        const sw_frame* f = w->refs->top;

        while (f->depth != depth) {
            f = f->up;
        }
        if (f->ref != NULL) {
            n = cf_fmt_append(path, sizeof path, n, "%S -> ", f->ref->value.u.t.p,
                              f->ref->value.u.t.n);
        } else {
            n = cf_fmt_append(path, sizeof path, n, "# -> ");
        }
    }
    (void)cf_fmt_append(path, sizeof path, n, "%S", ref->value.u.t.p, ref->value.u.t.n);
    (void)sw_fail(w, ref, path, NULL, 0);
}

/* The part that `ref` names, which the walk is inside of from here on. */
static const snode* sw_enter(const swalk* w, const snode* ref) {
    const snode*          s     = sw_target(w, ref);
    const sw_frame* const top   = w->refs->top;
    const int             depth = (top != NULL) ? top->depth : 0;
    const sw_frame*       f;
    sw_frame*             in;

    if (s == NULL) {
        return NULL;
    }
    for (f = top; f != NULL; f = f->up) {
        if (f->target == s) {
            sw_circle(w, ref, f);
            return NULL;
        }
    }
    if (depth >= CF_MAX_DEPTH) {
        (void)sw_fail(w, ref,
                      "the references nest deeper than this build's CF_MAX_DEPTH", NULL,
                      0);
        return NULL;
    }
    if (!sw_spend(w, ref, sn_weight(s))) {
        return NULL;
    }
    in = (sw_frame*)cf_arena_alloc(w->ar, sizeof *in);
    if (in == NULL) {
        (void)cf_error_set(w->err, CF_E_MEMORY, NULL, w->file,
                           "no room for a reference");
        return NULL;
    }
    in->up       = top;
    in->target   = s;
    in->ref      = ref;
    in->depth    = depth + 1;
    w->refs->top = in;
    return s;
}

/* Out of every part entered since `top` was the last. */
static void sw_leave(const swalk* w, const sw_frame* top) {
    w->refs->top = top;
}

/* The schema beside {"type": "null"} in an anyOf of these two, or NULL. */
static const snode* sn_or_null(const snode* c) {
    const snode* a = (c->kind == SN_ARRAY) ? c->first : NULL;
    const snode* b = (a != NULL) ? a->next : NULL;

    if ((b == NULL) || (b->next != NULL)) {
        return NULL;
    }
    if (sn_text(sn_child(a, "type"), "null") && (a->first->next == NULL)) {
        return b;
    }
    return (sn_text(sn_child(b, "type"), "null") && (b->first->next == NULL)) ? a
                                                                              : NULL;
}

/* The name beside "null" in a type of these two, or NULL. */
static const snode* sn_type_or_null(const snode* c) {
    const snode* a = (c->kind == SN_ARRAY) ? c->first : NULL;
    const snode* b = (a != NULL) ? a->next : NULL;

    if ((b == NULL) || (b->next != NULL)) {
        return NULL;
    }
    return sn_text(a, "null") ? b : (sn_text(b, "null") ? a : NULL);
}

/* Whether a schema has a word that sw_part is for. */
static cf_bool sn_plain(const snode* s) {
    const snode* c;

    if (s->parted == CF_FALSE) {
        return CF_TRUE;
    }
    for (c = s->first; c != NULL; c = c->next) {
        if ((c->nlen == 4u) || (c->nlen == 5u)) {
            if (sn_is(c, "$ref") || sn_is(c, "allOf") || sn_is(c, "anyOf") ||
                ((c->kind == SN_ARRAY) && sn_is(c, "type"))) {
                return CF_FALSE;
            }
        }
    }
    return CF_TRUE;
}

static const snode* sw_part(const swalk* w, const snode* s);

/* The parts that the allOf `all` names, added to `to`; what is a relation, there or
   in a part, stays in the allOf (sw_relations). */
static cf_bool sw_part_all(const swalk* w, snode* to, const snode* all) {
    const snode* e;
    snode*       kept;
    snode        own; /* a schema of nothing but what is kept */

    if (all->kind != SN_ARRAY) {
        return sw_append_copy(w, to, all);
    }
    (void)memset(&own, 0, sizeof own);
    own.kind = SN_OBJECT;
    kept     = sw_copy(w, all, CF_FALSE);
    if (kept == NULL) {
        return CF_FALSE;
    }
    for (e = all->first; e != NULL; e = e->next) {
        const sw_frame* const top  = w->refs->top;
        const snode*          part = NULL;

        if ((e->kind == SN_OBJECT) && (sn_child(e, "$ref") != NULL)) {
            part = sw_part(w, e);
            if (part == NULL) {
                return CF_FALSE;
            }
            if ((sn_child(part, "type") == NULL) &&
                (sn_child(part, "properties") == NULL)) {
                sw_leave(w, top);
                part = NULL;
            }
        }
        if (part != NULL) {
            if (!sw_add(w, to, part)) {
                return CF_FALSE;
            }
        } else if (!sw_append_copy(w, kept, e)) {
            return CF_FALSE;
        } else {
            /* read with the relations */
        }
    }
    if (kept->first == NULL) {
        return CF_TRUE;
    }
    sn_append(&own, kept);
    return sw_add(w, to, &own);
}

/* A schema as the walk reads it: see above. The parts entered on the way stay on
   w->refs->top, for the caller to leave. The references bound the depth. */
static const snode* sw_part(const swalk* w, const snode* s) {
    const snode* c;
    const snode* part;
    snode*       to;

    if ((s->kind != SN_OBJECT) || sn_plain(s)) {
        return s;
    }
    to = sw_copy(w, s, CF_FALSE);
    if (to == NULL) {
        return NULL;
    }
    /* First what is said here, for the nearest counts. */
    for (c = s->first; c != NULL; c = c->next) {
        const snode* named = sn_is(c, "type") ? sn_type_or_null(c) : NULL;

        if (sn_is(c, "$ref") || sn_is(c, "allOf") ||
            (sn_is(c, "anyOf") && (sn_or_null(c) != NULL))) {
            continue;
        }
        if (named != NULL) {
            snode* type = sw_copy(w, named, CF_TRUE);

            if (type == NULL) {
                return NULL;
            }
            type->name   = c->name;
            type->nlen   = c->nlen;
            to->nullable = CF_TRUE;
            sn_append(to, type);
        } else if (!sw_append_copy(w, to, c)) {
            return NULL;
        } else {
            /* as it is */
        }
    }
    c = sn_child(s, "$ref");
    if (c != NULL) {
        part = sw_enter(w, c);
        part = (part != NULL) ? sw_part(w, part) : NULL;
        if ((part == NULL) || !sw_add(w, to, part)) {
            return NULL;
        }
    }
    c    = sn_child(s, "anyOf");
    part = (c != NULL) ? sn_or_null(c) : NULL;
    if (part != NULL) {
        to->nullable = CF_TRUE;
        part         = sw_part(w, part);
        if ((part == NULL) || !sw_add(w, to, part)) {
            return NULL;
        }
    }
    c = sn_child(s, "allOf");
    if ((c != NULL) && !sw_part_all(w, to, c)) {
        return NULL;
    }
    c = sn_child(to, "default");
    if (to->nullable && (c != NULL) && (c->kind == SN_SCALAR) &&
        (c->value.type == CF_TYPE_NULL)) {
        sn_remove(to, c); /* no value is what a key has without a default */
    }
    return to;
}

/* The property `p` as the walk reads it, its items with it, and its default the one
   that `dflt`, the default of its table, has for it. */
static const snode* sw_property_part(const swalk* w, const snode* p,
                                     const snode* dflt) {
    const snode* s = sw_part(w, p);
    const snode* v = (dflt != NULL) ? sn_named(dflt, p->name, p->nlen) : NULL;
    const snode* items;
    const snode* item;
    snode*       to;
    const snode* c;

    if (s == NULL) {
        return NULL;
    }
    items = sn_text(sn_child(s, "type"), "array") ? sn_child(s, "items") : NULL;
    item  = (items != NULL) ? sw_part(w, items) : NULL;
    if ((items != NULL) && (item == NULL)) {
        return NULL;
    }
    if ((item != NULL) && item->nullable) {
        (void)sw_fail(w, items, "an element of a list has a value, and is never null",
                      NULL, 0);
        return NULL;
    }
    if ((item == items) && (v == NULL)) {
        return s;
    }
    to = sw_copy(w, s, CF_FALSE);
    for (c = s->first; (c != NULL) && (to != NULL); c = c->next) {
        if ((c == items) && (item != items)) {
            to = sw_append_copy(w, to, item) ? to : NULL;
            if (to != NULL) {
                to->last->name = items->name;
                to->last->nlen = items->nlen;
            }
        } else if ((v == NULL) || !sn_is(c, "default")) {
            to = sw_append_copy(w, to, c) ? to : NULL;
        } else {
            /* the table's instead */
        }
    }
    if ((to != NULL) && (v != NULL) &&
        !(s->nullable && (v->kind == SN_SCALAR) && (v->value.type == CF_TYPE_NULL))) {
        to = sw_append_copy(w, to, v) ? to : NULL;
        if (to != NULL) {
            to->last->name = "default";
            to->last->nlen = sizeof "default" - 1u;
        }
    }
    return to;
}

static cf_bool sw_relate(const swalk* w, const snode* at, cf_relation kind,
                         const char* key, const char* const* others, size_t n,
                         const char* value);

static cf_bool sw_defined(const swalk* w, const snode* s, const cf_def* d) {
    char why[CF_MESSAGE_MAX];

    if (cf_define(w->ds, d, w->err) != CF_FALSE) {
        return CF_TRUE;
    }
    /* The definition's own refusal, with the schema's place first. */
    if (w->err == NULL) {
        return CF_FALSE;
    }
    (void)cf_fmt(why, sizeof why, "%s", w->err->message);
    return sw_fail(w, s, why, NULL, 0);
}

/* The refusal that the definitions gave, with the schema's place first. */
static cf_bool sw_refused(const swalk* w, const snode* at) {
    char why[CF_MESSAGE_MAX];

    if (w->err->code == CF_E_MEMORY) {
        return CF_FALSE;
    }
    (void)cf_fmt(why, sizeof why, "%s", w->err->message);
    return sw_fail(w, at, why, NULL, 0);
}

/* `said`, a text or NULL, as what the table `name` is for (D-303). */
static cf_bool sw_told(const swalk* w, const snode* said, const char* name) {
    const char* text = NULL;

    if ((said != NULL) && (said->kind == SN_SCALAR) &&
        (said->value.type == CF_TYPE_TEXT) && (said->value.u.t.n > 0u)) {
        text = sw_dup(w, said);
        if (text == NULL) {
            return cf_error_set(w->err, CF_E_MEMORY, NULL, w->file,
                                "no room for the text of a table");
        }
    }
    return ((text == NULL) || (text[0] == '\0') ||
            cfi_defset_table(w->ds, name, text, w->err))
               ? CF_TRUE
               : CF_FALSE;
}

/* The variables that x-env names for a key that is defined (D-285). */
static cf_bool sw_env_names(const swalk* w, const snode* s, const char* key) {
    const snode*       c     = sn_child(s, "x-env");
    const char* const* names = NULL;

    if (c == NULL) {
        return CF_TRUE;
    }
    if (!sw_texts(w, c, "x-env is an array", "x-env holds names of variables",
                  &names) ||
        (names == NULL)) {
        return CF_FALSE;
    }
    for (; *names != NULL; ++names) {
        if (!cfi_defset_env_name(w->ds, key, *names, w->err)) {
            return sw_refused(w, c);
        }
    }
    return CF_TRUE;
}

/* The options that x-alias names, and the argument that x-argument numbers from 1
   (D-295). */
static cf_bool sw_command(const swalk* w, const snode* s, const char* key) {
    const snode*       a     = sn_child(s, "x-alias");
    const snode*       n     = sn_child(s, "x-argument");
    const char* const* names = NULL;
    cf_i64             turn  = 0;

    if ((a != NULL) && !sw_texts(w, a, "x-alias is an array",
                                 "x-alias holds names of options", &names)) {
        return CF_FALSE;
    }
    for (; (names != NULL) && (*names != NULL); ++names) {
        if (!cfi_defset_alias(w->ds, key, *names, w->err)) {
            return sw_refused(w, a);
        }
    }
    if (n == NULL) {
        return CF_TRUE;
    }
    if (!sw_int(n, &turn) || (turn < 1) || (turn > 65535)) {
        return sw_fail(w, n, "x-argument is the argument's number, from 1", NULL, 0);
    }
    return cfi_defset_argument(w->ds, key, (size_t)turn, w->err) ? CF_TRUE
                                                                 : sw_refused(w, n);
}

/* What each command of a key is for: enumDescriptions, in the order of enum, which only
   describes when the key is no such one (D-303). */
static cf_bool sw_commands(const swalk* w, const snode* s, const cf_def* d) {
    const snode* const told = sn_child(s, "enumDescriptions");
    const char* const  dot  = strrchr(d->key, '.');
    const size_t       at   = (dot != NULL) ? ((size_t)(dot - d->key) + 1u) : 0u;
    char               name[CF_KEY_MAX];
    const snode*       text;
    size_t             i = 0u;

    if ((told == NULL) || (told->kind != SN_ARRAY) || (d->allowed == NULL) ||
        ((d->flags & (unsigned)CF_COMMAND) == 0u)) {
        return CF_TRUE;
    }
    (void)memcpy(name, d->key, at);
    for (text = told->first; (text != NULL) && (d->allowed[i] != NULL);
         text = text->next) {
        const size_t n = cf_fmt(&name[at], sizeof name - at, "%s", d->allowed[i]);

        if (((at + n) < sizeof name) && !sw_told(w, text, name)) {
            return CF_FALSE;
        }
        ++i;
    }
    return CF_TRUE;
}

/* A key that is required: by itself, or with the others of its table. */
static unsigned sw_flag_required(const swalk* w) {
    return (w->refs->wanted == NULL) ? (unsigned)CF_REQUIRED : 0u;
}
static cf_bool sw_want(const swalk* w, const snode* at, const char* key);

/* A property that is a value or a list of values. */
static cf_bool sw_leaf(const swalk* w, const snode* s, const char* key,
                       cf_bool required) {
    static const char* const k_arr[] = {
        "type",  "items",   "default",    "deprecated",  "writeOnly",       "x-sources",
        "x-env", "x-alias", "x-argument", "uniqueItems", "x-file-relative", "x-hidden",
        NULL};
    cf_def       d;
    const snode* c;
    const snode* desc = sn_child(s, "description");
    const snode* body = s;

    cf_def_init(&d, CF_TYPE_TEXT, key);
    if (sn_text(sn_child(s, "type"), "array") != CF_FALSE) {
        if (!sw_known(w, s, k_arr)) {
            return CF_FALSE;
        }
        body = sn_child(s, "items");
        if ((body == NULL) || (body->kind != SN_OBJECT)) {
            return sw_fail(w, s, "is an array without one schema for its items",
                           s->name, s->nlen);
        }
        if (sn_text(sn_child(body, "type"), "array") != CF_FALSE) {
            return sw_fail(w, body,
                           "is a list of lists, which a definition cannot describe; "
                           "each element is its own key",
                           s->name, s->nlen);
        }
        d.list_mode = CF_LIST_REPLACE;
    }
    if (!sw_scalar(w, body, &d)) {
        return CF_FALSE;
    }
    if ((body != s) &&
        ((sn_child(body, "default") != NULL) ||
         (sn_child(body, "deprecated") != NULL) ||
         (sn_child(body, "writeOnly") != NULL) ||
         (sn_child(body, "x-sources") != NULL) || (sn_child(body, "x-env") != NULL))) {
        return sw_fail(w, body, "an item's default and flags belong to its array", NULL,
                       0);
    }
    if (desc == NULL) {
        desc = sn_child(s, "title");
    }
    d.description = sw_dup(w, desc);
    if (!sw_flag(w, s, "uniqueItems", "uniqueItems is true or false", CF_UNIQUE,
                 &d.flags) ||
        !sw_flag(w, s, "deprecated", "deprecated is true or false", CF_DEPRECATED,
                 &d.flags) ||
        !sw_flag(w, s, "writeOnly", "writeOnly is true or false", CF_SENSITIVE,
                 &d.flags) ||
        !sw_flag(w, s, "x-file-relative", "x-file-relative is true or false",
                 CF_FILE_RELATIVE, &d.flags) ||
        !sw_flag(w, s, "x-counted", "x-counted is true or false", CF_COUNTED,
                 &d.flags) ||
        !sw_flag(w, s, "x-command", "x-command is true or false", CF_COMMAND,
                 &d.flags) ||
        !sw_flag(w, s, "x-hidden", "x-hidden is true or false", CF_HIDDEN, &d.flags)) {
        return CF_FALSE;
    }
    if (required != CF_FALSE) {
        d.flags |= sw_flag_required(w);
    }
    if (s->nullable != CF_FALSE) {
        d.flags |= (unsigned)CF_NULLABLE;
    }
    c = sn_child(s, "x-sources");
    if (c != NULL) {
        if (!sw_texts(w, c, "x-sources is an array", "x-sources holds source names",
                      &d.policy)) {
            return CF_FALSE;
        }
        if (d.policy[0] == NULL) {
            return sw_fail(w, c, "x-sources names at least one source", NULL, 0);
        }
    }
    c = sn_child(s, "default");
    if (c != NULL) {
        if (d.list_mode == CF_LIST_NONE) {
            if (!sw_value(w, c, d.type, &d.default_value)) {
                return CF_FALSE;
            }
        } else {
            const snode* e;
            size_t       n = 0;
            size_t       i = 0;
            cf_value*    vals;
            if (c->kind != SN_ARRAY) {
                return sw_fail(w, c, "the default of an array is an array", NULL, 0);
            }
            for (e = c->first; e != NULL; e = e->next) {
                ++n;
            }
            vals = (cf_value*)cf_arena_calloc(w->ar, (n + 1u) * sizeof *vals);
            if (vals == NULL) {
                return cf_error_set(w->err, CF_E_MEMORY, NULL, w->file,
                                    "no room for a default");
            }
            for (e = c->first; e != NULL; e = e->next) {
                if (!sw_value(w, e, d.type, &vals[i++])) {
                    return CF_FALSE;
                }
            }
            d.list_defaults      = vals;
            d.list_default_count = n;
        }
        d.has_default = CF_TRUE;
    }
    if (!sw_defined(w, s, &d) || !sw_env_names(w, s, key) || !sw_command(w, s, key) ||
        !sw_commands(w, s, &d) || (required && !s->nullable && !sw_want(w, s, key))) {
        return CF_FALSE;
    }
#if CF_WITH_PATTERN
    c = sn_child(body, "pattern");
    if (c != NULL) {
        const char* pattern;

        if (c->kind != SN_SCALAR || c->value.type != CF_TYPE_TEXT ||
            memchr(c->value.u.t.p, 0, c->value.u.t.n) != NULL) {
            return sw_fail(w, c, "a pattern is a text without a NUL", NULL, 0);
        }
        pattern = sw_dup(w, c);
        if (pattern == NULL) {
            return cf_error_set(w->err, CF_E_MEMORY, NULL, w->file,
                                "no room for a pattern");
        }
        return sw_relate(w, c, CF_REL_MATCHES, key, NULL, 0u, pattern);
    }
#endif
    return CF_TRUE;
}

/* "required": the names of the properties that must be given. */
static cf_bool sw_required(const snode* obj, const char* name, size_t n) {
    const snode* r = sn_child(obj, "required");
    const snode* e;
    if ((r == NULL) || (r->kind != SN_ARRAY)) {
        return CF_FALSE;
    }
    for (e = r->first; e != NULL; e = e->next) {
        if ((e->kind == SN_SCALAR) && (e->value.type == CF_TYPE_TEXT) &&
            (e->value.u.t.n == n) && (memcmp(e->value.u.t.p, name, n) == 0)) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* ------------------------------------------------------------------ *
 * Relations between keys (D-211)
 *
 * A term is a key a small schema asks for: {"required": ["cert"]}, or, for
 * a key further down, {"properties": {"tls": {"required": ["cert"]}},
 * "required": ["tls"]}. Every name under "properties" is required too: to
 * JSON Schema a property that is absent passes its schema, and a rule that
 * an absent key fulfils is not the rule that was meant.
 * ------------------------------------------------------------------ */

typedef struct sw_term {
    struct sw_term* next;
    const snode*    at;
    const char*     key;
    const snode*    value; /* its const, or its enum, or NULL */
} sw_term;

typedef struct sw_terms {
    sw_term* first;
    sw_term* last;
    size_t   count;
} sw_terms;

/* The whole key of the name `n` in the object `key`, in the arena. */
static const char* sw_key(const swalk* w, const snode* at, const char* key, size_t klen,
                          const char* name, size_t n) {
    const size_t start = klen + ((klen > 0u) ? 1u : 0u);
    char*        whole;

    if ((start + n) >= (size_t)CF_KEY_MAX) {
        (void)sw_fail(w, at, "makes a key longer than CF_KEY_MAX", name, n);
        return NULL;
    }
    whole = (char*)cf_arena_alloc(w->ar, start + n + 1u);
    if (whole == NULL) {
        (void)cf_error_set(w->err, CF_E_MEMORY, NULL, w->file,
                           "no room for a relation");
        return NULL;
    }
    if (klen > 0u) {
        (void)memcpy(whole, key, klen);
        whole[klen] = '.';
    }
    (void)memcpy(&whole[start], name, n);
    whole[start + n] = '\0';
    return whole;
}

static cf_bool sw_term_add(const swalk* w, sw_terms* out, const snode* at,
                           const char* key, const snode* value) {
    sw_term* t = (sw_term*)cf_arena_alloc(w->ar, sizeof *t);

    if (t == NULL) {
        return cf_error_set(w->err, CF_E_MEMORY, NULL, w->file,
                            "no room for a relation");
    }
    t->next  = NULL;
    t->at    = at;
    t->key   = key;
    t->value = value;
    if (out->last != NULL) {
        out->last->next = t;
    } else {
        out->first = t;
    }
    out->last = t;
    ++out->count;
    return CF_TRUE;
}

/* `key`, which is required, for sw_maybe where that is only with its table. */
static cf_bool sw_want(const swalk* w, const snode* at, const char* key) {
    const char* kept;

    if (w->refs->wanted == NULL) {
        return CF_TRUE;
    }
    kept = cf_arena_dup(w->ar, key, strlen(key));
    if (kept == NULL) {
        return cf_error_set(w->err, CF_E_MEMORY, NULL, w->file,
                            "no room for a relation");
    }
    return sw_term_add(w, w->refs->wanted, at, kept, NULL);
}

/* The property `name` of `s`, or NULL. */
static const snode* sw_property(const snode* s, const char* name, size_t n) {
    const snode* props = sn_child(s, "properties");

    return (props != NULL) ? sn_named(props, name, n) : NULL;
}

/* The terms of `s`, whose names are in the object `key`; a const or an enum
   only where `values` lets one. The reader bounds the depth. */
static cf_bool sw_term_list(const swalk* w, const snode* s, const char* key,
                            size_t klen, cf_bool values, sw_terms* out) {
    static const char* const k_term[]  = {"properties", "required", NULL};
    static const char* const k_value[] = {"const", "enum", NULL};
    const snode*             req       = sn_child(s, "required");
    const snode*             props     = sn_child(s, "properties");
    const snode*             e;

    if ((s->kind != SN_OBJECT) || (req == NULL) || (req->kind != SN_ARRAY) ||
        ((props != NULL) && (props->kind != SN_OBJECT))) {
        return sw_fail(w, s,
                       "a relation asks for keys as \"required\": [names], with the "
                       "tables they are in under \"properties\"",
                       NULL, 0);
    }
    if (!sw_known(w, s, k_term)) {
        return CF_FALSE;
    }
    for (e = (props != NULL) ? props->first : NULL; e != NULL; e = e->next) {
        if (!sw_required(s, e->name, e->nlen)) {
            return sw_fail(w, e,
                           "is asked about and not in \"required\", so that an absent "
                           "key would pass",
                           e->name, e->nlen);
        }
    }
    for (e = req->first; e != NULL; e = e->next) {
        const snode* p     = NULL;
        const snode* value = NULL;
        const char*  whole;

        if ((e->kind != SN_SCALAR) || (e->value.type != CF_TYPE_TEXT)) {
            return sw_fail(w, e, "required holds names", NULL, 0);
        }
        whole = sw_key(w, e, key, klen, e->value.u.t.p, e->value.u.t.n);
        if (whole == NULL) {
            return CF_FALSE;
        }
        p = sw_property(s, e->value.u.t.p, e->value.u.t.n);
        if ((p != NULL) && (p->kind != SN_OBJECT)) {
            return sw_fail(w, p, "is a property whose schema is not an object", p->name,
                           p->nlen);
        }
        if ((p != NULL) && ((sn_child(p, "required") != NULL) ||
                            (sn_child(p, "properties") != NULL))) {
            if (!sw_term_list(w, p, whole, strlen(whole), values, out)) {
                return CF_FALSE;
            }
            continue;
        }
        if (p != NULL) {
            if (!sw_known(w, p, k_value)) {
                return CF_FALSE;
            }
            value = sn_child(p, "const");
            if (value == NULL) {
                value = sn_child(p, "enum");
            } else if (sn_child(p, "enum") != NULL) {
                return sw_fail(w, p, "has a const and an enum; one says it", p->name,
                               p->nlen);
            } else {
                /* the const */
            }
            if ((value != NULL) && !values) {
                return sw_fail(w, value,
                               "a value is asked about in \"if\" only; elsewhere a "
                               "relation asks for keys",
                               NULL, 0);
            }
        }
        if (!sw_term_add(w, out, e, whole, value)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The relation, its refusal said at its place in the schema. */
static cf_bool sw_relate(const swalk* w, const snode* at, cf_relation kind,
                         const char* key, const char* const* others, size_t n,
                         const char* value) {
    if (!cfi_defset_relation(w->ds, kind, key, others, n, value, w->err)) {
        char why[CF_MESSAGE_MAX];

        if ((w->err == NULL) || (w->err->code == CF_E_MEMORY)) {
            return CF_FALSE;
        }
        (void)cf_fmt(why, sizeof why, "%s", w->err->message);
        return sw_fail(w, at, why, NULL, 0);
    }
    return CF_TRUE;
}

/* The keys of the terms after `from`, as a relation takes them. */
static const char* const* sw_term_keys(const swalk* w, const sw_term* from, size_t n) {
    const char** list = (const char**)cf_arena_alloc(w->ar, (n + 1u) * sizeof *list);
    size_t       i    = 0u;

    if (list == NULL) {
        (void)cf_error_set(w->err, CF_E_MEMORY, NULL, w->file,
                           "no room for a relation");
        return NULL;
    }
    for (; from != NULL; from = from->next) {
        list[i] = from->key;
        ++i;
    }
    list[i] = NULL;
    return list;
}

/* The text of a const, which the relation reads as the key's type. */
static const char* sw_const(const swalk* w, const snode* v) {
    char  text[CF_VALUE_TEXT_MAX];
    char* kept = NULL;

    if ((v->kind == SN_SCALAR) && (v->value.type == CF_TYPE_TEXT)) {
        if (memchr(v->value.u.t.p, '\0', v->value.u.t.n) != NULL) {
            (void)sw_fail(w, v, "a value a relation asks about has no NUL", NULL, 0);
            return NULL;
        }
        kept = sw_dup(w, v);
    } else if ((v->kind == SN_SCALAR) &&
               ((v->value.type == CF_TYPE_BOOL) || (v->value.type == CF_TYPE_INT) ||
                (v->value.type == CF_TYPE_REAL))) {
        const size_t n = cf_value_to_text(&v->value, text, sizeof text);

        kept = cf_arena_dup(w->ar, text, n);
    } else {
        (void)sw_fail(w, v, "a relation asks about a text, a number or a boolean", NULL,
                      0);
        return NULL;
    }
    if (kept == NULL) {
        (void)cf_error_set(w->err, CF_E_MEMORY, NULL, w->file,
                           "no room for a relation");
    }
    return kept;
}

/* Whether a value of `d` can be the const `v`: JSON's 1 is not its "1", and a
   relation reads every const as the key's type. A number's kind is the
   relation's to refuse, and a text may be a number with the key's unit. */
static cf_bool sw_const_fits(const cf_def* d, const snode* v) {
    cf_type t;

    if ((d == NULL) || (v->kind != SN_SCALAR)) {
        return CF_TRUE; /* refused where the reason is known */
    }
    t = v->value.type;
    if (t == CF_TYPE_TEXT) {
        return ((d->type == CF_TYPE_TEXT) || (d->unit != NULL)) ? CF_TRUE : CF_FALSE;
    }
    if (t == CF_TYPE_BOOL) {
        return (d->type == CF_TYPE_BOOL) ? CF_TRUE : CF_FALSE;
    }
    return ((d->type == CF_TYPE_INT) || (d->type == CF_TYPE_REAL)) ? CF_TRUE : CF_FALSE;
}

/* The keys that a schema asks for, or that each schema of its allOf does. */
static cf_bool sw_term_all(const swalk* w, const snode* s, const char* key, size_t klen,
                           sw_terms* wanted) {
    static const char* const k_all[] = {"allOf", NULL};
    const snode*             all = (s->kind == SN_OBJECT) ? sn_child(s, "allOf") : NULL;

    if (all == NULL) {
        return sw_term_list(w, s, key, klen, CF_FALSE, wanted);
    }
    if (!sw_known(w, s, k_all)) {
        return CF_FALSE;
    }
    if (all->kind != SN_ARRAY) {
        return sw_fail(w, all, "allOf is an array of schemas", NULL, 0);
    }
    for (all = all->first; all != NULL; all = all->next) {
        if (!sw_term_list(w, all, key, klen, CF_FALSE, wanted)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* "if" one key, present or of one value or of several, "then" others. */
static cf_bool sw_if(const swalk* w, const snode* cond, const snode* then,
                     const char* key, size_t klen) {
    const char* const* others;
    const snode*       v;
    sw_terms           test   = {NULL, NULL, 0u};
    sw_terms           wanted = {NULL, NULL, 0u};

    if ((cond == NULL) || (then == NULL)) {
        return sw_fail(w, (cond != NULL) ? cond : then,
                       "\"if\" and \"then\" are a relation together", NULL, 0);
    }
    if (!sw_term_list(w, cond, key, klen, CF_TRUE, &test)) {
        return CF_FALSE;
    }
    if (test.count != 1u) {
        return sw_fail(w, cond, "\"if\" asks about one key", NULL, 0);
    }
    if (!sw_term_all(w, then, key, klen, &wanted)) {
        return CF_FALSE;
    }
    others = sw_term_keys(w, wanted.first, wanted.count);
    if (others == NULL) {
        return CF_FALSE;
    }
    v = test.first->value;
    if (v == NULL) {
        return sw_relate(w, cond, CF_REL_REQUIRES, test.first->key, others,
                         wanted.count, NULL);
    }
    if ((v->kind == SN_ARRAY) && (sn_is(v, "enum") != CF_FALSE)) {
        v = v->first;
        if (v == NULL) {
            return sw_fail(w, cond, "an enum has at least one value", NULL, 0);
        }
    } else if (sn_is(v, "enum") != CF_FALSE) {
        return sw_fail(w, v, "enum is an array", NULL, 0);
    } else {
        /* a const: one value, whatever follows it */
    }
    do {
        const char* text = sw_const(w, v);

        if ((text != NULL) &&
            !sw_const_fits(
                cf_defset_find(w->ds, test.first->key, strlen(test.first->key)), v)) {
            return sw_fail(w, v, "cannot have this value: it is of another type",
                           test.first->key, strlen(test.first->key));
        }
        if ((text == NULL) || !sw_relate(w, v, CF_REL_IF_EQUALS, test.first->key,
                                         others, wanted.count, text)) {
            return CF_FALSE;
        }
        v = (test.first->value->kind == SN_ARRAY) ? v->next : NULL;
    } while (v != NULL);
    return CF_TRUE;
}

/* "dependentRequired": {"key": ["other", ...], ...} */
static cf_bool sw_dependent(const swalk* w, const snode* dep, const char* key,
                            size_t klen) {
    const snode* p;

    if (dep->kind != SN_OBJECT) {
        return sw_fail(w, dep, "dependentRequired is an object of arrays of names",
                       NULL, 0);
    }
    for (p = dep->first; p != NULL; p = p->next) {
        const char*        whole = sw_key(w, p, key, klen, p->name, p->nlen);
        const char* const* others;
        const snode*       e;
        sw_terms           wanted = {NULL, NULL, 0u};

        if (whole == NULL) {
            return CF_FALSE;
        }
        if (p->kind != SN_ARRAY) {
            return sw_fail(w, p, "is given an array of names", p->name, p->nlen);
        }
        for (e = p->first; e != NULL; e = e->next) {
            const char* other;

            if ((e->kind != SN_SCALAR) || (e->value.type != CF_TYPE_TEXT)) {
                return sw_fail(w, e, "dependentRequired holds names", NULL, 0);
            }
            other = sw_key(w, e, key, klen, e->value.u.t.p, e->value.u.t.n);
            if ((other == NULL) || !sw_term_add(w, &wanted, e, other, NULL)) {
                return CF_FALSE;
            }
        }
        others = sw_term_keys(w, wanted.first, wanted.count);
        /* An empty array asks for nothing. */
        if ((others == NULL) ||
            ((wanted.count > 0u) &&
             !sw_relate(w, p, CF_REL_REQUIRES, whole, others, wanted.count, NULL))) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* "oneOf" of schemas that each ask for one key. */
static cf_bool sw_one_of(const swalk* w, const snode* one, const char* key,
                         size_t klen) {
    const char* const* others;
    const snode*       e;
    sw_terms           set = {NULL, NULL, 0u};

    if (one->kind != SN_ARRAY) {
        return sw_fail(w, one, "oneOf is an array of schemas", NULL, 0);
    }
    for (e = one->first; e != NULL; e = e->next) {
        const size_t before = set.count;

        if (!sw_term_list(w, e, key, klen, CF_FALSE, &set)) {
            return CF_FALSE;
        }
        if (set.count != (before + 1u)) {
            return sw_fail(w, e, "each schema of a oneOf asks for one key", NULL, 0);
        }
    }
    if (set.count < 2u) {
        return sw_fail(w, one, "a oneOf is of two keys or more", NULL, 0);
    }
    others = sw_term_keys(w, set.first->next, set.count - 1u);
    return (others != NULL) ? sw_relate(w, one, CF_REL_ONE_OF, set.first->key, others,
                                        set.count - 1u, NULL)
                            : CF_FALSE;
}

/* "not" of a schema that asks for two keys: at most one of them. */
static cf_bool sw_not(const swalk* w, const snode* no, const char* key, size_t klen) {
    const char* const* others;
    sw_terms           set = {NULL, NULL, 0u};

    if (!sw_term_all(w, no, key, klen, &set)) {
        return CF_FALSE;
    }
    if (set.count != 2u) {
        return sw_fail(w, no, "a \"not\" is of two keys, of which one may be given",
                       NULL, 0);
    }
    others = sw_term_keys(w, set.first->next, 1u);
    return (others != NULL)
               ? sw_relate(w, no, CF_REL_AT_MOST_ONE, set.first->key, others, 1u, NULL)
               : CF_FALSE;
}

/* "x-configforge-atleast": {"key": "pool.max", "other": "pool.min"} */
static cf_bool sw_at_least(const swalk* w, const snode* x, const char* key,
                           size_t klen) {
    static const char* const k_pair[] = {"key", "other", NULL};
    const snode*             a = (x->kind == SN_OBJECT) ? sn_child(x, "key") : NULL;
    const snode*             b = (x->kind == SN_OBJECT) ? sn_child(x, "other") : NULL;
    const char*              whole;
    const char*              others[2] = {NULL, NULL};

    if ((a == NULL) || (b == NULL) || (a->kind != SN_SCALAR) ||
        (b->kind != SN_SCALAR) || (a->value.type != CF_TYPE_TEXT) ||
        (b->value.type != CF_TYPE_TEXT)) {
        return sw_fail(
            w, x, "x-configforge-atleast is {\"key\": name, \"other\": name}", NULL, 0);
    }
    if (!sw_known(w, x, k_pair)) {
        return CF_FALSE;
    }
    whole     = sw_key(w, a, key, klen, a->value.u.t.p, a->value.u.t.n);
    others[0] = sw_key(w, b, key, klen, b->value.u.t.p, b->value.u.t.n);
    return ((whole != NULL) && (others[0] != NULL))
               ? sw_relate(w, x, CF_REL_AT_LEAST, whole, others, 1u, NULL)
               : CF_FALSE;
}

/* The relations an object's schema states, its properties being defined:
   the keywords of k_relation, and an allOf of schemas of nothing else. */
static cf_bool sw_relations(const swalk* w, const snode* s, const char* key,
                            size_t klen) {
    const snode* cond = sn_child(s, "if");
    const snode* then = sn_child(s, "then");
    const snode* dep  = sn_child(s, "dependentRequired");
    const snode* one  = sn_child(s, "oneOf");
    const snode* no   = sn_child(s, "not");
    const snode* x    = sn_child(s, "x-configforge-atleast");
    const snode* all  = sn_child(s, "allOf");

    if ((dep != NULL) && !sw_dependent(w, dep, key, klen)) {
        return CF_FALSE;
    }
    if (((cond != NULL) || (then != NULL)) && !sw_if(w, cond, then, key, klen)) {
        return CF_FALSE;
    }
    if ((one != NULL) && !sw_one_of(w, one, key, klen)) {
        return CF_FALSE;
    }
    if ((no != NULL) && !sw_not(w, no, key, klen)) {
        return CF_FALSE;
    }
    if ((x != NULL) && !sw_at_least(w, x, key, klen)) {
        return CF_FALSE;
    }
    if (all != NULL) {
        static const char* const k_relation[] = {
            "dependentRequired",     "if",    "then", "oneOf", "not",
            "x-configforge-atleast", "allOf", NULL};
        const sw_frame* const top = w->refs->top;
        const snode*          e;

        if (all->kind != SN_ARRAY) {
            return sw_fail(w, all, "allOf is an array of schemas", NULL, 0);
        }
        for (e = all->first; e != NULL; e = e->next) {
            const snode* part = sw_part(w, e);

            if (part == NULL) {
                return CF_FALSE;
            }
            if (part->kind != SN_OBJECT) {
                return sw_fail(w, e, "allOf holds schemas", NULL, 0);
            }
            if (!sw_known(w, part, k_relation) || !sw_relations(w, part, key, klen)) {
                return CF_FALSE;
            }
            w->refs->top = top;
        }
    }
    return CF_TRUE;
}

/* A table that may be null need not be there, so what it requires is required when
   one of its keys is given: each key defined from `first` on asks for the first of
   `wanted`, and that one for the others. A list of tables is given with its length.
   What has no key that a relation can name is refused, not left out. */
static cf_bool sw_maybe(const swalk* w, const snode* at, const sw_terms* wanted,
                        size_t first, size_t open) {
    const char* const* all = sw_term_keys(w, wanted->first, wanted->count);
    size_t             i;

    if (all == NULL) {
        return CF_FALSE;
    }
    if (wanted->count == 0u) {
        return CF_TRUE;
    }
    if (cfi_member_key(all[0]) != CF_FALSE) {
        return sw_fail(w, at,
                       "may be null and requires keys, which a table in a list or "
                       "under a name cannot yet",
                       at->name, at->nlen);
    }
    if (w->ds->open_count != open) {
        return sw_fail(w, at,
                       "may be null and requires keys, which a table with an open "
                       "part cannot yet",
                       at->name, at->nlen);
    }
    for (i = first; i < w->ds->count; ++i) {
        char        length[(size_t)CF_KEY_MAX + sizeof ".count"];
        const char* key = w->ds->defs[i].key;

        if (cfi_member_key(key) != CF_FALSE) {
            const size_t n = strcspn(key, "*<");

            if (key[n] == '<') {
                return sw_fail(w, at,
                               "may be null and requires keys, which a table with "
                               "names that the user picks cannot yet",
                               at->name, at->nlen);
            }
            if ((i > first) && (strncmp(w->ds->defs[i - 1u].key, key, n + 1u) == 0)) {
                continue; /* the list of the one before */
            }
            (void)memcpy(length, key, n);
            (void)memcpy(&length[n], "count", sizeof "count");
            key = length;
        }
        if ((strcmp(key, all[0]) != 0) &&
            !sw_relate(w, at, CF_REL_REQUIRES, key, all, 1u, NULL)) {
            return CF_FALSE;
        }
    }
    return (wanted->count > 1u) ? sw_relate(w, at, CF_REL_REQUIRES, all[0], &all[1],
                                            wanted->count - 1u, NULL)
                                : CF_TRUE;
}

/* The schema of a list's tables, or NULL for a property that is none. */
static const snode* sw_tables(const snode* p) {
    const snode* items =
        sn_text(sn_child(p, "type"), "array") ? sn_child(p, "items") : NULL;

    return ((items != NULL) && (items->kind == SN_OBJECT) &&
            (sn_text(sn_child(items, "type"), "object") ||
             (sn_child(items, "properties") != NULL)))
               ? items
               : NULL;
}

/* What an array of tables says of itself: how many there may be, whether the
   file must have it, and what it is for. That is a definition of its length,
   `key`, and none where it says nothing. */
static cf_bool sw_length(const swalk* w, const snode* p, const char* key,
                         cf_bool required) {
    static const char* const k_tables[] = {"type",     "items",   "minItems",
                                           "maxItems", "default", NULL};
    const snode*             lo         = sn_child(p, "minItems");
    const snode*             hi         = sn_child(p, "maxItems");
    const snode*             desc       = sn_child(p, "description");
    const snode*             none       = sn_child(p, "default");
    cf_def                   d;

    if (!sw_known(w, p, k_tables)) {
        return CF_FALSE;
    }
    if ((none != NULL) && ((none->kind != SN_ARRAY) || (none->first != NULL))) {
        return sw_fail(w, none,
                       "the default of a list of tables is [], which it is without one",
                       NULL, 0);
    }
    cf_def_init(&d, CF_TYPE_INT, key);
    d.has_range = CF_TRUE;
    d.imin      = 0;
    d.imax      = CF_I64_MAX;
    if ((lo != NULL) && (!sw_int(lo, &d.imin) || (d.imin < 0))) {
        return sw_fail(w, lo, "minItems is a count", NULL, 0);
    }
    if ((hi != NULL) && (!sw_int(hi, &d.imax) || (d.imax < 0))) {
        return sw_fail(w, hi, "maxItems is a count", NULL, 0);
    }
    if (desc == NULL) {
        desc = sn_child(p, "title");
    }
    if ((lo == NULL) && (hi == NULL) && (desc == NULL) && !required && !p->nullable) {
        return CF_TRUE;
    }
    d.description = sw_dup(w, desc);
    d.flags       = required ? sw_flag_required(w) : 0u;
    d.flags |= p->nullable ? (unsigned)CF_NULLABLE : 0u;
    return (sw_defined(w, p, &d) && (!required || p->nullable || sw_want(w, p, key)))
               ? CF_TRUE
               : CF_FALSE;
}

static cf_bool sw_object(const swalk* w, const snode* s, char* key, size_t klen,
                         int depth);

/* The property `p` of an object, whose key is the first `n` of `key`: a table, a
   list of tables, or a value. */
static cf_bool sw_member(const swalk* w, const snode* p, char* key, size_t n,
                         cf_bool required, int depth) {
    const snode*    tables = sw_tables(p);
    sw_terms* const outer  = w->refs->wanted;
    cf_bool         ok;

    if (sn_text(sn_child(p, "type"), "object") || (sn_child(p, "properties") != NULL)) {
        const size_t first  = w->ds->count;
        const size_t open   = w->ds->open_count;
        sw_terms     wanted = {NULL, NULL, 0u};

        if (!p->nullable || (sn_child(p, "default") != NULL)) {
            return sw_object(w, p, key, n, depth + 1);
        }
        w->refs->wanted = &wanted;
        ok              = sw_object(w, p, key, n, depth + 1);
        w->refs->wanted = outer;
        return ok ? sw_maybe(w, p, &wanted, first, open) : CF_FALSE;
    }
    if (tables == NULL) {
        return sw_leaf(w, p, key, required);
    }
    /* The tables of a list: their members are under "<key>.*". */
    if ((n + sizeof ".count") > (size_t)CF_KEY_MAX) {
        return sw_fail(w, p, "makes a key longer than CF_KEY_MAX", p->name, p->nlen);
    }
    (void)memcpy(&key[n], ".count", sizeof ".count");
    if (!sw_length(w, p, key, required)) {
        return CF_FALSE;
    }
    (void)memcpy(&key[n], ".*", 3u);
    w->refs->wanted = NULL; /* a table of a list is there, and asks for itself */
    ok              = sw_object(w, tables, key, n + 2u, depth + 1);
    w->refs->wanted = outer;
    return ok;
}

static cf_bool sw_word(const char* p, size_t n) {
    size_t i;

    for (i = 0; i < n; ++i) {
        if ((p[i] == '\0') ||
            (strchr("abcdefghijklmnopqrstuvwxyz0123456789_", p[i]) == NULL)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* What a table has under every name that `s`, its schema, does not know: `extra` is
   a schema of it, and the definitions are under "<key>.<name>" (D-290). */
static cf_bool sw_names(const swalk* w, const snode* s, const snode* extra, char* key,
                        size_t klen, int depth) {
    const snode* const    props = sn_child(s, "properties");
    const snode* const    said  = sn_child(s, "x-name");
    const sw_frame* const top   = w->refs->top;
    sw_terms* const       outer = w->refs->wanted;
    const char*           word  = "name";
    size_t                n     = 4u;
    const snode*          part;
    cf_bool               ok;

    if (said != NULL) {
        const cf_bool text =
            ((said->kind == SN_SCALAR) && (said->value.type == CF_TYPE_TEXT))
                ? CF_TRUE
                : CF_FALSE;

        word = text ? said->value.u.t.p : "";
        n    = text ? said->value.u.t.n : 0u;
        if ((n == 0u) || !sw_word(word, n)) {
            return sw_fail(w, said, "x-name is a word of a to z, 0 to 9 and _", NULL,
                           0);
        }
    }
    if (klen == 0u) {
        return sw_fail(w, extra,
                       "gives names of the user's at the top level, where a definition "
                       "has none",
                       NULL, 0);
    }
    if ((props != NULL) && (props->first != NULL)) {
        return sw_fail(w, extra,
                       "gives names of the user's beside properties, which a "
                       "definition cannot tell apart",
                       NULL, 0);
    }
    if ((klen + n + sizeof ".<>") > (size_t)CF_KEY_MAX) {
        return sw_fail(w, extra, "makes a key longer than CF_KEY_MAX", NULL, 0);
    }
    part = sw_property_part(w, extra, NULL);
    if (part == NULL) {
        return CF_FALSE;
    }
    (void)memcpy(&key[klen], ".<", 2u);
    (void)memcpy(&key[klen + 2u], word, n);
    (void)memcpy(&key[klen + 2u + n], ">", 2u);
    w->refs->wanted = NULL; /* a name is there, and asks for itself */
    ok              = sw_member(w, part, key, klen + n + 3u, CF_FALSE, depth);
    w->refs->wanted = outer;
    w->refs->top    = top;
    key[klen]       = '\0';
    return ok;
}

/* The default of a table is one of its keys': each name of it is a property. */
static cf_bool sw_table_default(const swalk* w, const snode* dflt, const snode* props) {
    const snode* v;

    if (dflt->kind != SN_OBJECT) {
        return sw_fail(w, dflt, "the default of an object is an object", NULL, 0);
    }
    for (v = dflt->first; v != NULL; v = v->next) {
        if ((props == NULL) || (sn_named(props, v->name, v->nlen) == NULL)) {
            return sw_fail(w, v, "is in the default of an object and no property of it",
                           v->name, v->nlen);
        }
    }
    return CF_TRUE;
}

static cf_bool sw_object(const swalk* w, const snode* s, char* key, size_t klen,
                         int depth) {
    static const char* const k_root[] = {"$schema",  "$id",
                                         "$defs",    "definitions",
                                         "type",     "properties",
                                         "required", "additionalProperties",
                                         "x-name",   "dependentRequired",
                                         "if",       "then",
                                         "oneOf",    "not",
                                         "allOf",    "x-configforge-atleast",
                                         NULL};
    static const char* const k_obj[]  = {"$defs",
                                         "definitions",
                                         "default",
                                         "type",
                                         "properties",
                                         "required",
                                         "additionalProperties",
                                         "x-name",
                                         "deprecated",
                                         "dependentRequired",
                                         "if",
                                         "then",
                                         "oneOf",
                                         "not",
                                         "allOf",
                                         "x-configforge-atleast",
                                         NULL};
    const snode*             props    = sn_child(s, "properties");
    const snode*             extra    = sn_child(s, "additionalProperties");
    const snode*             req      = sn_child(s, "required");
    const snode*             type     = sn_child(s, "type");
    const snode*             dflt     = sn_child(s, "default");
    const sw_frame* const    top      = w->refs->top;
    const size_t             had      = w->ds->count;
    const snode*             p;

    if (depth >= CF_MAX_DEPTH) {
        return sw_fail(w, s, "the schema nests deeper than this build's CF_MAX_DEPTH",
                       NULL, 0);
    }
    if (!sw_known(w, s, (depth == 0) ? k_root : k_obj)) {
        return CF_FALSE;
    }
    if ((type != NULL) && !sn_text(type, "object")) {
        return sw_fail(w, type, "a schema with properties is an object", NULL, 0);
    }
    if (req != NULL) {
        const snode* e;
        if (req->kind != SN_ARRAY) {
            return sw_fail(w, req, "required is an array of names", NULL, 0);
        }
        for (e = req->first; e != NULL; e = e->next) {
            if ((e->kind != SN_SCALAR) || (e->value.type != CF_TYPE_TEXT)) {
                return sw_fail(w, e, "required holds names", NULL, 0);
            }
        }
    }
    if (extra != NULL) {
        if ((extra->kind == SN_SCALAR) && (extra->value.type == CF_TYPE_BOOL)) {
            if (extra->value.u.b && (klen > 0u) &&
                !cf_defset_open(w->ds, key, w->err)) {
                return CF_FALSE;
            }
        } else if (extra->kind != SN_OBJECT) {
            return sw_fail(w, extra, "additionalProperties is true, false or a schema",
                           NULL, 0);
        } else if (extra->first == NULL) { /* any value, as true is */
            if ((klen > 0u) && !cf_defset_open(w->ds, key, w->err)) {
                return CF_FALSE;
            }
        } else if (!sw_names(w, s, extra, key, klen, depth)) {
            return CF_FALSE;
        } else {
            /* read */
        }
    }
    if ((props != NULL) && (props->kind != SN_OBJECT)) {
        return sw_fail(w, props, "properties is an object", NULL, 0);
    }
    if ((dflt != NULL) && !sw_table_default(w, dflt, props)) {
        return CF_FALSE;
    }
    if (props == NULL) {
        if ((req != NULL) && (req->first != NULL)) {
            return sw_fail(w, req->first, "is required and is not a property",
                           req->first->value.u.t.p, req->first->value.u.t.n);
        }
        return (sw_told(w, (w->ds->count > had) ? sn_child(s, "description") : NULL,
                        key) &&
                sw_relations(w, s, key, klen))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    for (p = props->first; p != NULL; p = p->next) {
        size_t       n = klen + ((klen > 0u) ? 1u : 0u) + p->nlen;
        const snode* part;

        if (p->kind != SN_OBJECT) {
            return sw_fail(w, p, "is a property whose schema is not an object", p->name,
                           p->nlen);
        }
        if (n >= (size_t)CF_KEY_MAX) {
            return sw_fail(w, p, "makes a key longer than CF_KEY_MAX", p->name,
                           p->nlen);
        }
        if ((p->nlen != 0u) && (memchr(p->name, '*', p->nlen) != NULL)) {
            return sw_fail(w, p,
                           "has a '*' in its name, which stands for the index of a "
                           "table in a list",
                           p->name, p->nlen);
        }
        if ((p->nlen != 0u) && (memchr(p->name, '<', p->nlen) != NULL)) {
            return sw_fail(w, p,
                           "has a '<' in its name, which stands for a name that the "
                           "user picks",
                           p->name, p->nlen);
        }
        if (klen > 0u) {
            key[klen] = '.';
        }
        (void)memcpy(key + klen + ((klen > 0u) ? 1u : 0u), p->name, p->nlen);
        key[n] = '\0';
        part   = sw_property_part(w, p, dflt);
        if ((part == NULL) ||
            !sw_member(w, part, key, n,
                       (sw_required(s, p->name, p->nlen) &&
                        ((dflt == NULL) || (sn_named(dflt, p->name, p->nlen) == NULL)))
                           ? CF_TRUE
                           : CF_FALSE,
                       depth)) {
            return CF_FALSE;
        }
        w->refs->top = top;
        key[klen]    = '\0';
    }
    /* A name in "required" that is no property here is a mistake in the
       schema, said rather than ignored. */
    if (req != NULL) {
        const snode* e;
        for (e = req->first; e != NULL; e = e->next) {
            for (p = props->first; p != NULL; p = p->next) {
                if ((p->nlen == e->value.u.t.n) &&
                    (memcmp(p->name, e->value.u.t.p, p->nlen) == 0)) {
                    break;
                }
            }
            if (p == NULL) {
                return sw_fail(w, e, "is required and is not a property",
                               e->value.u.t.p, e->value.u.t.n);
            }
        }
    }
    if ((klen > 0u) && (w->ds->count > had) &&
        !sw_told(w, sn_child(s, "description"), key)) {
        return CF_FALSE;
    }
    return sw_relations(w, s, key, klen);
}

cf_bool cf_defset_schema(cf_defset* ds, const char* text, size_t n, const char* name,
                         cf_error* err) {
    char            key[CF_KEY_MAX]; /* the key being built, a level at a time */
    const cf_codec* json = cf_codec_by_name("json");
    cf_doc_sink     sink;
    stree           t;
    swalk           w;
    sw_refs         refs;
    sw_frame        whole;
    cf_blob         blob;
    const snode*    ver;
    const snode*    root;

    if ((ds == NULL) || (text == NULL) || (json == NULL)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, name, "no schema to read");
    }
    (void)memset(&t, 0, sizeof t);
    t.ar = ds->arena;
    (void)memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = st_table;
    sink.begin_array  = st_array;
    sink.scalar       = st_scalar;
    sink.end          = st_end;
    sink.ctx          = &t;
    sink.reserve_text = st_text;
    cf_blob_mem(&blob, text, n, (name != NULL) ? name : "<schema>");
    if (!cf_codec_decode(json, &blob, &sink, err)) {
        return CF_FALSE;
    }
    if (t.failed || (t.root == NULL)) {
        return cf_error_set(err, CF_E_MEMORY, NULL, name, "no room to read the schema");
    }
    w.ds         = ds;
    w.ar         = ds->arena;
    w.err        = err;
    w.file       = blob.name;
    w.refs       = &refs;
    whole.up     = NULL;
    whole.target = t.root;
    whole.ref    = NULL;
    whole.depth  = 0;
    refs.root    = t.root;
    refs.top     = &whole;
    refs.brought = 0u;
    refs.wanted  = NULL;
    ver          = sn_child(t.root, "$schema");
    if ((ver != NULL) &&
        !sn_text(ver, "https://json-schema.org/draft/2020-12/schema") &&
        !sn_text(ver, "https://json-schema.org/draft/2019-09/schema")) {
        return sw_fail(&w, ver,
                       "is a JSON Schema draft this library does not read; it reads "
                       "2020-12 and 2019-09",
                       NULL, 0);
    }
    key[0] = '\0';
    root   = sw_part(&w, t.root);
    return (root != NULL) ? sw_object(&w, root, key, 0, 0) : CF_FALSE;
}

/* The file's bytes in an arena of their own when the definitions' arena
   has an allocator to take one from, and freed after; in a fixed arena,
   in that arena, which bounds them with everything else. */
cf_bool cf_defset_schema_file(cf_defset* ds, const char* path, cf_error* err) {
    const cf_allocator* a;
    cf_arena*           ar;
    cf_blob             blob;
    cf_bool             ok;

    if ((ds == NULL) || (path == NULL)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, path, "no schema to read");
    }
    a  = cf_arena_allocator(ds->arena);
    ar = (a != NULL) ? cf_arena_new(a, 0) : ds->arena;
    if (ar == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, path, "no room to read the schema");
    }
    ok = cf_blob_file(&blob, ar, path, err) &&
         cf_defset_schema(ds, blob.p, blob.n, path, err);
    if (ar != ds->arena) {
        cf_arena_free(ar);
    }
    return ok;
}

#else /* !CF_WITH_SCHEMA */

cf_bool cf_defset_schema(cf_defset* ds, const char* text, size_t n, const char* name,
                         cf_error* err) {
    (void)ds;
    (void)text;
    (void)n;
    return cf_error_set(err, CF_E_CAPABILITY, NULL, name,
#if CF_WITH_JSON
                        "a JSON Schema, and this build was compiled without "
                        "CF_WITH_SCHEMA");
#else
                        "a JSON Schema is read by the JSON reader, and this build has "
                        "none (CF_WITH_JSON=OFF)");
#endif
}

cf_bool cf_defset_schema_file(cf_defset* ds, const char* path, cf_error* err) {
    return cf_defset_schema(ds, NULL, 0, path, err);
}

#endif /* CF_WITH_SCHEMA */
