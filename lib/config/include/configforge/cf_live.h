/*
 * cf_live.h - a configuration that reloads, under a mode the program
 * chooses.
 *
 * cf_changed and cf_watcher say a file moved on; what to do then is a
 * rebuild, a check and a swap that readers on other threads must not
 * see half done. cf_live is that, once, so every program does not write
 * it again:
 *
 *     static cf_builder* build(void* user) {
 *         cf_builder* b = cf_app_builder("myapp", 0, NULL);
 *         cf_builder_int(b, "server.port", 8080, 1, 65535, CF_RESTART);
 *         cf_builder_text(b, "log.level", "info", 0);
 *         return b;
 *     }
 *
 *     cf_live* live = cf_live_open(CF_LIVE_AUTO, build, NULL, NULL, NULL, &err);
 *
 *     on any thread, for each request:
 *         cf_config* cfg = cf_live_get(live);
 *         ... read cfg ...
 *         cf_config_free(cfg);
 *
 *     on one thread, in the event loop or a timer:
 *         cf_live_poll(live, &err);
 *
 * Three modes:
 *
 *   CF_LIVE_MANUAL   nothing reloads until cf_live_reload is called -
 *                    an admin command, a SIGHUP.
 *   CF_LIVE_APPROVE  a change is noticed and built, then waits:
 *                    cf_live_pending shows it, cf_live_approve swaps it
 *                    in, cf_live_reject drops it. An operator, or a
 *                    Doctor preflight in `check`, decides.
 *   CF_LIVE_AUTO     a change is noticed, built, checked and swapped.
 *
 * Still no thread and no callback from a thread of the library's: the
 * caller's loop calls cf_live_poll, or cf_live_wait where it has none.
 * A build or a check that fails leaves the running snapshot in place,
 * and the error says why - a reload never makes a program worse.
 *
 * A key defined CF_RESTART cannot change while the program runs: the
 * port it listens on, the size of a pool it allocated. Its new value
 * does not reach readers; the running one is kept as the top source,
 * named "running", so explain() shows both - the file's new value
 * shadowed, the running one selected - and cf_live_restarts lists the
 * keys waiting for a restart.
 * A declared scalar list is held as a whole, including its count, when
 * any member changes. Its resolved values are not appended or expanded
 * again. The held members remain pinned in derived views of that
 * snapshot; a fresh build after restart reads the new list normally.
 *
 * Probation: a swap a program cannot vouch for until it has run on it -
 * a pool that connects, a route that answers. With `probation` set in
 * cf_live_options, the snapshot a swap replaced is kept, and for that
 * many polls the new one is on probation: cf_live_rollback returns
 * readers to the kept one, a `health` function asked at each of those
 * polls does it by answering CF_FALSE, and cf_live_confirm, or the last
 * of the polls, releases it. The library has no clock - C89 has none
 * worth the name - so the program's own poll interval is the unit: ten
 * polls a second apart is ten seconds. A swap during probation keeps the
 * snapshot that was last confirmed, not the one under suspicion, and
 * starts the count again. The files that were rolled back from still say
 * what they said, so the values they build to are not swapped in again:
 * a poll rebuilds them, finds the rejected values and stays where it is,
 * until a file says something else. cf_live_reload is asked for, so it is
 * a retry and may swap them in again.
 *
 * cf_live_get may be called from any thread, at any time - in a build
 * with threads: a CF_SINGLE_THREADED build (cf_has_feature reports
 * "single-threaded") has one. The others belong to one thread at a
 * time, the one that drives the reloads. A second one at the same
 * moment is refused with CF_LIVE_FAILED and CF_E_POLICY, and changes
 * nothing.
 */

#ifndef CONFIGFORGE_CF_LIVE_H
#define CONFIGFORGE_CF_LIVE_H

#include "configforge/cf_port.h"
#include "configforge/cf_error.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_log.h"

#ifdef __cplusplus
extern "C" {
#endif

struct cf_config;
struct cf_builder;

typedef struct cf_live cf_live;

typedef enum cf_live_mode {
    CF_LIVE_MANUAL  = 0,
    CF_LIVE_APPROVE = 1,
    CF_LIVE_AUTO    = 2
} cf_live_mode;

/* What a poll, a reload or an approval did. */
typedef enum cf_live_result {
    CF_LIVE_FAILED      = -1, /* refused or failed; the running one stays */
    CF_LIVE_UNCHANGED   = 0,  /* nothing to do                           */
    CF_LIVE_SWAPPED     = 1,  /* readers now get the new snapshot        */
    CF_LIVE_PENDING     = 2,  /* built, and waiting for cf_live_approve  */
    CF_LIVE_ROLLED_BACK = 3   /* readers have the snapshot before the
                                 last swap again (1.1)                   */
} cf_live_result;

/* A builder for the next snapshot: the same sources and contract each
   call. It is consumed whether or not it creates. */
typedef struct cf_builder* (*cf_live_build_fn)(void* user);

/* Asked about each snapshot before readers can get it, the first one
   included; CF_FALSE, with `err` saying why, refuses it. `running` is
   NULL for the first. A preflight (cf_doctor_check), a policy of the
   program's, a log line. */
typedef cf_bool (*cf_live_check_fn)(void* user, const struct cf_config* running,
                                    const struct cf_config* next, cf_error* err);

/* Asked at each poll while a swap is on probation, about the snapshot
   readers have; CF_FALSE, with `err` saying why, rolls it back, and the
   reason is the log's. A test of what the program built on it, not of
   the values: those were the check's. */
typedef cf_bool (*cf_live_health_fn)(void* user, const struct cf_config* running,
                                     cf_error* err);

/* Called on the driving thread, inside poll, reload, wait, approve, rollback
   and commit, after every swap and rollback, once readers can get `next`.
   `generation` is the one `next` has. `prev` may be NULL. `prev` and `next`
   are lent for the call only: a worker that reads a snapshot later takes its
   own with cf_live_get (released with cf_config_free). For posting to the
   program's own workers. Into `l` it may call cf_live_get and
   cf_live_generation; the driving calls are refused: poll, wait, reload,
   approve, rollback and commit with CF_LIVE_FAILED and CF_E_POLICY,
   reject by doing nothing, confirm by returning CF_FALSE. Any other call,
   cf_live_close and cf_live_status_get among them, must not be made from
   it and is not checked. A worker that needs the very snapshot notified
   takes its reference with cf_live_get inside this call; taken later, it
   may be a newer generation. */
typedef void (*cf_live_swap_fn)(void* user, cf_u64 generation,
                                const struct cf_config* prev,
                                const struct cf_config* next);

/* Everything cf_live_open_with takes, so 1.x can add a setting - a
   settle interval for a burst of writes, say - without another open
   function (D-51). Start from CF_LIVE_OPTIONS_INIT, which sets `size`
   and log_min to CF_LOG_INFO, and leaves every other member zero:
   MANUAL, no check, the default allocator, no log. */
typedef struct cf_live_options {
    size_t              size;
    cf_live_mode        mode;
    cf_live_build_fn    build;
    void*               build_user; /* given to build                   */
    cf_live_check_fn    check;      /* may be NULL                      */
    void*               check_user; /* given to check                   */
    const cf_allocator* allocator;  /* NULL: the default                */

    /* Where each reload's result goes (cf_log.h): "reload",
       "reload-pending", "reload-failed", "restart-pending",
       "edit-refused", and at debug a "key-changed" for each key a
       swap changed, before its "reload". Set on every
       builder the build function returns, so the configuration's own
       events go there too. NULL for nowhere. */
    cf_log_fn    log;
    void*        log_user;
    cf_log_level log_min;

    /* 1.1: probation, above. `health` may be NULL; `probation` 0, the
       default, keeps no snapshot and changes nothing. Read only where
       `size` reaches them. */
    cf_live_health_fn health;
    void*             health_user; /* given to health                  */
    unsigned          probation;   /* polls a swap stays on probation  */

    /* 1.3: polls a change waits after it is seen before it is read, so
       that a burst of writes - an editor's save, a deploy copying files
       one by one - is read once, when it is done, rather than half-way.
       0, the default, reads a change at the poll that sees it. */
    unsigned settle;

    /* 1.4: told of every swap and rollback, above. NULL, the default,
       tells nobody. Read only where `size` reaches them. */
    cf_live_swap_fn swapped;
    void*           swapped_user; /* given to swapped                 */
} cf_live_options;

/* clang-format off */
#define CF_LIVE_OPTIONS_INIT {sizeof(cf_live_options), CF_LIVE_MANUAL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, CF_LOG_INFO, NULL, NULL, 0, 0, NULL, NULL}
/* clang-format on */

/* The same, as a call a binding can make: `size`, and every member at
   its default - what the macro sets. A NULL `o` does nothing.
   Guarantee: nothrow. */
CF_API void cf_live_options_init(cf_live_options* o);

/* Builds and checks the first snapshot, and fails as that does. A size
   below 1.0's is refused; NULL options are refused too, since `build` is
   required (docs/Architecture.md, "Options with defaults").
   Guarantee: strong. The options are checked before anything is made; a refusal
   or a failed first build leaves nothing behind but `err`. */
CF_NODISCARD CF_API cf_live* cf_live_open_with(const cf_live_options* o, cf_error* err);

/* The shorthand: one `user` for both functions. `check` may be NULL; `a`
   NULL is the default allocator.
   Guarantee: strong. As cf_live_open_with. */
CF_NODISCARD CF_API cf_live* cf_live_open(cf_live_mode mode, cf_live_build_fn build,
                                          cf_live_check_fn check, void* user,
                                          const cf_allocator* a, cf_error* err);

/* Stops the reloads and frees them with the snapshots they hold; a reader's own
   reference to a snapshot outlives it.
   Guarantee: nothrow. A NULL `l` is accepted; `l` is consumed. */
CF_API void cf_live_close(cf_live* l);

/* The current snapshot, with a reference the caller releases with
   cf_config_free. Any thread. A reader keeps the snapshot it got for as
   long as it holds it, so one request sees one configuration.
   Guarantee: nothrow. NULL for a NULL `l`; the reference is the caller's. */
CF_API struct cf_config* cf_live_get(cf_live* l);

/* Under APPROVE and AUTO: if a file of the running snapshot (or of the
   one pending) has changed, rebuild. MANUAL: CF_LIVE_UNCHANGED.
   Guarantee: strong. A failed rebuild keeps serving the snapshot readers had:
   CF_LIVE_FAILED, `err` set, the failure counted in the status. */
CF_API cf_live_result cf_live_poll(cf_live* l, cf_error* err);

/* Rebuild now, in any mode, as if a file had changed: SWAPPED, PENDING
   under APPROVE, or UNCHANGED when the rebuild found the same values
   (the file stamps are refreshed, and no new generation counted).
   Guarantee: strong. As cf_live_poll: a failed reload keeps serving the snapshot it
   had. */
CF_API cf_live_result cf_live_reload(cf_live* l, cf_error* err);

/* cf_live_poll after waiting up to `timeout_ms` for a file to change,
   on a watcher cf_live keeps open on the running snapshot's files. For
   a program with no loop of its own, on a thread it gives to this.
   Where the platform has no watcher, or the snapshot read no file, it
   polls at once: C89 has no portable way to sleep. Under MANUAL there
   is nothing to wait for and it returns UNCHANGED at once, so a thread
   looping on it spins: use cf_live_reload there.
   Guarantee: strong. As cf_live_poll. */
CF_API cf_live_result cf_live_wait(cf_live* l, long timeout_ms, cf_error* err);

struct cf_edit;

/* Commit `e` (cf_edit.h) and reload, in one step: the change an
   administrator made reaches readers the way an edit to a file does,
   through the build, the check and the mode - under APPROVE it waits to
   be approved. CF_LIVE_FAILED, with `err` saying why, when the commit
   was refused, and nothing was written: the log has an "edit-refused"
   event, and the status is not touched, since nothing was reloaded. An
   edit that commits and then fails the build or the check is a failed
   reload like any other. Consumes the edit.
   Guarantee: strong. A refused commit writes nothing and touches no snapshot; one
   that commits and then fails the build or the check keeps serving the snapshot
   readers had, as cf_live_reload. */
CF_NODISCARD CF_API cf_live_result cf_live_commit(cf_live* l, struct cf_edit* e,
                                                  const char* note, cf_error* err);

/* The snapshot waiting for approval, or NULL; it stays the cf_live's.
   Guarantee: nothrow. NULL for a NULL `l`. */
CF_API const struct cf_config* cf_live_pending(const cf_live* l);

/* Makes the pending snapshot the one readers get; CF_LIVE_UNCHANGED when none waits.
   Guarantee: strong. Nothing waiting, or a NULL `l` (FAILED, `err` set), changes
   nothing; otherwise the swap is whole. */
CF_API cf_live_result cf_live_approve(cf_live* l, cf_error* err);

/* Drops the pending snapshot; the running one is untouched.
   Refused while another call drives: does nothing.
   Guarantee: nothrow. A NULL `l` is accepted. */
CF_API void cf_live_reject(cf_live* l);

/* Readers get the snapshot the probationary swap replaced, and the
   probation ends: CF_LIVE_ROLLED_BACK, the generation one more, a
   "reload-rolled-back" event with `reason`. CF_LIVE_FAILED, with `err`
   saying so and nothing else touched, when no swap is on probation.
   `reason` may be NULL. (1.1)
   Guarantee: strong. With no swap on probation nothing is touched; otherwise the
   old snapshot is back whole. */
CF_API cf_live_result cf_live_rollback(cf_live* l, const char* reason, cf_error* err);

/* Ends the probation: the snapshot readers have is the one to keep, and
   the one before it is released. False when none was on probation. A
   "reload-confirmed" event. (1.1) Refused while another call drives:
   does nothing and returns CF_FALSE.
   Guarantee: strong. False changes nothing. */
CF_NODISCARD CF_API cf_bool cf_live_confirm(cf_live* l);

/* How many snapshots readers have been given: 1 after open, one more a
   swap. A reader can tell that what it holds is no longer current.
   Reads an atomic and takes no lock; compare it for equality: it counts
   swaps modulo 2^32.
   Guarantee: nothrow. 0 for a NULL `l`. */
CF_API cf_u64 cf_live_generation(cf_live* l);

/* A worker's handle on `l` (2.7, D-193): it caches the snapshot it was
   last given, so that a call when nothing was swapped writes no shared
   memory, where cf_live_get writes the lock's counters and the
   snapshot's count. Open one a worker, keep it, close it before
   cf_live_close: a reader that outlives its live reads freed memory.
   One thread at a time uses a reader; any number of readers may exist.
   CF_E_CAPABILITY for a NULL `l`, CF_E_MEMORY when it cannot be made.
   Guarantee: strong. NULL changes nothing. */
typedef struct cf_live_reader                      cf_live_reader;
CF_NODISCARD CF_EXPERIMENTAL(2, 7) cf_live_reader* cf_live_reader_open(cf_live*  l,
                                                                       cf_error* err);

/* Releases the held snapshot and frees the reader.
   Guarantee: nothrow. A NULL `r` is accepted. */
CF_EXPERIMENTAL(2, 7) void cf_live_reader_close(cf_live_reader* r);

/* The current snapshot, borrowed: valid until the next call on this
   reader, cf_live_reader_release or cf_live_reader_close; do not free it.
   When no swap or rollback happened since the last call it is the same
   pointer, read with one atomic load and no write.
   Guarantee: nothrow. NULL for a NULL `r`. */
CF_EXPERIMENTAL(2, 7) const struct cf_config* cf_live_reader_get(cf_live_reader* r);

/* The generation of the snapshot the reader holds, as cf_live_status
   counts it; 0 before the first get and after a release.
   Guarantee: nothrow. 0 for a NULL `r`. */
CF_EXPERIMENTAL(2, 7) cf_u64 cf_live_reader_generation(const cf_live_reader* r);

/* Drops the held snapshot, for a worker going idle: a reader that is not
   called pins the snapshot it last saw, however many swaps come after.
   The next get takes the current one.
   Guarantee: nothrow. A NULL `r` is accepted. */
CF_EXPERIMENTAL(2, 7) void cf_live_reader_release(cf_live_reader* r);

/* The CF_RESTART keys whose new value waits for a restart, one a line,
   in `buf` as far as `cap` allows; the length it needs, 0 for none.
   Guarantee: nothrow. Measure-or-write: the text is cut where `cap` ends and is
   terminated; a NULL `buf` stores nothing. */
CF_API size_t cf_live_restarts(const cf_live* l, char* buf, size_t cap);

/* What a health page says about the reloads: how many were tried and
   failed, what the last one did, whether a change waits for approval -
   "running generation 7; the last edit was refused: CFD007 ..." with
   cf_live_last_error - without the program keeping a copy of its own.
   Any thread. */
typedef struct cf_live_status {
    size_t         size;       /* sizeof(cf_live_status) at the call site */
    cf_u64         generation; /* as cf_live_generation                  */
    cf_u64         reloads;    /* rebuilds tried, from poll, reload, wait */
    cf_u64         failures;   /* of those, refused or failed            */
    cf_live_result last;       /* what the last rebuild, approval or
                                  rejection did; UNCHANGED after a
                                  rejection                              */
    cf_bool pending;           /* a change waits for cf_live_approve     */
    /* 1.1 */
    cf_u64  rollbacks; /* swaps undone, by cf_live_rollback or health   */
    cf_bool probation; /* a swap is on probation now                    */
} cf_live_status;

/* Copies the status into `out`, whose `size` the caller sets, as far as
   it reaches (D-51): a caller built against a later, larger struct gets
   what this library has, one built against an earlier gets what it
   asked for. False for a NULL, or a size smaller than 1.0's.
   Guarantee: strong. False writes nothing to `out`; the live is only read. */
CF_NODISCARD CF_API cf_bool cf_live_status_get(cf_live* l, cf_live_status* out);

/* The last failure's error, copied into `err` (cf_error_copy); false,
   and `err` cleared, when no reload has failed. Any thread.
   Guarantee: strong. The live is only read; the copy is the caller's. */
CF_NODISCARD CF_API cf_bool cf_live_last_error(cf_live* l, cf_error* err);

/* Internal: the generation being replaced, as the guess for how many
   candidates the next one's key space will hold (D-76). */
void cfi_builder_expect_like(struct cf_builder* b, const struct cf_config* previous);

/* Internal typed overlay used by reload; not a public derivation API. */
struct cf_config* cfi_config_keep_values(const struct cf_config* base,
                                         const struct cf_config* running,
                                         const char* const* keys, size_t count,
                                         cf_error* err);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_LIVE_H */
