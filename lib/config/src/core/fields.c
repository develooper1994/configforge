/*
 * fields.c - a program's own struct, filled from one table (Y-56, D-256). C89.
 *
 * An entry becomes a definition, so the contract refuses what the member cannot
 * hold, with the key and the place, before anything is read. Reading goes over
 * the table twice: once to see that every value fits, once to write them, and
 * a struct is never half new. The configuration does not change between.
 *
 * A list and a rule are entries behind their field (Y-57, D-276): field_more
 * gathers them, and says what is wrong with them, for both functions. A list of
 * structs (Y-58, D-277) is defined under "<key>.*." and read under "<key>.<i>.",
 * by the same steps; it has no other list of structs in it, so nothing recurses.
 * A map of structs (Y-69, D-291) is the same with the names that there are, and
 * each struct gets its own.
 */

#include "configforge/cf_fields.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_define.h"
#include "configforge/cf_edit.h"
#include "configforge/cf_error.h"
#include "configforge/cf_iterate.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"
#include "configforge/configforge.h"

#include <float.h>
#include <limits.h>
#include <stddef.h>
#include <string.h>

/* The ends of an integer of `size` bytes; CF_FALSE when no type has that. */
static cf_bool field_ends(size_t size, cf_bool with_sign, cf_i64* lo, cf_i64* hi) {
    const size_t whole = sizeof(cf_i64);
    cf_u64       top; /* the greatest signed value */

    if ((size != 1u) && (size != sizeof(short)) && (size != sizeof(int)) &&
        (size != whole)) {
        return CF_FALSE;
    }
    top = (cf_u64)CF_I64_MAX >> (8u * (whole - size));
    if (with_sign != CF_FALSE) {
        *hi = (cf_i64)top;
        *lo = -(cf_i64)top - 1;
    } else {
        *hi = (size == whole) ? (cf_i64)top : (cf_i64)((top << 1) | 1u);
        *lo = 0;
    }
    return CF_TRUE;
}

static cf_bool field_signed(const cf_field* f) {
    return ((f->kind == CF_FIELD_KIND_INT) || (f->kind == CF_FIELD_KIND_DURATION))
               ? CF_TRUE
               : CF_FALSE;
}

/* How many names a choice has. */
static size_t field_names(const cf_field* f) {
    size_t n = 0;

    while ((f->names != NULL) && (f->names[n] != NULL)) {
        ++n;
    }
    return n;
}

/* An integer's range, within what the member holds. */
static const char* field_range(const cf_field* f, cf_def* d) {
    if (!field_ends(f->size, field_signed(f), &d->imin, &d->imax)) {
        return "its member has the size of no integer";
    }
    d->has_range = CF_TRUE;
    if ((f->min != 0) || (f->max != 0)) {
        if ((f->min < d->imin) || (f->max > d->imax)) {
            return "its range is wider than its member";
        }
        d->imin = f->min;
        d->imax = f->max;
    } else if (f->kind == CF_FIELD_KIND_DURATION) {
        d->imin = 0;
    } else {
        /* the member's own */
    }
    cf_value_int(&d->default_value, f->dflt);
    return NULL;
}

static const char* field_text(const cf_field* f, cf_def* d) {
    if (f->size < 2u) {
        return "its member has no room for a text";
    }
    d->max_len = f->size - 1u;
    if (f->text == NULL) {
        d->has_default = CF_FALSE;
    } else {
        const size_t n = strlen(f->text);
        if (n > d->max_len) {
            return "its default is longer than its member";
        }
        cf_value_text(&d->default_value, f->text, n);
    }
    return NULL;
}

static const char* field_choice(const cf_field* f, cf_def* d) {
    const size_t n  = field_names(f);
    cf_i64       lo = 0;
    cf_i64       hi = 0;

    if ((n == 0u) || !field_ends(f->size, CF_TRUE, &lo, &hi) ||
        ((cf_u64)hi < ((cf_u64)n - 1u))) {
        return "it has no names, or more than its member can tell apart";
    }
    d->allowed = f->names;
    if (d->has_default != CF_FALSE) {
        if ((f->dflt < 0) || ((cf_u64)f->dflt >= (cf_u64)n)) {
            return "its default is none of its names";
        }
        cf_value_text(&d->default_value, f->names[f->dflt], strlen(f->names[f->dflt]));
    }
    return NULL;
}

#if CF_WITH_REAL
static const char* field_real(const cf_field* f, cf_def* d) {
    if (f->size != sizeof(float) && f->size != sizeof(double)) {
        return "its member is no float or double";
    }
    if (f->real_min < 0.0 || f->real_min > 0.0 || f->real_max < 0.0 ||
        f->real_max > 0.0) {
        d->has_range = CF_TRUE;
        d->rmin      = f->real_min;
        d->rmax      = f->real_max;
    }
    cf_value_real(&d->default_value, f->real);
    return NULL;
}
#endif

/* The definition of `f`: NULL, or why there is none. */
static const char* field_def(const cf_field* f, cf_def* d) {
    static const cf_type types[] = {CF_TYPE_NULL, CF_TYPE_BOOL, CF_TYPE_INT,
                                    CF_TYPE_INT,  CF_TYPE_INT,  CF_TYPE_INT,
                                    CF_TYPE_REAL, CF_TYPE_TEXT, CF_TYPE_TEXT};
    const size_t         kind    = (size_t)f->kind;
    const char*          why     = NULL;
    cf_i64               lo      = 0;
    cf_i64               hi      = 0;

    if ((kind == 0u) || (kind >= (sizeof(types) / sizeof(types[0])))) {
        cf_def_init(d, CF_TYPE_TEXT, f->key);
        return "its kind is none there is";
    }
    cf_def_init(d, types[kind], f->key);
    d->flags       = f->flags;
    d->description = f->description;
    d->has_default = ((f->flags & (unsigned)CF_REQUIRED) != 0u) ? CF_FALSE : CF_TRUE;
    switch (f->kind) {
    case CF_FIELD_KIND_BOOL:
        cf_value_bool(&d->default_value, (f->dflt != 0) ? CF_TRUE : CF_FALSE);
        why = field_ends(f->size, CF_FALSE, &lo, &hi)
                  ? NULL
                  : "its member has the size of no integer";
        break;
    case CF_FIELD_KIND_TEXT:
        why = field_text(f, d);
        break;
    case CF_FIELD_KIND_CHOICE:
        why = field_choice(f, d);
        break;
    case CF_FIELD_KIND_REAL:
#if CF_WITH_REAL
        why = field_real(f, d);
#else
        why = "this build has no reals";
#endif
        break;
    case CF_FIELD_KIND_DURATION:
        d->unit = cf_unit_duration_get();
        why     = field_range(f, d);
        break;
    case CF_FIELD_KIND_BYTES:
        d->unit = cf_unit_size_get();
        why     = field_range(f, d);
        break;
    case CF_FIELD_KIND_INT:
    case CF_FIELD_KIND_UINT:
    case CF_FIELD_KIND_LIST: /* not here: the field before it has it */
    case CF_FIELD_KIND_RULE:
    case CF_FIELD_KIND_ENV:
    case CF_FIELD_KIND_ALIAS:
    case CF_FIELD_KIND_ARGUMENT:
    case CF_FIELD_KIND_FORMAT:
    case CF_FIELD_KIND_STEP:
    case CF_FIELD_KIND_TABLES: /* nor these: they are no one definition */
    case CF_FIELD_KIND_NAME:
    default:
        why = field_range(f, d);
        break;
    }
    return why;
}

/* A table whose entries are `each` bytes apart: this library's own size, or that
   of a build whose entry ends sooner, with fewer members or without reals. */
static cf_bool fields_known(const cf_field* fields, size_t count, size_t each) {
    const size_t least = offsetof(cf_field, names) + sizeof fields->names;

    return ((count == 0u) ||
            ((fields != NULL) && (each >= least) && (each <= sizeof(cf_field))))
               ? CF_TRUE
               : CF_FALSE;
}

/* Entry `i` of such a table; what it does not have is 0. */
static void field_at(const cf_field* fields, size_t i, size_t each, cf_field* f) {
    if (each == sizeof *f) {
        *f = fields[i];
    } else {
        (void)memset(f, 0, sizeof *f);
        (void)memcpy((char*)f, &((const char*)fields)[i * each], each);
    }
}

/* What the entries behind a field say of it. */
typedef struct field_extra {
    size_t               next; /* the next field's index        */
    const cf_field_rule* rule; /* or NULL                       */
    size_t               own;  /* how many names of its own     */
    cf_text_format       format;
    cf_i64               step;
    cf_bool              is_list;
    cf_bool              is_value; /* of a map's name: no default */
    size_t               array;    /* the array's offset            */
    size_t               holds;    /* and how many elements it has  */
    size_t               count;    /* the offset of its count       */
    size_t               count_size;
} field_extra;

static const char* field_more_list(const cf_field* f, const cf_field* e,
                                   field_extra* m) {
    const char* why = NULL;
    cf_i64      lo  = 0;
    cf_i64      hi  = 0;

    if (m->is_list != CF_FALSE) {
        why = "two lists or two rules for one field";
    } else if (((cf_u64)e->dflt != (cf_u64)f->offset) ||
               ((cf_u64)e->min != (cf_u64)f->size)) {
        why = "its array is not the member before it";
    } else if (e->max <= 0) {
        why = "its array has no elements";
    } else if (!field_ends(e->size, CF_FALSE, &lo, &hi) || (hi < e->max)) {
        why = "its count's member is too narrow";
    } else {
        m->is_list    = CF_TRUE;
        m->array      = f->offset;
        m->holds      = (size_t)e->max;
        m->count      = e->offset;
        m->count_size = e->size;
    }
    return why;
}

static const char* field_more_rule(const cf_field* e, field_extra* m) {
    const void* const          at   = e->text;
    const cf_field_rule* const rule = (const cf_field_rule*)at;

    if (m->rule != NULL) {
        return "two lists or two rules for one field";
    }
    if ((rule == NULL) || (rule->check == NULL)) {
        return "its rule has no function";
    }
    m->rule = rule;
    return NULL;
}

static const char* field_more_format(const cf_field* e, field_extra* m) {
    static const cf_text_format all[] = {
        CF_FORMAT_NONE, CF_FORMAT_IPV4, CF_FORMAT_IPV6, CF_FORMAT_HOSTNAME,
        CF_FORMAT_URI,  CF_FORMAT_UUID, CF_FORMAT_DATE, CF_FORMAT_DATE_TIME};

    if ((e->dflt <= 0) || ((cf_u64)e->dflt >= (cf_u64)(sizeof(all) / sizeof(all[0])))) {
        return "its format is none that there is";
    }
    m->format = all[e->dflt];
    return NULL;
}

/* Whether an entry of this kind says more of the field before it. */
static cf_bool field_says_more(cf_field_kind kind) {
    return ((kind == CF_FIELD_KIND_LIST) || (kind == CF_FIELD_KIND_RULE) ||
            (kind == CF_FIELD_KIND_ENV) || (kind == CF_FIELD_KIND_FORMAT) ||
            (kind == CF_FIELD_KIND_STEP) || (kind == CF_FIELD_KIND_ALIAS) ||
            (kind == CF_FIELD_KIND_ARGUMENT))
               ? CF_TRUE
               : CF_FALSE;
}

/* The field at `i` and what is behind it: NULL, or why they are none. */
static const char* field_more(const cf_field* fields, size_t count, size_t each,
                              size_t i, cf_field* f, field_extra* m) {
    const char* why = NULL;

    (void)memset(m, 0, sizeof *m);
    m->next   = i + 1u;
    m->rule   = NULL;
    m->format = CF_FORMAT_NONE;
    field_at(fields, i, each, f);
    if (field_says_more(f->kind) != CF_FALSE) {
        return "an entry that says more of a field, and no field before it";
    }
    while ((why == NULL) && (m->next < count)) {
        cf_field      e;
        cf_field_kind kind = CF_FIELD_KIND_BOOL;

        /* Only an entry's kind is looked at where nothing is behind the field. */
        (void)memcpy(
            &kind, &((const char*)fields)[(m->next * each) + offsetof(cf_field, kind)],
            sizeof kind);
        if (field_says_more(kind) == CF_FALSE) {
            break;
        }
        if ((f->kind == CF_FIELD_KIND_TABLES) || (f->kind == CF_FIELD_KIND_NAME)) {
            return "an entry that says more of a field, and no field before it";
        }
        field_at(fields, m->next, each, &e);
        if (kind == CF_FIELD_KIND_LIST) {
            why = field_more_list(f, &e, m);
        } else if (kind == CF_FIELD_KIND_RULE) {
            why = field_more_rule(&e, m);
        } else if (kind == CF_FIELD_KIND_FORMAT) {
            why = field_more_format(&e, m);
        } else if (kind == CF_FIELD_KIND_STEP) {
            m->step = e.dflt;
            why     = (e.dflt < 1) ? "its step is 1 or more" : NULL;
        } else {
            ++m->own;
        }
        ++m->next;
    }
    return why;
}

/* The definition of a list of what `f` is; its default is the empty one. */
static const char* field_def_list(const cf_field* f, cf_def* d) {
    cf_field    one = *f;
    const char* why;

    one.flags |= (unsigned)CF_REQUIRED; /* its default is not looked at */
    one.text = NULL;
    why      = field_def(&one, d);
    (void)memset(&d->default_value, 0, sizeof d->default_value);
    d->flags          = f->flags;
    d->has_default    = ((f->flags & (unsigned)CF_REQUIRED) != 0u) ? CF_FALSE : CF_TRUE;
    d->list_mode      = CF_LIST_REPLACE;
    d->list_separator = ',';
    return why;
}

/* Whether `n` things of `size` bytes from `offset` lie within `whole` bytes. */
static cf_bool field_inside(size_t offset, size_t size, size_t n, size_t whole) {
    return ((offset <= whole) && (size != 0u) && (n <= ((whole - offset) / size)))
               ? CF_TRUE
               : CF_FALSE;
}

/* The field at `i` of a struct that is in no list and no map. */
static const char* field_on_top(const cf_field* fields, size_t count, size_t each,
                                size_t i, cf_field* f, field_extra* m) {
    const char* const why = field_more(fields, count, each, i, f, m);

    return ((why == NULL) && (f->kind == CF_FIELD_KIND_NAME))
               ? "a CF_FIELD_NAME outside the table of a map"
               : why;
}

/* Whether the structs are a map's, "server.<name>", and not a list's. */
static cf_bool field_is_map(const cf_field* f) {
    const size_t n = (f->key != NULL) ? strlen(f->key) : 0u;

    return ((n != 0u) && (f->key[n - 1u] == '>')) ? CF_TRUE : CF_FALSE;
}

/* The bytes of a map's key before its names: "server" of "server.<name>". */
static size_t field_map_over(const cf_field* f) {
    const char* const at = strrchr(f->key, '<');
    const size_t      n  = (at != NULL) ? (size_t)(at - f->key) : 0u;

    return (n != 0u) ? (n - 1u) : 0u;
}

/* One entry of an element's table: NULL, or why it is none. */
static const char* field_in_table(const cf_field_table* t, size_t i, size_t whole,
                                  cf_field* f, field_extra* m) {
    const char* why = field_more(t->fields, t->count, t->each, i, f, m);

    if (why != NULL) {
        return why;
    }
    if (f->kind == CF_FIELD_KIND_TABLES) {
        why = "a list of structs inside another";
    } else if ((f->key == NULL) && (f->kind != CF_FIELD_KIND_NAME)) {
        why = "a field of its table has no key";
    } else if (m->own != 0u) {
        why = "a field of its table names a variable, an option or an argument, which "
              "gives one element only";
    } else if (!field_inside(f->offset, f->size,
                             (m->is_list != CF_FALSE) ? m->holds : 1u, whole) ||
               ((m->is_list != CF_FALSE) &&
                !field_inside(m->count, m->count_size, 1u, whole))) {
        why = "its field lies outside its struct";
    } else {
        /* a field of the struct */
    }
    return why;
}

/* The table of a list of structs, every entry looked at: NULL, or why not. */
static const char* field_tables(const cf_field* f, cf_field_table* t) {
    const void* const at     = f->text;
    const char*       why    = NULL;
    cf_i64            lo     = 0;
    cf_i64            hi     = 0;
    size_t            i      = 0;
    size_t            names  = 0;
    size_t            values = 0; /* of the names themselves */
    size_t            others = 0;
    const cf_bool     map    = field_is_map(f);

    (void)memset(t, 0, sizeof *t);
    if (at != NULL) {
        *t = *(const cf_field_table*)at;
    }
    if (f->key == NULL) {
        why = "it has no key";
    } else if ((f->flags & ~(unsigned)CF_REQUIRED) != 0u) {
        why = "a list of structs has no flag but CF_REQUIRED";
    } else if ((map != CF_FALSE) && (f->flags != 0u)) {
        why = "a map of structs has no flags";
    } else if (t->count == 0u) {
        why = "its table has no fields";
    } else if (!fields_known(t->fields, t->count, t->each)) {
        why = "its table is none that this library knows";
    } else if (f->max <= 0) {
        why = "its array has no elements";
    } else if (!field_ends(f->size, CF_FALSE, &lo, &hi) || (hi < f->max)) {
        why = "its count's member is too narrow";
    } else {
        /* its entries */
    }
    while ((why == NULL) && (i < t->count)) {
        cf_field    in;
        field_extra m;

        why = field_in_table(t, i, (size_t)f->min, &in, &m);
        i   = m.next;
        if (in.kind == CF_FIELD_KIND_NAME) {
            ++names;
        } else if ((in.key != NULL) && (in.key[0] == '\0')) {
            ++values;
        } else {
            ++others;
        }
    }
    if (why != NULL) {
        return why;
    }
    if (names != ((map != CF_FALSE) ? 1u : 0u)) {
        why = (map != CF_FALSE) ? "the table of a map has one CF_FIELD_NAME"
                                : "a CF_FIELD_NAME in the table of a list";
    } else if ((values != 0u) &&
               ((map == CF_FALSE) || (values != 1u) || (others != 0u))) {
        why = "the key \"\" is that of a map's names, and no other field is beside it";
    } else if ((values + others) == 0u) {
        why = "its table has no fields but the name";
    } else {
        /* a table */
    }
    return why;
}

/* `b` fails: `key` is no field, and why. */
static CF_NOINLINE cf_bool fields_refuse(cf_builder* b, const char* key,
                                         const char* why) {
    cf_error e = CF_ERROR_INIT;

    (void)cf_error_set(&e, CF_E_DEFINITION, key, NULL, "%s: %s",
                       (key != NULL) ? key : "a field", why);
    cfi_builder_refuse(b, &e);
    return CF_FALSE;
}

static cf_bool fields_define_one(cf_builder* b, const cf_field* f,
                                 const field_extra* m) {
    cf_def      d;
    const char* why =
        (m->is_list != CF_FALSE) ? field_def_list(f, &d) : field_def(f, &d);

    if (why != NULL) {
        return fields_refuse(b, f->key, why);
    }
    if (m->rule != NULL) {
        d.check      = m->rule->check;
        d.check_user = m->rule->user;
    }
    if (m->is_value != CF_FALSE) { /* no name is known that lacks it */
        d.has_default = CF_FALSE;
        (void)memset(&d.default_value, 0, sizeof d.default_value);
    }
    d.format = m->format;
    d.step   = m->step;
    return cf_builder_define(b, &d);
}

/* The key of a field in one struct: that of the struct, and its own in it. */
static cf_bool field_key(char* key, size_t cap, const char* one, const cf_field* in) {
    return (cf_fmt(key, cap, "%s%s%s", one, (in->key[0] != '\0') ? "." : "", in->key) <
            cap)
               ? CF_TRUE
               : CF_FALSE;
}

/* "<key>.count", and each entry of the table under "<key>.*."; a map has no
   length, and its key has the names in it. */
static cf_bool fields_define_tables(cf_builder* b, const cf_field* f) {
    char           key[CF_KEY_MAX];
    char           one[CF_KEY_MAX];
    const cf_bool  map = field_is_map(f);
    cf_field_table t;
    field_extra    m;
    cf_field       in  = *f;
    const char*    why = field_tables(f, &t);
    size_t         i   = 0;

    if (why != NULL) {
        return fields_refuse(b, f->key, why);
    }
    /* The length is a field as any other, with the array's own as its range. */
    (void)memset(&m, 0, sizeof m);
    in.key  = key;
    in.kind = CF_FIELD_KIND_UINT;
    in.dflt = 0;
    in.min  = 0;
    if ((cf_fmt(key, sizeof key, "%s.count", f->key) >= sizeof key) ||
        (cf_fmt(one, sizeof one, "%s%s", f->key, (map != CF_FALSE) ? "" : ".*") >=
         sizeof one)) {
        return fields_refuse(b, f->key, "its key is too long");
    }
    if ((map == CF_FALSE) && !fields_define_one(b, &in, &m)) {
        return CF_FALSE;
    }
    while (i < t.count) {
        (void)field_in_table(&t, i, (size_t)f->min, &in, &m);
        i = m.next;
        if (in.kind == CF_FIELD_KIND_NAME) {
            continue;
        }
        if (!field_key(key, sizeof key, one, &in)) {
            return fields_refuse(b, f->key, "a key of its table is too long");
        }
        m.is_value = (in.key[0] == '\0') ? CF_TRUE : CF_FALSE;
        in.key     = key;
        if (!fields_define_one(b, &in, &m)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The field with its key under `under`, written into `key`, which holds CF_KEY_MAX;
   CF_FALSE where that is too long. */
static cf_bool field_under(cf_field* f, const char* under, char* key) {
    if ((under == NULL) || (under[0] == '\0')) {
        return CF_TRUE;
    }
    if (cf_fmt(key, CF_KEY_MAX, "%s.%s", under, f->key) >= (size_t)CF_KEY_MAX) {
        return CF_FALSE;
    }
    f->key = key;
    return CF_TRUE;
}

cf_bool cf_fields_define(cf_builder* b, const cf_field* fields, size_t count,
                         size_t each) {
    return cf_fields_define_under(b, NULL, fields, count, each);
}

cf_bool cf_fields_define_under(cf_builder* b, const char* under, const cf_field* fields,
                               size_t count, size_t each) {
    char    key[CF_KEY_MAX];
    size_t  i  = 0;
    cf_bool ok = CF_TRUE;

    if (b == NULL) {
        return CF_FALSE;
    }
    if (!fields_known(fields, count, each)) {
        return fields_refuse(b, NULL,
                             "the table of fields is none that this library knows");
    }
    cfi_builder_expect(b, count);
    while ((ok != CF_FALSE) && (i < count)) {
        cf_field    f;
        field_extra m;
        const char* why = field_on_top(fields, count, each, i, &f, &m);

        if (why != NULL) {
            ok = fields_refuse(b, f.key, why);
        } else if (!field_under(&f, under, key)) {
            ok = fields_refuse(b, f.key, "its key is too long there");
        } else if (f.kind == CF_FIELD_KIND_TABLES) {
            ok = fields_define_tables(b, &f);
        } else {
            ok = fields_define_one(b, &f, &m);
            for (++i; (ok != CF_FALSE) && (i < m.next); ++i) {
                cf_field e;

                field_at(fields, i, each, &e);

                if (e.kind == CF_FIELD_KIND_ENV) {
                    ok = cf_builder_env_name(b, f.key, e.text);
                } else if (e.kind == CF_FIELD_KIND_ALIAS) {
                    ok = cf_builder_alias(b, f.key, e.text);
                } else if (e.kind == CF_FIELD_KIND_ARGUMENT) {
                    ok = cf_builder_argument(b, f.key);
                } else {
                    /* the definition has it */
                }
            }
        }
        i = m.next;
    }
    return ok;
}

/* The refusal of a value the member cannot hold, which only a configuration
   without these definitions has; a secret's says nothing of the value. */
static cf_bool field_refused(const cf_config* c, const cf_field* f, cf_error* err,
                             const char* why) {
    const char* place = cf_where(c, f->key);

    return cf_error_set(err, CF_E_CONVERT, f->key, place, "%s%s%s: %s",
                        (place != NULL) ? place : "", (place != NULL) ? ": " : "",
                        f->key,
                        (((f->flags & (unsigned)CF_SENSITIVE) != 0u) ||
                         (((f->flags & (unsigned)CF_NOT_SECRET) == 0u) &&
                          cfi_named_secret(NULL, f->key, strlen(f->key), CF_TYPE_INT)))
                            ? "the value does not fit its member"
                            : why);
}

/* An integer into a member of its size. The members are written by memcpy: the
   table says where one is, and the compiler nothing about its alignment. */
static void field_put(void* to, size_t size, cf_i64 v) {
    if (size == 1u) {
        const unsigned char x = (unsigned char)((cf_u64)v & 0xFFu);
        (void)memcpy(to, &x, sizeof x);
    } else if (size == sizeof(cf_i64)) {
        (void)memcpy(to, &v, sizeof v);
    } else if (size == sizeof(short)) {
        const unsigned short x = (unsigned short)((cf_u64)v & (cf_u64)(USHRT_MAX));
        (void)memcpy(to, &x, sizeof x);
    } else {
        const unsigned x = (unsigned)((cf_u64)v & (cf_u64)(UINT_MAX));
        (void)memcpy(to, &x, sizeof x);
    }
}

/* How many fields' values are remembered from the look at them to the writing, and
   what: the value of a plain field, and the index of the next one. */
#define FIELDS_SEEN 32u
typedef struct field_seen {
    const cf_value* value; /* or NULL: it is to be looked at again */
    size_t          next;
} field_seen;

/* The value of a field, looked up, or as `seen` has it from the last time; `seen` may
   be NULL. */
static cf_code field_value(const cf_config* c, const cf_field* f, cf_type want,
                           const cf_value** seen, const cf_value** v) {
    cf_code code = CF_OK;

    if ((seen != NULL) && (*seen != NULL)) {
        *v = *seen;
        return CF_OK;
    }
    code = cfi_config_value(c, f->key, want, v);
    if ((code == CF_OK) && (seen != NULL)) {
        *seen = *v;
    }
    return code;
}

/* The text of a text or a choice; "" for a text with no value. */
static cf_bool field_get_text(const cf_config* c, const cf_field* f, cf_error* err,
                              const cf_value** seen, void* to) {
    const cf_value* v    = NULL;
    const char*     p    = "";
    size_t          n    = 0;
    const size_t    many = field_names(f);
    size_t          i;

    /* A key without a value is no misread of a text (cf_misreads). */
    if ((f->kind == CF_FIELD_KIND_CHOICE) || !cf_tracks_misreads(c) ||
        (*seen != NULL) || cf_has(c, f->key)) {
        const cf_code code = field_value(c, f, CF_TYPE_TEXT, seen, &v);

        if (code == CF_OK) {
            p = v->u.t.p;
            n = v->u.t.n;
        } else if ((code != CF_E_KEY) || (f->kind == CF_FIELD_KIND_CHOICE)) {
            return field_refused(c, f, err, cf_code_description(code));
        } else {
            /* "" */
        }
    }
    if (f->kind == CF_FIELD_KIND_TEXT) {
        if (n >= f->size) {
            return field_refused(c, f, err, "the text is longer than its member");
        }
        if (memchr(p, 0, n) != NULL) {
            return field_refused(c, f, err, "the text has a NUL character in it");
        }
        if (to != NULL) {
            (void)memcpy(to, p, n);
            (void)memset(&((char*)to)[n], 0, f->size - n);
        }
        return CF_TRUE;
    }
    for (i = 0; i < many; ++i) {
        if ((strlen(f->names[i]) == n) && (memcmp(f->names[i], p, n) == 0)) {
            if (to != NULL) {
                field_put(to, f->size, (cf_i64)i);
            }
            return CF_TRUE;
        }
    }
    return field_refused(c, f, err, "the text is none of its names");
}

#if CF_WITH_REAL
static cf_bool field_get_real(const cf_config* c, const cf_field* f, cf_error* err,
                              const cf_value** seen, void* to) {
    const cf_value* found = NULL;
    const cf_code   code  = field_value(c, f, CF_TYPE_REAL, seen, &found);
    double          v;

    if (code != CF_OK) {
        return field_refused(c, f, err, cf_code_description(code));
    }
    v = found->u.r;
    if (f->size == sizeof(double)) {
        if (to != NULL) {
            (void)memcpy(to, &v, sizeof v);
        }
        return CF_TRUE;
    }
    /* Not an infinity or a NaN, which a float has too. */
    if ((v > (double)FLT_MAX && v <= DBL_MAX) ||
        (v < -(double)FLT_MAX && v >= -DBL_MAX)) {
        return field_refused(c, f, err, "the value is outside a float's range");
    }
    if (to != NULL) {
        const float x = (float)v;
        (void)memcpy(to, &x, sizeof x);
    }
    return CF_TRUE;
}
#endif

/* The field's value into `to`, or, with NULL, only whether there is one that
   fits. */
static cf_bool field_get(const cf_config* c, const cf_field* f, cf_error* err,
                         const cf_value** seen, void* to) {
    const cf_value* found = NULL;
    cf_i64          v     = 0;
    cf_i64          lo    = 0;
    cf_i64          hi    = 0;
    cf_code         code;

    if ((f->kind == CF_FIELD_KIND_TEXT) || (f->kind == CF_FIELD_KIND_CHOICE)) {
        return field_get_text(c, f, err, seen, to);
    }
#if CF_WITH_REAL
    if (f->kind == CF_FIELD_KIND_REAL) {
        return field_get_real(c, f, err, seen, to);
    }
#endif
    code =
        field_value(c, f, (f->kind == CF_FIELD_KIND_BOOL) ? CF_TYPE_BOOL : CF_TYPE_INT,
                    seen, &found);
    if (code != CF_OK) {
        return field_refused(c, f, err, cf_code_description(code));
    }
    if (f->kind == CF_FIELD_KIND_BOOL) {
        v = (found->u.b != CF_FALSE) ? 1 : 0;
    } else {
        v = found->u.i;
    }
    if (!field_ends(f->size, field_signed(f), &lo, &hi) || (v < lo) || (v > hi)) {
        return field_refused(c, f, err, "the value is outside its member's range");
    }
    if (to != NULL) {
        field_put(to, f->size, v);
    }
    return CF_TRUE;
}

/* More elements than the member holds: said where the first one too many is, or,
   when that is no value, where the length is. */
static cf_bool field_too_many(const cf_config* c, const char* key, size_t n,
                              size_t holds, cf_error* err) {
    char        at[CF_KEY_MAX];
    const char* place = NULL;

    if (cf_array_key(at, sizeof at, key, holds) < sizeof at) {
        place = cf_where(c, at);
    }
    if ((place == NULL) && (cf_fmt(at, sizeof at, "%s.count", key) < sizeof at)) {
        place = cf_where(c, at);
    }
    return cf_error_set(err, CF_E_CONVERT, key, place,
                        "%s%s%s: it has %zu elements, and its member holds %zu",
                        (place != NULL) ? place : "", (place != NULL) ? ": " : "", key,
                        n, holds);
}

static cf_bool field_key_long(const char* key, cf_error* err) {
    return cf_error_set(err, CF_E_DEFINITION, key, NULL,
                        "%s: the keys of its elements are too long", key);
}

/* A list's elements, zeros behind them, and the count, into the struct `out`; or,
   with NULL, only whether they are there and fit. */
static cf_bool field_get_list(const cf_config* c, const cf_field* f,
                              const field_extra* m, cf_error* err, char* out) {
    char         key[CF_KEY_MAX];
    cf_field     one = *f;
    const size_t n   = cf_array_count(c, f->key);
    size_t       i;

    if (n > m->holds) {
        return field_too_many(c, f->key, n, m->holds, err);
    }
    if (out != NULL) {
        (void)memset(&out[m->array], 0, m->holds * f->size);
        field_put(&out[m->count], m->count_size, (cf_i64)n);
    }
    one.key = key;
    for (i = 0; i < n; ++i) {
        if (cf_array_key(key, sizeof key, f->key, i) >= sizeof key) {
            return field_key_long(f->key, err);
        }
        if (!cf_has(c, key)) {
            return field_refused(c, &one, err,
                                 cf_code_description(cf_try_int(c, key, NULL)));
        }
        if (!field_get(c, &one, err, NULL,
                       (out != NULL) ? &out[m->array + (i * f->size)] : NULL)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* A value or a list of them into the struct `out`, or, with NULL, whether it fits. */
static cf_bool field_get_one(const cf_config* c, const cf_field* f,
                             const field_extra* m, cf_error* err, const cf_value** seen,
                             char* out) {
    if (m->is_list != CF_FALSE) {
        return field_get_list(c, f, m, err, out);
    }
    return field_get(c, f, err, seen, (out != NULL) ? &out[f->offset] : NULL);
}

/* The struct `out`, or, with NULL, whether it fits, from the table `one` of `f`;
   of a map, `name` of `n` bytes is its name. */
static cf_bool field_get_element(const cf_config* c, const cf_field* f,
                                 const cf_field_table* t, const char* one,
                                 const char* name, size_t n, cf_error* err, char* out) {
    char   key[CF_KEY_MAX];
    size_t i = 0;

    while (i < t->count) {
        cf_field    in;
        field_extra m;

        (void)field_in_table(t, i, (size_t)f->min, &in, &m);
        i = m.next;
        if (in.kind == CF_FIELD_KIND_NAME) {
            if (n >= in.size) {
                in.key = one;
                return field_refused(c, &in, err, "the name is longer than its member");
            }
            /* all of which is 0; of a list, no name */
            if ((out != NULL) && (name != NULL)) {
                (void)memcpy(&out[in.offset], name, n);
            }
            continue;
        }
        if (!field_key(key, sizeof key, one, &in)) {
            return field_key_long(f->key, err);
        }
        in.key = key;
        if (!field_get_one(c, &in, &m, err, NULL, out)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The tables of a map, in the order of their names, as field_get_list. */
static cf_bool field_get_map(const cf_config* c, const cf_field* f,
                             const cf_field_table* t, cf_error* err, char* out) {
    char         key[CF_KEY_MAX];
    const size_t over  = field_map_over(f);
    const size_t array = (size_t)f->dflt;
    const size_t size  = (size_t)f->min;
    const size_t holds = (size_t)f->max;
    size_t       n     = 0;
    cf_iter      it;

    if (cf_fmt(key, sizeof key, "%S", f->key, over) >= sizeof key) {
        return field_key_long(f->key, err);
    }
    if (out != NULL) {
        (void)memset(&out[array], 0, holds * size);
    }
    (void)cf_iter_children(&it, c, key);
    while (cf_iter_next(&it) != CF_FALSE) {
        char one[CF_KEY_MAX];

        if (cf_fmt(one, sizeof one, "%s.%S", key, it.name, it.namelen) >= sizeof one) {
            return field_key_long(f->key, err);
        }
        if (n >= holds) {
            const char* const place = cf_where(c, it.key);

            return cf_error_set(
                err, CF_E_CONVERT, one, place,
                "%s%s%s: there are more names than its member holds, which is %zu",
                (place != NULL) ? place : "", (place != NULL) ? ": " : "", one, holds);
        }
        if (!field_get_element(c, f, t, one, it.name, it.namelen, err,
                               (out != NULL) ? &out[array + (n * size)] : NULL)) {
            return CF_FALSE;
        }
        ++n;
    }
    if (out != NULL) {
        field_put(&out[f->offset], f->size, (cf_i64)n);
    }
    return CF_TRUE;
}

/* A list of structs, as field_get_list. */
static cf_bool field_get_tables(const cf_config* c, const cf_field* f,
                                const cf_field_table* t, cf_error* err, char* out) {
    const size_t n     = cf_array_count(c, f->key);
    const size_t array = (size_t)f->dflt;
    const size_t size  = (size_t)f->min;
    const size_t holds = (size_t)f->max;
    size_t       i;

    if (n > holds) {
        return field_too_many(c, f->key, n, holds, err);
    }
    if (out != NULL) {
        (void)memset(&out[array], 0, holds * size);
        field_put(&out[f->offset], f->size, (cf_i64)n);
    }
    for (i = 0; i < n; ++i) {
        char one[CF_KEY_MAX];

        if (cf_array_key(one, sizeof one, f->key, i) >= sizeof one) {
            return field_key_long(f->key, err);
        }
        if (!field_get_element(c, f, t, one, NULL, 0u, err,
                               (out != NULL) ? &out[array + (i * size)] : NULL)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* Every field into the struct `out`, or, with NULL, only whether all fit. */
static cf_bool fields_get(const cf_config* c, const char* under, const cf_field* fields,
                          size_t count, size_t each, cf_error* err, field_seen* seen,
                          char* out) {
    char   key[CF_KEY_MAX];
    size_t i = 0;

    while (i < count) {
        cf_field       f;
        field_extra    m;
        cf_field_table t;
        cf_bool        ok;
        const char*    why = NULL;

        /* The second time: what is written is all that is left to do. */
        if ((out != NULL) && (i < FIELDS_SEEN) && (each == sizeof f) &&
            (seen[i].value != NULL)) {
            (void)field_get(c, &fields[i], NULL, &seen[i].value,
                            &out[fields[i].offset]);
            i = seen[i].next;
            continue;
        }
        why = field_on_top(fields, count, each, i, &f, &m);

        if ((why == NULL) && !field_under(&f, under, key)) {
            why = "its key is too long there";
        }
        if ((why == NULL) && (f.kind == CF_FIELD_KIND_TABLES)) {
            why = field_tables(&f, &t);
        }
        if (why != NULL) {
            return cf_error_set(err, CF_E_DEFINITION, f.key, NULL, "%s: %s",
                                (f.key != NULL) ? f.key : "a field", why);
        }
        if (f.kind == CF_FIELD_KIND_TABLES) {
            ok = (field_is_map(&f) != CF_FALSE) ? field_get_map(c, &f, &t, err, out)
                                                : field_get_tables(c, &f, &t, err, out);
        } else {
            ok = field_get_one(c, &f, &m, err,
                               (i < FIELDS_SEEN) ? &seen[i].value : NULL, out);
        }
        if (ok == CF_FALSE) {
            return CF_FALSE;
        }
        if (i < FIELDS_SEEN) {
            seen[i].next = m.next;
        }
        i = m.next;
    }
    return CF_TRUE;
}

cf_bool cf_fields_read(const cf_config* c, const cf_field* fields, size_t count,
                       size_t each, void* out, cf_error* err) {
    return cf_fields_read_under(c, NULL, fields, count, each, out, err);
}

cf_bool cf_fields_read_under(const cf_config* c, const char* under,
                             const cf_field* fields, size_t count, size_t each,
                             void* out, cf_error* err) {
    field_seen seen[FIELDS_SEEN];

    if ((c == NULL) || (out == NULL) || !fields_known(fields, count, each)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, NULL,
                            "no configuration, no struct to fill, or no table of "
                            "fields that this library knows");
    }
    (void)memset((void*)seen, 0, sizeof seen);
    if (!fields_get(c, under, fields, count, each, err, seen, NULL)) {
        return CF_FALSE;
    }
    (void)fields_get(c, under, fields, count, each, NULL, seen, (char*)out);
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * The struct written back (Y-76, D-297)
 * ------------------------------------------------------------------ */

/* What the writing goes with: the edit, its configuration and the struct. */
typedef struct field_out {
    cf_edit*         e;
    const cf_config* c;
    const char*      in;
    cf_error*        err;
} field_out;

static cf_bool field_unfit(const field_out* o, const char* key, const char* why) {
    return cf_error_set(o->err, CF_E_CONVERT, key, NULL, "%s: %s", key, why);
}

/* What a setter answered, with an error where it refused. */
static cf_bool field_set(const field_out* o, const char* key, cf_bool ok) {
    return (ok != CF_FALSE) ? CF_TRUE
                            : field_unfit(o, key, "no room for the change, or no key");
}

/* An integer from a member of its size, as field_put writes one. */
static cf_i64 field_take_int(const void* from, size_t size, cf_bool with_sign) {
    cf_i64 v = 0;

    if (size == 1u) {
        signed char   s = 0;
        unsigned char u = 0;
        (void)memcpy(&s, from, sizeof s);
        (void)memcpy(&u, from, sizeof u);
        v = (with_sign != CF_FALSE) ? (cf_i64)s : (cf_i64)u;
    } else if (size == sizeof(cf_i64)) {
        (void)memcpy(&v, from, sizeof v);
    } else if (size == sizeof(short)) {
        short          s = 0;
        unsigned short u = 0;
        (void)memcpy(&s, from, sizeof s);
        (void)memcpy(&u, from, sizeof u);
        v = (with_sign != CF_FALSE) ? (cf_i64)s : (cf_i64)u;
    } else {
        int      s = 0;
        unsigned u = 0;
        (void)memcpy(&s, from, sizeof s);
        (void)memcpy(&u, from, sizeof u);
        v = (with_sign != CF_FALSE) ? (cf_i64)s : (cf_i64)u;
    }
    return v;
}

#if CF_WITH_REAL
/* The double that a float was written as: 0.1 and not 0.100000001490116, where nine
   decimals or fewer are the float again. */
static double field_widen(float x) {
    const double most = 9007199254740992.0; /* 2^53: every whole number below is one */
    double       ten  = 1.0;
    int          i;

    for (i = 0; i < 10; ++i) {
        const double up = (double)x * ten;
        double       d;

        if (!((up < most) && (up > -most))) {
            break;
        }
        d = (double)(cf_i64)((up < 0.0) ? (up - 0.5) : (up + 0.5)) / ten;
        if (!((float)d < x) && !((float)d > x)) {
            return d;
        }
        ten *= 10.0;
    }
    return (double)x;
}

/* A float that is the configuration's own is given as it is there. */
static double field_take_real(const field_out* o, const cf_field* f, const char* key,
                              const void* from) {
    double has = 0.0;
    double v   = 0.0;
    float  x   = 0.0F;

    if (f->size == sizeof(double)) {
        (void)memcpy(&v, from, sizeof v);
        return v;
    }
    (void)memcpy(&x, from, sizeof x);
    /* Asked so that a NaN is not what is there. */
    return ((cf_try_real(o->c, key, &has) == CF_OK) && (x >= (float)has) &&
            (x <= (float)has))
               ? has
               : field_widen(x);
}
#endif

/* The member at `from` into the edit as `key`. */
static cf_bool field_give(const field_out* o, const cf_field* f, const char* key,
                          const void* from, cf_bool element) {
    cf_i64 v;

    if (f->kind == CF_FIELD_KIND_TEXT) {
        const char* const text = (const char*)from;

        if (memchr(text, 0, f->size) == NULL) {
            return field_unfit(o, key, "its text has no end");
        }
        /* No value reads as "": an empty text is then none still. */
        return field_set(o, key,
                         ((text[0] == '\0') && (element == CF_FALSE) &&
                          ((f->flags & (unsigned)CF_REQUIRED) == 0u) &&
                          !cf_has(o->c, key))
                             ? cf_edit_unset(o->e, key)
                             : cf_edit_set_text(o->e, key, text));
    }
#if CF_WITH_REAL
    if (f->kind == CF_FIELD_KIND_REAL) {
        return field_set(o, key,
                         cf_edit_set_real(o->e, key, field_take_real(o, f, key, from)));
    }
#endif
    v = field_take_int(from, f->size, field_signed(f));
    if (f->kind == CF_FIELD_KIND_CHOICE) {
        if ((v < 0) || ((cf_u64)v >= (cf_u64)field_names(f))) {
            return field_unfit(o, key, "its member is none of its names");
        }
        return field_set(o, key, cf_edit_set_text(o->e, key, f->names[(size_t)v]));
    }
    if (f->kind == CF_FIELD_KIND_BOOL) {
        return field_set(o, key,
                         cf_edit_set_bool(o->e, key, (v != 0) ? CF_TRUE : CF_FALSE));
    }
    if ((f->size == sizeof(cf_i64)) && !field_signed(f) && (v < 0)) {
        return field_unfit(o, key, "the number is beyond 64 bits with a sign");
    }
    return field_set(o, key, cf_edit_set_int(o->e, key, v));
}

/* How many elements the struct's count says, set as the list's length; a map has
   none. A count of 0 does not tell a list that may be null and is from an empty one:
   where there is none, it stays so, and what the edit gave it before goes. */
static cf_bool field_give_count(const field_out* o, const char* key, const void* from,
                                size_t size, size_t holds, cf_bool map,
                                cf_bool nullable, size_t* n) {
    char         at[CF_KEY_MAX];
    const cf_u64 v = (cf_u64)field_take_int(from, size, CF_FALSE);

    if (v > (cf_u64)holds) {
        return field_unfit(o, key, "its count is beyond its array");
    }
    *n = (size_t)v;
    if (map != CF_FALSE) {
        return CF_TRUE;
    }
    if (cf_fmt(at, sizeof at, "%s.count", key) >= sizeof at) {
        return field_key_long(key, o->err);
    }
    return ((v == 0u) && (nullable != CF_FALSE) && !cf_has(o->c, at))
               ? field_set(o, key, cf_edit_unset(o->e, key)) /* the element is there */
               : field_set(o, at, cf_edit_set_int(o->e, at, (cf_i64)v));
}

/* A value or a list of them, from the struct `base`. */
static cf_bool field_give_one(const field_out* o, const cf_field* f,
                              const field_extra* m, const char* base) {
    char   at[CF_KEY_MAX];
    size_t n = 0;
    size_t i;

    if (m->is_list == CF_FALSE) {
        return field_give(o, f, f->key, &base[f->offset], CF_FALSE);
    }
    if (!field_give_count(
            o, f->key, &base[m->count], m->count_size, m->holds, CF_FALSE,
            ((f->flags & (unsigned)CF_NULLABLE) != 0u) ? CF_TRUE : CF_FALSE, &n)) {
        return CF_FALSE;
    }
    for (i = 0; i < n; ++i) {
        if (cf_array_key(at, sizeof at, f->key, i) >= sizeof at) {
            return field_key_long(f->key, o->err);
        }
        if (!field_give(o, f, at, &base[m->array + (i * f->size)], CF_TRUE)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The struct `base` into the table `one` of `f`. */
static CF_NOINLINE cf_bool field_give_element(const field_out* o, const cf_field* f,
                                              const cf_field_table* t, const char* one,
                                              const char* base) {
    char   key[CF_KEY_MAX];
    size_t i = 0;

    while (i < t->count) {
        cf_field    in;
        field_extra m;

        (void)field_in_table(t, i, (size_t)f->min, &in, &m);
        i = m.next;
        if (in.kind == CF_FIELD_KIND_NAME) {
            continue;
        }
        if (!field_key(key, sizeof key, one, &in)) {
            return field_key_long(f->key, o->err);
        }
        in.key = key;
        if (!field_give_one(o, &in, &m, base)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The offset of the name in a map's struct, and its size. */
static size_t field_name_at(const cf_field* f, const cf_field_table* t, size_t* size) {
    size_t i = 0;

    *size = 0;
    while (i < t->count) {
        cf_field    in;
        field_extra m;

        (void)field_in_table(t, i, (size_t)f->min, &in, &m);
        if (in.kind == CF_FIELD_KIND_NAME) {
            *size = in.size;
            return in.offset;
        }
        i = m.next;
    }
    return 0u;
}

/* Why the name of a map's struct `i` is none, NULL when it is one. */
static const char* field_bad_name(const char* name, size_t size, size_t i,
                                  size_t stride) {
    size_t k;

    if ((memchr(name, 0, size) == NULL) || (name[0] == '\0') ||
        (strchr(name, '.') != NULL) || !cf_key_valid(name, strlen(name))) {
        return "one of its names is no part of a key";
    }
    for (k = 1; k <= i; ++k) {
        if (strcmp(name - (k * stride), name) == 0) {
            return "two of its structs have one name";
        }
    }
    return NULL;
}

/* A list of structs, or a map of them: the names it has no more go with its key. */
static CF_NOINLINE cf_bool field_give_tables(const field_out* o, const cf_field* f,
                                             const cf_field_table* t) {
    char          key[CF_KEY_MAX];
    char          one[CF_KEY_MAX];
    const cf_bool map   = field_is_map(f);
    const size_t  keyed = (map != CF_FALSE) ? field_map_over(f) : strlen(f->key);
    size_t        size  = 0;
    const size_t  at    = (map != CF_FALSE) ? field_name_at(f, t, &size) : 0u;
    size_t        n     = 0;
    size_t        i;

    if (cf_fmt(key, sizeof key, "%S", f->key, keyed) >= sizeof key) {
        return field_key_long(f->key, o->err);
    }
    if (!field_give_count(o, key, &o->in[f->offset], f->size, (size_t)f->max, map,
                          CF_FALSE, &n) ||
        ((map != CF_FALSE) && !field_set(o, key, cf_edit_unset(o->e, key)))) {
        return CF_FALSE;
    }
    for (i = 0; i < n; ++i) {
        const char* const base = &o->in[(size_t)f->dflt + (i * (size_t)f->min)];
        size_t            len;

        if (map != CF_FALSE) {
            const char* const why = field_bad_name(&base[at], size, i, (size_t)f->min);

            if (why != NULL) {
                return field_unfit(o, key, why);
            }
            len = cf_fmt(one, sizeof one, "%s.%s", key, &base[at]);
        } else {
            len = cf_array_key(one, sizeof one, key, i);
        }
        if (len >= sizeof one) {
            return field_key_long(f->key, o->err);
        }
        if (!field_give_element(o, f, t, one, base)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* Every field of the struct. Apart, for a frame of its own. */
static CF_NOINLINE cf_bool fields_give(const field_out* o, const char* under,
                                       const cf_field* fields, size_t count,
                                       size_t each) {
    char   key[CF_KEY_MAX];
    size_t i = 0;

    while (i < count) {
        cf_field       f;
        field_extra    m;
        cf_field_table t;
        const char*    why = field_on_top(fields, count, each, i, &f, &m);

        if ((why == NULL) && !field_under(&f, under, key)) {
            why = "its key is too long there";
        }
        if ((why == NULL) && (f.kind == CF_FIELD_KIND_TABLES)) {
            why = field_tables(&f, &t);
        }
        if (why != NULL) {
            return cf_error_set(o->err, CF_E_DEFINITION, f.key, NULL, "%s: %s",
                                (f.key != NULL) ? f.key : "a field", why);
        }
        if (!((f.kind == CF_FIELD_KIND_TABLES) ? field_give_tables(o, &f, &t)
                                               : field_give_one(o, &f, &m, o->in))) {
            return CF_FALSE;
        }
        i = m.next;
    }
    return CF_TRUE;
}

cf_bool cf_fields_edit(cf_edit* e, const char* under, const cf_field* fields,
                       size_t count, size_t each, const void* in, cf_error* err) {
    const size_t from = cf_edit_count(e);
    cf_error     why  = CF_ERROR_INIT;
    cf_bool      done;
    field_out    o;

    if (e == NULL) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "no edit to write to");
    }
    o.e   = e;
    o.c   = cfi_edit_config(e);
    o.in  = (const char*)in;
    o.err = &why;
    if ((in == NULL) || !fields_known(fields, count, each)) {
        (void)cf_error_set(&why, CF_E_DEFINITION, NULL, NULL,
                           "no struct to write, or no table of fields that this "
                           "library knows");
    } else if (!fields_give(&o, under, fields, count, each)) {
        /* `why` says it */
    } else if (cf_edit_changes(e, from) != CF_FALSE) {
        return CF_TRUE;
    } else {
        (void)cf_error_set(&why, CF_E_MEMORY, NULL, NULL, "no room for the change");
    }
    done = cfi_edit_refuse(e, &why);
    cf_error_copy(err, &why);
    return done;
}

cf_bool cf_load(const char* name, int argc, char* const* argv, const cf_field* fields,
                size_t count, size_t each, void* out, cf_error* err) {
    cf_builder* b = cf_app_builder(name, argc, argv);
    cf_config*  c;
    cf_bool     ok;

    if (b != NULL) {
        cf_builder_unknown(b, CF_UNKNOWN_REJECT);
        (void)cf_fields_define(b, fields, count,
                               each); /* create() says what is wrong */
    }
    c = cf_builder_create(b, err);
    if (c == NULL) {
        return CF_FALSE;
    }
    ok = cf_fields_read(c, fields, count, each, out, err);
    cf_config_free(c);
    return ok;
}
