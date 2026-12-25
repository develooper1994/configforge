/*
 * fields.c - a program's own struct, filled from one table (Y-56, D-256). C89.
 *
 * An entry becomes a definition, so the contract refuses what the member cannot
 * hold, with the key and the place, before anything is read. Reading goes over
 * the table twice: once to see that every value fits, once to write them, and
 * a struct is never half new. The configuration does not change between.
 */

#include "configforge/cf_fields.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_define.h"
#include "configforge/cf_error.h"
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
static cf_field field_at(const cf_field* fields, size_t i, size_t each) {
    cf_field f;

    (void)memset(&f, 0, sizeof f);
    (void)memcpy((char*)&f, &((const char*)fields)[i * each], each);
    return f;
}

cf_bool cf_fields_define(cf_builder* b, const cf_field* fields, size_t count,
                         size_t each) {
    size_t i;

    if (b == NULL) {
        return CF_FALSE;
    }
    if (!fields_known(fields, count, each)) {
        cf_error e = CF_ERROR_INIT;
        (void)cf_error_set(&e, CF_E_DEFINITION, NULL, NULL,
                           "the table of fields is none that this library knows");
        cfi_builder_refuse(b, &e);
        return CF_FALSE;
    }
    for (i = 0; i < count; ++i) {
        const cf_field f = field_at(fields, i, each);
        cf_def         d;
        const char*    why = field_def(&f, &d);

        if (why != NULL) {
            cf_error e = CF_ERROR_INIT;
            (void)cf_error_set(&e, CF_E_DEFINITION, f.key, NULL, "%s: %s",
                               (f.key != NULL) ? f.key : "a field", why);
            cfi_builder_refuse(b, &e);
            return CF_FALSE;
        }
        if (!cf_builder_define(b, &d)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The refusal of a value the member cannot hold, which only a configuration
   without these definitions has; a secret's says nothing of the value. */
static cf_bool field_refused(const cf_config* c, const cf_field* f, cf_error* err,
                             const char* why) {
    const char* place = cf_where(c, f->key);

    return cf_error_set(err, CF_E_CONVERT, f->key, place, "%s%s%s: %s",
                        (place != NULL) ? place : "", (place != NULL) ? ": " : "",
                        f->key,
                        ((f->flags & (unsigned)CF_SENSITIVE) != 0u)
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

/* The text of a text or a choice; "" for a text with no value. */
static cf_bool field_get_text(const cf_config* c, const cf_field* f, cf_error* err,
                              void* to) {
    const char*  p    = "";
    size_t       n    = 0;
    const size_t many = field_names(f);
    size_t       i;

    if (cf_has(c, f->key) || (f->kind == CF_FIELD_KIND_CHOICE)) {
        const cf_code code = cf_try_text(c, f->key, &p, &n);
        if (code != CF_OK) {
            return field_refused(c, f, err, cf_code_description(code));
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
                              void* to) {
    double        v    = 0.0;
    const cf_code code = cf_try_real(c, f->key, &v);

    if (code != CF_OK) {
        return field_refused(c, f, err, cf_code_description(code));
    }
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
                         void* to) {
    cf_i64  v  = 0;
    cf_i64  lo = 0;
    cf_i64  hi = 0;
    cf_code code;

    if ((f->kind == CF_FIELD_KIND_TEXT) || (f->kind == CF_FIELD_KIND_CHOICE)) {
        return field_get_text(c, f, err, to);
    }
#if CF_WITH_REAL
    if (f->kind == CF_FIELD_KIND_REAL) {
        return field_get_real(c, f, err, to);
    }
#endif
    if (f->kind == CF_FIELD_KIND_BOOL) {
        cf_bool b = CF_FALSE;
        code      = cf_try_bool(c, f->key, &b);
        v         = (b != CF_FALSE) ? 1 : 0;
    } else {
        code = cf_try_int(c, f->key, &v);
    }
    if (code != CF_OK) {
        return field_refused(c, f, err, cf_code_description(code));
    }
    if (!field_ends(f->size, field_signed(f), &lo, &hi) || (v < lo) || (v > hi)) {
        return field_refused(c, f, err, "the value is outside its member's range");
    }
    if (to != NULL) {
        field_put(to, f->size, v);
    }
    return CF_TRUE;
}

cf_bool cf_fields_read(const cf_config* c, const cf_field* fields, size_t count,
                       size_t each, void* out, cf_error* err) {
    size_t i;

    if ((c == NULL) || (out == NULL) || !fields_known(fields, count, each)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, NULL,
                            "no configuration, no struct to fill, or no table of "
                            "fields that this library knows");
    }
    for (i = 0; i < count; ++i) {
        const cf_field f = field_at(fields, i, each);

        if (!field_get(c, &f, err, NULL)) {
            return CF_FALSE;
        }
    }
    for (i = 0; i < count; ++i) {
        const cf_field f = field_at(fields, i, each);

        (void)field_get(c, &f, NULL, &((char*)out)[f.offset]);
    }
    return CF_TRUE;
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
