/*
 * flatten.c - document events to and from the flat key space. C89.
 *
 * This is the bridge, and it deliberately lives outside the
 * serialization layer: that layer may use the leaf types and may not
 * touch a key space. Keeping the bridge here is what makes the
 * boundary in D-27 real rather than aspirational.
 *
 * Every parser feeds this one flattener, so key construction, array
 * counting and location formatting exist in exactly one place. A
 * parser that also built keys would be a parser that drifts from its
 * siblings, which is the repetition this project exists to remove -
 * applied to its own internals.
 */

#include "configforge/cf_flatten.h"
#include "configforge/cf_define.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_encoding.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"

#include <string.h>

/* ------------------------------------------------------------------ *
 * Decoding: events into the key space
 * ------------------------------------------------------------------ */

/* Whether a name of n bytes can be added to the path: the dot before it,
   when there is a path, and the terminator after it. A key that fills
   the buffer but for its terminator is the longest key, and is read. */
static cf_bool fl_fit(cf_flatten* f, size_t len) {
    size_t limit;
    size_t cap;
    char*  grown;

    if (len < f->path_cap) {
        return CF_TRUE;
    }
    limit = cfi_ks_key_limit(f->ks);
    if ((len > limit) || (len >= (cf_flatten_len)-1)) {
        if (f->ks->key_limit != 0u) {
            f->over_key = CF_TRUE; /* the sizing mode's, not the build's */
        }
        return CF_FALSE;
    }
    /* Past the build's buffer, inside the mode's limit: a block twice the
       size, from the arena the key goes to. */
    cap = f->path_cap;
    while (cap <= len) {
        cap = (cap > ((size_t)-1 / 2u)) ? (len + 1u) : (cap * 2u);
    }
    grown = (char*)cf_arena_alloc(f->ks->arena, cap);
    if (grown == NULL) {
        f->failed = CF_TRUE;
        return CF_FALSE;
    }
    (void)memcpy(grown, f->path, f->plen);
    f->path     = grown;
    f->path_cap = cap;
    return CF_TRUE;
}

/* A segment the key space can take: valid, and no longer than the mode's
   limit, which is noted when it is the sizing mode's (D-176). */
static cf_bool fl_name_valid(cf_flatten* f, const char* name, size_t n) {
    size_t limit = cfi_ks_key_limit(f->ks);

    if (cfi_key_valid_n(name, n, limit) != CF_FALSE) {
        return CF_TRUE;
    }
    if ((n > limit) && (f->ks->key_limit != 0u)) {
        f->over_key = CF_TRUE;
    }
    return CF_FALSE;
}

/* D-82: whether this document may still add a key of `keylen` bytes
   holding `textlen` bytes of text. Once refused, every later key is. */
static cf_bool fl_charge(cf_flatten* f, size_t keylen, size_t textlen) {
    size_t cost = keylen + textlen + CF_DECODE_KEY_COST;
    if (f->budget == 0u) {
        return CF_TRUE;
    }
    if (f->over_budget || (cost < keylen) || (cost > (f->budget - f->spent))) {
        f->over_budget = CF_TRUE;
        return CF_FALSE;
    }
    f->spent += cost;
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * Names made into keys (CF_FOLD_NAMES, D-271)
 *
 * What a name was is kept beside the key it became, as a key space of its
 * own: a candidate for each time a key is met, its value the name and its
 * place the name's. Resolved, the names of one key are together, whatever
 * the order they came in.
 * ------------------------------------------------------------------ */

/* What a key has no place for, whatever its case. */
static cf_bool fold_other(unsigned char c) {
    return (cf_is_lower(c) || cf_is_digit(c) ||
            ((c >= (unsigned char)'A') && (c <= (unsigned char)'Z')) ||
            (c == (unsigned char)'-') || (c == (unsigned char)'_') ||
            (c == (unsigned char)'.'))
               ? CF_FALSE
               : CF_TRUE;
}

struct cfi_fold {
    cf_keyspace names;
    char*       key; /* the name as a key: at most the key limit */
    size_t      cap;

    /* The last name with a dot in it, and the key it became: the tables that the
       next one has with it are in `names`. */
    char*  dotted;
    size_t dotted_cap;
    size_t dotted_name; /* the name's length; its key is after it */
    size_t dotted_key;

    /* The name of each open table, and how many of the outer ones are in
       `names`: one is put there by its first value, which has a place. */
    const char** open; /* own_open, or a block for the deeper levels */
    size_t*      openlen;
    const char*  own_open[CF_FLATTEN_MAX_DEPTH];
    size_t       own_openlen[CF_FLATTEN_MAX_DEPTH];
    int          noted;
    cf_bool      failed;
};

cf_bool cfi_flatten_fold(cf_flatten* f, cf_arena* work) {
    struct cfi_fold* o = (struct cfi_fold*)cf_arena_calloc(work, sizeof *o);

    if ((o == NULL) || !cf_ks_init(&o->names, work, 0u)) {
        return CF_FALSE;
    }
    cfi_ks_limits(&o->names, cfi_ks_key_limit(f->ks), 0u);
    o->open    = o->own_open;
    o->openlen = o->own_openlen;
    if (f->ks->document_depth > (size_t)CF_FLATTEN_MAX_DEPTH) {
        o->open =
            (const char**)cf_arena_alloc(work, f->ks->document_depth * sizeof *o->open);
        o->openlen =
            (size_t*)cf_arena_alloc(work, f->ks->document_depth * sizeof *o->openlen);
        if ((o->open == NULL) || (o->openlen == NULL)) {
            return CF_FALSE;
        }
    }
    f->fold = o;
    return CF_TRUE;
}

/* `name` as a key, in the fold's own room. One that is too long for any key is
   left as it is, to be refused as such. */
static void fold_name(cf_flatten* f, const char** name, size_t* n) {
    struct cfi_fold* o = f->fold;
    const char*      p = *name;
    size_t           k = 0u;
    size_t           i;

    /* YAML's "<<" is no name but a merge, which is refused, folded or not. */
    if ((*n > cfi_ks_key_limit(f->ks)) || ((*n == 2u) && (memcmp(p, "<<", 2u) == 0))) {
        return;
    }
    if (*n > o->cap) {
        o->key = (char*)cf_arena_alloc(o->names.arena, *n * 2u);
        o->cap = (o->key != NULL) ? (*n * 2u) : 0u;
        if (o->key == NULL) {
            o->failed = CF_TRUE;
            return;
        }
    }
    for (i = 0u; i < *n; ++i) {
        const unsigned char c = (unsigned char)p[i];

        if ((c >= (unsigned char)'A') && (c <= (unsigned char)'Z')) {
            o->key[k] = (char)(unsigned char)(c | 0x20u);
            ++k;
        } else if (cf_is_lower(c) || cf_is_digit(c) || (p[i] == '-') || (p[i] == '_') ||
                   (p[i] == '.')) {
            o->key[k] = p[i];
            ++k;
        } else if ((i == 0u) || !fold_other((unsigned char)p[i - 1u])) {
            o->key[k] = '_';
            ++k;
        } else {
            /* One of a run, whose first is there. */
        }
    }
    *name = o->key;
    *n    = k;
}

/* Whether the table f->path[0, kend), of the name name[0, nend), is one that the
   last dotted name was in too, which is noted. */
static cf_bool fold_known(const cf_flatten* f, size_t kend, const char* name,
                          size_t nend) {
    const struct cfi_fold* o = f->fold;

    return ((nend < o->dotted_name) && (kend < o->dotted_key) &&
            (o->dotted[nend] == '.') && (o->dotted[o->dotted_name + kend] == '.') &&
            (memcmp(o->dotted, name, nend) == 0) &&
            (memcmp(&o->dotted[o->dotted_name], f->path, kend) == 0))
               ? CF_TRUE
               : CF_FALSE;
}

static cf_bool fold_keep(cf_flatten* f, size_t plen, const char* name, size_t n) {
    struct cfi_fold* o = f->fold;

    if ((plen + n) > o->dotted_cap) {
        o->dotted_name = 0u;
        o->dotted      = (char*)cf_arena_alloc(o->names.arena, (plen + n) * 2u);
        o->dotted_cap  = (o->dotted != NULL) ? ((plen + n) * 2u) : 0u;
        if (o->dotted == NULL) {
            o->failed = CF_TRUE;
            return CF_FALSE;
        }
    }
    (void)memcpy(o->dotted, name, n);
    (void)memcpy(&o->dotted[n], f->path, plen);
    o->dotted_name = n;
    o->dotted_key  = plen;
    return CF_TRUE;
}

/* Note that the key f->path[0, plen) was `name`. Each has as many dots, and a
   dot is a table: "A.b" is a table too, and its name is "A". */
static cf_bool fold_note(cf_flatten* f, size_t plen, const char* name, size_t n,
                         const char* at) {
    struct cfi_fold* o      = f->fold;
    size_t           kend   = plen;
    size_t           nend   = n;
    cf_bool          more   = CF_TRUE;
    cf_bool          dotted = CF_FALSE;

    while (more != CF_FALSE) {
        size_t   k = kend;
        size_t   m = nend;
        cf_value was;

        while ((k > 0u) && (f->path[k - 1u] != '.')) {
            --k;
        }
        while ((m > 0u) && (name[m - 1u] != '.')) {
            --m;
        }
        cf_value_text(&was, &name[m], nend - m);
        if (!fl_charge(f, kend, nend - m)) {
            return CF_FALSE;
        }
        if (!cf_ks_add(&o->names, f->path, kend, 0, &was, at)) {
            o->failed = CF_TRUE;
            return CF_FALSE;
        }
        more   = ((m > 0u) && (k > 0u)) ? CF_TRUE : CF_FALSE;
        kend   = (k > 0u) ? (k - 1u) : 0u;
        nend   = (m > 0u) ? (m - 1u) : 0u;
        dotted = ((dotted != CF_FALSE) || (more != CF_FALSE)) ? CF_TRUE : CF_FALSE;
        if ((more != CF_FALSE) && fold_known(f, kend, name, nend)) {
            more = CF_FALSE;
        }
    }
    return ((dotted == CF_FALSE) || fold_keep(f, plen, name, n)) ? CF_TRUE : CF_FALSE;
}

/* The table that was opened last is called `name`; NULL for an element. */
static cf_bool fold_open(cf_flatten* f, const char* name, size_t n) {
    struct cfi_fold* o = f->fold;

    o->open[f->depth]    = NULL;
    o->openlen[f->depth] = n;
    if ((name != NULL) && ((f->depth == 0) || !f->frames[f->depth - 1].is_array)) {
        o->open[f->depth] = cf_arena_dup(o->names.arena, name, n);
        if (o->open[f->depth] == NULL) {
            o->failed = CF_TRUE;
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The tables that are open and not noted yet are, `at` a value in them. */
static cf_bool fold_tables(cf_flatten* f, size_t plen, const char* at) {
    struct cfi_fold* o = f->fold;

    while (o->noted <= f->depth) {
        const int    d   = o->noted;
        const size_t end = (d < f->depth) ? (size_t)f->frames[d + 1].saved_len : plen;

        ++o->noted;
        if ((d >= 0) && (o->open[d] != NULL) &&
            !fold_note(f, end, o->open[d], o->openlen[d], at)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The innermost table ends: one with no value in it is noted now. */
static cf_bool fold_close(cf_flatten* f) {
    const cf_bool ok = fold_tables(f, f->plen, NULL);

    if (f->fold->noted > f->depth) {
        f->fold->noted = f->depth;
    }
    return ok;
}

cf_bool cfi_flatten_folded(cf_flatten* f, const char* path, cf_error* err) {
    struct cfi_fold* o = f->fold;
    size_t           i;

    if (o == NULL) {
        return CF_TRUE;
    }
    if (o->failed || !cf_ks_resolve(&o->names)) {
        return cf_error_set(err, CF_E_MEMORY, NULL, path,
                            "'%s': no room for the names in it", path);
    }
    for (i = 0u; i < cf_ks_count(&o->names); ++i) {
        const cf_entry*     e = cf_ks_at(&o->names, i);
        const cf_candidate* a = e->chain; /* the last one first */
        const cf_candidate* b = (a != NULL) ? a->next : NULL;

        while ((b != NULL) && (b->value.u.t.n == a->value.u.t.n) &&
               (memcmp(b->value.u.t.p, a->value.u.t.p, a->value.u.t.n) == 0)) {
            b = b->next;
        }
        if (b != NULL) {
            const char* const at = (b->at != NULL) ? b->at : path;

            (void)cf_error_set(err, CF_E_KEY, e->key, at,
                               "%s: '%S' is the key '%s', and so is '%S' at %s", at,
                               b->value.u.t.p, b->value.u.t.n, e->key, a->value.u.t.p,
                               a->value.u.t.n, (a->at != NULL) ? a->at : path);
            cf_error_place(err, CF_REASON_KEY, 0u, 0u);
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

static cf_bool fl_room(cf_flatten* f, size_t n) {
    return fl_fit(f, f->plen + ((f->plen > 0u) ? 1u : 0u) + n);
}

static cf_bool fl_deepen(cf_flatten* f, size_t most) {
    cf_flatten_frame* const room = (cf_flatten_frame*)cf_arena_alloc(
        (f->work != NULL) ? f->work : f->ks->arena, most * sizeof *room);

    if (room == NULL) {
        return CF_FALSE;
    }
    (void)memcpy(room, f->stack, sizeof f->stack);
    f->frames = room;
    return CF_TRUE;
}

static cf_bool fl_can_push(cf_flatten* f) {
    const size_t cap  = f->ks->document_depth;
    const size_t next = (f->depth < 0) ? 0u : ((size_t)f->depth + 1u);

    if ((cap != 0u) && (next >= cap)) {
        f->over_depth = CF_TRUE;
        f->overflow   = CF_TRUE;
        return CF_FALSE;
    }
    if (next >= (sizeof f->stack / sizeof f->frames[0])) {
        /* Past the build's levels: where the builder asks for more, the frames
           move to a block of that many. */
        if ((cap <= (size_t)CF_FLATTEN_MAX_DEPTH) ||
            ((f->frames == f->stack) && !fl_deepen(f, cap))) {
            f->overflow = CF_TRUE;
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

static cf_bool fl_push(cf_flatten* f, const char* name, size_t n, cf_bool is_array) {
    cf_flatten_frame* fr;

    if (!fl_can_push(f)) {
        return CF_FALSE;
    }
    if ((name != NULL) && (f->fold != NULL)) {
        fold_name(f, &name, &n);
    }
    if (name != NULL) {
        /* Segment validity is checked here rather than at cf_ks_add so
           that the parser can turn a refusal into a message with a
           line and column in it. */
        if (!fl_name_valid(f, name, n)) {
            return CF_FALSE;
        }
        if (!fl_room(f, n)) {
            f->overflow = CF_TRUE;
            return CF_FALSE;
        }
    }

    fr            = &f->frames[++f->depth];
    fr->saved_len = (cf_flatten_len)f->plen;
    fr->is_array  = (cf_u8)(is_array ? 1 : 0);
    fr->index     = 0;

    if (name != NULL) {
        if (f->plen > 0u) {
            f->path[f->plen++] = '.';
        }
        (void)memcpy(f->path + f->plen, name, n);
        f->plen += n;
    }
    return CF_TRUE;
}

/* Inside an array the position is the name, so the flattener supplies
   it. Every parser would otherwise have to, and they would disagree
   about whether the first element is 0 or 1. */
static cf_bool fl_enter_member(cf_flatten* f, const char* name, size_t n,
                               size_t* saved) {
    *saved = f->plen;

    if ((f->depth >= 0) && f->frames[f->depth].is_array) {
        char   idx[CF_I64_DIGITS];
        size_t k;
        if (f->frames[f->depth].index == 0xFFFFFFFFu) {
            f->overflow = CF_TRUE;
            return CF_FALSE;
        }
        k = cf_u64_to_text((cf_u64)f->frames[f->depth].index, idx, sizeof idx);
        ++f->frames[f->depth].index;
        if (!fl_room(f, k)) {
            f->overflow = CF_TRUE;
            return CF_FALSE;
        }
        if (f->plen > 0u) {
            f->path[f->plen++] = '.';
        }
        (void)memcpy(f->path + f->plen, idx, k);
        f->plen += k;
        return CF_TRUE;
    }
    if (name == NULL) {
        return CF_FALSE;
    }
    if (f->fold != NULL) {
        fold_name(f, &name, &n);
    }
    if (!fl_name_valid(f, name, n)) {
        return CF_FALSE;
    }
    if (!fl_room(f, n)) {
        f->overflow = CF_TRUE;
        return CF_FALSE;
    }
    if (f->plen > 0u) {
        f->path[f->plen++] = '.';
    }
    (void)memcpy(f->path + f->plen, name, n);
    f->plen += n;
    return CF_TRUE;
}

static cf_bool fl_begin_table(void* ctx, const char* name, size_t n) {
    cf_flatten* f = (cf_flatten*)ctx;
    size_t      saved;

    if (f->depth >= 0) {
        if (!fl_enter_member(f, name, n, &saved)) {
            return CF_FALSE;
        }
        {
            cf_flatten_frame* fr;
            if (!fl_can_push(f)) {
                return CF_FALSE;
            }
            fr            = &f->frames[++f->depth];
            fr->saved_len = (cf_flatten_len)saved;
            fr->is_array  = 0;
            fr->index     = 0;
            return (f->fold != NULL) ? fold_open(f, name, n) : CF_TRUE;
        }
    }
    return fl_push(f, name, n, CF_FALSE) &&
           ((f->fold == NULL) || fold_open(f, name, n));
}

static cf_bool fl_begin_array(void* ctx, const char* name, size_t n) {
    cf_flatten*       f = (cf_flatten*)ctx;
    size_t            saved;
    cf_flatten_frame* fr;

    if (f->depth < 0) {
        return CF_FALSE; /* a document is never an array */
    }
    if (!fl_enter_member(f, name, n, &saved)) {
        return CF_FALSE;
    }
    if (!fl_can_push(f)) {
        return CF_FALSE;
    }
    fr            = &f->frames[++f->depth];
    fr->saved_len = (cf_flatten_len)saved;
    fr->is_array  = 1;
    fr->index     = 0;
    return (f->fold != NULL) ? fold_open(f, name, n) : CF_TRUE;
}

/* A declared list's text, split at its separator into the elements and
   the count every array is: what fl_begin_array, fl_scalar and fl_end
   write for one, and what the environment's reader writes for the same
   text (entry.c). An empty value is an empty list, as it is there. */
static cf_bool fl_split(cf_flatten* f, const cf_def* d, const cf_value* v,
                        const char* at_text, cf_bool yaml_writeback) {
    size_t      base = f->plen;
    size_t      i;
    size_t      start = 0;
    cf_u64      count = 0;
    const char* p     = v->u.t.p;
    size_t      n     = v->u.t.n;
    cf_value    total;

    for (i = 0; (n != 0u) && (i <= n); ++i) {
        size_t  klen;
        cf_bool added;
        if ((i != n) && (p[i] != d->list_separator)) {
            continue;
        }
        klen = cf_fmt(NULL, 0, ".%U", count);
        if (!fl_fit(f, base + klen)) {
            f->overflow = CF_TRUE;
            f->plen     = base;
            return CF_FALSE;
        }
        (void)cf_fmt(f->path + base, f->path_cap - base, ".%U", count);
        if (!fl_charge(f, base + klen, i - start)) {
            f->plen = base;
            return CF_FALSE;
        }
        /* A text element cut out of a YAML scalar is not itself a YAML
           plain token. In particular, "null" and "true" stay strings. */
        if (yaml_writeback && (d->type == CF_TYPE_TEXT)) {
            cf_value part;

            cf_value_text(&part, &p[start], i - start);
            added = cf_ks_add_authored(f->ks, f->path, base + klen, f->rank, &part,
                                       at_text);
        } else {
            added = cf_ks_add_text(f->ks, f->path, base + klen, f->rank, &p[start],
                                   i - start, at_text);
        }
        if (!added) {
            f->failed = CF_TRUE;
            f->plen   = base;
            return CF_FALSE;
        }
        ++count;
        start = i + 1u;
    }
    if (!fl_fit(f, base + 6u)) {
        f->overflow = CF_TRUE;
        f->plen     = base;
        return CF_FALSE;
    }
    (void)memcpy(f->path + base, ".count", 7);
    cf_value_int(&total, (cf_i64)count);
    if (!fl_charge(f, base + 6u, 0)) {
        f->path[base] = '\0';
        f->plen       = base;
        return CF_FALSE;
    }
    if (!(yaml_writeback
              ? cfi_ks_add_array_count(f->ks, f->path, base + 6u, f->rank, &total)
              : cf_ks_add(f->ks, f->path, base + 6u, f->rank, &total, NULL))) {
        f->failed = CF_TRUE;
    }
    f->path[base] = '\0';
    f->plen       = base;
    return f->failed ? CF_FALSE : CF_TRUE;
}

static cf_bool fl_scalar_with(cf_flatten* f, const char* name, size_t n,
                              const cf_value* v, cf_bool textual, const cf_loc* at,
                              cf_bool yaml_writeback) {
    size_t      saved;
    char        where[CF_KEY_MAX];
    const char* at_text = NULL;
    cf_bool     ok;

    if (f->depth < 0) {
        return CF_FALSE;
    }
    /* An extension of the syntax (D-228): `$include` and `$import` with a
       text value are the hook's, before the member's key is built; with no
       hook, or any other member, nothing here changes. */
    if ((f->hook != NULL) && (name != NULL) && (v->type == CF_TYPE_TEXT) &&
        (((n == 8u) && ((f->hook->kinds & CF_HOOK_INCLUDE) != 0u) &&
          (memcmp(name, "$include", 8) == 0)) ||
         ((n == 7u) && ((f->hook->kinds & CF_HOOK_IMPORT) != 0u) &&
          (memcmp(name, "$import", 7) == 0))) &&
        !f->frames[f->depth].is_array) {
        return f->hook->member(f->hook->ctx, f, name, n, v, at);
    }
    if (!fl_enter_member(f, name, n, &saved)) {
        return CF_FALSE;
    }
    if ((f->ks->text_limit != 0u) && (v->type == CF_TYPE_TEXT) &&
        (v->u.t.n > f->ks->text_limit)) {
        f->over_text = CF_TRUE;
        f->plen      = saved;
        return CF_FALSE;
    }
    if ((at != NULL) &&
        ((at->file != NULL) || ((f->doc != NULL) && (at->line != 0u)))) {
        cf_loc here = *at;

        if (here.file == NULL) {
            here.file = f->doc;
        }
        (void)cf_loc_text(&here, where, sizeof where);
        at_text = where;
    }
    if ((f->fold != NULL) &&
        (!fold_tables(f, saved, at_text) ||
         (!f->frames[f->depth].is_array && !fold_note(f, f->plen, name, n, at_text)))) {
        f->plen = saved;
        return CF_FALSE;
    }
    if ((f->lists != NULL) && textual && (v->type == CF_TYPE_TEXT) &&
        !f->frames[f->depth].is_array) {
        const cf_def* d = cf_defset_find(f->lists, f->path, f->plen);
        if ((d != NULL) && (d->list_mode != CF_LIST_NONE) && (d->list_separator != 0) &&
            (cfi_member_key(d->key) ||
             (cf_key_cmp(d->key, strlen(d->key), f->path, f->plen) == 0))) {
            ok      = fl_split(f, d, v, at_text, yaml_writeback);
            f->plen = saved;
            return ok;
        }
    }
    if (!fl_charge(f, f->plen, (textual || (v->type == CF_TYPE_TEXT)) ? v->u.t.n : 0)) {
        f->plen = saved;
        return CF_FALSE;
    }
    if (textual != CF_FALSE) {
        ok = cf_ks_add_text(f->ks, f->path, f->plen, f->rank, v->u.t.p, v->u.t.n,
                            at_text);
    } else if (f->lit != NULL) { /* fl_number's, for this call only (D-241) */
        ok = cfi_ks_add_number(f->ks, f->path, f->plen, f->rank, v, f->lit, f->litlen,
                               at_text);
    } else {
        /* Typed, and still written by somebody: a JSON string can
           carry ${ as easily as an environment variable can. */
        ok = cf_ks_add_authored(f->ks, f->path, f->plen, f->rank, v, at_text);
    }
    f->plen = saved;
    if (!ok) {
        f->failed = CF_TRUE;
    }
    return ok;
}

static cf_bool fl_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* at) {
    return fl_scalar_with((cf_flatten*)ctx, name, n, v, textual, at, CF_FALSE);
}

static cf_bool fl_number(void* ctx, const char* name, size_t n, const cf_value* v,
                         const char* text, size_t len, const cf_loc* at) {
    cf_flatten* f = (cf_flatten*)ctx;
    cf_bool     ok;

    f->lit    = text;
    f->litlen = len;
    ok        = fl_scalar(ctx, name, n, v, CF_FALSE, at);
    f->lit    = NULL;
    f->litlen = 0;
    return ok;
}

static cf_bool fl_end(void* ctx) {
    cf_flatten*             f = (cf_flatten*)ctx;
    const cf_flatten_frame* fr;

    if (f->depth < 0) {
        return CF_FALSE;
    }
    fr = &f->frames[f->depth];
    if ((f->fold != NULL) && !fold_close(f)) {
        return CF_FALSE;
    }

    /* An array's length is a property of the whole array, so it is
       recorded as a key of its own. Without it a high-precedence
       source that shortens an array would leave the extra elements of
       a lower one behind as ghosts - the documented defect this model
       inherits from .NET, and the reason the resolver truncates. */
    if (fr->is_array) {
        cf_value count;
        size_t   plen = f->plen;

        if (fl_fit(f, plen + 6u) != CF_FALSE) {
            (void)memcpy(f->path + plen, ".count",
                         7); /* with its terminator: room was checked */
            cf_value_int(&count, (cf_i64)fr->index);
            if (!fl_charge(f, plen + 6u, 0)) {
                f->path[plen] = '\0';
                return CF_FALSE;
            }
            if (!cfi_ks_add_array_count(f->ks, f->path, plen + 6u, f->rank, &count)) {
                f->failed = CF_TRUE;
            }
            f->path[plen] = '\0';
        } else {
            /* Its elements fit and its length does not. Read without
               it, the array would be one no source could shorten. */
            f->overflow = CF_TRUE;
        }
    }
    f->plen = fr->saved_len;
    --f->depth;
    return CF_TRUE;
}

static char* fl_reserve_text(void* ctx, size_t n) {
    cf_flatten* f = (cf_flatten*)ctx;
    if ((f->ks->text_limit != 0u) && (n > (f->ks->text_limit + 1u))) {
        f->over_text = CF_TRUE; /* the sizing cap, and the terminator */
        return NULL;
    }
    if (n > f->text_cap) {
        size_t cap = (f->text_cap == 0u) ? 256 : f->text_cap;
        char*  text;
        while (cap < n) {
            if (cap > ((size_t)-1 / 2u)) {
                cap = n;
                break;
            }
            cap *= 2u;
        }
        text = (char*)cf_arena_alloc(f->ks->arena, cap);
        if (text == NULL) {
            return NULL;
        }
        f->text     = text;
        f->text_cap = cap;
    }
    return f->text;
}

/* The reader's bookkeeping, from the arena the keys go to: a fixed arena
   bounds it with everything else, and it is released with them. A stream's
   window and what it gathers are the document's bytes: they go to `work`,
   which is wiped as soon as the document is read. */
static void* fl_reserve_work(void* ctx, size_t n) {
    const cf_flatten* f = (const cf_flatten*)ctx;

    return cf_arena_alloc((f->work != NULL) ? f->work : f->ks->arena, n);
}

cf_bool cf_flatten_init(cf_flatten* f, cf_keyspace* ks, int rank) {
    if ((f == NULL) || (ks == NULL)) {
        return CF_FALSE;
    }
    (void)memset(f, 0, sizeof *f);
    f->ks       = ks;
    f->rank     = rank;
    f->depth    = -1;
    f->path     = f->path_buf;
    f->path_cap = sizeof f->path_buf;
    f->frames   = f->stack;

    f->sink.size         = sizeof(cf_doc_sink);
    f->sink.begin_table  = fl_begin_table;
    f->sink.begin_array  = fl_begin_array;
    f->sink.scalar       = fl_scalar;
    f->sink.end          = fl_end;
    f->sink.ctx          = f;
    f->sink.reserve_text = fl_reserve_text;
    f->sink.reserve_work = fl_reserve_work;
    f->sink.key_limit    = ks->key_limit;
    f->sink.number       = fl_number;
    f->sink.numbers      = ks->numbers;
    /* The readers take room for more levels than the build's where the builder
       asks (D-331). The number itself is held here, as the frames are pushed, so
       that it is refused in the same words whatever it is: a reader gets two more,
       which covers XML's leaf element. */
    f->sink.max_depth = 0u;
    if (ks->document_depth > (size_t)CF_MAX_DEPTH) {
        f->sink.max_depth = (ks->document_depth < ((size_t)CF_DEPTH_CEILING - 2u))
                                ? (ks->document_depth + 2u)
                                : (size_t)CF_DEPTH_CEILING;
    }
    return CF_TRUE;
}

const cf_doc_sink* cf_flatten_sink(cf_flatten* f) {
    return (f != NULL) ? &f->sink : NULL;
}

cf_bool cfi_flatten_under(cf_flatten* f, const char* key) {
    const size_t n = strlen(key);

    if (fl_fit(f, n) == CF_FALSE) {
        return CF_FALSE;
    }
    (void)memcpy(f->path, key, n);
    f->plen = n;
    return CF_TRUE;
}

/* Where the reader's events go: the part's sink, when one is read. */
static const cf_doc_sink* fl_first(cf_flatten* f) {
#if CF_WITH_INCLUDE
    if (f->part != NULL) {
        return &f->part->sink;
    }
#endif
    return cf_flatten_sink(f);
}

/* The reader's answer, unless the part made it. */
static cf_bool fl_last(const cf_flatten* f, cf_bool ok, const char* path,
                       cf_error* err) {
#if CF_WITH_INCLUDE
    if (f->part != NULL) {
        return cfi_part_verdict(f->part, ok, path, err);
    }
#else
    (void)f;
    (void)path;
    (void)err;
#endif
    return ok;
}

void cf_flatten_lists(cf_flatten* f, const struct cf_defset* ds) {
    if (f != NULL) {
        f->lists = ds;
    }
}

size_t cf_decode_budget(size_t n) {
    if (n > (((size_t)-1 - CF_DECODE_FLOOR) / CF_DECODE_FACTOR)) {
        return (size_t)-1;
    }
    return (n * CF_DECODE_FACTOR) + CF_DECODE_FLOOR;
}

void cf_flatten_budget(cf_flatten* f, size_t bytes) {
    if (f != NULL) {
        f->budget = bytes;
        f->spent  = 0;
    }
}

static const char fl_over_budget[] =
    "'%s' makes more than %U bytes of keys and values from %U bytes of its "
    "own: a document may make %u times its size and 1 MiB more";

#if CF_WITH_TOML
struct cfi_toml_observer {
    cf_keyspace* ks;
    size_t       first;
    size_t       end;
    cf_bool      marked;
    cf_bool      contiguous;
    size_t       offset;
    size_t       begin;
    cf_bool      active;
    cf_bool      located;
    cf_arena*    scratch;
#if CF_WITH_COMPOSE
    const cf_doc_sink* next;
    size_t             depth;
    size_t             count_depth;
    size_t             count_offset;
    cf_bool            count_armed;
#endif
};

#if CF_WITH_COMPOSE
static cf_bool order_table(void* ctx, const char* name, size_t n) {
    cfi_toml_observer* o  = (cfi_toml_observer*)ctx;
    cf_bool            ok = o->next->begin_table(o->next->ctx, name, n);

    if (ok == CF_TRUE) {
        ++o->depth;
    }
    return ok;
}

static cf_bool order_array(void* ctx, const char* name, size_t n) {
    cfi_toml_observer* o  = (cfi_toml_observer*)ctx;
    cf_bool            ok = o->next->begin_array(o->next->ctx, name, n);

    if (ok == CF_TRUE) {
        ++o->depth;
    }
    return ok;
}

static cf_bool order_position(cfi_toml_observer* o, size_t offset, cf_bool located,
                              const size_t* count, cf_bool ok) {
    if (located == CF_TRUE) {
        o->active = CF_TRUE;
        o->offset = offset;
    }
    o->located     = located;
    o->count_armed = CF_FALSE;
    if (count != NULL) {
        o->count_armed  = CF_TRUE;
        o->count_depth  = o->depth;
        o->count_offset = *count;
    }
    return ok;
}
#endif

static cf_bool order_record(cfi_toml_observer* o, size_t begin, size_t offset) {
    cf_bool ok = CF_TRUE;

    if ((o->active == CF_TRUE) && (begin != o->ks->ncand)) {
        if (o->located == CF_TRUE) {
            if (o->marked == CF_FALSE) {
                o->first      = begin;
                o->contiguous = CF_TRUE;
                o->marked     = CF_TRUE;
            } else if (o->end != begin) {
                o->contiguous = CF_FALSE;
            } else {
                /* The preceding output ends where this event starts. */
            }
            cfi_ks_mark_order(o->ks, begin, offset);
            o->end = o->ks->ncand;
        } else {
            ok = CF_FALSE;
        }
    }
    return ok;
}

/* Without arbitrary filter output, one input event is one completed
   candidate band. A closing count uses its last array-append location. */
static cf_bool order_direct(cfi_toml_observer* o, size_t offset, cf_bool located,
                            const size_t* count, cf_bool ok) {
    cf_bool result = ok;

    if (located == CF_TRUE) {
        o->begin   = o->ks->ncand;
        o->offset  = (count != NULL) ? *count : offset;
        o->active  = CF_TRUE;
        o->located = CF_TRUE;
    } else if (o->located == CF_TRUE) {
        if (ok == CF_TRUE) {
            result = order_record(o, o->begin, o->offset);
        }
        o->located = CF_FALSE;
    } else {
        /* An event without a preceding location emitted no tracked band. */
    }
    return result;
}

#if CF_WITH_COMPOSE
static cf_bool order_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                            cf_bool textual, const cf_loc* at) {
    cfi_toml_observer* o     = (cfi_toml_observer*)ctx;
    size_t             begin = o->ks->ncand;
    cf_bool            ok    = o->next->scalar(o->next->ctx, name, n, v, textual, at);
    if (ok == CF_TRUE) {
        ok = order_record(o, begin, o->offset);
    }
    return ok;
}

static cf_bool order_number(void* ctx, const char* name, size_t n, const cf_value* v,
                            const char* text, size_t len, const cf_loc* at) {
    cfi_toml_observer* o     = (cfi_toml_observer*)ctx;
    const size_t       begin = o->ks->ncand;

    if (cf_sink_number(o->next, name, n, v, text, len, at) == CF_FALSE) {
        return CF_FALSE;
    }
    return order_record(o, begin, o->offset);
}

static cf_bool order_end(void* ctx) {
    cfi_toml_observer* o      = (cfi_toml_observer*)ctx;
    size_t             begin  = o->ks->ncand;
    size_t             offset = o->offset;
    cf_bool            ok     = o->next->end(o->next->ctx);

    if (ok == CF_TRUE) {
        /* The flatten sink itself adds only the array count on end.
           Filter-generated scalars go through order_scalar instead.
           A nested close emitted by the filter has a different depth. */
        if ((o->count_armed == CF_TRUE) && (o->count_depth == o->depth)) {
            offset         = o->count_offset;
            o->count_armed = CF_FALSE;
        }
        if (o->depth != 0u) {
            --o->depth;
        }
        ok = order_record(o, begin, offset);
    }
    return ok;
}

static char* order_text(void* ctx, size_t n) {
    const cf_doc_sink* up = ((cfi_toml_observer*)ctx)->next;
    return up->reserve_text(up->ctx, n);
}

static void* order_work(void* ctx, size_t n) {
    const cf_doc_sink* up = ((cfi_toml_observer*)ctx)->next;
    return up->reserve_work(up->ctx, n);
}

#endif

static cf_bool order_decode_toml(cfi_toml_observer* o, const cf_blob* blob,
                                 const cf_doc_sink* sink, cf_error* err,
                                 cfi_toml_position_fn position) {
    cf_bool ok;

    if (o->scratch != NULL) {
        ok = cfi_toml_decode_include(blob, sink, err, position, o, o->scratch);
    } else {
        ok = cfi_toml_decode_ordered(blob, sink, err, position, o);
    }
    return ok;
}

#if CF_WITH_COMPOSE
/* A composition accepts many leaf decoders; only its dispatch needs
   an erased context. The TOML position observer is typed end to end. */
static cf_bool order_decode_leaf(void* ctx, const cf_codec* codec, const cf_blob* blob,
                                 const cf_doc_sink* sink, cf_error* err) {
    (void)codec;
    return order_decode_toml((cfi_toml_observer*)ctx, blob, sink, err, order_position);
}
#endif

/* Only potentially reordered documents need these two stack records. In particular,
   ordinary includes may call the reader hundreds of times on one stack. */
static cf_bool flatten_ordered(cf_keyspace* ks, const cf_codec* codec,
                               const cf_blob* blob, const cf_doc_sink* sink,
                               cf_error* err, cf_arena* scratch) {
    cfi_toml_observer o;
    cf_bool           ok;

    (void)memset(&o, 0, sizeof o);
    o.ks      = ks;
    o.scratch = scratch;
#if CF_WITH_COMPOSE
    if (codec != cf_codec_by_name("toml")) {
        cf_doc_sink proxy = *sink;

        o.next             = sink;
        proxy.ctx          = &o;
        proxy.begin_table  = order_table;
        proxy.begin_array  = order_array;
        proxy.scalar       = order_scalar;
        proxy.number       = order_number;
        proxy.end          = order_end;
        proxy.reserve_text = order_text;
        proxy.reserve_work = order_work;
        ok = cfi_compose_decode_leaf(codec, blob, &proxy, err, order_decode_leaf, &o);
    } else
#else
    (void)codec;
#endif
    {
        ok = order_decode_toml(&o, blob, sink, err, order_direct);
    }
    if (o.marked == CF_TRUE) {
        const cf_bool commit =
            ((ok == CF_TRUE) && (o.contiguous == CF_TRUE)) ? CF_TRUE : CF_FALSE;
        const cf_bool ordered = cfi_ks_finish_order(ks, o.first, o.end, commit);

        if ((ok == CF_TRUE) && ((ordered == CF_FALSE) || (commit == CF_FALSE))) {
            ok = cf_error_set(err, CF_E_MEMORY, NULL, blob->name,
                              "no room to preserve document assignment order");
        }
    }
    return ok;
}

typedef enum fl_toml_route {
    FL_TOML_ORDINARY,
    FL_TOML_INCLUDE,
    FL_TOML_ORDERED,
    FL_TOML_COMPOSED
} fl_toml_route;

static fl_toml_route flatten_toml_route(const cf_codec* codec, const cf_blob* blob,
                                        const cf_arena* scratch) {
    fl_toml_route   route = FL_TOML_ORDINARY;
    const cf_codec* toml  = cf_codec_by_name("toml");

    if (codec != NULL) {
        if (codec == toml) {
            if (cfi_toml_has_tables(blob->p, blob->n) == CF_TRUE) {
                route = FL_TOML_ORDERED;
            } else if (scratch != NULL) {
                route = FL_TOML_INCLUDE;
            } else {
                /* An ordinary TOML read uses the public codec path. */
            }
        }
#if CF_WITH_COMPOSE
        else if (cfi_compose_leaf_codec(codec) == toml) {
            /* A repair may introduce array headers that the original lacks. */
            route = FL_TOML_COMPOSED;
        } else {
            /* Other codecs are unchanged. */
        }
#endif
    }
    return route;
}
#endif

/* The flattener's own sink copies by length, and may be given a document's own bytes.
   It is said here and not in cf_flatten_init: a program may copy that sink and put a
   scalar of its own in, which looks for a NUL. */
static const cf_doc_sink* fl_lent(const cf_doc_sink* sink, cf_doc_sink* own) {
    if ((sink == NULL) || (sink->scalar != fl_scalar) || (sink->number != fl_number)) {
        return sink;
    }
    *own = *sink;
    own->numbers |= CF_SINK_TEXT_LENT;
    return own;
}

cf_bool cfi_flatten_read(cf_keyspace* ks, const cf_codec* codec, const cf_blob* blob,
                         const cf_doc_sink* given, cf_error* err, cf_arena* scratch) {
    cf_doc_sink        own;
    const cf_doc_sink* sink = fl_lent(given, &own);
#if CF_WITH_TOML
    fl_toml_route route = flatten_toml_route(codec, blob, scratch);
    cf_bool       ok    = CF_FALSE;

    if (route == FL_TOML_ORDINARY) {
        ok = cf_codec_decode(codec, blob, sink, err);
    } else {
        cf_bool check_text = CF_TRUE;

        if (route == FL_TOML_COMPOSED) {
            check_text =
                ((codec->caps & (CF_CODEC_BINARY | CF_CODEC_SELF_ENCODED)) == 0u)
                    ? CF_TRUE
                    : CF_FALSE;
        }
        if ((check_text == CF_FALSE) ||
            (cf_encoding_check(blob->name, blob->p, blob->n, err) == CF_TRUE)) {
            if (route == FL_TOML_INCLUDE) {
                ok = cfi_toml_decode_include(blob, sink, err, NULL, NULL, scratch);
            } else {
                ok = flatten_ordered(ks, codec, blob, sink, err, scratch);
            }
        }
    }
    return ok;
#else
    (void)ks;
    (void)scratch;
    return cf_codec_decode(codec, blob, sink, err);
#endif
}

/* The reader for one document. A file to be written back is read by the
   binary formats' own strict readers, which refuse what their writers
   cannot keep. */
static cf_bool flatten_decode_as(cf_flatten* f, const cf_codec* codec,
                                 const cf_blob* blob, const cf_doc_sink* sink,
                                 cf_bool writeback, cf_error* err) {
#if CF_WITH_WRITEBACK
    if (writeback && (codec != NULL)) {
#if CF_WITH_CBOR
        if (codec == cf_codec_by_name("cbor")) {
            return cfi_cbor_decode_writeback(blob, sink, err);
        }
#endif
#if CF_WITH_MSGPACK
        if (codec == cf_codec_by_name("msgpack")) {
            return cfi_msgpack_decode_writeback(blob, sink, err);
        }
#endif
#if CF_WITH_BSON
        if (codec == cf_codec_by_name("bson")) {
            return cfi_bson_decode_writeback(blob, sink, err);
        }
#endif
#if CF_WITH_UBJSON
        if (codec == cf_codec_by_name("ubjson")) {
            return cfi_ubjson_decode_writeback(blob, sink, err);
        }
#endif
#if CF_WITH_SMILE
        if (codec == cf_codec_by_name("smile")) {
            return cfi_smile_decode_writeback(blob, sink, err);
        }
#endif
    }
#else
    (void)writeback;
#endif
    return cfi_flatten_read(f->ks, codec, blob, sink, err, NULL);
}

/* What a read of `n` bytes says: the reader's `ok` and `err`, unless a bound of
   this flattener stopped it, which the reader can only take for a key it could
   not add. */
static cf_bool flatten_verdict(const cf_flatten* f, cf_bool ok, size_t n,
                               cf_bool tighter, const char* path, cf_error* err) {
    if (f->over_depth != CF_FALSE) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, path,
                           "'%s': nesting exceeds the document depth limit of %U", path,
                           (cf_u64)f->ks->document_depth);
        cf_error_place(err, CF_REASON_BUDGET, 0, 0);
        return CF_FALSE;
    }
    if (f->over_key || f->over_text) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, path,
                           "'%s': a %s is longer than the sizing cap", path,
                           f->over_key ? "key" : "value");
        cf_error_place(err, CF_REASON_BUDGET, 0, 0);
        return CF_FALSE;
    }
    if (f->over_budget != CF_FALSE) {
        if (tighter != CF_FALSE) {
            (void)cf_error_set(
                err, CF_E_SOURCE, NULL, path,
                "'%s': keys and values exceed the document budget of %U bytes", path,
                (cf_u64)f->budget);
        } else {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, path, fl_over_budget, path,
                               (cf_u64)f->budget, (cf_u64)n,
                               (unsigned)CF_DECODE_FACTOR);
        }
        cf_error_place(err, CF_REASON_BUDGET, 0, 0);
        return CF_FALSE;
    }
    if (!ok &&
        (((f->fold != NULL) && f->fold->failed) || cfi_arena_refused(f->ks->arena) ||
         ((f->work != NULL) && cfi_arena_refused(f->work)))) {
        /* The sink said no because it had no room, and the reader can only
           say that what it was given was refused: a key not valid. */
        (void)cf_error_set(err, CF_E_MEMORY, NULL, path, "'%s': no room to read it",
                           path);
        return CF_FALSE;
    }
    return ok;
}

static cf_bool flatten_decode_to(cf_flatten* f, const cf_codec* codec,
                                 const cf_blob* blob, const cf_doc_sink* sink,
                                 const char* path, cf_bool writeback, cf_error* err) {
    cf_bool       ok;
    const size_t  cap     = f->ks->document_budget;
    const size_t  budget  = (f->budget != 0u) ? f->budget : cf_decode_budget(blob->n);
    const cf_bool tighter = ((cap != 0u) && (cap < budget)) ? CF_TRUE : CF_FALSE;

    if ((f->budget == 0u) || tighter) {
        cf_flatten_budget(f, tighter ? cap : budget);
    }
    f->doc = blob->name;
    ok     = flatten_decode_as(f, codec, blob, sink, writeback, err);
    f->doc = NULL;
    return flatten_verdict(f, ok, blob->n, tighter, path, err);
}

#if CF_WITH_STREAM
/* A stream's length is not known before its end, so its budget is that of the
   bytes read so far and grows with them. */
typedef struct fl_metered {
    cf_feed     feed;
    cf_feed*    from;
    cf_flatten* flat;
    size_t      n;
    cf_bool     tighter; /* the document budget is the smaller bound */
} fl_metered;

static void fl_meter(fl_metered* m, size_t more) {
    const size_t cap = m->flat->ks->document_budget;
    size_t       budget;

    m->n       = (more > ((size_t)-1 - m->n)) ? (size_t)-1 : (m->n + more);
    budget     = cf_decode_budget(m->n);
    m->tighter = ((cap != 0u) && (cap < budget)) ? CF_TRUE : CF_FALSE;
    /* The bound alone: what the document has taken so far is still taken. */
    m->flat->budget = m->tighter ? cap : budget;
}

static size_t fl_metered_read(void* ctx, char* buf, size_t cap, cf_error* err) {
    fl_metered*  m   = (fl_metered*)ctx;
    const size_t got = m->from->read(m->from->ctx, buf, cap, err);

    if (got != (size_t)-1) {
        fl_meter(m, got);
    }
    return got;
}

cf_bool cfi_flatten_decode_stream(cf_flatten* f, const cf_codec* codec, cf_feed* in,
                                  cf_arena* work, const char* path, cf_error* err) {
    fl_metered  m;
    cf_doc_sink own;
    cf_bool     ok;

    m.feed.size = sizeof m.feed;
    m.feed.read = fl_metered_read;
    m.feed.ctx  = &m;
    m.feed.name = path;
    m.from      = in;
    m.flat      = f;
    m.n         = 0;
    cf_flatten_budget(f, 0);
    fl_meter(&m, 0);
    f->work = work;
    ok      = cf_codec_decode_stream(codec, &m.feed, fl_lent(fl_first(f), &own), err);
    ok      = fl_last(f, flatten_verdict(f, ok, m.n, m.tighter, path, err), path, err);
    f->work = NULL;
    return ok;
}
#endif

cf_bool cf_flatten_decode(cf_flatten* f, const cf_codec* codec, const cf_blob* blob,
                          const char* path, cf_error* err) {
    const cf_bool ok =
        flatten_decode_to(f, codec, blob, fl_first(f), path, CF_FALSE, err);

    return fl_last(f, ok, path, err);
}

#if CF_WITH_WRITEBACK

typedef struct fl_empty_table {
    struct fl_empty_table* next;
    char*                  prefix;
    size_t                 n;
} fl_empty_table;

typedef struct fl_override {
    cf_flatten*     flat;
    fl_empty_table* empty;
    cf_bool         segments;
    cf_bool         reopened_tables;
    cf_bool         yaml_writeback;
    cf_bool         dotted;
    cf_bool         empty_refused;
} fl_override;

static cf_bool fl_override_child(fl_override* o, const char* name, size_t n) {
    cf_flatten* f = o->flat;

    if (f->depth >= 0) {
        if (o->segments && name != NULL && memchr(name, '.', n) != NULL) {
            o->dotted = CF_TRUE;
            return CF_FALSE;
        }
        if (!f->frames[f->depth].is_array) {
            /* A table does not use index to count array elements. */
            f->frames[f->depth].index = 1;
        }
    }
    return CF_TRUE;
}

static cf_bool fl_override_table(void* ctx, const char* name, size_t n) {
    fl_override* o = (fl_override*)ctx;
    return fl_override_child(o, name, n) && fl_begin_table(o->flat, name, n);
}

static cf_bool fl_override_array(void* ctx, const char* name, size_t n) {
    fl_override* o = (fl_override*)ctx;
    return fl_override_child(o, name, n) && fl_begin_array(o->flat, name, n);
}

static cf_bool fl_override_scalar(void* ctx, const char* name, size_t n,
                                  const cf_value* v, cf_bool textual,
                                  const cf_loc* at) {
    fl_override* o = (fl_override*)ctx;
    return fl_override_child(o, name, n) &&
           fl_scalar_with(o->flat, name, n, v, textual, at, o->yaml_writeback);
}

static cf_bool fl_override_number(void* ctx, const char* name, size_t n,
                                  const cf_value* v, const char* text, size_t len,
                                  const cf_loc* at) {
    cf_flatten* f = ((fl_override*)ctx)->flat;
    cf_bool     ok;

    f->lit    = text;
    f->litlen = len;
    ok        = fl_override_scalar(ctx, name, n, v, CF_FALSE, at);
    f->lit    = NULL;
    f->litlen = 0;
    return ok;
}

static char* fl_override_text(void* ctx, size_t n) {
    return fl_reserve_text(((fl_override*)ctx)->flat, n);
}

static void* fl_override_work(void* ctx, size_t n) {
    return fl_reserve_work(((fl_override*)ctx)->flat, n);
}

static cf_bool fl_override_end(void* ctx) {
    fl_override* o = (fl_override*)ctx;
    cf_flatten*  f = o->flat;

    if (f->depth > 0 && !f->frames[f->depth].is_array &&
        f->frames[f->depth].index == 0) {
        fl_empty_table* e;

        if (!o->reopened_tables) {
            o->empty_refused = CF_TRUE;
            return CF_FALSE;
        }
        /* TOML can reopen this table and then emit its child. Remember
           an apparently empty frame; decide once all frames are read. */
        if (!fl_charge(f, f->plen + 1u, 0)) {
            return CF_FALSE;
        }
        e = (fl_empty_table*)cf_arena_alloc(f->ks->arena, sizeof *e);
        if (e == NULL) {
            return CF_FALSE;
        }
        e->prefix = (char*)cf_arena_alloc(f->ks->arena, f->plen + 1u);
        if (e->prefix == NULL) {
            return CF_FALSE;
        }
        memcpy(e->prefix, f->path, f->plen);
        e->prefix[f->plen] = '.';
        e->n               = f->plen + 1u;
        e->next            = o->empty;
        o->empty           = e;
    }
    return fl_end(f);
}

static cf_bool override_check_tables(fl_override* o, const char* path, cf_error* err) {
    const fl_empty_table* e;
    /* Resolve a view only when needed. Resolution builds a separate
       index; the original keyspace stays open for incoming edits.
       Both views share candidates, whose selected/shadowed states can
       still win when the final resolution runs with those edits. */
    cf_keyspace view = *o->flat->ks;

    if (!cf_ks_resolve(&view)) {
        return cf_error_set(err, CF_E_MEMORY, NULL, path,
                            "'%s': no room to check table contents", path);
    }
    for (e = o->empty; e != NULL; e = e->next) {
        size_t          i     = cf_ks_lower_bound(&view, e->prefix, e->n);
        const cf_entry* child = cf_ks_at(&view, i);

        if (child == NULL || child->keylen <= e->n ||
            memcmp(child->key, e->prefix, e->n) != 0) {
            o->empty_refused = CF_TRUE;
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

cf_bool cfi_flatten_decode_overrides(cf_flatten* f, const cf_codec* codec,
                                     const cf_blob* blob, const char* path,
                                     cf_error* err) {
    fl_override o;
    cf_doc_sink sink;
    cf_bool     ok;

    if (f == NULL) {
        return CF_FALSE;
    }
    sink = f->sink;
    memset(&o, 0, sizeof o);
    o.flat            = f;
    o.segments        = codec != NULL && (codec->caps & CF_CODEC_ARRAYS) != 0;
    o.reopened_tables = codec != NULL && codec == cf_codec_by_name("toml");
    o.yaml_writeback  = codec != NULL && codec == cf_codec_by_name("yaml");
    sink.ctx          = &o;
    sink.begin_table  = fl_override_table;
    sink.begin_array  = fl_override_array;
    sink.scalar       = fl_override_scalar;
    sink.number       = fl_override_number;
    sink.end          = fl_override_end;
    sink.reserve_text = fl_override_text;
    sink.reserve_work = fl_override_work;
    ok                = flatten_decode_to(f, codec, blob, &sink, path, CF_TRUE, err);
    if (ok && o.empty != NULL) {
        ok = override_check_tables(&o, path, err);
    }
    if (!ok && o.dotted) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, path,
                            "'%s': cannot write back a literal dot in a member name",
                            path);
    }
    if (!ok && o.empty_refused) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, path,
                            "'%s': cannot write back an empty nested table", path);
    }
    return ok;
}

#endif /* CF_WITH_WRITEBACK */

#if CF_WITH_EMIT

/* ------------------------------------------------------------------ *
 * Encoding: the key space back into events
 *
 * The keys are sorted, so a single pass reconstructs the structure:
 * two adjacent keys share a prefix exactly as deep as the tables that
 * enclose them both. No tree is built, because the sort already is one.
 * ------------------------------------------------------------------ */

/* Emission is a recursive walk over ranges of the sorted key array
   rather than a linear pass, for one reason that only shows up in
   round trips: at every level the leaves must come out before the
   containers.
   An INI writer that emits a root key after the first [section] puts
   it inside that section, and reading the file back gives a different
   configuration than the one written. That is the classic way a
   hand-written INI writer corrupts its own output, and ordering the
   document properly fixes it for every format at once instead of
   making each codec buffer.

   Among the containers, arrays come before tables, for the same
   reason one level up. Every format that has arrays writes them inline
   - JSON, TOML - so to the format an array is a leaf, and TOML cannot
   go back to a parent once a sub-table's [header] is written: an array
   after it would land in the sub-table. Found by a TOML round trip that
   moved a top-level array into the last table before it.

   Inside an array the rule is the other way round: the members come out
   in index order, leaves and containers as they come, because there
   position is the name. The keys are in byte order, where "10" sorts
   before "2", so an array is walked by the length of the index first -
   digit strings of one length compare as numbers - and nothing is
   allocated for it. The index space itself is never counted up to
   `count`, which a source can set to anything. */

static cf_bool all_digits(const char* p, size_t n) {
    size_t i;
    if (n == 0) {
        return CF_FALSE;
    }
    for (i = 0; i < n; ++i) {
        if (!cf_is_digit((unsigned char)p[i])) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* Length of the segment starting at plen, and whether it is the last. */
static size_t seg_len(const cf_entry* e, size_t plen, cf_bool* is_leaf) {
    size_t j = plen;
    while (j < e->keylen && e->key[j] != '.') {
        ++j;
    }
    *is_leaf = (j >= e->keylen) ? CF_TRUE : CF_FALSE;
    return j - plen;
}

/* The length key's value, when it is a whole number that is not negative:
   an integer, or the text of one that nothing has typed yet, which is
   what it is in a keyspace read from a text format and not applied to
   definitions. A string somebody wrote is a string and not a length: as
   an array it would come back an integer. */
static cf_bool count_value(const cf_entry* e, cf_u64* out) {
    const cf_candidate* c = e->selected;
    const cf_value*     v = &c->value;
    cf_value            n;

    if (v->type == CF_TYPE_TEXT && (c->flags & CF_CAND_TEXTUAL) != 0 &&
        cf_value_from_text(CF_TYPE_INT, v->u.t.p, v->u.t.n, &n)) {
        v = &n;
    }
    if (v->type != CF_TYPE_INT || v->u.i < 0) {
        return CF_FALSE;
    }
    *out = (cf_u64)v->u.i;
    return CF_TRUE;
}

/* An index in the form the readers write it: digits, no leading zero,
   and few enough of them to be held. "007" is a name, not a position. */
#define INDEX_DIGITS_MAX 18

static cf_bool index_value(const char* d, size_t n, cf_u64* out) {
    return (n <= INDEX_DIGITS_MAX && (n <= 1 || d[0] != '0'))
               ? cf_text_to_u64(d, n, out, NULL)
               : CF_FALSE;
}

/* An array is a group of index keys and the length key the flattener
   synthesises, and nothing else; and a group that is written as one has
   to be one exactly, or what is written is not what was there. The
   indexes are 0, 1, 2 and so on with none left out, each as the readers
   write it and none of them both a value and a table, and the length is
   a whole number that is how many there are.

   Any other group is a table, with its index keys and its `count` as
   members, and that reads back as the same keys. Written as an array,
   {"count": 2, "0": "a"} was ["a"] and came back with a length of one;
   with an index missing, the ones after it moved up a place; and an
   index that was both a value and a table became two elements. A table
   that merely has a member called `count` - a pool size, a retry count -
   is a table as well, and taken for an array it came out as `[]` with
   everything else in it lost, and INI refused to write it at all.

   One index may be missing: that of `{}`, which has no key to be one by. The
   length says so when a reader gave it and no later source: it is then that of
   an array there was, and what has no key in it was an empty table.

   An array with no index key is the empty one, which is why a `count` of
   zero is enough to make one and any other count with no element is a
   table's member. Without that case an empty array would silently
   become a table.

   It is counted from what is there, in one pass and without a buffer:
   the keys are in byte order, so in a group of indexes and a length the
   keys of one index are together, each index is counted where it first
   appears, and the largest says whether any was left out. The length is
   never counted up to, which a source can set to anything. [lo, hi) are
   the keys under "<group>." and `glen` is the length of "<group>". */
static cf_bool group_is_array(const cf_keyspace* ks, size_t lo, size_t hi,
                              size_t glen) {
    const cf_entry* count  = NULL;
    const char*     last   = NULL; /* the index counted last */
    size_t          last_n = 0;
    cf_bool         value  = CF_FALSE; /* it has a value of its own */
    cf_bool         table  = CF_FALSE; /* and keys below it */
    cf_u64          have   = 0;        /* indexes counted */
    cf_u64          top    = 0;        /* the largest of them */
    cf_u64          want   = 0;        /* what the length says */
    size_t          i;

    for (i = lo; i < hi; ++i) {
        const cf_entry* e = cf_ks_at(ks, i);
        const char*     seg;
        cf_bool         leaf;
        size_t          n;
        cf_u64          v;

        if (e->selected == NULL) {
            continue;
        }
        seg = e->key + glen + 1;
        n   = seg_len(e, glen + 1, &leaf);
        if (leaf && n == 5 && memcmp(seg, "count", 5) == 0) {
            count = e;
            continue;
        }
        if (!index_value(seg, n, &v)) {
            return CF_FALSE;
        }
        if (last == NULL || n != last_n || memcmp(seg, last, n) != 0) {
            ++have;
            last   = seg;
            last_n = n;
            value  = CF_FALSE;
            table  = CF_FALSE;
        }
        if (leaf) {
            value = CF_TRUE;
        } else {
            table = CF_TRUE;
        }
        if (value && table) {
            return CF_FALSE;
        }
        if (v > top) {
            top = v;
        }
    }
    if (count == NULL ||
        ((count->selected->flags & (unsigned)CFI_CAND_NAMED_COUNT) != 0u) ||
        !count_value(count, &want)) {
        return CF_FALSE;
    }
    if (want != have && (want < have || (count->selected->flags &
                                         (unsigned)CFI_CAND_ARRAY_COUNT) == 0u)) {
        return CF_FALSE;
    }
    return (have == 0 || top + 1 <= want) ? CF_TRUE : CF_FALSE;
}

cf_bool cfi_ks_is_array(const cf_keyspace* ks, const char* group, size_t glen) {
    const size_t lo = cf_ks_lower_bound(ks, group, glen + 1u); /* with its "." */
    size_t       hi = lo;

    while (hi < cf_ks_count(ks)) {
        const cf_entry* e = cf_ks_at(ks, hi);

        if ((e->keylen <= glen) || (memcmp(e->key, group, glen + 1u) != 0)) {
            break;
        }
        ++hi;
    }
    return ((hi > lo) && group_is_array(ks, lo, hi, glen)) ? CF_TRUE : CF_FALSE;
}

typedef struct emit_ctx {
    cf_emit_pred pred;
    const void*  ctx;
    cf_bool      writeback;
    cf_bool      xml;
} emit_ctx;

static cf_bool included(const emit_ctx* f, const cf_entry* e) {
    if (e->selected == NULL) {
        return CF_FALSE;
    }
    if (f == NULL || f->pred == NULL) {
        return CF_TRUE;
    }
    return f->pred(f->ctx, e);
}

/* In a saved document only the reader, not a member named "count",
   knows which containers were arrays. Keep the evidence even when a
   later edit supplies a new count; only a complete array may be saved. */
static cf_bool override_array(const cf_keyspace* ks, size_t lo, size_t hi,
                              size_t glen) {
    size_t i;
    for (i = lo; i < hi; ++i) {
        const cf_entry* e = cf_ks_at(ks, i);
        if (e->keylen == glen + 6 && memcmp(e->key + glen, ".count", 6) == 0) {
            const cf_candidate* c;
            for (c = e->chain; c != NULL; c = c->next) {
                if ((c->flags & CFI_CAND_ARRAY_COUNT) != 0) {
                    return CF_TRUE;
                }
            }
            break;
        }
    }
    return CF_FALSE;
}

static cf_bool emit_is_array(const cf_keyspace* ks, size_t lo, size_t hi, size_t glen,
                             const emit_ctx* f) {
    return (f != NULL && f->writeback) ? override_array(ks, lo, hi, glen)
                                       : group_is_array(ks, lo, hi, glen);
}

static cf_bool emit_textual(const emit_ctx* f, const cf_candidate* c) {
    if ((c->flags & CF_CAND_NUMBER_TEXT) != 0) {
        return CFI_TEXTUAL_NUMBER;
    }
    return (f != NULL && f->writeback && (c->flags & CF_CAND_TEXTUAL) != 0) ? CF_TRUE
                                                                            : CF_FALSE;
}

/* Does anything in this range survive the filter? Asked before a group
   is opened, so an empty table is never written - and, for an array,
   because an array is all or nothing. */
static cf_bool any_included(const cf_keyspace* ks, const emit_ctx* f, size_t lo,
                            size_t hi) {
    size_t i;
    for (i = lo; i < hi; ++i) {
        if (included(f, cf_ks_at(ks, i))) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* The end of the run of keys that share, from `i`, the segment of
   length `n` at `plen`. The key at `i` is not a leaf at that level. */
static size_t run_end(const cf_keyspace* ks, size_t i, size_t hi, size_t plen,
                      size_t n) {
    const cf_entry* e = cf_ks_at(ks, i);
    size_t          j = i;

    while (j < hi) {
        const cf_entry* g = cf_ks_at(ks, j);
        cf_bool         gleaf;
        size_t          gn = seg_len(g, plen, &gleaf);
        if (gleaf || gn != n || memcmp(g->key + plen, e->key + plen, n) != 0) {
            break;
        }
        ++j;
    }
    return j;
}

static cf_bool emit_table(const cf_keyspace* ks, const cf_doc_sink* out, size_t lo,
                          size_t hi, size_t plen, int depth, const emit_ctx* f,
                          cf_error* err);
static cf_bool emit_array(const cf_keyspace* ks, const cf_doc_sink* out, size_t lo,
                          size_t hi, size_t plen, int depth, const emit_ctx* f,
                          cf_error* err);

/* An error whose message holds a key, held to the sizing mode as
   cf_error_set holds it under MANUAL and cf_error_set_long under SEMI
   and DYNAMIC (D-176). */
static cf_bool fl_key_fail(const cf_keyspace* ks, cf_error* err, cf_code code,
                           const char* key, const char* fmt, const char* arg) {
    if (ks->key_limit == 0) {
        return cf_error_set(err, code, key, NULL, fmt, arg);
    }
    return cf_error_set_long(err, code, key, NULL,
                             (ks->key_limit == (size_t)-1) ? 0u : ks->key_limit, fmt,
                             arg);
}

/* A value the writer did not take: by name when it is a number the format
   has no form for (D-241). */
static cf_bool emit_refused(const cf_keyspace* ks, cf_error* err, const cf_entry* e) {
    const cf_candidate* c = e->selected;

    if ((c->flags & CF_CAND_NUMBER_TEXT) != 0) {
        return fl_key_fail(ks, err, CF_E_CONVERT, e->key,
                           "'%s' is a number beyond 64 bits or a double, which this "
                           "format cannot write",
                           e->key);
    }
#if CF_WITH_REAL
    if (c->value.type == CF_TYPE_REAL &&
        ((cf_f64_bits(c->value.u.r) >> 52) & 0x7FFu) == 0x7FFu) {
        return fl_key_fail(ks, err, CF_E_CONVERT, e->key,
                           "'%s' is an infinity or NaN, which this format cannot write",
                           e->key);
    }
#endif
    return fl_key_fail(ks, err, CF_E_SOURCE, NULL, "sink refused '%s'", e->key);
}

/* The levels a document made of `ks` may have: what the program said of writing, or
   of reading, or the build's. */
int cfi_doc_write_depth(const cf_keyspace* ks) {
    size_t most = ks->document_write_depth;

    if (most == 0u) {
        most = ks->document_depth;
    }
    return ((most == 0u) || (most > (size_t)CF_DEPTH_CEILING)) ? CF_EMIT_MAX_DEPTH
                                                               : (int)most;
}

static cf_bool too_deep(const cf_keyspace* ks, cf_error* err) {
    return cf_error_set(err, CF_E_KEY, NULL, NULL,
                        "the document nests deeper than %d levels",
                        cfi_doc_write_depth(ks));
}

/* One container: [i, j) are its keys and `n` is the length of its
   segment at `plen`. Inside an array it has no name, because there its
   position is the name: handed "1", the JSON encoder wrote
   ["a", "1": {...}] - a key in the middle of a list.

   `depth` is the level of the container this one sits in, the document
   itself being 0. The readers take the document and CF_MAX_DEPTH - 1
   levels inside it, and it is the walk that holds the writers to that:
   left to each encoder it was whichever of them noticed first, which
   for JSON was one level too late to be read back, and the one that did
   notice refused the container with "sink refused", which says nothing
   about why. */
static cf_bool emit_group(const cf_keyspace* ks, const cf_doc_sink* out, size_t i,
                          size_t j, size_t plen, size_t n, cf_bool is_array,
                          cf_bool in_array, int depth, const emit_ctx* f,
                          cf_error* err) {
    const cf_entry* e    = cf_ks_at(ks, i);
    const char*     name = in_array ? NULL : e->key + plen;
    size_t          nlen = in_array ? 0 : n;
    emit_ctx        inner;

    if (is_array && f != NULL && f->writeback && !group_is_array(ks, i, j, plen + n)) {
        return fl_key_fail(ks, err, CF_E_CAPABILITY, e->key,
                           "cannot change the shape of an array: '%s'", e->key);
    }
    if (depth + 1 >= cfi_doc_write_depth(ks)) {
        return too_deep(ks, err);
    }
    if (!(is_array ? out->begin_array(out->ctx, name, nlen)
                   : out->begin_table(out->ctx, name, nlen))) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "sink refused '%S'", e->key,
                            plen + n);
    }
    /* An array was asked about as a whole, so what is in it is not
       filtered again. */
    if (f != NULL) {
        inner      = *f;
        inner.pred = NULL;
    }
    if (!(is_array ? emit_array(ks, out, i, j, plen + n + 1, depth + 1,
                                f != NULL ? &inner : NULL, err)
                   : emit_table(ks, out, i, j, plen + n + 1, depth + 1, f, err))) {
        return CF_FALSE;
    }
    /* XML's writer refuses an array of one element here (D-308). */
    if (!out->end(out->ctx)) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "sink refused the end of '%S'", e->key, plen + n);
    }
    return CF_TRUE;
}

/* Whether the value of this name goes in the first pass over a table's values: all but
   for XML, whose writer has "#text" and the declarations of prefixes before the rest.
 */
static cf_bool emit_early(const emit_ctx* f, const char* name, size_t n) {
#if CF_WITH_XML
    if (f != NULL && f->xml) {
        return (name[0] == '#' || cfi_xml_declares(name, n)) ? CF_TRUE : CF_FALSE;
    }
#endif
    (void)f;
    (void)name;
    (void)n;
    return CF_TRUE;
}

static cf_bool emit_values(const cf_keyspace* ks, const cf_doc_sink* out, size_t lo,
                           size_t hi, size_t plen, const emit_ctx* f, cf_bool early,
                           cf_error* err) {
    size_t i;

    for (i = lo; i < hi; ++i) {
        const cf_entry* e = cf_ks_at(ks, i);
        cf_bool         leaf;
        size_t          n;

        if (e->selected == NULL) {
            continue;
        }
        n = seg_len(e, plen, &leaf);
        if (!leaf || emit_early(f, e->key + plen, n) != early || !included(f, e)) {
            continue;
        }
        if (!out->scalar(out->ctx, e->key + plen, n, &e->selected->value,
                         emit_textual(f, e->selected), NULL)) {
            return emit_refused(ks, err, e);
        }
    }
    return CF_TRUE;
}

static cf_bool emit_table(const cf_keyspace* ks, const cf_doc_sink* out, size_t lo,
                          size_t hi, size_t plen, int depth, const emit_ctx* f,
                          cf_error* err) {
    int pass;

    /* Leaves first. */
    if (!emit_values(ks, out, lo, hi, plen, f, CF_TRUE, err) ||
        (f != NULL && f->xml &&
         !emit_values(ks, out, lo, hi, plen, f, CF_FALSE, err))) {
        return CF_FALSE;
    }

    /* Then the containers, each a contiguous run because the keys are
       sorted: the arrays in one pass, then the tables. */
    for (pass = 0; pass < 2; ++pass) {
        size_t i = lo;

        while (i < hi) {
            const cf_entry* e = cf_ks_at(ks, i);
            cf_bool         leaf;
            size_t          n = seg_len(e, plen, &leaf);
            size_t          j;
            cf_bool         is_array;

            if (leaf) {
                ++i;
                continue;
            }
            j        = run_end(ks, i, hi, plen, n);
            is_array = emit_is_array(ks, i, j, plen + n, f);
            if ((pass == 0) != (is_array != CF_FALSE) || !any_included(ks, f, i, j)) {
                i = j;
                continue;
            }
            {
                const cf_entry* value = cf_ks_find(ks, e->key, plen + n);
                if (value != NULL && included(f, value)) {
                    return fl_key_fail(ks, err, CF_E_KEY, value->key,
                                       "key '%s' is both a value and a container",
                                       value->key);
                }
            }
            if (is_array && f != NULL && f->writeback) {
                size_t k;
                for (k = i; k < j; ++k) {
                    const cf_entry* member = cf_ks_at(ks, k);
                    if (member->selected != NULL && !included(f, member)) {
                        return fl_key_fail(ks, err, CF_E_CAPABILITY, member->key,
                                           "cannot remove part of an array: '%s'",
                                           member->key);
                    }
                }
            }
            if (!emit_group(ks, out, i, j, plen, n, is_array, CF_FALSE, depth, f,
                            err)) {
                return CF_FALSE;
            }
            i = j;
        }
    }
    return CF_TRUE;
}

/* The empty tables from `*next` up to `index`, which have no keys. */
static cf_bool emit_empties(const cf_keyspace* ks, const cf_doc_sink* out, cf_u64* next,
                            cf_u64 index, int depth, cf_error* err) {
    if (*next < index && depth + 1 >= cfi_doc_write_depth(ks)) {
        return too_deep(ks, err);
    }
    for (; *next < index; ++*next) {
        if (!out->begin_table(out->ctx, NULL, 0) || !out->end(out->ctx)) {
            return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                                "sink refused an empty table in an array");
        }
    }
    return CF_TRUE;
}

/* How long the array of the keys [lo, hi) is, by its length key. */
static cf_u64 array_length(const cf_keyspace* ks, size_t lo, size_t hi, size_t plen) {
    cf_u64 n = 0;

    for (; lo < hi; ++lo) {
        const cf_entry* e = cf_ks_at(ks, lo);
        if (e->keylen == plen + 5u && memcmp(e->key + plen, "count", 5) == 0 &&
            e->selected != NULL) {
            (void)count_value(e, &n);
            break;
        }
    }
    return n;
}

/* The members of an array, in index order. Inside an array only the
   index keys are members; the length key lives at the same level and is
   an artifact of the flat model rather than part of the document. */
static cf_bool emit_array(const cf_keyspace* ks, const cf_doc_sink* out, size_t lo,
                          size_t hi, size_t plen, int depth, const emit_ctx* f,
                          cf_error* err) {
    size_t done = 0; /* indexes of this many digits are written */
    cf_u64 next = 0; /* and every one below this */
    cf_u64 at   = 0;

    for (;;) {
        size_t want = 0;
        size_t i;

        /* The next length: the shortest index longer than the last. */
        for (i = lo; i < hi; ++i) {
            const cf_entry* e = cf_ks_at(ks, i);
            cf_bool         leaf;
            size_t          n = seg_len(e, plen, &leaf);

            if (n > done && (want == 0 || n < want) && all_digits(e->key + plen, n)) {
                want = n;
            }
        }
        if (want == 0) {
            return emit_empties(ks, out, &next, array_length(ks, lo, hi, plen), depth,
                                err);
        }

        i = lo;
        while (i < hi) {
            const cf_entry* e = cf_ks_at(ks, i);
            cf_bool         leaf;
            size_t          n = seg_len(e, plen, &leaf);
            size_t          j;

            if (n != want || !all_digits(e->key + plen, n)) {
                ++i;
                continue;
            }
            j = leaf ? i + 1u : run_end(ks, i, hi, plen, n);
            if (any_included(ks, NULL, i, j)) {
                if (index_value(e->key + plen, n, &at) &&
                    !emit_empties(ks, out, &next, at, depth, err)) {
                    return CF_FALSE;
                }
                ++next;
                if (!leaf) {
                    if (!emit_group(ks, out, i, j, plen, n,
                                    emit_is_array(ks, i, j, plen + n, f), CF_TRUE,
                                    depth, f, err)) {
                        return CF_FALSE;
                    }
                } else if (!out->scalar(out->ctx, NULL, 0, &e->selected->value,
                                        emit_textual(f, e->selected), NULL)) {
                    return emit_refused(ks, err, e);
                } else {
                    /* written */
                }
            }
            i = j;
        }
        done = want;
    }
}

cf_bool cf_doc_emit(const cf_keyspace* ks, const cf_doc_sink* out, cf_error* err) {
    return cf_doc_emit_where(ks, out, NULL, NULL, err);
}

cf_bool cfi_doc_emit_how(const cf_keyspace* ks, const cf_doc_sink* out,
                         cf_emit_pred pred, const void* ctx, unsigned how,
                         cf_error* err) {
    emit_ctx f;

    f.pred      = pred;
    f.ctx       = ctx;
    f.writeback = ((how & CFI_EMIT_OVERRIDES) != 0u) ? CF_TRUE : CF_FALSE;
    f.xml       = ((how & CFI_EMIT_XML) != 0u) ? CF_TRUE : CF_FALSE;

    if (ks == NULL || out == NULL) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "nothing to emit");
    }
    if (!out->begin_table(out->ctx, NULL, 0)) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "sink refused");
    }
    if (!emit_table(ks, out, 0, cf_ks_count(ks), 0, 0, &f, err)) {
        return CF_FALSE;
    }
    return out->end(out->ctx)
               ? CF_TRUE
               : cf_error_set(err, CF_E_SOURCE, NULL, NULL, "sink refused the end");
}

cf_bool cf_doc_emit_where(const cf_keyspace* ks, const cf_doc_sink* out,
                          cf_emit_pred pred, const void* ctx, cf_error* err) {
    return cfi_doc_emit_how(ks, out, pred, ctx, 0u, err);
}

#else /* !CF_WITH_EMIT */

cf_bool cf_doc_emit(const cf_keyspace* ks, const cf_doc_sink* out, cf_error* err) {
    return cf_doc_emit_where(ks, out, NULL, NULL, err);
}

cf_bool cf_doc_emit_where(const cf_keyspace* ks, const cf_doc_sink* out,
                          cf_emit_pred pred, const void* ctx, cf_error* err) {
    (void)ks;
    (void)out;
    (void)pred;
    (void)ctx;
    return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                        "this build was compiled without CF_WITH_EMIT");
}

cf_bool cfi_ks_is_array(const cf_keyspace* ks, const char* group, size_t glen) {
    (void)ks;
    (void)group;
    (void)glen;
    return CF_FALSE; /* nothing here writes an array */
}

#endif /* CF_WITH_EMIT */
