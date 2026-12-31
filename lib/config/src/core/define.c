/*
 * define.c - definitions and the definition set. C89.
 */

#include "configforge/cf_define.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include <float.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

/* Do not read an extension from the tail padding of an older caller. */
#define DEF_SIZE_1_0 (offsetof(cf_def, policy) + sizeof(((cf_def*)0)->policy))
#define DEF_SIZE_LIST                                                                  \
    (offsetof(cf_def, list_default_count) + sizeof(((cf_def*)0)->list_default_count))
/* The unit's size is spelt as a type: sizeof on the member is flagged by
   bugprone-sizeof-expression (a pointer to a struct). */
#define DEF_SIZE_UNIT (offsetof(cf_def, unit) + sizeof(const struct cf_unit*))
#define DEF_SIZE_MIGRATE                                                               \
    (offsetof(cf_def, migrate_user) + sizeof(((cf_def*)0)->migrate_user))
#define DEF_SIZE_MIGRATE_FROM (offsetof(cf_def, migrate_from_user) + sizeof(void*))
#define DEF_SIZE_CHECK (offsetof(cf_def, check_user) + sizeof(void*))

void cf_def_init_sized(cf_def* d, size_t size, cf_type type, const char* key) {
    if ((d == NULL) || (size < DEF_SIZE_1_0)) {
        if ((d != NULL) && (size >= sizeof d->size)) {
            d->size = size; /* refused by cf_builder_define, by name */
        }
        return;
    }
    (void)memset(d, 0, (size < sizeof *d) ? size : sizeof *d);
    d->size       = size;
    d->type       = type;
    d->key        = key;
    d->on_invalid = CF_INVALID_STRICT;
}

cf_bool cf_defset_init(cf_defset* ds, cf_arena* arena, size_t hint) {
    if ((ds == NULL) || (arena == NULL)) {
        return CF_FALSE;
    }
    if (hint < 2u) {
        hint = 2;
    }
    /* Zeroed whole rather than field by field. Adding open_prefixes and
       forgetting to initialise open_count segfaulted every caller that
       built a defset on the stack, and the next field added would do
       the same. */
    (void)memset(ds, 0, sizeof *ds);
    ds->arena         = arena;
    ds->count         = 0;
    ds->capacity      = hint;
    ds->sealed        = CF_FALSE;
    ds->open_limit    = CF_MAX_OPEN_PREFIXES;
    ds->pattern_steps = CF_PATTERN_STEPS;
    ds->defs          = (cf_def*)cf_arena_alloc(arena, hint * sizeof(cf_def));
    return (ds->defs != NULL) ? CF_TRUE : CF_FALSE;
}

static cf_bool defset_grow(cf_defset* ds, size_t ncap) {
    cf_def* nd = (cf_def*)cf_arena_alloc(ds->arena, ncap * sizeof(cf_def));

    if (nd == NULL) {
        return CF_FALSE;
    }
    (void)memcpy(nd, ds->defs, ds->count * sizeof(cf_def));
    ds->defs     = nd;
    ds->capacity = ncap;
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * The index of an unsealed set
 *
 * Open addressing over a hash of the key's bytes, which is the equality
 * cf_key_cmp has. Positions in `defs` do not move until the set is
 * sealed, so the index stores them; a set that outgrows half its index
 * gets one twice the size, rehashed, from the arena. Without memory for
 * it a set still works, by the linear search it used to do.
 * ------------------------------------------------------------------ */

static cf_u64 index_hash_start(void) {
    return ((cf_u64)3421674724U << 32) | (cf_u64)2216829733U;
}

static cf_u64 index_hash_extend(cf_u64 h, const char* key, size_t n) {
    cf_u64 v = h;
    size_t i;
    for (i = 0; i < n; ++i) {
        v ^= (cf_u64)(unsigned char)key[i];
        v *= ((cf_u64)256U << 32) | (cf_u64)435U;
    }
    return v;
}

static size_t index_hash_fold(cf_u64 h) {
    return (size_t)(h ^ (h >> 32));
}

static size_t index_hash(const char* key, size_t n) {
    return index_hash_fold(index_hash_extend(index_hash_start(), key, n));
}

/* Of a definition's key, a word at a time; index_hash, which can go on from a prefix,
   is for the lists. */
static size_t def_hash(const char* key, size_t n) {
    return cf_text_hash(0u, key, n);
}

static void index_put(size_t* slots, size_t cap, size_t hash, size_t pos) {
    size_t mask = cap - 1u;
    size_t at   = hash & mask;
    while (slots[at] != 0u) {
        at = (at + 1u) & mask;
    }
    slots[at] = pos + 1u;
}

/* Room for `need` definitions at under half full, or false. */
static cf_bool index_reserve(cf_defset* ds, size_t need) {
    size_t  cap = (ds->index_cap != 0u) ? ds->index_cap : 16;
    size_t* slots;
    size_t  i;

    if ((ds->index != NULL) && ((need * 2u) <= ds->index_cap)) {
        return CF_TRUE;
    }
    while ((need * 2u) > cap) {
        if (cap > ((size_t)-1 / 4u / sizeof *slots)) {
            return CF_FALSE;
        }
        cap *= 2u;
    }
    slots = (size_t*)cf_arena_calloc(ds->arena, cap * sizeof *slots);
    if (slots == NULL) {
        return CF_FALSE;
    }
    for (i = 0; i < ds->count; ++i) {
        index_put(slots, cap, def_hash(ds->defs[i].key, strlen(ds->defs[i].key)), i);
    }
    ds->index     = slots;
    ds->index_cap = cap;
    return CF_TRUE;
}

void cfi_defset_expect(cf_defset* ds, size_t more) {
    const size_t most = 4096u; /* beyond it the doubling does */

    if ((ds->defs != NULL) && (ds->sealed == CF_FALSE) && (more <= most) &&
        !cf_arena_is_fixed(ds->arena)) {
        /* Refused, the doubling still works. */
        if (more > (ds->capacity - ds->count)) {
            /* At least doubled: a call for each few would copy all of them each time.
             */
            (void)defset_grow(ds, ((ds->count + more) > (2u * ds->capacity))
                                      ? (ds->count + more)
                                      : (2u * ds->capacity));
        }
        (void)index_reserve(ds, ds->count + more);
    }
}

/* Whether `name` is key[0, n), which has no NUL in it or is none. */
static cf_bool key_is(const char* name, const char* key, size_t n) {
    return ((strncmp(name, key, n) == 0) && (strlen(name) == n)) ? CF_TRUE : CF_FALSE;
}

static cf_def* index_find_hashed(const cf_defset* ds, const char* key, size_t n,
                                 size_t hash) {
    size_t mask = ds->index_cap - 1u;
    size_t at   = hash & mask;
    while (ds->index[at] != 0u) {
        cf_def* d = &ds->defs[ds->index[at] - 1u];
        if (key_is(d->key, key, n) != CF_FALSE) {
            return d;
        }
        at = (at + 1u) & mask;
    }
    return NULL;
}

static cf_def* index_find(const cf_defset* ds, const char* key, size_t n) {
    return index_find_hashed(ds, key, n, def_hash(key, n));
}

/* The slot of the list key[0, n), whose hash this is: its own, or the empty one
   it takes. */
static size_t lists_slot(struct cf_list_projection* const* slots, size_t cap,
                         const char* key, size_t n, size_t hash) {
    const size_t mask = cap - 1u;
    size_t       at   = hash & mask;

    while ((slots[at] != NULL) &&
           ((slots[at]->keylen != n) || (memcmp(slots[at]->count.key, key, n) != 0))) {
        at = (at + 1u) & mask;
    }
    return at;
}

cf_bool cfi_lists_add(cf_arena* arena, struct cfi_lists** set,
                      struct cf_list_projection* p) {
    struct cfi_lists* s = *set;

    if (s == NULL) {
        s = (struct cfi_lists*)cf_arena_calloc(arena, sizeof *s);
        if (s == NULL) {
            return CF_FALSE;
        }
        *set = s;
    }
    if (((s->count + 1u) * 2u) > s->cap) {
        const size_t                cap = (s->cap != 0u) ? (s->cap * 2u) : 8u;
        struct cf_list_projection** slots =
            (struct cf_list_projection**)cf_arena_calloc(arena, cap * sizeof *slots);
        size_t i;

        if (slots == NULL) {
            return CF_FALSE;
        }
        for (i = 0u; i < s->cap; ++i) {
            struct cf_list_projection* const q = s->slots[i];

            if (q != NULL) {
                slots[lists_slot(slots, cap, q->count.key, q->keylen,
                                 index_hash(q->count.key, q->keylen))] = q;
            }
        }
        s->slots = slots;
        s->cap   = cap;
    }
    s->slots[lists_slot(s->slots, s->cap, p->count.key, p->keylen,
                        index_hash(p->count.key, p->keylen))] = p;
    ++s->count;
    return CF_TRUE;
}

const struct cf_list_projection* cfi_lists_find(const struct cfi_lists* set,
                                                const char* key, size_t n) {
    return ((set != NULL) && (set->cap != 0u))
               ? set->slots[lists_slot(set->slots, set->cap, key, n,
                                       index_hash(key, n))]
               : NULL;
}

/* The slot of `key` among `cap` patterns: its own, or the empty one it takes. */
static size_t pattern_slot(const cf_rel* const* slots, size_t cap, const char* key) {
    const size_t mask = cap - 1u;
    size_t       at   = index_hash(key, strlen(key)) & mask;

    while ((slots[at] != NULL) && (strcmp(slots[at]->key, key) != 0)) {
        at = (at + 1u) & mask;
    }
    return at;
}

const cf_rel* cfi_defset_pattern(const cf_defset* ds, const char* key) {
    return (ds->patterns_cap != 0u)
               ? ds->patterns[pattern_slot(ds->patterns, ds->patterns_cap, key)]
               : NULL;
}

cf_bool cfi_defset_pattern_add(cf_defset* ds, const cf_rel* r) {
    if ((ds->pattern_count + 1u) > (ds->patterns_cap / 2u)) {
        const size_t   cap = (ds->patterns_cap != 0u) ? (ds->patterns_cap * 2u) : 8u;
        const cf_rel** slots;
        size_t         i;

        if (cap > ((size_t)-1 / sizeof *slots)) {
            return CF_FALSE;
        }
        slots = (const cf_rel**)cf_arena_calloc(ds->arena, cap * sizeof *slots);
        if (slots == NULL) {
            return CF_FALSE;
        }
        for (i = 0u; i < ds->patterns_cap; ++i) {
            if (ds->patterns[i] != NULL) {
                slots[pattern_slot(slots, cap, ds->patterns[i]->key)] = ds->patterns[i];
            }
        }
        ds->patterns     = slots;
        ds->patterns_cap = cap;
    }
    ds->patterns[pattern_slot(ds->patterns, ds->patterns_cap, r->key)] = r;
    ++ds->pattern_count;
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * Self-consistency
 *
 * A definition that contradicts itself is a programming error, and the
 * right moment to refuse it is where it was written rather than when a
 * value happens to exercise it.
 * ------------------------------------------------------------------ */

const char* cf_def_range_text(const cf_def* d, char* buf, size_t cap) {
    char lo[CF_VALUE_TEXT_MAX];
    char hi[CF_VALUE_TEXT_MAX];

    lo[0] = '\0';
    hi[0] = '\0';
    if (d->type == CF_TYPE_INT) {
        if (d->imin != CF_I64_MIN) {
            (void)cf_fmt(lo, sizeof lo, "%I", d->imin);
        }
        if (d->imax != CF_I64_MAX) {
            (void)cf_fmt(hi, sizeof hi, "%I", d->imax);
        }
#if CF_WITH_REAL
    } else if (d->type == CF_TYPE_REAL) {
        if (d->rmin > -DBL_MAX) {
            (void)cf_f64_to_text(d->rmin, lo, sizeof lo);
        }
        if (d->rmax < DBL_MAX) {
            (void)cf_f64_to_text(d->rmax, hi, sizeof hi);
        }
#endif
    }
    (void)cf_fmt(buf, cap, "%s..%s", lo, hi);
    return buf;
}

/* What the program's own check has against `v`, or NULL. */
const char* cfi_def_asked(const cf_def* d, const cf_value* v, char* why, size_t cap) {
    why[0] = '\0';
    if (d->check(v, d->check_user, why, cap) != CF_FALSE) {
        return NULL;
    }
    why[cap - 1u] = '\0';
    if ((why[0] == '\0') ||
        (cfi_named_secret(d, d->key, strlen(d->key), d->type) != CF_FALSE)) {
        (void)cf_fmt(why, cap, "%s", cf_refusal_text(CF_REFUSAL_CHECK));
    }
    return why;
}

static cf_bool def_check_default(const cf_def* d, const cf_value* v, cf_error* err) {
    char range[CF_RANGE_TEXT_MAX];

    if (v->type != d->type) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "default is %s but the parameter is %s",
                            cf_type_name(v->type), cf_type_name(d->type));
    }
    if (d->has_range && (d->type == CF_TYPE_INT) &&
        ((v->u.i < d->imin) || (v->u.i > d->imax))) {
        if (cfi_named_secret(d, d->key, strlen(d->key), d->type) != CF_FALSE) {
            return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                                "default is outside its own range");
        }
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "default %I is outside its own range %s", v->u.i,
                            cf_def_range_text(d, range, sizeof range));
    }
#if CF_WITH_REAL
    if (d->has_range && d->type == CF_TYPE_REAL &&
        !(v->u.r >= d->rmin && v->u.r <= d->rmax)) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "default is outside its own range");
    }
#endif
    if ((d->step > 1) && ((v->u.i % d->step) != 0)) {
        if (cfi_named_secret(d, d->key, strlen(d->key), d->type) != CF_FALSE) {
            return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                                "'%s': the default is not a multiple of its step",
                                d->key);
        }
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "'%s': the default %I is not a multiple of %I", d->key,
                            v->u.i, d->step);
    }
    if ((d->type == CF_TYPE_TEXT) &&
        !cfi_text_format_holds(d->format, v->u.t.p, v->u.t.n)) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "'%s': the default is not in the format %s", d->key,
                            cfi_text_format_name(d->format));
    }
    if (d->check != NULL) {
        char        reason[CF_MESSAGE_MAX];
        const char* why = cfi_def_asked(d, v, reason, sizeof reason);

        if (why != NULL) {
            return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                                "'%s': the default is refused by its own check: %s",
                                d->key, why);
        }
    }
    return CF_TRUE;
}

/* *member: whether the key is of a table in a list or a map. */
static cf_bool def_check(const cf_def* d, size_t* keylen, cf_bool* member,
                         cf_error* err) {
    size_t  klen;
    size_t  i;
    cf_bool migration_ok = CF_TRUE;

    if ((d == NULL) || (d->key == NULL)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, NULL, "definition has no key");
    }
    klen    = strlen(d->key);
    *keylen = klen;
    if (!cf_key_valid(d->key, klen)) {
        const char* why;

        if (!cfi_member_key(d->key)) {
            return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                                "'%s' is not a valid key: canonical keys are "
                                "dotted lowercase ASCII",
                                d->key);
        }
        if (!cfi_members_here(d->key, err)) {
            return CF_FALSE;
        }
        *member = CF_TRUE;
        why     = cfi_member_refused(d);
        if (why != NULL) {
            return cf_error_set(err, CF_E_DEFINITION, d->key, NULL, "'%s': %s", d->key,
                                why);
        }
    }
    if (d->size < DEF_SIZE_1_0) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "descriptor was not initialised with cf_def_init");
    }
    if ((d->flags & ~(unsigned)CF_DEF_FLAGS) != 0u) {
        return cf_error_set(
            err, CF_E_DEFINITION, d->key, NULL,
            "'%s': flags 0x%x are not definition flags this library "
            "knows; a source flag such as CF_OPTIONAL belongs on the source",
            d->key, d->flags & ~(unsigned)CF_DEF_FLAGS);
    }
    if ((d->migrate != NULL) &&
        (((d->flags & CF_DEPRECATED) == 0u) || (d->replaced_by == NULL) ||
         (d->list_mode != CF_LIST_NONE))) {
        migration_ok = cf_error_set(
            err, CF_E_DEFINITION, d->key, NULL,
            "'%s': migrate needs CF_DEPRECATED, replaced_by and a scalar key", d->key);
    } else if (((d->migrate_from != NULL) && (d->migrate_from_key == NULL)) ||
               ((d->migrate_from_key != NULL) &&
                ((d->list_mode != CF_LIST_NONE) ||
                 (cf_key_valid(d->migrate_from_key, strlen(d->migrate_from_key)) ==
                  CF_FALSE) ||
                 (strcmp(d->key, d->migrate_from_key) == 0) ||
                 ((d->replaced_by != NULL) &&
                  (strcmp(d->replaced_by, d->migrate_from_key) == 0))))) {
        migration_ok = cfi_split_error(err, d->key);
    } else {
        /* No invalid migration relationship in this descriptor. */
    }
    if (migration_ok == CF_FALSE) {
        return CF_FALSE;
    }
    if (d->replaced_by != NULL) {
        size_t rlen = strlen(d->replaced_by);
        if ((d->flags & CF_DEPRECATED) == 0u) {
            return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                                "'%s' names a replacement and is not CF_DEPRECATED",
                                d->key);
        }
        if (!cf_key_valid(d->replaced_by, rlen) ||
            (strcmp(d->replaced_by, d->key) == 0)) {
            return cf_error_set(
                err, CF_E_DEFINITION, d->key, NULL,
                "'%s' is replaced by '%s', which is not another valid key", d->key,
                d->replaced_by);
        }
    }
    if ((d->unit != NULL) && (d->type != CF_TYPE_INT)) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL, "a unit needs an int");
    }
    if ((d->unit != NULL) && (d->unit->parse == NULL)) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "a unit needs a parser");
    }
    if (d->has_range && (d->type != CF_TYPE_INT) && (d->type != CF_TYPE_REAL)) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "a range is meaningless on type %s", cf_type_name(d->type));
    }
    if (d->has_range && (d->type == CF_TYPE_INT) && (d->imin > d->imax)) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "range is inverted: %I > %I", d->imin, d->imax);
    }
    if ((d->allowed != NULL) && (d->type != CF_TYPE_TEXT)) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "a permitted-value list applies only to text");
    }
    if ((d->allowed != NULL) && (d->allowed[0] == NULL)) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "permitted-value list is empty, so nothing "
                            "could ever be accepted");
    }
    if (d->format != CF_FORMAT_NONE) {
        if (cfi_text_format_name(d->format) == NULL) {
            return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                                "'%s': its format is none that there is", d->key);
        }
        if (d->type != CF_TYPE_TEXT) {
            return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                                "'%s': a format applies only to text", d->key);
        }
    }
    if ((d->step < 0) || ((d->step != 0) && (d->type != CF_TYPE_INT))) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "'%s': a step is of an int, and is 1 or more", d->key);
    }
    if (((d->flags & (unsigned)CF_UNIQUE) != 0u) && (d->list_mode == CF_LIST_NONE)) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "'%s': CF_UNIQUE is for a list", d->key);
    }
    if (((d->flags & (unsigned)CF_FILE_RELATIVE) != 0u) && (d->type != CF_TYPE_TEXT)) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "'%s': CF_FILE_RELATIVE is for a text", d->key);
    }
    if (((d->flags & (unsigned)CF_COUNTED) != 0u) &&
        ((d->type != CF_TYPE_INT) || (d->list_mode != CF_LIST_NONE) ||
         (d->unit != NULL))) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "'%s': CF_COUNTED is for one int without a unit", d->key);
    }
    if (((d->flags & (unsigned)CF_COMMAND) != 0u) &&
        ((d->type != CF_TYPE_TEXT) || (d->list_mode != CF_LIST_NONE) ||
         (d->allowed == NULL) || cfi_member_key(d->key))) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "'%s': CF_COMMAND is for one text with allowed values",
                            d->key);
    }
    if ((d->max_len != 0u) && (d->min_len > d->max_len)) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "length bounds are inverted");
    }
    if (((d->flags & CF_REQUIRED) != 0u) && d->has_default) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "required and defaulted at once: a default "
                            "means it can never be absent");
    }
    if ((d->list_mode != CF_LIST_NONE) && (d->list_mode != CF_LIST_REPLACE) &&
        (d->list_mode != CF_LIST_APPEND)) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "unsupported list mode");
    }
    if (d->list_mode == CF_LIST_NONE) {
        if ((d->list_separator != 0) || (d->list_defaults != NULL) ||
            (d->list_default_count != 0u)) {
            return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                                "list settings need an explicit list mode");
        }
        return !d->has_default || def_check_default(d, &d->default_value, err);
    }
    if (klen > (CF_KEY_MAX - sizeof(".count"))) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "list key leaves no room for its .count member");
    }
    if (d->default_value.type != CF_TYPE_NULL) {
        return cf_error_set(
            err, CF_E_DEFINITION, d->key, NULL,
            "a list default belongs in list_defaults, not default_value");
    }
    if ((unsigned char)d->list_separator > 127u) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "list separator must be ASCII");
    }
    if ((!d->has_default &&
         ((d->list_defaults != NULL) || (d->list_default_count != 0u))) ||
        ((d->list_default_count != 0u) && (d->list_defaults == NULL))) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "list default needs has_default and its element values");
    }
    /* A count no larger than SIZE_MAX / sizeof(cf_value) is also within
     * CF_I64_MAX (a cf_value is two bytes or more); a second test says
     * "always false" to -Wtype-limits where size_t is 32 bits. */
    if (d->list_default_count > ((size_t)-1 / sizeof(cf_value))) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "list default is too large");
    }
    if ((d->list_default_count != 0u) &&
        (cf_fmt(NULL, 0, "%s.%zu", d->key, d->list_default_count - 1u) >= CF_KEY_MAX)) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "list default indices exceed the key limit");
    }
    for (i = 0; i < d->list_default_count; ++i) {
        if (!def_check_default(d, &d->list_defaults[i], err)) {
            return CF_FALSE;
        }
        if ((d->type == CF_TYPE_TEXT) &&
            ((d->list_defaults[i].u.t.n < d->min_len) ||
             ((d->max_len != 0u) && (d->list_defaults[i].u.t.n > d->max_len)))) {
            return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                                "list default element %zu violates its length bounds",
                                i);
        }
        if (d->allowed != NULL) {
            size_t j;
            for (j = 0; d->allowed[j] != NULL; ++j) {
                if ((strlen(d->allowed[j]) == d->list_defaults[i].u.t.n) &&
                    (memcmp(d->allowed[j], d->list_defaults[i].u.t.p,
                            d->list_defaults[i].u.t.n) == 0)) {
                    break;
                }
            }
            if (d->allowed[j] == NULL) {
                return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                                    "list default element %zu is not permitted", i);
            }
        }
    }
    return CF_TRUE;
}

/* A copy of a NULL-terminated list of strings in the set's arena, so the
   caller's may go as soon as cf_define returns. */
static const char* const* defset_dup_list(cf_arena* ar, const char* const* list,
                                          cf_bool* ok) {
    size_t       n = 0;
    size_t       i;
    const char** out;

    if (list == NULL) {
        return NULL;
    }
    while (list[n] != NULL) {
        ++n;
    }
    out = (const char**)cf_arena_calloc(ar, (n + 1u) * sizeof *out);
    if (out == NULL) {
        *ok = CF_FALSE;
        return NULL;
    }
    for (i = 0; i < n; ++i) {
        out[i] = cf_arena_dup(ar, list[i], strlen(list[i]));
        if (out[i] == NULL) {
            *ok = CF_FALSE;
            return NULL;
        }
    }
    return out;
}

static const char* defset_dup(cf_arena* ar, const char* s, cf_bool* ok) {
    char* out;
    if (s == NULL) {
        return NULL;
    }
    out = cf_arena_dup(ar, s, strlen(s));
    if (out == NULL) {
        *ok = CF_FALSE;
    }
    return out;
}

static cf_bool defset_under(const char* key, size_t n, const char* parent, size_t pn) {
    return (n > pn) && (key[pn] == '.') && (memcmp(key, parent, pn) == 0);
}

static cf_bool defset_project_list(cf_defset* ds, const cf_def* d, size_t klen) {
    struct cf_list_projection* p;
    char*                      count_key;
    p         = (struct cf_list_projection*)cf_arena_alloc(ds->arena, sizeof *p);
    count_key = (char*)cf_arena_alloc(ds->arena, klen + sizeof(".count"));
    if ((p == NULL) || (count_key == NULL)) {
        return CF_FALSE;
    }
    (void)memcpy(count_key, d->key, klen);
    (void)memcpy(count_key + klen, ".count", sizeof(".count"));
    cf_def_init(&p->count, CF_TYPE_INT, count_key);
    p->count.flags       = d->flags & ~(unsigned)CF_NULLABLE;
    p->count.on_invalid  = d->on_invalid;
    p->count.description = d->description;
    p->count.policy      = d->policy;
    p->count.has_range   = CF_TRUE;
    p->count.imin        = 0;
    p->count.imax        = CF_I64_MAX;
    p->count.has_default = d->has_default;
    cf_value_int(&p->count.default_value, (cf_i64)d->list_default_count);
    p->item = *d;
    p->item.flags &= ~((unsigned)CF_REQUIRED | (unsigned)CF_NULLABLE);
    p->item.has_default = CF_FALSE;
    cf_value_null(&p->item.default_value);
    p->item.aliases            = NULL;
    p->item.replaced_by        = NULL;
    p->item.migrate            = NULL;
    p->item.migrate_user       = NULL;
    p->item.migrate_from_key   = NULL;
    p->item.migrate_from       = NULL;
    p->item.migrate_from_user  = NULL;
    p->item.list_mode          = CF_LIST_NONE;
    p->item.list_separator     = 0;
    p->item.list_defaults      = NULL;
    p->item.list_default_count = 0;
    p->keylen                  = klen;
    return cfi_lists_add(ds->arena, &ds->lists, p);
}

cf_bool cf_define(cf_defset* ds, const cf_def* d, cf_error* err) {
    size_t      klen = 0;
    const char* key;
    size_t      i;
    cf_bool     copied = CF_TRUE;
    cf_bool     member = CF_FALSE;
    cf_def*     kept;
    size_t      bytes;
    size_t      hash = 0;

    if ((ds == NULL) || (ds->defs == NULL)) {
        return cf_error_set(err, CF_E_MEMORY, NULL, NULL,
                            "definition set was not initialised");
    }
    if (ds->sealed != CF_FALSE) {
        return cf_error_set(err, CF_E_DEFINITION, d ? d->key : NULL, NULL,
                            "the definition set is sealed");
    }
    if ((d == NULL) || (d->size < DEF_SIZE_1_0)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, NULL,
                            "descriptor was not initialised with cf_def_init");
    }
    if ((ds->count == ds->capacity) &&
        !defset_grow(ds, (ds->capacity < 8u) ? 16u : (ds->capacity * 2u))) {
        return cf_error_set(err, CF_E_MEMORY, d->key, NULL,
                            "no room for another definition");
    }
    /* Written where it will be, and one of the set only when the count says so. */
    kept  = &ds->defs[ds->count];
    bytes = (d->size < sizeof *kept) ? d->size : sizeof *kept;
    if ((bytes > DEF_SIZE_MIGRATE) && (bytes < DEF_SIZE_MIGRATE_FROM)) {
        bytes = DEF_SIZE_MIGRATE;
    } else if ((bytes > DEF_SIZE_MIGRATE_FROM) && (bytes < DEF_SIZE_CHECK)) {
        bytes = DEF_SIZE_MIGRATE_FROM;
    } else {
        /* a size that ends with a member */
    }
    (void)memcpy(kept, d, bytes);
    if (bytes < sizeof *kept) {
        (void)memset(&((char*)kept)[bytes], 0, sizeof *kept - bytes);
    }
    if (d->size < DEF_SIZE_LIST) {
        kept->list_mode          = CF_LIST_NONE;
        kept->list_separator     = 0;
        kept->list_defaults      = NULL;
        kept->list_default_count = 0;
    }
    if (d->size < DEF_SIZE_UNIT) {
        kept->unit = NULL;
    }
    if (d->size < DEF_SIZE_MIGRATE) {
        kept->migrate      = NULL;
        kept->migrate_user = NULL;
    }
    d = kept;
    if (!def_check(d, &klen, &member, err)) {
        return CF_FALSE;
    }

    if (index_reserve(ds, ds->count + 1u) != CF_FALSE) {
        /* The same three refusals as the scan below, each without one:
           the key itself, a list above it - one look-up a segment - and,
           only for a new list, a key already under it. */
        for (i = 0; (ds->lists != NULL) && (i < klen); ++i) {
            const cf_def* above;

            if (d->key[i] != '.') {
                continue;
            }
            above = index_find(ds, d->key, i);
            if ((above != NULL) && (above->list_mode != CF_LIST_NONE)) {
                return cf_error_set(
                    err, CF_E_DEFINITION, d->key, NULL,
                    "a list owns its count and indexed member definitions");
            }
        }
        hash = def_hash(d->key, klen);
        if (index_find_hashed(ds, d->key, klen, hash) != NULL) {
            return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                                "'%s' is defined twice", d->key);
        }
        for (i = 0; (d->list_mode != CF_LIST_NONE) && (i < ds->count); ++i) {
            const char* other = ds->defs[i].key;
            size_t      same  = 0; /* most differ early, so no length is asked for */

            while ((same < klen) && (other[same] == d->key[same])) {
                ++same;
            }
            if ((same == klen) && (other[klen] == '.')) {
                return cf_error_set(
                    err, CF_E_DEFINITION, d->key, NULL,
                    "a list owns its count and indexed member definitions");
            }
        }
    } else {
        for (i = 0; i < ds->count; ++i) {
            size_t n = strlen(ds->defs[i].key);
            if (cf_key_cmp(ds->defs[i].key, n, d->key, klen) == 0) {
                return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                                    "'%s' is defined twice", d->key);
            }
            if (((d->list_mode != CF_LIST_NONE) &&
                 defset_under(ds->defs[i].key, n, d->key, klen)) ||
                ((ds->defs[i].list_mode != CF_LIST_NONE) &&
                 defset_under(d->key, klen, ds->defs[i].key, n))) {
                return cf_error_set(
                    err, CF_E_DEFINITION, d->key, NULL,
                    "a list owns its count and indexed member definitions");
            }
        }
    }
    if (((ds->tables != NULL) || member) && cfi_member_clash(ds, d)) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "'%s': a list of tables has its elements under its key "
                            "and their number, .count, a map the names that a user "
                            "picks, and neither has another key beside them",
                            d->key);
    }
    key = cf_arena_dup(ds->arena, d->key, klen);
    if (key == NULL) {
        return cf_error_set(err, CF_E_MEMORY, d->key, NULL, "no room to copy the key");
    }

    kept->size = sizeof *kept;
    kept->key  = key;

    /* Nothing the caller handed over is borrowed past this call: a
       description, a new name, the lists - each copied, so a buffer the
       caller frees afterwards is never read. */
    if (d->description != NULL) {
        kept->description = defset_dup(ds->arena, d->description, &copied);
    }
    if (d->replaced_by != NULL) {
        kept->replaced_by = defset_dup(ds->arena, d->replaced_by, &copied);
    }
    if (d->migrate_from_key != NULL) {
        kept->migrate_from_key = defset_dup(ds->arena, d->migrate_from_key, &copied);
    }
    if (d->allowed != NULL) {
        kept->allowed = defset_dup_list(ds->arena, d->allowed, &copied);
    }
    if (d->aliases != NULL) {
        kept->aliases = defset_dup_list(ds->arena, d->aliases, &copied);
    }
    if (d->policy != NULL) {
        kept->policy = defset_dup_list(ds->arena, d->policy, &copied);
    }
    if (!copied) {
        return cf_error_set(err, CF_E_MEMORY, d->key, NULL,
                            "no room to copy the definition");
    }

    if ((d->list_mode == CF_LIST_NONE) && d->has_default && (d->type == CF_TYPE_TEXT)) {
        const char* t =
            cf_arena_dup(ds->arena, d->default_value.u.t.p, d->default_value.u.t.n);
        if (t == NULL) {
            return cf_error_set(err, CF_E_MEMORY, d->key, NULL,
                                "no room to copy the default");
        }
        kept->default_value.u.t.p = t;
    }
    if (d->list_mode != CF_LIST_NONE) {
        if (d->list_default_count != 0u) {
            cf_value* values = (cf_value*)cf_arena_alloc(
                ds->arena, d->list_default_count * sizeof *values);
            if (values == NULL) {
                copied = CF_FALSE;
            } else {
                (void)memcpy(values, d->list_defaults,
                             d->list_default_count * sizeof *values);
                for (i = 0; (i < d->list_default_count) && copied; ++i) {
                    CF_ANALYZER_COUNTED; /* values holds that many, i below it */
                    if (values[i].type == CF_TYPE_TEXT) {
                        values[i].u.t.p =
                            cf_arena_dup(ds->arena, values[i].u.t.p, values[i].u.t.n);
                        if (values[i].u.t.p == NULL) {
                            copied = CF_FALSE;
                        }
                    }
                }
                kept->list_defaults = values;
            }
        } else {
            kept->list_defaults = NULL;
        }
        cf_value_null(&kept->default_value);
        if (!copied || !defset_project_list(ds, kept, klen)) {
            return cf_error_set(err, CF_E_MEMORY, d->key, NULL,
                                "no room to copy the list definition");
        }
    }
    if (member && !cfi_member_defined(ds, key)) {
        return cf_error_set(err, CF_E_MEMORY, d->key, NULL,
                            "no room for the list of a table's member");
    }
    if (((d->flags & (unsigned)CF_COMMAND) != 0u) &&
        !cfi_defset_command(ds, key, err)) {
        return CF_FALSE;
    }
    if (ds->index != NULL) {
        index_put(ds->index, ds->index_cap, hash, ds->count);
    }
    ++ds->count;
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * The command line's own names, and its arguments (D-295)
 * ------------------------------------------------------------------ */

/* The definition of `key` itself, which is no member of a list's tables: its place in
   the set, or its count. */
static size_t defset_own(const cf_defset* ds, const char* key) {
    size_t i = 0u;

    while ((i < ds->count) && ((key == NULL) || cfi_member_key(key) ||
                               (strcmp(ds->defs[i].key, key) != 0))) {
        ++i;
    }
    return i;
}

/* Whether two keys may be of two commands: they part before the last segment of each.
   Which keys name commands is only known when all are defined. */
static cf_bool defset_may_part(const char* a, const char* b) {
    const char* p = a;
    const char* q = b;

    while ((*p == *q) && (*p != '\0')) {
        ++p;
        ++q;
    }
    return ((strchr(p, '.') != NULL) && (strchr(q, '.') != NULL)) ? CF_TRUE : CF_FALSE;
}

/* The key that has the alias where `mine` can have it too, or NULL. */
static const char* defset_aliased(cf_defset* ds, const char* alias, const char* mine) {
    const char* key = NULL;
    size_t      i;
    size_t      j;

    for (i = 0u; (i < ds->count) && (key == NULL); ++i) {
        const char* const* names = ds->defs[i].aliases;

        for (j = 0u; (names != NULL) && (names[j] != NULL); ++j) {
            if (strcmp(names[j], alias) != 0) {
                /* another name */
            } else if (defset_may_part(ds->defs[i].key, mine) != CF_FALSE) {
                ds->shared = CF_TRUE;
            } else {
                key = ds->defs[i].key;
            }
        }
    }
    return key;
}

cf_bool cfi_defset_alias(cf_defset* ds, const char* key, const char* alias,
                         cf_error* err) {
    const size_t at     = defset_own(ds, key);
    cf_bool      copied = CF_TRUE;
    size_t       n      = 0u;
    const char*  other;
    const char** names;

    if (at == ds->count) {
        return cf_error_set(err, CF_E_DEFINITION, key, NULL,
                            "an option is named for '%s', which is no key of the "
                            "contract that one option can give",
                            (key != NULL) ? key : "(null)");
    }
    if ((alias == NULL) || (alias[0] == '\0') || (alias[0] == '-') ||
        (strchr(alias, '=') != NULL)) {
        return cf_error_set(err, CF_E_DEFINITION, key, NULL,
                            "'%s': an option's name is not empty, begins with no '-' "
                            "and has no '='",
                            key);
    }
    other = defset_aliased(ds, alias, key);
    if (other != NULL) {
        return cf_error_set(err, CF_E_DEFINITION, key, NULL,
                            "the option '%s' gives '%s', and cannot give '%s' too",
                            alias, other, key);
    }
    while ((ds->defs[at].aliases != NULL) && (ds->defs[at].aliases[n] != NULL)) {
        ++n;
    }
    names = (const char**)cf_arena_calloc(ds->arena, (n + 2u) * sizeof *names);
    if (names != NULL) {
        size_t i;

        for (i = 0u; i < n; ++i) {
            names[i] = ds->defs[at].aliases[i];
        }
        names[n] = defset_dup(ds->arena, alias, &copied);
    }
    if ((names == NULL) || !copied) {
        return cf_error_set(err, CF_E_MEMORY, key, NULL,
                            "no room for the name of an option");
    }
    ds->defs[at].aliases = names;
    return CF_TRUE;
}

cf_bool cfi_defset_argument(cf_defset* ds, const char* key, size_t turn,
                            cf_error* err) {
    const size_t at     = defset_own(ds, key);
    cf_bool      copied = CF_TRUE;
    cf_bool      twice  = CF_FALSE;
    cf_bool      behind = CF_FALSE;
    cf_argument* a;
    cf_argument* before = NULL;
    cf_argument* p;

    if (at == ds->count) {
        return cf_error_set(err, CF_E_DEFINITION, key, NULL,
                            "an argument is '%s', which is no key of the contract that "
                            "one argument can give",
                            (key != NULL) ? key : "(null)");
    }
    a = (cf_argument*)cf_arena_calloc(ds->arena, sizeof *a);
    if (a != NULL) {
        a->key = defset_dup(ds->arena, key, &copied);
    }
    if ((a == NULL) || !copied) {
        return cf_error_set(err, CF_E_MEMORY, key, NULL, "no room for an argument");
    }
    a->rest = (ds->defs[at].list_mode != CF_LIST_NONE) ? CF_TRUE : CF_FALSE;
    a->turn = turn;
    if (turn == 0u) {
        for (p = ds->arguments; p != NULL; p = p->next) {
            a->turn = p->turn;
        }
        ++a->turn;
    }
    for (p = ds->arguments; p != NULL; p = p->next) {
        const cf_bool same = (strcmp(p->key, key) == 0) ? CF_TRUE : CF_FALSE;

        if (p->turn <= a->turn) {
            before = p;
        }
        if (same || (p->turn == a->turn) || ((p->turn < a->turn) ? p->rest : a->rest)) {
            /* they cannot be together, unless two commands have them */
            if (!same && defset_may_part(p->key, key)) {
                ds->shared = CF_TRUE;
            } else if (same || (p->turn == a->turn)) {
                twice = CF_TRUE;
            } else {
                behind = CF_TRUE;
            }
        }
    }
    if (twice != CF_FALSE) {
        return cf_error_set(err, CF_E_DEFINITION, key, NULL,
                            "'%s': two arguments of one key, or two keys of one "
                            "argument",
                            key);
    }
    if (behind != CF_FALSE) {
        return cf_error_set(err, CF_E_DEFINITION, key, NULL,
                            "'%s': an argument is behind a list, which takes all that "
                            "are left",
                            key);
    }
    a->next = (before != NULL) ? before->next : ds->arguments;
    if (before != NULL) {
        before->next = a;
    } else {
        ds->arguments = a;
    }
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * The environment's own names (D-285)
 * ------------------------------------------------------------------ */

const cf_env_name* cfi_env_name_find(const cf_defset* ds, const char* name, size_t n) {
    const cf_env_name* e = ds->env_names;

    while ((e != NULL) && ((strncmp(e->name, name, n) != 0) || (e->name[n] != '\0'))) {
        e = e->next;
    }
    return e;
}

const cf_env_name* cfi_env_next(const cf_defset* ds, const char* key,
                                const cf_env_name* from) {
    const cf_env_name* e = (from != NULL) ? from->next : ds->env_names;

    while ((e != NULL) && (strcmp(e->key, key) != 0)) {
        e = e->next;
    }
    return e;
}

static cf_bool env_name_valid(const char* name) {
    size_t i = 0u;

    while ((name[i] != '\0') && (name[i] != '=') && ((unsigned char)name[i] >= 0x20u) &&
           ((unsigned char)name[i] != 0x7Fu)) {
        ++i;
    }
    return (name[i] == '\0') ? CF_TRUE : CF_FALSE;
}

cf_bool cfi_defset_env_name(cf_defset* ds, const char* key, const char* name,
                            cf_error* err) {
    const cf_def*      d = ((key != NULL) && !cfi_member_key(key))
                               ? cf_defset_find(ds, key, strlen(key))
                               : NULL;
    const cf_env_name* other;
    const cf_env_name* mine;
    cf_env_name*       e;
    cf_bool            copied = CF_TRUE;

    if ((d == NULL) || (strcmp(d->key, key) != 0)) {
        return cf_error_set(err, CF_E_DEFINITION, key, NULL,
                            "a variable is named for '%s', which is no key of the "
                            "contract that one variable can give",
                            (key != NULL) ? key : "(null)");
    }
    if ((name == NULL) || (name[0] == '\0') || !env_name_valid(name)) {
        return cf_error_set(err, CF_E_DEFINITION, key, NULL,
                            "'%s': a variable's name is not empty and has no '=' and "
                            "no control character",
                            key);
    }
    other = cfi_env_name_find(ds, name, strlen(name));
    if (other != NULL) {
        return cf_error_set(err, CF_E_DEFINITION, key, NULL,
                            "the variable '%s' gives '%s', and cannot give '%s' too",
                            name, other->key, key);
    }
    e = (cf_env_name*)cf_arena_calloc(ds->arena, sizeof *e);
    if (e != NULL) {
        e->name = defset_dup(ds->arena, name, &copied);
        e->key  = defset_dup(ds->arena, key, &copied);
    }
    if ((e == NULL) || !copied) {
        return cf_error_set(err, CF_E_MEMORY, key, NULL,
                            "no room for the name of a variable");
    }
    e->turn = 1u;
    for (mine = cfi_env_next(ds, key, NULL); mine != NULL;
         mine = cfi_env_next(ds, key, mine)) {
        ++e->turn;
    }
    ds->env_turns = (e->turn > ds->env_turns) ? e->turn : ds->env_turns;
    if (ds->last_env_name == NULL) {
        ds->env_names = e;
    } else {
        ds->last_env_name->next = e;
    }
    ds->last_env_name = e;
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * Convenience
 * ------------------------------------------------------------------ */

cf_bool cf_def_bool(cf_defset* ds, const char* key, cf_bool dflt, unsigned flags,
                    cf_error* err) {
    cf_def d;
    cf_def_init(&d, CF_TYPE_BOOL, key);
    d.flags = flags;
    if ((flags & CF_REQUIRED) == 0u) {
        d.has_default = CF_TRUE;
        cf_value_bool(&d.default_value, dflt);
    }
    return cf_define(ds, &d, err);
}

cf_bool cf_def_int(cf_defset* ds, const char* key, cf_i64 dflt, cf_i64 min, cf_i64 max,
                   unsigned flags, cf_error* err) {
    cf_def d;
    cf_def_init(&d, CF_TYPE_INT, key);
    d.flags = flags;
    if (min != max) {
        d.has_range = CF_TRUE;
        d.imin      = min;
        d.imax      = max;
    }
    if ((flags & CF_REQUIRED) == 0u) {
        d.has_default = CF_TRUE;
        cf_value_int(&d.default_value, dflt);
    }
    return cf_define(ds, &d, err);
}

cf_bool cf_def_text(cf_defset* ds, const char* key, const char* dflt, unsigned flags,
                    cf_error* err) {
    cf_def d;
    cf_def_init(&d, CF_TYPE_TEXT, key);
    d.flags = flags;
    if (((flags & CF_REQUIRED) == 0u) && (dflt != NULL)) {
        d.has_default = CF_TRUE;
        cf_value_text(&d.default_value, dflt, strlen(dflt));
    }
    return cf_define(ds, &d, err);
}

#if CF_WITH_REAL
cf_bool cf_def_real(cf_defset* ds, const char* key, double dflt, double min, double max,
                    unsigned flags, cf_error* err) {
    cf_def d;
    cf_def_init(&d, CF_TYPE_REAL, key);
    d.flags = flags;
    if (min != max) {
        d.has_range = CF_TRUE;
        d.rmin      = min;
        d.rmax      = max;
    }
    if ((flags & CF_REQUIRED) == 0) {
        d.has_default = CF_TRUE;
        cf_value_real(&d.default_value, dflt);
    }
    return cf_define(ds, &d, err);
}
#endif

/* ------------------------------------------------------------------ *
 * Sealing and lookup
 * ------------------------------------------------------------------ */

/* Room for one more open prefix: the list is grown in the arena, 8 entries
   and then doubled. */
static cf_bool defset_open_room(cf_defset* ds) {
    cf_bool ok = CF_TRUE;

    if (ds->open_count == ds->open_capacity) {
        size_t       ncap = (ds->open_capacity == 0u) ? 8u : (ds->open_capacity * 2u);
        const char** np =
            (const char**)cf_arena_alloc(ds->arena, ncap * sizeof(const char*));

        if (np == NULL) {
            ok = CF_FALSE;
        } else {
            size_t i;

            for (i = 0u; i < ds->open_count; ++i) {
                np[i] = ds->open_prefixes[i];
            }
            ds->open_prefixes = np;
            ds->open_capacity = ncap;
        }
    }
    return ok;
}

cf_bool cf_defset_open(cf_defset* ds, const char* prefix, cf_error* err) {
    if ((ds == NULL) || (prefix == NULL) || (prefix[0] == '\0')) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, NULL,
                            "an open prefix must name something");
    }
    if (cfi_member_key(prefix) != CF_FALSE) {
        cf_def as;

        if (!cfi_members_here(prefix, err)) {
            return CF_FALSE;
        }
        cf_def_init(&as, CF_TYPE_TEXT, prefix);
        if (!cfi_member_prefix_valid(prefix, strlen(prefix)) ||
            cfi_member_clash(ds, &as)) {
            return cf_error_set(err, CF_E_DEFINITION, prefix, NULL,
                                "'%s' does not open the tables of a list or a map",
                                prefix);
        }
        if (!cfi_member_defined(ds, prefix)) {
            return cf_error_set(err, CF_E_MEMORY, prefix, NULL,
                                "no room to keep the prefix");
        }
    }
    if ((ds->open_limit != 0u) && (ds->open_count >= ds->open_limit)) {
        return cf_error_set(err, CF_E_DEFINITION, prefix, NULL,
                            "more than %zu open prefixes", ds->open_limit);
    }
    {
        cf_bool     ok   = CF_TRUE;
        const char* kept = defset_dup(ds->arena, prefix, &ok);
        const char* why  = ok ? NULL : "no room to copy the prefix";

        if ((why == NULL) && (!defset_open_room(ds))) {
            why = "no room to keep the prefix";
        }
        if (why != NULL) {
            return cf_error_set(err, CF_E_MEMORY, prefix, NULL, "%s", why);
        }
        ds->open_prefixes[ds->open_count++] = kept;
    }
    return CF_TRUE;
}

/* At a segment boundary only: opening "plugins" must not open
   "pluginsomething", which is the bug every prefix check has. */
static cf_bool open_over(const char* prefix, const char* key, size_t keylen) {
    const size_t n = strlen(prefix);

    return ((keylen > n) && (memcmp(key, prefix, n) == 0) && (key[n] == '.'))
               ? CF_TRUE
               : CF_FALSE;
}

/* Under "upstream.*", which opens the tables of a list. */
static cf_bool open_over_tables(const cf_defset* ds, const char* prefix,
                                const char* key, size_t keylen) {
    char         pattern[CF_KEY_MAX];
    const size_t n = cfi_member_pattern(ds, key, keylen, pattern, sizeof pattern);

    return open_over(prefix, pattern, n);
}

cf_bool cf_defset_is_open(const cf_defset* ds, const char* key, size_t keylen) {
    size_t i;

    if ((ds == NULL) || (key == NULL)) {
        return CF_FALSE;
    }
    for (i = 0; i < ds->open_count; ++i) {
        const char* p = ds->open_prefixes[i];

        if (open_over(p, key, keylen) ||
            (cfi_member_key(p) && open_over_tables(ds, p, key, keylen))) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

static int def_order(const void* a, const void* b) {
    const cf_def* x = (const cf_def*)a;
    const cf_def* y = (const cf_def*)b;
    return strcmp(x->key, y->key); /* the order of cf_key_cmp: bytes, then length */
}

static void defset_inherit_sensitive(cf_defset* ds);

const cf_def* cfi_split_source(const cf_defset* ds, const char* key) {
    const cf_def* d = cfi_defset_exact(ds, key, strlen(key));
    if ((d == NULL) || (d->list_mode != CF_LIST_NONE) ||
        ((d->flags & CF_DEPRECATED) == 0u) || (d->replaced_by != NULL) ||
        (d->migrate_from_key != NULL)) {
        d = NULL;
    }
    return d;
}

cf_bool cfi_split_error(cf_error* err, const char* key) {
    return cf_error_set(err, CF_E_DEFINITION, key, NULL,
                        "'%s': migrate_from needs a deprecated, defined, "
                        "scalar old key without replaced_by, not itself",
                        key);
}

/* Sorted for the binary search lookups use from now on. qsort, not the
   insertion sort this was: "definition counts are in the tens" was the
   reason given for it, and the benchmark showed ten thousand. Keys are
   unique - cf_define refuses a second - so an unstable sort is exact. */
void cf_defset_seal(cf_defset* ds) {
    if ((ds == NULL) || ds->sealed) {
        return;
    }
    if (ds->count > 1u) {
        qsort(ds->defs, ds->count, sizeof *ds->defs, def_order);
    }
    ds->index     = NULL; /* positions moved; the arena keeps the memory */
    ds->index_cap = 0;
    ds->sealed    = CF_TRUE;
    defset_inherit_sensitive(ds);
}

/* A deprecated name is as sensitive as the key that replaced it. Its
   value is the new key's value written under the old name - the rename
   offers it to the new key - and the old entry stays in the key space,
   where explain(), the report, a diff and a reference read it by its own
   definition. Nobody marks the old name CF_SENSITIVE: it was declared to
   say "use the other one", so it takes that from the other one here,
   once, and every reader sees it without each being taught. Through a
   chain of renames too, so it is repeated until nothing changes; each
   round marks one more or stops, so it ends. */
static void defset_inherit_sensitive(cf_defset* ds) {
    cf_bool changed = CF_TRUE;
    size_t  i;

    while (changed != CF_FALSE) {
        changed = CF_FALSE;
        for (i = 0; i < ds->count; ++i) {
            cf_def*     d = &ds->defs[i];
            const char* related;
            cf_def*     r;
            cf_bool sensitive = ((d->flags & CF_SENSITIVE) != 0u) ? CF_TRUE : CF_FALSE;
            if (sensitive != CF_FALSE) {
                /* A sensitive split part protects the combined old value. */
                related = (d->migrate_from != NULL) ? d->migrate_from_key : NULL;
            } else {
                related = ((d->flags & CF_DEPRECATED) != 0u) ? d->replaced_by : NULL;
            }
            if (related == NULL) {
                continue;
            }
            r = cfi_defset_exact(ds, related, strlen(related));
            if (r != NULL) {
                cf_bool related_sensitive =
                    ((r->flags & CF_SENSITIVE) != 0u) ? CF_TRUE : CF_FALSE;
                if (sensitive != related_sensitive) {
                    cf_def* receiver = (sensitive != CF_FALSE) ? r : d;
                    receiver->flags |= CF_SENSITIVE;
                    changed = CF_TRUE;
                }
            }
        }
    }
    /* A list's elements and length are read by their projections, which
       copied the flags when the list was defined. */
    for (i = 0u; (ds->lists != NULL) && (i < ds->lists->cap); ++i) {
        struct cf_list_projection* const p = ds->lists->slots[i];
        const cf_def*                    d =
            (p != NULL) ? cfi_defset_exact(ds, p->item.key, p->keylen) : NULL;
        if ((d != NULL) && ((d->flags & CF_SENSITIVE) != 0u)) {
            p->item.flags |= CF_SENSITIVE;
            p->count.flags |= CF_SENSITIVE;
        }
    }
}

cf_def* cfi_defset_exact(const cf_defset* ds, const char* key, size_t keylen) {
    size_t lo;
    size_t hi;

    if ((ds == NULL) || (ds->count == 0u) || (key == NULL)) {
        return NULL;
    }
    if (!ds->sealed && (ds->index != NULL)) {
        return index_find(ds, key, keylen);
    }
    if (!ds->sealed) {
        size_t i;
        for (i = 0; i < ds->count; ++i) {
            if (cf_key_cmp(ds->defs[i].key, strlen(ds->defs[i].key), key, keylen) ==
                0) {
                return &ds->defs[i];
            }
        }
        return NULL;
    }
    lo = 0;
    hi = ds->count;
    while (lo < hi) {
        size_t mid = lo + ((hi - lo) / 2u);
        int r = cf_key_cmp(ds->defs[mid].key, strlen(ds->defs[mid].key), key, keylen);
        if (r == 0) {
            return &ds->defs[mid];
        }
        if (r < 0) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

static const struct cf_list_projection*
defset_list_projection(const cf_defset* ds, const char* key, size_t keylen) {
    const struct cf_list_projection* p    = NULL;
    cf_u64                           hash = index_hash_start();
    size_t                           from = 0u;

    if ((ds == NULL) || (key == NULL) || (ds->lists == NULL) ||
        (ds->lists->cap == 0u)) {
        return NULL;
    }
    /* The key, and each table it is in: no list has a list in it. */
    while ((p == NULL) && (from < keylen)) {
        size_t to = from + 1u;

        while ((to < keylen) && (key[to] != '.')) {
            ++to;
        }
        hash = index_hash_extend(hash, &key[from], to - from);
        p    = ds->lists->slots[lists_slot(ds->lists->slots, ds->lists->cap, key, to,
                                           index_hash_fold(hash))];
        from = to;
    }
    return p;
}

/* A declared list's count or element, or NULL. */
const cf_def* cfi_defset_in_list(const cf_defset* ds, const char* key, size_t keylen) {
    const struct cf_list_projection* p = defset_list_projection(ds, key, keylen);
    size_t                           i;
    cf_u64                           index = 0;

    if ((p == NULL) || (keylen <= (p->keylen + 1u))) {
        return NULL;
    }
    i = p->keylen + 1u;
    if (((keylen - i) == 5u) && (memcmp(key + i, "count", 5) == 0)) {
        return &p->count;
    }
    if ((key[i] == '0') && ((keylen - i) != 1u)) {
        return NULL;
    }
    return (cf_text_to_u64(key + i, keylen - i, &index, NULL) &&
            (index <= (cf_u64)CF_I64_MAX))
               ? &p->item
               : NULL;
}

/* A key no definition has: what is in a declared list, or in a table of a
   list, or NULL. */
static const cf_def* defset_projected(const cf_defset* ds, const char* key,
                                      size_t keylen) {
    const cf_def* d;

    /* Most contracts have neither, and this is asked for every open key. */
    if ((ds == NULL) || (key == NULL) ||
        ((ds->lists == NULL) && (ds->tables == NULL))) {
        return NULL;
    }
    d = cfi_defset_in_list(ds, key, keylen);
    return ((d == NULL) && (ds->tables != NULL)) ? cfi_member_find(ds, key, keylen) : d;
}

const cf_def* cf_defset_find(const cf_defset* ds, const char* key, size_t keylen) {
    const cf_def* d = cfi_defset_exact(ds, key, keylen);

    return (d != NULL) ? d : defset_projected(ds, key, keylen);
}

static int defset_near_cmp(const void* table, size_t i, const char* key,
                           size_t keylen) {
    const char* const name = ((const cf_def*)table)[i].key;
    const int         r    = strncmp(name, key, keylen);
    size_t            n;

    if (r != 0) {
        return r;
    }
    n = strlen(name); /* less than keylen where the key has a NUL in it */
    return (n == keylen) ? 0 : ((n < keylen) ? -1 : 1);
}

const cf_def* cfi_defset_near(const cf_defset* ds, const char* key, size_t keylen,
                              size_t* walk) {
    size_t        i = 0;
    const cf_def* d;

    if ((ds == NULL) || (key == NULL) || !ds->sealed) {
        return cf_defset_find(ds, key, keylen);
    }
#if CF_WITH_MEMBERS
    /* The members of a table follow one another in the walk as in the contract. */
    if ((ds->tables != NULL) && (*walk < ds->count) &&
        cfi_member_is(ds, ds->defs[*walk].key, key, keylen)) {
        d = &ds->defs[*walk];
        ++*walk;
        return d;
    }
#endif
    if (cfi_near(ds->defs, ds->count, defset_near_cmp, key, keylen, walk, &i) !=
        CF_FALSE) {
        return &ds->defs[i];
    }
    d = defset_projected(ds, key, keylen);
#if CF_WITH_MEMBERS
    if ((d != NULL) && cfi_member_key(d->key)) {
        /* The walk goes on after it. An element's own projection has its list's key. */
        (void)cfi_near(ds->defs, ds->count, defset_near_cmp, d->key, strlen(d->key),
                       walk, &i);
    }
#endif
    return d;
}

const cf_def* cf_defset_list(const cf_defset* ds, const char* key, size_t keylen) {
    const struct cf_list_projection* p = defset_list_projection(ds, key, keylen);

    if ((p == NULL) && (ds != NULL) && (key != NULL) && (ds->tables != NULL)) {
        char         pattern[CF_KEY_MAX];
        const size_t n = cfi_member_pattern(ds, key, keylen, pattern, sizeof pattern);

        p = (n != 0u) ? defset_list_projection(ds, pattern, n) : NULL;
    }
    return (p != NULL) ? cfi_defset_exact(ds, p->item.key, p->keylen) : NULL;
}

static size_t key_dots(const char* key, size_t n) {
    size_t dots = 0;
    size_t i;

    for (i = 0; i < n; ++i) {
        dots += (key[i] == '.') ? 1u : 0u;
    }
    return dots;
}

size_t cfi_defset_length(const cf_defset* ds, const char* key, size_t n) {
    static const char tail[] = ".count";
    const size_t      most   = sizeof(tail) - 1u;
    const size_t      root   = (n > most) ? (n - most) : 0u;
    const cf_def*     d;
    cf_entry          e;

    if ((ds == NULL) || (root == 0u) || (memcmp(&key[root], tail, most) != 0)) {
        return 0u;
    }
    (void)memset(&e, 0, sizeof e);
    e.key    = key;
    e.keylen = n;
    if (cfi_members_length(ds, &e) != CF_FALSE) {
        return root;
    }
    /* A list is found by any key in it: this one is beside its elements. */
    d = cf_defset_list(ds, key, n);
    return ((d != NULL) && (key_dots(d->key, strlen(d->key)) == key_dots(key, root)))
               ? root
               : 0u;
}

size_t cf_defset_count(const cf_defset* ds) {
    return (ds != NULL) ? ds->count : 0;
}

const cf_def* cf_defset_at(const cf_defset* ds, size_t i) {
    if ((ds == NULL) || (i >= ds->count)) {
        return NULL;
    }
    return &ds->defs[i];
}

/* ------------------------------------------------------------------ *
 * Nearest key
 *
 * Levenshtein distance over two rolling rows rather than a full
 * matrix: O(n*m) time, O(m) memory.
 *
 * The rows hold cf_u16 rather than size_t. Two size_t rows of 257
 * entries are four kilobytes of stack, which broke the 2 KB budget the
 * build enforces - and that budget exists precisely so that a
 * diagnostic helper cannot quietly make the library unusable on a
 * small target. A distance can never exceed the key length, so 16 bits
 * is not a compromise.
 * ------------------------------------------------------------------ */

#define CF_EDIT_MAX (CF_KEY_MAX + 1)

/* The bytes of a text as a set: one bit for the 64 values that the low bits have. */
static cf_u64 letters_of(const char* p, size_t n) {
    cf_u64 set = 0u;
    size_t i;

    for (i = 0; i < n; ++i) {
        set |= (cf_u64)1u << ((unsigned)(unsigned char)p[i] & 63u);
    }
    return set;
}

/* Whether more than `cutoff` letters of `a` are not in `b`: each takes an edit. */
static cf_bool letters_apart(cf_u64 a, cf_u64 b, size_t cutoff) {
    cf_u64 only = a & ~b;
    size_t n    = 0u;

    while ((only != 0u) && (n <= cutoff)) {
        only &= only - 1u;
        ++n;
    }
    return (n > cutoff) ? CF_TRUE : CF_FALSE;
}

static size_t edit_distance(const char* a, size_t alen, const char* b, size_t blen,
                            size_t cutoff) {
    cf_u16 prev[CF_EDIT_MAX];
    cf_u16 cur[CF_EDIT_MAX];
    size_t i;
    size_t j;

    if ((alen >= CF_EDIT_MAX) || (blen >= CF_EDIT_MAX)) {
        return cutoff + 1u;
    }
    /* Two neighbours that changed places are one slip, not two edits:
       "prot" is "port". */
    if (alen == blen) {
        for (i = 0; (i < alen) && (a[i] == b[i]); ++i) {
        }
        if (((alen - i) >= 2u) && (a[i] == b[i + 1u]) && (a[i + 1u] == b[i]) &&
            (memcmp(a + i + 2u, b + i + 2u, alen - i - 2u) == 0)) {
            return 1u;
        }
    }
    /* A length difference alone already exceeds the cutoff. */
    if (((alen > blen) ? (alen - blen) : (blen - alen)) > cutoff) {
        return cutoff + 1u;
    }
    for (j = 0; j <= blen; ++j) {
        prev[j] = (cf_u16)j;
    }
    for (i = 1; i <= alen; ++i) {
        cf_u16 best = (cf_u16)i;
        cur[0]      = (cf_u16)i;
        for (j = 1; j <= blen; ++j) {
            cf_u16 del = (cf_u16)(prev[j] + 1u);
            cf_u16 ins = (cf_u16)(cur[j - 1u] + 1u);
            cf_u16 sub = (cf_u16)(prev[j - 1u] + ((a[i - 1u] == b[j - 1u]) ? 0 : 1));
            cf_u16 v   = del;
            if (ins < v) {
                v = ins;
            }
            if (sub < v) {
                v = sub;
            }
            cur[j] = v;
            if (v < best) {
                best = v;
            }
        }
        /* Every remaining row can only grow, so bail out early. */
        if (best > cutoff) {
            return cutoff + 1u;
        }
        for (j = 0; j <= blen; ++j) {
            prev[j] = cur[j];
        }
    }
    return prev[blen];
}

/* A third of the key, capped. Suggesting something four edits away
   is not a suggestion, it is noise. */
static size_t nearest_cutoff(size_t keylen) {
    size_t cutoff = keylen / 3u;
    if (cutoff < 1u) {
        cutoff = 1;
    }
    if (cutoff > 4u) {
        cutoff = 4;
    }
    return cutoff;
}

/* The key to compare with the definitions': with "*" for its indices where
   lists of tables are defined. */
static const char* members_as_defined(const cf_defset* ds, const char* key, size_t* n,
                                      char* buf, size_t cap) {
    const size_t len =
        (ds->tables != NULL) ? cfi_member_pattern(ds, key, *n, buf, cap) : 0u;

    if (len == 0u) {
        return key;
    }
    *n = len;
    return buf;
}

/* The distance of key[0, n) from the key of a definition, with what stands there for
   an index or a name (D-290) as `key` has it: it is no part of a mistake. Where `key`
   ends before one, the definition's does too. */
static size_t spelt_distance(const char* def, const char* key, size_t n,
                             size_t cutoff) {
    char   as[CF_KEY_MAX];
    size_t at  = 0u; /* in `key`, at the start of the segment */
    size_t len = 0u;
    size_t i   = 0u;

    as[0] = '\0';
    while (def[i] != '\0') {
        const size_t  to   = strcspn(&def[i], ".");
        const size_t  have = (at < n) ? strcspn(&key[at], ".") : 0u;
        const size_t  end  = ((at + have) < n) ? have : ((at < n) ? (n - at) : 0u);
        const cf_bool any  = ((def[i] == '*') || (def[i] == '<')) ? CF_TRUE : CF_FALSE;
        const size_t  add  = any ? end : to;

        if ((any && (end == 0u)) || (len > (sizeof(as) - 2u)) ||
            (add > ((sizeof(as) - 2u) - len))) {
            break;
        }
        if (len != 0u) {
            as[len] = '.';
            ++len;
        }
        (void)memcpy(&as[len], any ? &key[at] : &def[i], add);
        len += add;
        i += to + ((def[i + to] == '.') ? 1u : 0u);
        at += end + 1u;
    }
    return edit_distance(key, n, as, len, cutoff);
}

size_t cfi_defset_secrets(const cf_defset* ds, cf_arena* ar, const cf_def*** out) {
    size_t n = 0;
    size_t i;

    *out = NULL;
    for (i = 0; i < ds->count; ++i) {
        n += ((ds->defs[i].flags & CF_SENSITIVE) != 0u) ? 1u : 0u;
    }
    if (n == 0u) {
        return 0;
    }
    *out = (const cf_def**)cf_arena_alloc(ar, n * sizeof **out);
    if (*out != NULL) {
        size_t k = 0;
        for (i = 0; i < ds->count; ++i) {
            if ((ds->defs[i].flags & CF_SENSITIVE) != 0u) {
                (*out)[k++] = &ds->defs[i];
            }
        }
    }
    return n;
}

const cf_def* cfi_defset_nearest_secret(const cf_defset* ds, const cf_def* const* only,
                                        size_t n, const char* key, size_t keylen,
                                        size_t* left) {
    char          pattern[CF_KEY_MAX];
    const char*   asked;
    const cf_def* best  = NULL;
    const size_t  whole = keylen;
    size_t        cutoff;
    size_t        best_d;
    size_t        i;
    cf_u64        letters;

    if ((ds == NULL) || (key == NULL) || (keylen == 0u) ||
        cf_defset_is_open(ds, key, keylen)) {
        return NULL;
    }
    asked  = members_as_defined(ds, key, &keylen, pattern, sizeof pattern);
    cutoff = nearest_cutoff(keylen);
    best_d = cutoff + 1u;
    if (only == NULL) {
        n = ds->count;
    }
    letters = letters_of(asked, keylen);
    for (i = 0; i < n; ++i) {
        const cf_def* def    = (only != NULL) ? only[i] : &ds->defs[i];
        const size_t  deflen = strlen(def->key);
        cf_bool       member;
        size_t        d;
        if ((def->flags & CF_SENSITIVE) == 0u) {
            continue;
        }
        /* What stands at the table of a secret may be the secret itself: `db: x` for
           a `db.password`. */
        if ((deflen > keylen) && (def->key[keylen] == '.') &&
            (memcmp(def->key, asked, keylen) == 0)) {
            return def;
        }
        member = cfi_member_key(def->key);
        if (!member &&
            ((((deflen > keylen) ? (deflen - keylen) : (keylen - deflen)) > cutoff) ||
             letters_apart(letters, letters_of(def->key, deflen), cutoff))) {
            continue;
        }
        if (left != NULL) {
            if (*left == 0u) {
                return def; /* enough was compared: held to be one */
            }
            --*left;
        }
        d = edit_distance(asked, keylen, def->key, deflen, cutoff);
        if ((d >= best_d) && member) {
            d = spelt_distance(def->key, key, whole, nearest_cutoff(whole));
        }
        if (d < best_d) {
            best_d = d;
            best   = def;
        }
    }
    return best;
}

/* The last name of `key` that is no index, in lower case and without '_' and '-',
   into `out`; its length, or 0 for one too long to end in a word below. */
static size_t secret_name(const char* key, size_t keylen, char* out, size_t cap) {
    size_t end = keylen;
    size_t at;
    size_t n = 0;

    for (;;) {
        cf_bool index = CF_TRUE;

        at = end;
        while ((at > 0u) && (key[at - 1u] != '.')) {
            --at;
            if ((key[at] < '0') || (key[at] > '9')) {
                index = CF_FALSE;
            }
        }
        if ((index == CF_FALSE) || (at == 0u)) {
            break;
        }
        end = at - 1u;
    }
    for (; (at < end) && (n < cap); ++at) {
        const char ch = key[at];

        if ((ch != '_') && (ch != '-')) {
            out[n] = (char)cf_to_lower((unsigned char)ch);
            ++n;
        }
    }
    return (at < end) ? 0u : n;
}

cf_bool cfi_named_secret(const cf_def* d, const char* key, size_t keylen,
                         cf_type type) {
    static const struct {
        const char* word;
        cf_bool     number; /* of a number too: a password of digits is read as one */
    } words[] = {
        {"password", CF_TRUE},   {"passwd", CF_TRUE},     {"passphrase", CF_TRUE},
        {"secret", CF_TRUE},     {"token", CF_FALSE},     {"apikey", CF_FALSE},
        {"secretkey", CF_FALSE}, {"accesskey", CF_FALSE}, {"privatekey", CF_FALSE}};
    char   name[CF_KEY_MAX];
    size_t n;
    size_t i;

    if (d != NULL) {
        if ((d->flags & CF_SENSITIVE) != 0u) {
            return CF_TRUE;
        }
        if (((d->flags & (unsigned)CF_NOT_SECRET) != 0u) || (d->allowed != NULL)) {
            return CF_FALSE;
        }
    }
    if ((type != CF_TYPE_TEXT) && (type != CF_TYPE_INT) && (type != CF_TYPE_REAL)) {
        return CF_FALSE;
    }
    n = secret_name(key, keylen, name, sizeof name);
    if ((n > 0u) && (name[n - 1u] == 's')) {
        --n;
    }
    for (i = 0; i < (sizeof(words) / sizeof(words[0])); ++i) {
        const size_t w = strlen(words[i].word);

        if ((n >= w) && (memcmp(&name[n - w], words[i].word, w) == 0) &&
            ((type == CF_TYPE_TEXT) || (words[i].number != CF_FALSE))) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

static cf_bool entry_secret_as(const cf_def* d, const cf_entry* e) {
    const cf_candidate* c;

    if ((d == NULL) && (e->chain != NULL) &&
        ((e->chain->flags & CF_CAND_SECRET_LIKE) != 0u)) {
        return CF_TRUE;
    }
    if (e->chain == NULL) {
        return cfi_named_secret(d, e->key, e->keylen, CF_TYPE_TEXT);
    }
    /* One value of the chain is enough: they are shown together. */
    for (c = e->chain; c != NULL; c = c->next) {
        if (cfi_named_secret(d, e->key, e->keylen, c->value.type) != CF_FALSE) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

cf_bool cfi_entry_secret(const cf_defset* ds, const cf_entry* e) {
    return ((ds != NULL) && (e != NULL) &&
            entry_secret_as(cf_defset_find(ds, e->key, e->keylen), e))
               ? CF_TRUE
               : CF_FALSE;
}

const cf_def* cf_defset_nearest(const cf_defset* ds, const char* key, size_t keylen,
                                size_t* distance) {
    char          pattern[CF_KEY_MAX];
    const char*   asked;
    const cf_def* best   = NULL;
    const size_t  whole  = keylen;
    size_t        best_d = 0;
    size_t        cutoff;
    size_t        i;

    if ((ds == NULL) || (key == NULL) || (keylen == 0u)) {
        return NULL;
    }
    asked  = members_as_defined(ds, key, &keylen, pattern, sizeof pattern);
    cutoff = nearest_cutoff(keylen);
    best_d = cutoff + 1u;

    for (i = 0; i < ds->count; ++i) {
        const char* k = ds->defs[i].key;
        size_t      d = edit_distance(asked, keylen, k, strlen(k), cutoff);

        if ((d >= best_d) && cfi_member_key(k)) {
            d = spelt_distance(k, key, whole, nearest_cutoff(whole));
        }
        if (d < best_d) {
            best_d = d;
            best   = &ds->defs[i];
        }
    }
    if ((best != NULL) && (distance != NULL)) {
        *distance = best_d;
    }
    return best;
}

/* ------------------------------------------------------------------ *
 * Fingerprint
 *
 * cf_ks_digest's walk - key, type and canonical value text of every
 * selected entry, in key order, FNV-1a - with one difference: a secret
 * is hashed as the digest a value-blind report shows for it. The
 * fingerprint is meant for logs and traces, which are kept and read
 * more widely than a report; through it, a guess at a secret can be
 * checked no better than through a blind report.
 * ------------------------------------------------------------------ */

static cf_u64 fp_mix(cf_u64 h, const char* p, size_t n) {
    static const cf_u64 prime = ((cf_u64)256U << 32) | (cf_u64)435U;
    size_t              i;
    if (p == NULL) {
        return h; /* an empty text value has no bytes to point at */
    }
    for (i = 0; i < n; ++i) {
        h ^= (cf_u64)(unsigned char)p[i];
        h *= prime;
    }
    return h;
}

cf_u64 cf_fingerprint_seed(void) {
    return ((cf_u64)3421674724U << 32) | (cf_u64)2216829733U;
}

/* One entry's step, which Doctor takes as well: it holds a report's
   keys as text, and the algorithm stays here. */
cf_u64 cf_fingerprint_step(cf_u64 h, const char* key, size_t keylen, const char* type,
                           const char* text, size_t n) {
    h = fp_mix(h, key, keylen);
    h = fp_mix(h, "\037", 1);
    h = fp_mix(h, type, (type != NULL) ? strlen(type) : 0);
    h = fp_mix(h, "\037", 1);
    h = fp_mix(h, text, n);
    return fp_mix(h, "\036", 1);
}

/* A field is a minimal base-128 length in least-significant group
   order, followed by exactly that many bytes. No byte in a value is
   interpreted as a field boundary. */
static void fp_update(cf_fp_state* s, const void* p, size_t n) {
    if (s->fn != NULL) {
        s->fn->update(s->fn->ctx, p, n);
    } else {
        cfi_sha256_update(&s->sha, p, n);
    }
}

static void fp_sha_field(cf_fp_state* s, const char* p, size_t n) {
    unsigned char length[((sizeof(size_t) * (size_t)CHAR_BIT) + 6u) / 7u];
    size_t        k         = 0u;
    size_t        remaining = (p != NULL) ? n : 0u;

    do {
        unsigned char octet = (unsigned char)(remaining & 127u);
        remaining >>= 7;
        length[k] = (unsigned char)(octet | ((remaining != 0u) ? 128u : 0u));
        ++k;
    } while (remaining != 0u);
    fp_update(s, length, k);
    if ((p != NULL) && (n != 0u)) {
        fp_update(s, p, n);
    }
}

static const char fp_domain[] = "ConfigForge/fingerprint/sha256/v1";

void cf_fp_begin(cf_fp_state* s, int kind) {
    if (s != NULL) {
        s->kind = (kind == (int)CF_FP_SHA256) ? CF_FP_SHA256 : CF_FP_FNV1A;
        s->fnv  = cf_fingerprint_seed();
        s->fn   = NULL;
        if (s->kind == (int)CF_FP_SHA256) {
            cfi_sha256_init(&s->sha);
            fp_update(s, fp_domain, (sizeof fp_domain) - 1u);
        }
    }
}

/* Both modes cover the same entries; only SHA-256 uses framing. */
void cf_fp_entry(cf_fp_state* s, const char* key, size_t keylen, const char* type,
                 const char* text, size_t n) {
    if (s == NULL) {
        /* nothing to add to */
    } else if (s->kind == (int)CF_FP_SHA256) {
        fp_sha_field(s, key, keylen);
        fp_sha_field(s, type, (type != NULL) ? strlen(type) : 0u);
        fp_sha_field(s, text, n);
    } else {
        s->fnv = cf_fingerprint_step(s->fnv, key, keylen, type, text, n);
    }
}

/* The kind's name, a colon and the hex digits, written straight into `buf` one
   character at a time: MSVC's /analyze took the earlier copy through a
   72-byte buffer for a read past what had been written (C6385). */
size_t cf_fp_text(cf_fp_state* s, char* buf, size_t cap) {
    static const char hx[] = "0123456789abcdef";
    size_t            n;

    if ((s == NULL) || (s->kind != (int)CF_FP_SHA256)) {
        n = cf_ks_digest_text((s != NULL) ? s->fnv : cf_fingerprint_seed(), buf, cap);
    } else {
        unsigned char d[CFI_DIGEST_MAX];
        const char*   name = (s->fn != NULL) ? s->fn->name : "sha256";
        size_t        lead = strlen(name) + 1u;

        (void)memset(d, 0, sizeof d);
        if (s->fn != NULL) {
            s->fn->final(s->fn->ctx, d);
            n = lead + (2u * s->fn->out_len);
        } else {
            cfi_sha256_final(&s->sha, d);
            n = lead + 64u;
        }
        if ((buf != NULL) && (cap != 0u)) {
            size_t k = (n < (cap - 1u)) ? n : (cap - 1u);
            size_t i;

            for (i = 0u; i < k; ++i) {
                if ((i + 1u) < lead) {
                    buf[i] = name[i];
                } else if (i < lead) {
                    buf[i] = ':';
                } else {
                    size_t b = (size_t)d[(i - lead) / 2u];
                    buf[i]   = hx[(((i - lead) % 2u) == 0u) ? (b >> 4) : (b & 15u)];
                }
            }
            buf[k] = '\0';
        }
    }
    return n;
}

/* The selected entries of `ks` in key order, a secret by its digest text. */
static void fp_walk(const cf_defset* ds, const cf_keyspace* ks, cf_fp_state* st) {
    size_t i;
    size_t walk = 0;
    char   buf[CF_VALUE_TEXT_MAX > 64 ? CF_VALUE_TEXT_MAX : 64];

    for (i = 0; i < cf_ks_count(ks); ++i) {
        const cf_entry* e = cf_ks_at(ks, i);
        const char*     text;
        size_t          n;

        if ((e == NULL) || (e->selected == NULL)) {
            continue;
        }
        if ((ds != NULL) &&
            entry_secret_as(cfi_defset_near(ds, e->key, e->keylen, &walk), e)) {
            n    = cf_ks_secret_digest_text(&e->selected->value, ds->digest_key, buf,
                                            sizeof buf);
            text = buf;
        } else if (e->selected->value.type == CF_TYPE_TEXT) {
            text = e->selected->value.u.t.p;
            n    = e->selected->value.u.t.n;
        } else {
            n    = cf_value_to_text(&e->selected->value, buf, sizeof buf);
            text = buf;
        }
        cf_fp_entry(st, e->key, e->keylen, cf_type_name(e->selected->value.type), text,
                    n);
    }
}

cf_u64 cf_defset_fingerprint(const cf_defset* ds, const cf_keyspace* ks) {
    cf_fp_state st;
    cf_fp_begin(&st, CF_FP_FNV1A);
    fp_walk(ds, ks, &st);
    return st.fnv;
}

size_t cf_defset_fingerprint_text(const cf_defset* ds, const cf_keyspace* ks, char* buf,
                                  size_t cap) {
    cf_fp_state st;

    if ((ds != NULL) && (ds->fp_text != NULL)) {
        size_t n = strlen(ds->fp_text);
        if ((buf != NULL) && (cap != 0u)) {
            size_t k = (n < cap) ? n : (cap - 1u);
            (void)memcpy(buf, ds->fp_text, k);
            buf[k] = '\0';
        }
        return n;
    }
    cf_fp_begin(&st, (ds != NULL) ? ds->fp_kind : (int)CF_FP_FNV1A);
    fp_walk(ds, ks, &st);
    return cf_fp_text(&st, buf, cap);
}

cf_bool cfi_defset_fingerprint_store(cf_defset* ds, const cf_keyspace* ks,
                                     cf_arena* arena) {
    cf_fp_state st;
    char        text[CFI_FP_TEXT_MAX];

    text[0] = '\0';
    /* SHA-256's stream, given to the program's function instead. */
    st.kind = CF_FP_SHA256;
    st.fnv  = 0u;
    st.fn   = ds->digest_fn;
    st.fn->init(st.fn->ctx);
    fp_update(&st, fp_domain, (sizeof fp_domain) - 1u);
    fp_walk(ds, ks, &st);
    ds->fp_text = cf_arena_dup(arena, text, cf_fp_text(&st, text, sizeof text));
    return (ds->fp_text != NULL) ? CF_TRUE : CF_FALSE;
}
