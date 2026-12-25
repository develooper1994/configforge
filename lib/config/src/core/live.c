/*
 * live.c - a configuration that reloads: rebuild, check, keep what
 * cannot change live, and swap so that no reader sees it half done.
 * C89. cf_live.h has the contract.
 */

#include "configforge/configforge.h"
#include "configforge/cf_live.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_define.h"
#include "configforge/cf_edit.h"
#include "configforge/cf_error.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_log.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

void cf_live_options_init(cf_live_options* o) {
    if (o != NULL) {
        (void)memset(o, 0, sizeof *o);
        o->size    = sizeof(cf_live_options);
        o->mode    = CF_LIVE_MANUAL;
        o->log_min = CF_LOG_INFO;
    }
}

#if CF_WITH_LIVE

struct cf_live {
    const cf_allocator* a;
    cf_live_mode        mode;
    cf_live_build_fn    build;
    cf_live_check_fn    check;
    void*               build_user;
    void*               check_user;
    cf_log_fn           log;
    void*               log_user;
    cf_log_level        log_min;

    /* Held only to read or replace `current` and the counters beside
       it; nothing that can fail or allocate happens under it. */
    cf_refcount ticket_next;
    cf_refcount ticket_serving;
    cf_config*  current;
    cf_u64      generation;
    cf_refcount gen32; /* generation modulo 2^32, read without the lock (D-192) */
    cf_refcount epoch; /* one more at every change of `current`, quiet
                          swaps and rollbacks too: a cf_live_reader's
                          test, read without the lock (D-193) */
    char*  restarts;   /* the CF_RESTART keys kept, a line each */
    size_t restarts_len;

    /* For cf_live_status_get, under the lock; `scratch` is where the
       driving thread assembles a rebuild's error, off the stack. */
    cf_live_status status;
    cf_error       last_error;
    cf_error       scratch;

    /* The driving thread's alone. */
    cf_config*  pending;
    char*       pending_restarts;
    size_t      pending_restarts_len;
    cf_watcher* watcher;

    /* Probation, the driving thread's too. `kept` is the snapshot the
       first swap of a probation replaced, with its restart list; `left`
       the polls until it is released. `rejected` is what a rollback came
       from, held so that a poll can tell the same values again from a
       real change, and released by one. */
    /* The fingerprints of the snapshot readers have and of the one they
       had before the last swap or rollback, for the log's events. */
    cf_u64 fingerprint;
    cf_u64 previous;

    cf_live_health_fn health;
    void*             health_user;
    unsigned          probation;
    cf_config*        kept;
    char*             kept_restarts;
    size_t            kept_restarts_len;
    unsigned          left;
    cf_config*        rejected;

    /* Settling: polls a seen change waits, and how many are left. */
    unsigned settle;
    unsigned settling;

    cf_live_swap_fn swapped;
    void*           swapped_user;

    cf_refcount driving;
};

/* A ticket lock, made of the atomics the port has: take the next
   ticket, wait until it is served, serve the next on the way out. A
   lock of one count - take it from 0 to 1, or give the step back and
   retry - livelocks: with five threads each can step up, see 2 or more,
   step back, and all of them do it again, forever (the tcc build ran
   for two hours that way). Tickets are served in order, so every waiter
   gets in. Equality survives the counters wrapping. The section it
   guards is a pointer copy and a reference count. */
static void live_lock(cf_live* l) {
    cf_i32 mine = cf_ref_inc(&l->ticket_next) - 1;
    while (cf_ref_get(&l->ticket_serving) != mine) {
    }
}

static void live_unlock(cf_live* l) {
    (void)cf_ref_inc(&l->ticket_serving);
}

/* Guarantee: strong. Refusal backs out the increment and calls no callback. */
static cf_bool live_enter(cf_live* l, const char* what, const char* missing,
                          cf_error* err) {
    cf_bool entered = CF_FALSE;

    if (l == NULL) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL, "no reloads to %s",
                           (missing != NULL) ? missing : what);
    } else if (cf_ref_inc(&l->driving) != 1) {
        (void)cf_ref_dec(&l->driving);
        (void)cf_error_set(
            err, CF_E_POLICY, NULL, NULL,
            "another thread is driving this cf_live: cf_live_%s was "
            "called while it ran; its calls belong to one thread at a time",
            what);
    } else {
        entered = CF_TRUE;
    }
    return entered;
}

/* Guarantee: nothrow. Releases the driving guard. */
static void live_leave(cf_live* l) {
    (void)cf_ref_dec(&l->driving);
}

static void live_release(cf_live* l, void* p) {
    if (p != NULL) {
        l->a->release(l->a->ctx, p);
    }
}

/* ------------------------------------------------------------------ *
 * Keeping what cannot change live
 * ------------------------------------------------------------------ */

static cf_bool live_member(const cf_entry* e, const char* root, size_t n) {
    return (e != NULL) && (e->keylen > (n + 1u)) && (e->key[n] == '.') &&
           (memcmp(e->key, root, n) == 0);
}

/* Whether `b` has nothing under the name that `e` is under in root[0, n). */
static cf_bool live_new_name(const cf_config* b, const char* root, size_t n,
                             const cf_entry* e) {
    const cf_keyspace* ks  = cf_keys(b);
    const size_t       end = n + 1u + strcspn(&e->key[n + 1u], ".");

    return ((root[n + 1u] == '<') &&
            ((end == e->keylen) ||
             !live_member(cf_ks_at(ks, cf_ks_lower_bound(ks, e->key, end + 1u)), e->key,
                          end)))
               ? CF_TRUE
               : CF_FALSE;
}

/* Whether a member that needs a restart is in the lists at root[0, n) of `a`
   and not the same in `b`; of `next`, where a new name may take its first values. */
static cf_bool live_tables_differ(const cf_config* a, const cf_config* b,
                                  const char* root, size_t n, cf_bool next) {
    const cf_keyspace* ks = cf_keys(a);
    size_t             i  = cf_ks_lower_bound(ks, root, n + 1u);
    const cf_entry*    e;

    for (e = cf_ks_at(ks, i); live_member(e, root, n); e = cf_ks_at(ks, i)) {
        const cf_def* d = cf_defset_find(cf_defs(b), e->key, e->keylen);

        if ((e->selected != NULL) && (d != NULL) && ((d->flags & CF_RESTART) != 0u)) {
            const cf_value* v = cf_ks_get(cf_keys(b), e->key, e->keylen);

            if ((v == NULL) ? !(next && live_new_name(b, root, n, e))
                            : !cf_value_equal(&e->selected->value, v)) {
                return CF_TRUE;
            }
        }
        ++i;
    }
    return CF_FALSE;
}

/* A list of tables is kept whole too, and so are the names a user picked, once for all
   the members in it that need a restart: `at` is the definition of one. Returns `n` and
   the pins. */
static size_t live_tables(const cf_config* running, const cf_config* next, size_t at,
                          const char** keys, size_t cap, size_t n) {
    const cf_defset*   ds   = cf_defs(next);
    const cf_keyspace* old  = cf_keys(running);
    const char*        root = ds->defs[at].key;
    const size_t       len  = strcspn(root, "*<") - 1u;
    const cf_entry*    e;
    size_t             held = n;
    size_t             i;

    for (i = 0; i < at; ++i) {
        const cf_def* d = &ds->defs[i];

        if (((d->flags & CF_RESTART) != 0u) && (strncmp(d->key, root, len + 2u) == 0)) {
            return n; /* that one had the list */
        }
    }
    i = cf_ks_lower_bound(old, root, len + 1u);
    if (!live_member(cf_ks_at(old, i), root, len) ||
        (!live_tables_differ(running, next, root, len, CF_FALSE) &&
         !live_tables_differ(next, running, root, len, CF_TRUE))) {
        return n;
    }
    for (e = cf_ks_at(old, i); live_member(e, root, len); e = cf_ks_at(old, i)) {
        if (e->selected != NULL) {
            if ((keys != NULL) && (held < cap)) {
                keys[held] = e->key;
            }
            ++held;
        }
        ++i;
    }
    return held;
}

/* A list is kept whole when any member changes. A previously absent
   setting has nothing to keep and may take its first value. */
static size_t live_pins(const cf_config* running, const cf_config* next,
                        const char** keys, size_t cap) {
    const cf_defset* ds = cf_defs(next);
    size_t           i;
    size_t           n = 0;

    for (i = 0; i < ds->count; ++i) {
        const cf_def*   d = &ds->defs[i];
        size_t          klen;
        const cf_value* was;
        const cf_value* now;

        if ((d->flags & CF_RESTART) == 0u) {
            continue;
        }
        klen = strlen(d->key);
        if (cfi_member_key(d->key) != CF_FALSE) {
            n = live_tables(running, next, i, keys, cap, n);
            continue;
        }
        if (d->list_mode != CF_LIST_NONE) {
            const cf_keyspace* old = cf_keys(running);
            const cf_entry*    e;
            char               prefix[CF_KEY_MAX];
            size_t             first;
            size_t             j;
            cf_bool            changed = CF_FALSE;
            (void)cf_fmt(prefix, sizeof prefix, "%s.", d->key);
            first = cf_ks_lower_bound(old, prefix, klen + 1u);
            for (j = first; live_member((e = cf_ks_at(old, j)), d->key, klen); ++j) {
                if (e->selected == NULL) {
                    continue;
                }
                now = cf_ks_get(cf_keys(next), e->key, e->keylen);
                if ((now == NULL) || !cf_value_equal(&e->selected->value, now)) {
                    changed = CF_TRUE;
                    break;
                }
            }
            if (changed != CF_FALSE) {
                for (j = first; live_member((e = cf_ks_at(old, j)), d->key, klen);
                     ++j) {
                    if (e->selected != NULL) {
                        if ((keys != NULL) && (n < cap)) {
                            keys[n] = e->key;
                        }
                        ++n;
                    }
                }
            }
            continue;
        }
        was = cf_ks_get(cf_keys(running), d->key, klen);
        now = cf_ks_get(cf_keys(next), d->key, klen);
        if ((was == NULL) || ((now != NULL) && cf_value_equal(was, now))) {
            continue;
        }
        if ((keys != NULL) && (n < cap)) {
            keys[n] = d->key;
        }
        ++n;
    }
    return n;
}

/* The held keys, a line each, from the allocator. */
static char* live_list(cf_live* l, const char* const* keys, size_t n, size_t* len) {
    size_t i;
    size_t need = 0;
    char*  out;
    char*  p;

    *len = 0;
    if (n == 0u) {
        return NULL;
    }
    for (i = 0; i < n; ++i) {
        need += strlen(keys[i]) + 1u;
    }
    out = (char*)l->a->alloc(l->a->ctx, need + 1u);
    if (out == NULL) {
        return NULL;
    }
    p = out;
    for (i = 0; i < n; ++i) {
        size_t k = strlen(keys[i]);
        (void)memcpy(p, keys[i], k);
        p += k;
        *p++ = '\n';
    }
    *p   = '\0';
    *len = need;
    return out;
}

/* `next` with the running values of its CF_RESTART keys kept on top,
   as a source named "running"; `next` itself is consumed. */
static cf_config* live_keep(cf_live* l, const cf_config* running, cf_config* next,
                            char** list, size_t* list_len, cf_error* err) {
    cf_arena*    ar;
    const char** keys;
    size_t       n;
    cf_config*   kept;

    *list     = NULL;
    *list_len = 0;
    n         = live_pins(running, next, NULL, 0);
    if (n == 0u) {
        return next;
    }
    ar   = cf_arena_new(l->a, 0);
    keys = (ar != NULL) ? (const char**)cf_arena_alloc(ar, n * sizeof *keys) : NULL;
    if ((keys == NULL) || (live_pins(running, next, keys, n) != n)) {
        cf_arena_free(ar);
        cf_config_free(next);
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL,
                           "no room to keep the keys that need a restart");
        return NULL;
    }
    kept = cfi_config_keep_values(next, running, keys, n, err);
    if (kept != NULL) {
        *list = live_list(l, keys, n, list_len);
        if (*list == NULL) {
            cf_config_free(kept);
            kept = NULL;
            (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL,
                               "no room to list the keys that need a restart");
        }
    }
    cf_arena_free(ar);
    cf_config_free(next);
    return kept;
}

/* ------------------------------------------------------------------ *
 * Building and swapping
 * ------------------------------------------------------------------ */

/* The next snapshot, built, kept and checked, or NULL with `err` set. */
static cf_config* live_build(cf_live* l, const cf_config* running, char** list,
                             size_t* list_len, cf_error* err) {
    cf_builder* b;
    cf_config*  next;

    *list     = NULL;
    *list_len = 0;
    b         = l->build(l->build_user);
    if ((b != NULL) && (l->log != NULL)) {
        cf_builder_log(b, l->log, l->log_user, l->log_min);
    }
    if (b == NULL) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                           "the build function made no builder");
        return NULL;
    }
    cfi_builder_expect_like(b, running);
    next = cf_builder_create(b, err);
    if (next == NULL) {
        return NULL;
    }
    if (running != NULL) {
        next = live_keep(l, running, next, list, list_len, err);
        if (next == NULL) {
            return NULL;
        }
    }
    if (l->check != NULL) {
        cf_error mine = CF_ERROR_INIT;
        if (!l->check(l->check_user, running, next, &mine)) {
            if (mine.message[0] == '\0') {
                (void)cf_error_set(&mine, CF_E_POLICY, NULL, NULL,
                                   "the check refused the new configuration");
            }
            cf_error_copy(err, &mine);
            cf_error_clear(&mine);
            live_release(l, *list);
            *list     = NULL;
            *list_len = 0;
            cf_config_free(next);
            return NULL;
        }
    }
    return next;
}

/* A watcher on the running snapshot's files, or none: a platform
   without one, or a configuration read from no file, polls instead. */
static void live_watch(cf_live* l) {
    cf_watcher_close(l->watcher);
    l->watcher = cf_watcher_open(l->current, l->a, NULL);
}

static void live_drop_kept(cf_live* l) {
    cf_config_free(l->kept);
    live_release(l, l->kept_restarts);
    l->kept              = NULL;
    l->kept_restarts     = NULL;
    l->kept_restarts_len = 0;
    l->left              = 0;
}

static void live_log_changes(const cf_live* l, const cf_config* old,
                             const cf_config* next);

/* Readers get `next` from now on; `quiet` says it is the same values
   (a neighbour woke the watcher, or a file was touched), so the stamps
   move on and the generation does not. A swap that is not quiet starts
   a probation where one is set: the snapshot it replaces is kept,
   unless one already is - that one was confirmed, this one never was. */
static void live_swap(cf_live* l, cf_config* next, char* list, size_t list_len,
                      cf_bool quiet) {
    cf_config* old;
    char*      old_list;
    size_t     old_len;
    cf_bool    keep = (!quiet && (l->probation > 0u)) ? CF_TRUE : CF_FALSE;
    cf_u64     gen;

    live_lock(l);
    old             = l->current;
    old_list        = l->restarts;
    old_len         = l->restarts_len;
    l->current      = next;
    l->restarts     = list;
    l->restarts_len = list_len;
    l->generation += quiet ? 0u : 1u;
    if (!quiet) {
        (void)cf_ref_inc(&l->gen32);
    }
    (void)cf_ref_inc(&l->epoch);
    if (keep != CF_FALSE) {
        l->status.probation = CF_TRUE;
    }
    gen = l->generation;
    live_unlock(l);
    if (!quiet) {
        l->previous    = l->fingerprint;
        l->fingerprint = cf_fingerprint(next);
        live_log_changes(l, old, next);
        if (l->swapped != NULL) {
            l->swapped(l->swapped_user, gen, old, next);
        }
    }
    if (keep && (l->kept == NULL)) {
        l->kept              = old;
        l->kept_restarts     = old_list;
        l->kept_restarts_len = old_len;
    } else {
        cf_config_free(old); /* a reader holding it keeps it */
        live_release(l, old_list);
    }
    if (keep != CF_FALSE) {
        l->left = l->probation;
    }
    live_watch(l);
}

static void live_drop_pending(cf_live* l) {
    cf_config_free(l->pending);
    live_release(l, l->pending_restarts);
    l->pending              = NULL;
    l->pending_restarts     = NULL;
    l->pending_restarts_len = 0;
}

/* The first entry at or after `i` that has a value, or the count. */
static size_t live_next_value(const cf_keyspace* ks, size_t i) {
    while ((i < cf_ks_count(ks)) && (cf_ks_at(ks, i)->selected == NULL)) {
        ++i;
    }
    return i;
}

static cf_bool live_same_value(const cf_value* a, const cf_value* b) {
    char   x[CF_VALUE_TEXT_MAX];
    char   y[CF_VALUE_TEXT_MAX];
    size_t n;

    if (a->type != b->type) {
        return CF_FALSE;
    }
    if (a->type == CF_TYPE_TEXT) {
        return cf_value_equal(a, b);
    }
    n = cf_value_to_text(a, x, sizeof x);
    return ((cf_value_to_text(b, y, sizeof y) == n) && (memcmp(x, y, n) == 0))
               ? CF_TRUE
               : CF_FALSE;
}

/* Whether two snapshots hold the same values: the same keys, each with the
   same type and text. Compared one by one and not by cf_digest, which joins
   the fields and so cannot tell where one of them ends. */
static cf_bool live_same_values(const cf_config* a, const cf_config* b) {
    const cf_keyspace* x = cf_keys(a);
    const cf_keyspace* y = cf_keys(b);
    size_t             i = live_next_value(x, 0);
    size_t             j = live_next_value(y, 0);

    while ((i < cf_ks_count(x)) && (j < cf_ks_count(y))) {
        const cf_entry* e = cf_ks_at(x, i);
        const cf_entry* f = cf_ks_at(y, j);

        if ((cf_key_cmp(e->key, e->keylen, f->key, f->keylen) != 0) ||
            !live_same_value(&e->selected->value, &f->selected->value)) {
            return CF_FALSE;
        }
        i = live_next_value(x, i + 1u);
        j = live_next_value(y, j + 1u);
    }
    return ((i == cf_ks_count(x)) && (j == cf_ks_count(y))) ? CF_TRUE : CF_FALSE;
}

static cf_live_result live_rebuild_once(cf_live* l, cf_error* err) {
    char*      list;
    size_t     list_len;
    cf_config* next = live_build(l, l->current, &list, &list_len, err);

    if (next == NULL) {
        return CF_LIVE_FAILED;
    }
    if (l->rejected != NULL) {
        cf_bool again = live_same_values(next, l->rejected);
        cf_config_free(l->rejected);
        l->rejected = NULL;
        if (again != CF_FALSE) {
            /* The same values as were rolled back from: held, with the
               files' new stamps, so the next poll waits for a change. */
            l->rejected = next;
            live_release(l, list);
            return CF_LIVE_UNCHANGED;
        }
    }
    if (live_same_values(next, l->current) && (list_len == l->restarts_len) &&
        ((list_len == 0u) || (memcmp(list, l->restarts, list_len) == 0))) {
        live_drop_pending(l);
        live_swap(l, next, list, list_len, CF_TRUE);
        return CF_LIVE_UNCHANGED;
    }
    if (l->mode == CF_LIVE_APPROVE) {
        live_drop_pending(l);
        l->pending              = next;
        l->pending_restarts     = list;
        l->pending_restarts_len = list_len;
        return CF_LIVE_PENDING;
    }
    live_swap(l, next, list, list_len, CF_FALSE);
    return CF_LIVE_SWAPPED;
}

/* One event to the reloads' log, if there is one and it is loud enough. */
static void live_event(const cf_live* l, cf_log_level level, const char* event,
                       cf_code code, const char* key, const char* source,
                       const char* message) {
    cf_log_event e;

    if ((l->log == NULL) || (level < l->log_min)) {
        return;
    }
    e.size        = sizeof e;
    e.level       = level;
    e.event       = event;
    e.code        = code;
    e.key         = key;
    e.source      = source;
    e.message     = message;
    e.previous    = l->previous;
    e.fingerprint = l->fingerprint;
    l->log(l->log_user, &e);
}

static void live_log(const cf_live* l, cf_log_level level, const char* event,
                     cf_code code, const char* key, const char* message) {
    live_event(l, level, event, code, key, NULL, message);
}

/* One "key-changed" event for each key `fn` is called with: the key and
   where its new value comes from, in a fixed sentence and never the
   value itself, so that a secret needs no case of its own. */
typedef struct live_changed {
    const cf_live*   l;
    const cf_config* next;
} live_changed;

/* public signature: cf_diff_fn fixes it */
/* cppcheck-suppress constParameterCallback */
static cf_bool live_key_changed(void* ctx, const char* key, size_t klen, cf_change kind,
                                const cf_candidate* before, const cf_candidate* after) {
    const live_changed* c = (const live_changed*)ctx;
    char                name[CF_KEY_MAX];
    const char*         what;

    (void)before;
    if (klen >= sizeof name) {
        klen = sizeof name - 1u;
    }
    (void)memcpy(name, key, klen);
    name[klen] = '\0';
    switch (kind) {
    case CF_CHANGE_ADDED:
        what = "added";
        break;
    case CF_CHANGE_REMOVED:
        what = "removed";
        break;
    case CF_CHANGE_VALUE:
        what = "changed";
        break;
    case CF_CHANGE_ORIGIN:
    default:
        what = "same value, from another source";
        break;
    }
    live_event(c->l, CF_LOG_DEBUG, "key-changed", CF_OK, name,
               (after != NULL) ? cfi_source_name(c->next, after) : NULL, what);
    return CF_TRUE;
}

/* Only with a sink that asked for debug: otherwise no pass is made. */
static void live_log_changes(const cf_live* l, const cf_config* old,
                             const cf_config* next) {
    live_changed c;

    if ((l->log == NULL) || (l->log_min > CF_LOG_DEBUG)) {
        return;
    }
    c.l    = l;
    c.next = next;
    (void)cf_diff(old, next, live_key_changed, &c);
}

/* Each key the swap kept at its running value: one line apiece, so a
   restart's reason is in the log as well as in cf_live_restarts. */
static void live_log_restarts(const cf_live* l) {
    char        msg[CF_MESSAGE_MAX];
    char        key[CF_KEY_MAX];
    const char* p = l->restarts;

    while ((p != NULL) && (*p != '\0')) {
        size_t      n;
        const char* nl;
        nl = strchr(p, '\n');
        n  = (nl != NULL) ? (size_t)(nl - p) : strlen(p);
        if (n >= sizeof key) {
            n = sizeof key - 1u;
        }
        (void)memcpy(key, p, n);
        key[n] = '\0';
        (void)cf_fmt(msg, sizeof msg,
                     "'%s' changed and keeps its running value until a restart", key);
        live_log(l, CF_LOG_WARN, "restart-pending", CF_OK, key, msg);
        p = (nl != NULL) ? (nl + 1) : NULL;
    }
}

/* What a rebuild or an approval did, for the status, and the error for
   the caller who asked for one. */
static cf_live_result live_record(cf_live* l, cf_live_result r, cf_bool rebuilt,
                                  cf_error* err) {
    live_lock(l);
    l->status.reloads += rebuilt ? 1u : 0u;
    l->status.last       = r;
    l->status.pending    = (l->pending != NULL) ? CF_TRUE : CF_FALSE;
    l->status.generation = l->generation;
    if (r == CF_LIVE_FAILED) {
        ++l->status.failures;
        cf_error_copy(&l->last_error, &l->scratch);
    }
    live_unlock(l);
    if (r == CF_LIVE_FAILED) {
        cf_error_copy(err, &l->scratch);
        live_log(l, CF_LOG_ERROR, "reload-failed", (cf_code)l->scratch.code,
                 (l->scratch.key[0] != '\0') ? l->scratch.key : NULL,
                 l->scratch.message);
    } else if (l->log != NULL) {
        if (r == CF_LIVE_ROLLED_BACK) {
            /* logged by live_rollback, with its reason */
        } else if (r == CF_LIVE_SWAPPED) {
            char fp[24];
            char msg[96];
            (void)cf_fingerprint_format(l->fingerprint, fp, sizeof fp);
            (void)cf_fmt(msg, sizeof msg, "generation %U serving, %s",
                         l->status.generation, fp);
            live_log(l, CF_LOG_INFO, "reload", CF_OK, NULL, msg);
            live_log_restarts(l);
        } else if (r == CF_LIVE_PENDING) {
            live_log(l, CF_LOG_INFO, "reload-pending", CF_OK, NULL,
                     "a change waits for approval");
        } else {
            live_log(l, CF_LOG_DEBUG, "reload", CF_OK, NULL, "nothing changed");
        }
    } else {
        /* every other case needs nothing */
    }
    return r;
}

/* Readers get the kept snapshot again. The one rolled back from is held
   as `rejected`, its stamps the files' as they are now. */
static cf_live_result live_rollback(cf_live* l, const char* reason, cf_error* err) {
    cf_config* from;
    char*      from_list;
    char       msg[CF_MESSAGE_MAX];
    cf_u64     gen;

    live_lock(l);
    from            = l->current;
    from_list       = l->restarts;
    l->current      = l->kept;
    l->restarts     = l->kept_restarts;
    l->restarts_len = l->kept_restarts_len;
    l->generation += 1u;
    (void)cf_ref_inc(&l->gen32);
    (void)cf_ref_inc(&l->epoch);
    l->status.probation = CF_FALSE;
    ++l->status.rollbacks;
    gen = l->generation;
    live_unlock(l);
    l->kept              = NULL;
    l->kept_restarts     = NULL;
    l->kept_restarts_len = 0;
    l->left              = 0;
    l->previous          = l->fingerprint;
    l->fingerprint       = cf_fingerprint(l->current);
    cf_config_free(l->rejected);
    l->rejected = from; /* a reader holding it keeps it */
    live_release(l, from_list);
    live_watch(l);
    (void)cf_fmt(msg, sizeof msg, "generation %U serving the snapshot before: %s",
                 l->generation,
                 ((reason != NULL) && (reason[0] != '\0')) ? reason : "rolled back");
    live_log(l, CF_LOG_WARN, "reload-rolled-back", CF_OK, NULL, msg);
    if (l->swapped != NULL) {
        l->swapped(l->swapped_user, gen, from, l->current);
    }
    return live_record(l, CF_LIVE_ROLLED_BACK, CF_FALSE, err);
}

static void live_confirm(cf_live* l) {
    live_drop_kept(l);
    live_lock(l);
    l->status.probation = CF_FALSE;
    live_unlock(l);
    live_log(l, CF_LOG_INFO, "reload-confirmed", CF_OK, NULL,
             "probation over; the snapshot before is released");
}

/* One poll of a probation: ask the health function, then count. */
static cf_live_result live_probation(cf_live* l, cf_error* err) {
    if (l->kept == NULL) {
        return CF_LIVE_UNCHANGED;
    }
    if (l->health != NULL) {
        cf_config* c   = cf_live_get(l);
        cf_error   why = CF_ERROR_INIT;
        cf_bool    ok  = l->health(l->health_user, c, &why);
        cf_config_free(c);
        if (!ok) {
            cf_live_result r = live_rollback(
                l, (why.message[0] != '\0') ? why.message : "unhealthy", err);
            cf_error_clear(&why);
            return r;
        }
    }
    if (l->left > 0u) {
        --l->left;
    }
    if (l->left == 0u) {
        live_confirm(l);
    }
    return CF_LIVE_UNCHANGED;
}

static cf_live_result live_rebuild(cf_live* l, cf_error* err) {
    cf_error_clear(&l->scratch);
    l->scratch.size = sizeof l->scratch;
    return live_record(l, live_rebuild_once(l, &l->scratch), CF_TRUE, err);
}

/* ------------------------------------------------------------------ *
 * The interface
 * ------------------------------------------------------------------ */

cf_live* cf_live_open(cf_live_mode mode, cf_live_build_fn build, cf_live_check_fn check,
                      void* user, const cf_allocator* a, cf_error* err) {
    cf_live_options o = CF_LIVE_OPTIONS_INIT;

    o.mode       = mode;
    o.build      = build;
    o.build_user = user;
    o.check      = check;
    o.check_user = user;
    o.allocator  = a;
    return cf_live_open_with(&o, err);
}

/* cf_live_options as 1.0 has it: the smallest a caller may pass, and
   the end past which a member is read only where o->size reaches it.
   1.1's first member is a pointer, so it starts past 1.0's padding. */
typedef struct live_options_1_0 {
    size_t              size;
    cf_live_mode        mode;
    cf_live_build_fn    build;
    void*               build_user;
    cf_live_check_fn    check;
    void*               check_user;
    const cf_allocator* allocator;
    cf_log_fn           log;
    void*               log_user;
    cf_log_level        log_min;
} live_options_1_0;
#define LIVE_OPTIONS_SIZE_1_0 sizeof(live_options_1_0)
#define LIVE_OPTIONS_HAS(o, m)                                                         \
    (offsetof(cf_live_options, m) >= LIVE_OPTIONS_SIZE_1_0 &&                          \
     (o)->size >= offsetof(cf_live_options, m) + sizeof((o)->m))

cf_live* cf_live_open_with(const cf_live_options* o, cf_error* err) {
    cf_live*            l;
    char*               list;
    size_t              list_len;
    const cf_allocator* a;
    cf_live_mode        mode;
    cf_live_build_fn    build;

    if ((o == NULL) || (o->size < LIVE_OPTIONS_SIZE_1_0)) {
        (void)cf_error_set(
            err, CF_E_CAPABILITY, NULL, NULL,
            "no reload options, or options without CF_LIVE_OPTIONS_INIT");
        return NULL;
    }
    a     = o->allocator;
    mode  = o->mode;
    build = o->build;
    if (a == NULL) {
        a = cf_default_allocator();
    }
    if ((build == NULL) || (a == NULL)) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL, "%s",
                           (build == NULL) ? "no build function to reload with"
                                           : "no allocator for the reloads");
        return NULL;
    }
    if ((mode != CF_LIVE_MANUAL) && (mode != CF_LIVE_APPROVE) &&
        (mode != CF_LIVE_AUTO)) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL, "%d is not a reload mode",
                           (int)mode);
        return NULL;
    }
    l = (cf_live*)a->alloc(a->ctx, sizeof *l);
    if (l == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for the reloads");
        return NULL;
    }
    (void)memset(l, 0, sizeof *l);
    l->a          = a;
    l->mode       = mode;
    l->build      = build;
    l->build_user = o->build_user;
    l->check      = o->check;
    l->check_user = o->check_user;
    l->log        = o->log;
    l->log_user   = o->log_user;
    l->log_min    = o->log_min;
    if (LIVE_OPTIONS_HAS(o, probation)) {
        l->health      = o->health;
        l->health_user = o->health_user;
        l->probation   = o->probation;
    }
    /* A struct that ends at `probation` has bytes where `settle` came to be:
       its padding, which holds anything. Its size is the same with them and
       without, so only the member after says that the caller's struct has it. */
    if (LIVE_OPTIONS_HAS(o, swapped)) {
        l->settle = o->settle;
    }
    if (LIVE_OPTIONS_HAS(o, swapped_user)) {
        l->swapped      = o->swapped;
        l->swapped_user = o->swapped_user;
    }
    cf_ref_init(&l->ticket_next, 0);
    cf_ref_init(&l->ticket_serving, 0);
    cf_ref_init(&l->gen32, 1);
    cf_ref_init(&l->epoch, 0);
    cf_ref_init(&l->driving, 0);
    l->current = live_build(l, NULL, &list, &list_len, err);
    if (l->current == NULL) {
        a->release(a->ctx, l);
        return NULL;
    }
    l->generation        = 1;
    l->fingerprint       = cf_fingerprint(l->current);
    l->previous          = l->fingerprint;
    l->status.size       = sizeof l->status;
    l->status.generation = 1;
    l->status.last       = CF_LIVE_SWAPPED;
    cf_error_clear(&l->last_error);
    l->last_error.size = sizeof l->last_error;
    if (mode != CF_LIVE_MANUAL) {
        live_watch(l);
    }
    return l;
}

void cf_live_close(cf_live* l) {
    if (l == NULL) {
        return;
    }
    live_drop_pending(l);
    live_drop_kept(l);
    cf_error_clear(&l->last_error);
    cf_error_clear(&l->scratch);
    cf_config_free(l->rejected);
    cf_watcher_close(l->watcher);
    cf_config_free(l->current);
    live_release(l, l->restarts);
    l->a->release(l->a->ctx, l);
}

cf_config* cf_live_get(cf_live* l) {
    cf_config* c;

    if (l == NULL) {
        return NULL;
    }
    live_lock(l);
    c = l->current;
    cf_config_ref(c);
    live_unlock(l);
    return c;
}

/* cf_live_get, with the epoch and the generation of the same moment. */
static cf_config* live_get_epoch(cf_live* l, cf_i32* epoch, cf_u64* gen) {
    cf_config* c;

    live_lock(l);
    c = l->current;
    cf_config_ref(c);
    *epoch = cf_ref_get(&l->epoch);
    *gen   = l->generation;
    live_unlock(l);
    return c;
}

/* A worker's cached snapshot (Y-11, D-193). `held` is a reference the
   reader owns; `epoch` the live's epoch when it was taken. */
struct cf_live_reader {
    cf_live*   l;
    cf_config* held;
    cf_i32     epoch;
    cf_u64     gen;
};

cf_live_reader* cf_live_reader_open(cf_live* l, cf_error* err) {
    cf_live_reader* r;

    if (l == NULL) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL, "no cf_live to read");
        return NULL;
    }
    r = (cf_live_reader*)l->a->alloc(l->a->ctx, sizeof *r);
    if (r == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL,
                           "no room for a cf_live_reader");
        return NULL;
    }
    r->l     = l;
    r->held  = NULL;
    r->epoch = 0;
    r->gen   = 0;
    return r;
}

const cf_config* cf_live_reader_get(cf_live_reader* r) {
    cf_config* next;

    if (r == NULL) {
        return NULL;
    }
    /* The one shared access while nothing changed: a load. A change
       after it leaves `held` valid (the reader owns it) and is seen at
       the next call, which is all "borrowed until the next call" asks. */
    if ((r->held != NULL) && (cf_ref_get(&r->l->epoch) == r->epoch)) {
        return r->held;
    }
    next = live_get_epoch(r->l, &r->epoch, &r->gen);
    cf_config_free(r->held);
    r->held = next;
    return next;
}

cf_u64 cf_live_reader_generation(const cf_live_reader* r) {
    return ((r == NULL) || (r->held == NULL)) ? 0u : r->gen;
}

void cf_live_reader_release(cf_live_reader* r) {
    if (r == NULL) {
        return;
    }
    cf_config_free(r->held);
    r->held = NULL;
    r->gen  = 0;
}

void cf_live_reader_close(cf_live_reader* r) {
    const cf_allocator* a;

    if (r == NULL) {
        return;
    }
    cf_live_reader_release(r);
    a = r->l->a;
    a->release(a->ctx, r);
}

/* Guarantee: strong. A failed rebuild keeps the snapshot serving. */
static cf_live_result live_poll_body(cf_live* l, cf_error* err) {
    const cf_config* watched;

    /* Probation counts in every mode: a MANUAL program polls for it. */
    if (live_probation(l, err) == CF_LIVE_ROLLED_BACK) {
        return CF_LIVE_ROLLED_BACK;
    }
    if (l->mode == CF_LIVE_MANUAL) {
        return CF_LIVE_UNCHANGED;
    }
    /* A change waiting for approval is the newest the program knows of,
       so an edit after it replaces it rather than being lost behind it;
       after a rollback, the files as they were rolled back from. */
    watched = (l->pending != NULL)    ? l->pending
              : (l->rejected != NULL) ? l->rejected
                                      : l->current;
    if (!cf_changed(watched)) {
        return CF_LIVE_UNCHANGED;
    }
    /* A change seen is read `settle` polls later, whatever else is
       written meanwhile: a burst is read once, at its end. */
    if (l->settle > 0u) {
        if (l->settling == 0u) {
            l->settling = l->settle;
            live_log(l, CF_LOG_DEBUG, "reload", CF_OK, NULL,
                     "a change is seen and left to settle");
            return CF_LIVE_UNCHANGED;
        }
        if (--l->settling > 0u) {
            return CF_LIVE_UNCHANGED;
        }
    }
    return live_rebuild(l, err);
}

/* Guarantee: strong. A failed rebuild keeps the snapshot serving. */
static cf_live_result live_reload_body(cf_live* l, cf_error* err) {
    /* Asked for, so a retry: values a rollback came from may come back. */
    cf_config_free(l->rejected);
    l->rejected = NULL;
    return live_rebuild(l, err);
}

const cf_config* cf_live_pending(const cf_live* l) {
    return (l != NULL) ? l->pending : NULL;
}

/* Guarantee: strong. A pending swap is whole. */
static cf_live_result live_approve_body(cf_live* l, cf_error* err) {
    if (l->pending == NULL) {
        return CF_LIVE_UNCHANGED;
    }
    live_swap(l, l->pending, l->pending_restarts, l->pending_restarts_len, CF_FALSE);
    l->pending              = NULL;
    l->pending_restarts     = NULL;
    l->pending_restarts_len = 0;
    return live_record(l, CF_LIVE_SWAPPED, CF_FALSE, err);
}

/* Guarantee: nothrow. Drops the pending snapshot. */
static void live_reject_body(cf_live* l) {
    live_drop_pending(l);
    live_lock(l);
    l->status.pending = CF_FALSE;
    l->status.last    = CF_LIVE_UNCHANGED;
    live_unlock(l);
}

/* Guarantee: strong. The old snapshot is back whole on success. */
static cf_live_result live_rollback_body(cf_live* l, const char* reason,
                                         cf_error* err) {
    if (l->kept == NULL) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                           "no swap is on probation, so none to roll back");
        return CF_LIVE_FAILED;
    }
    return live_rollback(l, reason, err);
}

/* Guarantee: strong. False changes nothing. */
static cf_bool live_confirm_body(cf_live* l) {
    if (l->kept == NULL) {
        return CF_FALSE;
    }
    live_confirm(l);
    return CF_TRUE;
}

/* One guarded dispatcher holds the full extent of each operation, including
   watcher waits and callbacks. None of the bodies acquires the guard again. */
typedef enum live_operation {
    LIVE_POLL,
    LIVE_WAIT,
    LIVE_RELOAD,
    LIVE_APPROVE,
    LIVE_REJECT,
    LIVE_ROLLBACK,
    LIVE_CONFIRM,
    LIVE_COMMIT
} live_operation;

static cf_live_result live_edit(cf_live* l, cf_edit* e, const char* note,
                                cf_error* err) {
    cf_live_result r = CF_LIVE_FAILED;

    if (cf_edit_commit(e, note, err) != CF_FALSE) {
        r = live_reload_body(l, err);
    } else {
        live_log(l, CF_LOG_ERROR, "edit-refused",
                 (err != NULL) ? (cf_code)err->code : CF_E_POLICY,
                 ((err != NULL) && (err->key[0] != 0)) ? err->key : NULL,
                 (err != NULL) ? err->message : "an edit was refused");
    }
    return r;
}

static cf_live_result live_drive(cf_live* l, live_operation op, long timeout_ms,
                                 const char* text, cf_edit* e, cf_error* err) {
    static const char* const name[] = {"poll",   "wait",     "reload",  "approve",
                                       "reject", "rollback", "confirm", "commit"};
    cf_live_result           r      = CF_LIVE_FAILED;

    const char* missing = (op == LIVE_WAIT)       ? "poll"
                          : (op == LIVE_ROLLBACK) ? "roll back"
                                                  : NULL;

    if (live_enter(l, name[op], missing, err) != CF_FALSE) {
        switch (op) {
        case LIVE_WAIT:
        case LIVE_POLL:
            if ((op == LIVE_WAIT) && (l->watcher != NULL) &&
                (l->mode != CF_LIVE_MANUAL)) {
                (void)cf_watcher_wait(l->watcher, timeout_ms);
            }
            r = live_poll_body(l, err);
            break;
        case LIVE_RELOAD:
            r = live_reload_body(l, err);
            break;
        case LIVE_APPROVE:
            r = live_approve_body(l, err);
            break;
        case LIVE_REJECT:
            live_reject_body(l);
            break;
        case LIVE_ROLLBACK:
            r = live_rollback_body(l, text, err);
            break;
        case LIVE_CONFIRM:
            /* Only the wrapper reads this status; confirming does not swap. */
            r = live_confirm_body(l) ? CF_LIVE_SWAPPED : CF_LIVE_UNCHANGED;
            break;
        case LIVE_COMMIT:
            r = live_edit(l, e, text, err);
            break;
        default:
            break;
        }
        live_leave(l);
    } else if (op == LIVE_COMMIT) {
        cf_edit_abort(e);
    } else {
        /* A refused drive has no edit to dispose of. */
    }
    return r;
}

cf_live_result cf_live_poll(cf_live* l, cf_error* err) {
    return live_drive(l, LIVE_POLL, 0L, NULL, NULL, err);
}

cf_live_result cf_live_reload(cf_live* l, cf_error* err) {
    return live_drive(l, LIVE_RELOAD, 0L, NULL, NULL, err);
}

cf_live_result cf_live_wait(cf_live* l, long timeout_ms, cf_error* err) {
    return live_drive(l, LIVE_WAIT, timeout_ms, NULL, NULL, err);
}

cf_live_result cf_live_approve(cf_live* l, cf_error* err) {
    return live_drive(l, LIVE_APPROVE, 0L, NULL, NULL, err);
}

void cf_live_reject(cf_live* l) {
    (void)live_drive(l, LIVE_REJECT, 0L, NULL, NULL, NULL);
}

cf_live_result cf_live_rollback(cf_live* l, const char* reason, cf_error* err) {
    return live_drive(l, LIVE_ROLLBACK, 0L, reason, NULL, err);
}

cf_bool cf_live_confirm(cf_live* l) {
    return (live_drive(l, LIVE_CONFIRM, 0L, NULL, NULL, NULL) == CF_LIVE_SWAPPED)
               ? CF_TRUE
               : CF_FALSE;
}

/* cf_live_status as 1.0 has it: the smallest a caller may pass, the
   offset just past `pending`. */
#define LIVE_STATUS_SIZE_1_0 offsetof(cf_live_status, rollbacks)

cf_live_result cf_live_commit(cf_live* l, cf_edit* e, const char* note, cf_error* err) {
    cf_live_result r = CF_LIVE_FAILED;

    if (l == NULL) {
        cf_edit_abort(e);
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL, "no reloads to commit to");
    } else {
        r = live_drive(l, LIVE_COMMIT, 0L, note, e, err);
    }
    return r;
}

cf_bool cf_live_status_get(cf_live* l, cf_live_status* out) {
    size_t n;

    if ((l == NULL) || (out == NULL) || (out->size < LIVE_STATUS_SIZE_1_0)) {
        return CF_FALSE;
    }
    n = (out->size < sizeof *out) ? out->size : sizeof *out;
    live_lock(l);
    /* Everything after `size`, as far as both structs reach. */
    (void)memcpy((char*)out + sizeof out->size,
                 (const char*)&l->status + sizeof out->size, n - sizeof out->size);
    live_unlock(l);
    return CF_TRUE;
}

cf_bool cf_live_last_error(cf_live* l, cf_error* err) {
    cf_bool failed;

    if (l == NULL) {
        return CF_FALSE;
    }
    live_lock(l);
    failed = (l->status.failures > 0u) ? CF_TRUE : CF_FALSE;
    if (failed != CF_FALSE) {
        cf_error_copy(err, &l->last_error);
    }
    live_unlock(l);
    if (!failed && (err != NULL)) {
        cf_error_clear(err);
    }
    return failed;
}

cf_u64 cf_live_generation(cf_live* l) {
    if (l == NULL) {
        return 0;
    }
    return (cf_u64)(cf_u32)cf_ref_get(&l->gen32);
}

size_t cf_live_restarts(const cf_live* l, char* buf, size_t cap) {
    size_t n;

    if ((l == NULL) || (l->restarts == NULL)) {
        if ((buf != NULL) && (cap > 0u)) {
            buf[0] = '\0';
        }
        return 0;
    }
    n = l->restarts_len;
    if ((buf != NULL) && (cap > 0u)) {
        size_t k = (n < (cap - 1u)) ? n : (cap - 1u);
        (void)memcpy(buf, l->restarts, k);
        buf[k] = '\0';
    }
    return n;
}

#else /* !CF_WITH_LIVE */

/* No cf_live is ever made, so every call that takes one is given NULL and does
   what it does for NULL. */

static cf_live_result live_without(cf_error* err) {
    (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                       "reloading a configuration needs CF_WITH_LIVE, and this build "
                       "was compiled without it");
    return CF_LIVE_FAILED;
}

cf_live* cf_live_open(cf_live_mode mode, cf_live_build_fn build, cf_live_check_fn check,
                      void* user, const cf_allocator* a, cf_error* err) {
    (void)mode;
    (void)build;
    (void)check;
    (void)user;
    (void)a;
    (void)live_without(err);
    return NULL;
}

cf_live* cf_live_open_with(const cf_live_options* o, cf_error* err) {
    (void)o;
    (void)live_without(err);
    return NULL;
}

void cf_live_close(cf_live* l) {
    (void)l;
}

cf_config* cf_live_get(cf_live* l) {
    (void)l;
    return NULL;
}

cf_live_reader* cf_live_reader_open(cf_live* l, cf_error* err) {
    (void)l;
    (void)live_without(err);
    return NULL;
}

const cf_config* cf_live_reader_get(cf_live_reader* r) {
    (void)r;
    return NULL;
}

cf_u64 cf_live_reader_generation(const cf_live_reader* r) {
    (void)r;
    return 0u;
}

void cf_live_reader_release(cf_live_reader* r) {
    (void)r;
}

void cf_live_reader_close(cf_live_reader* r) {
    (void)r;
}

const cf_config* cf_live_pending(const cf_live* l) {
    (void)l;
    return NULL;
}

cf_live_result cf_live_poll(cf_live* l, cf_error* err) {
    (void)l;
    return live_without(err);
}

cf_live_result cf_live_reload(cf_live* l, cf_error* err) {
    (void)l;
    return live_without(err);
}

cf_live_result cf_live_wait(cf_live* l, long timeout_ms, cf_error* err) {
    (void)l;
    (void)timeout_ms;
    return live_without(err);
}

cf_live_result cf_live_approve(cf_live* l, cf_error* err) {
    (void)l;
    return live_without(err);
}

void cf_live_reject(cf_live* l) {
    (void)l;
}

cf_live_result cf_live_rollback(cf_live* l, const char* reason, cf_error* err) {
    (void)l;
    (void)reason;
    return live_without(err);
}

cf_bool cf_live_confirm(cf_live* l) {
    (void)l;
    return CF_FALSE;
}

cf_live_result cf_live_commit(cf_live* l, cf_edit* e, const char* note, cf_error* err) {
    (void)l;
    (void)note;
    cf_edit_abort(e);
    return live_without(err);
}

cf_bool cf_live_status_get(cf_live* l, cf_live_status* out) {
    (void)l;
    (void)out;
    return CF_FALSE;
}

cf_bool cf_live_last_error(cf_live* l, cf_error* err) {
    (void)l;
    (void)err;
    return CF_FALSE;
}

cf_u64 cf_live_generation(cf_live* l) {
    (void)l;
    return 0u;
}

size_t cf_live_restarts(const cf_live* l, char* buf, size_t cap) {
    (void)l;
    if (buf != NULL && cap > 0u) {
        buf[0] = '\0';
    }
    return 0u;
}

#endif /* CF_WITH_LIVE */
