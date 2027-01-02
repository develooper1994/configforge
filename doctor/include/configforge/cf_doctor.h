/*
 * cf_doctor.h - ConfigForge Doctor's rules, as a library.
 *
 * The `doctor` program is this library with a command line around it.
 * A program can run the same rules on itself - at startup, before it
 * serves, a service can refuse a production configuration whose
 * password came from the command line - and a test can assert that a
 * configuration has no findings, without starting a process or writing
 * a report to disk.
 *
 *     cf_doctor* d = cf_doctor_new();
 *     cf_doctor_lint(d, cfg, "production", &err);
 *     for (i = 0; i < cf_doctor_count(d); ++i) {
 *         const cf_finding* f = cf_doctor_finding(d, i);
 *         fprintf(stderr, "%s %s %s: %s\n", f->rule, f->level, f->key, f->message);
 *     }
 *     cf_doctor_free(d);
 *
 * Doctor reads provenance reports and never resolves configuration
 * itself (Doctor.md): linting a cf_config writes its report in memory
 * and reads that, so the rules see exactly what `doctor lint` sees.
 * Findings accumulate across calls on one context until it is freed;
 * a context is used by one thread at a time.
 *
 * A separate library, libconfigforge_doctor, static, and not part of
 * the configuration library: a device that reads configuration does not
 * carry the rules that audit it.
 */

#ifndef CONFIGFORGE_CF_DOCTOR_H
#define CONFIGFORGE_CF_DOCTOR_H

#include "configforge/configforge.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Declarations of a static library: plain extern, never the
   configuration library's CF_API, which in a Windows DLL build would
   import them from a DLL they are not in. */
#define CF_DOCTOR_API extern

typedef struct cf_doctor cf_doctor;

/* One finding. It and its strings belong to the context, each finding
   its own, and stay valid until the next call that adds findings or
   frees the context. `at` is where the value was set, "app.ini:14:3",
   or NULL when the report does not say. */
typedef struct cf_finding {
    const char* rule;  /* "CFD010"                          */
    const char* level; /* "error", "warning" or "info"       */
    const char* key;
    const char* at;
    const char* message;
} cf_finding;

/* A context, or NULL when there is no memory for one. */
CF_DOCTOR_API cf_doctor* cf_doctor_new(void);
CF_DOCTOR_API void       cf_doctor_free(cf_doctor* d);

/* A finding already accepted - "CFD001", "server.port" - so it is
   counted and not reported. cf_doctor_baseline reads them from a file,
   one per line, as `doctor --baseline` does; a missing file is an empty
   baseline. */
CF_DOCTOR_API cf_bool cf_doctor_accept(cf_doctor* d, const char* rule, const char* key);
CF_DOCTOR_API cf_bool cf_doctor_baseline(cf_doctor* d, const char* path, cf_error* err);

/* Where a project disagrees with a rule's default: `level` is "error",
   "warning", "info" or "off", for every profile or only `profile`.
   cf_doctor_severity_file reads a `doctor --severity` file. Neither
   takes effect for findings already recorded. */
CF_DOCTOR_API cf_bool cf_doctor_severity(cf_doctor* d, const char* rule,
                                         const char* level, const char* profile,
                                         cf_error* err);
CF_DOCTOR_API cf_bool cf_doctor_severity_file(cf_doctor* d, const char* path,
                                              cf_error* err);

/* Lint one configuration. A cf_config is reported in memory, with every
   value, so the type and range rules can run; `profile` is the one the
   report states, which some severities depend on, and may be NULL. A
   report - text, or a file - is linted as `doctor lint` lints it, with
   the profile it carries. False with `err` set when the input cannot be
   read; true otherwise, whatever was found. */
CF_DOCTOR_API cf_bool cf_doctor_lint(cf_doctor* d, const cf_config* c,
                                     const char* profile, cf_error* err);
CF_DOCTOR_API cf_bool cf_doctor_lint_report(cf_doctor* d, const char* json, size_t n,
                                            const char* name, cf_error* err);
CF_DOCTOR_API cf_bool cf_doctor_lint_file(cf_doctor* d, const char* path,
                                          cf_error* err);

/* `doctor lint --base B --only-changed`: from now on a lint reports only
   what a change touched - the keys whose candidates differ from the
   report in `path`, or that only one of the two has, and the sources
   those came from - so a large configuration can adopt Doctor one change
   at a time. The rest are counted (cf_doctor_unchanged_count), not
   recorded. A later call replaces the base. (1.2) */
CF_DOCTOR_API cf_bool cf_doctor_only_changed_file(cf_doctor* d, const char* path,
                                                  cf_error* err);
CF_DOCTOR_API size_t  cf_doctor_unchanged_count(const cf_doctor* d);

/* `doctor lint --schema F`: from now on every report is held to the contract in
   `path` too, a JSON Schema as cf_schema_write and `configforge gen schema` write
   it. CFD012 then says which required keys and which with a default a report
   lacks, which of its keys the contract has no name for, and which the contract
   has and the program that wrote the report does not define; a comparison of two
   says of a key that one lacks whether the contract has it. No value is checked:
   the program did, and CFD006 has what it refused. A later call replaces the
   contract. False with `err` set when the file is none. (2.8) */
CF_DOCTOR_API cf_bool cf_doctor_contract_file(cf_doctor* d, const char* path,
                                              cf_error* err);

/* From now on, nothing this context reports shows the value of any
   key, as if each were sensitive: a finding says that a value
   changed, was refused or came from somewhere, not what it is.
   Comparisons still use the values a full report carries. For
   output that goes where the configuration should not, such as a
   pull-request comment. */
CF_DOCTOR_API void cf_doctor_redact_all(cf_doctor* d, cf_bool on);

/* Compare and show the kind of source of each value in drift findings.
   Guarantee: nothrow. A null context is allowed. */
CF_DOCTOR_API void cf_doctor_drift_by_source(cf_doctor* d, cf_bool on);

/* Compare two: what one has and the other lacks, values from sources
   of different kinds, overrides in one and not the other, and every
   value that differs - `doctor diff`. */
CF_DOCTOR_API cf_bool cf_doctor_diff(cf_doctor* d, const cf_config* a,
                                     const cf_config* b, cf_error* err);
CF_DOCTOR_API cf_bool cf_doctor_diff_report(cf_doctor* d, const char* a, size_t an,
                                            const char* aname, const char* b, size_t bn,
                                            const char* bname, cf_error* err);
CF_DOCTOR_API cf_bool cf_doctor_diff_files(cf_doctor* d, const char* a, const char* b,
                                           cf_error* err);

/* A sequence of reports, oldest first - one service's report from each
   deployment - in the order given; a report's own date is not trusted
   to order it. cf_doctor_history_files adds an info finding, rule
   "HISTORY", for each change from one report to the next: a key added
   or removed, now set or no longer set, a value that changed, a value
   that came from another source, and a step that cannot be settled
   because one report has only a digest the other cannot match. `key`
   limits it to one key, NULL for every key. cf_doctor_blame_files adds
   one, rule "BLAME": the report since which `key` has been as the last
   report has it, and what changed there, placed where that report says
   the value was set. Neither puts a value in a message.
   False with `err` set, and nothing found, when a report cannot be
   read, `key` is in none of them, or there is no memory to record the
   result. */
CF_DOCTOR_API cf_bool cf_doctor_history_files(cf_doctor* d, const char* const* paths,
                                              size_t n, const char* key, cf_error* err);
CF_DOCTOR_API cf_bool cf_doctor_blame_files(cf_doctor* d, const char* const* paths,
                                            size_t n, const char* key, cf_error* err);

/* A set of reports, in no order - one host's report each (1.9.0). For
   each key on which they do not all agree, cf_doctor_drift_files adds a
   warning finding, rule "DRIFT", whose message groups the reports by
   what they hold: the values, or only "value 1", "value 2" for a secret
   or under cf_doctor_redact_all, and "absent from" the reports that lack
   the key. A set whose reports cannot all be compared for a key, a digest
   on one side and none of its kind on the other, gets an info finding,
   rule "CFD020", for that key instead. The source of a value is not
   compared. `key` limits it to one key, NULL for every key. False with
   `err` set, and nothing found, when a report cannot be read, there are
   fewer than two reports or more than 1024, `key` is in none of them, or
   there is no memory to record the result. */
CF_DOCTOR_API cf_bool cf_doctor_drift_files(cf_doctor* d, const char* const* paths,
                                            size_t n, const char* key, cf_error* err);

/* How many reports a set takes at most. */
#define CF_DOCTOR_REPORTS_MAX 1024

/* CFD023, a key that no program of a set reads, needs this many reports of it: 0 is
   the default, 3. (2.18)
   Guarantee: nothrow. */
CF_DOCTOR_API void cf_doctor_drift_min_reports(cf_doctor* d, size_t n);

/* Why the last cf_doctor_drift_files left CFD023 undecided, or NULL. (2.18)
   Guarantee: nothrow. */
CF_DOCTOR_API const char* cf_doctor_note(const cf_doctor* d);

/* The findings so far, in the order they were found. */
CF_DOCTOR_API size_t            cf_doctor_count(const cf_doctor* d);
CF_DOCTOR_API const cf_finding* cf_doctor_finding(cf_doctor* d, size_t i);

/* How many at a level - "error", "warning", "info" - or "accepted", for
   the ones the baseline accepted. */
CF_DOCTOR_API size_t cf_doctor_count_at(const cf_doctor* d, const char* level);

/* A level as a threshold: 3 for "error", 2 "warning", 1 "info", 0 "off" and "never",
   -1 for a word that is no level. (2.18)
   Guarantee: nothrow. */
CF_DOCTOR_API int cf_doctor_level_rank(const char* level);

/* Where a finding's or a value's `at` points: the length of its origin in `*len`, and
   the line and column, 0 for none. "app.ini:14:3" is app.ini, 14 and 3; "argv[3]" is
   argv and 3. False for an origin with no position in it; `column` may be NULL. (2.18)
   Guarantee: nothrow. */
CF_DOCTOR_API cf_bool cf_doctor_place(const char* at, size_t* len, long* line,
                                      long* column);

/* Baseline entries that matched nothing: a fix worth noticing, or a
   rule that quietly stopped working. */
CF_DOCTOR_API size_t  cf_doctor_stale_count(const cf_doctor* d);
CF_DOCTOR_API cf_bool cf_doctor_stale(const cf_doctor* d, size_t i, const char** rule,
                                      const char** key);

/* ------------------------------------------------------------------ *
 * Reading a report (2.18)
 *
 * What `doctor dump` and `doctor explain` show, for a program that shows it its own
 * way. Every text is the report's and lives until the report is closed. A sensitive
 * key's value is never among them, nor any value under cf_doctor_redact_all.
 * ------------------------------------------------------------------ */

typedef struct cf_doctor_report cf_doctor_report;

typedef struct cf_doctor_about {
    const char* path;
    const char* mode;        /* "full" or "blind"; or NULL           */
    const char* profile;     /* or NULL                              */
    const char* fingerprint; /* or NULL                              */
    size_t      keys;
    cf_bool     predicted; /* from files, not seen in a process      */
} cf_doctor_about;

typedef struct cf_doctor_key {
    const char* key; /* `n` bytes, with no NUL after them            */
    size_t      n;
    const char* type; /* or NULL                                     */
    cf_bool     sensitive;
    size_t      values; /* how many sources gave it one              */
    size_t      index;  /* of the key in its report                  */
} cf_doctor_key;

typedef struct cf_doctor_value {
    const char* source;      /* or NULL                                   */
    const char* text;        /* "<redacted>" for one that is not shown    */
    const char* at;          /* or NULL                                   */
    const char* outcome;     /* NULL for the one that won                 */
    const char* reason;      /* why it was refused; or NULL               */
    const char* reason_kind; /* one word for it; or NULL                  */
    const char* format;      /* the source's document was read as; or NULL */
    const char* format_how;  /* and how that was chosen; or NULL          */
    cf_bool     is_default;  /* the definition's                          */
} cf_doctor_value;

/* The report in `path`, whose findings go to `d`; `path` is kept and not copied, and
   `d` outlives the report. NULL with `err` set for a file that is none.
   Guarantee: strong. */
CF_DOCTOR_API cf_doctor_report* cf_doctor_report_open(cf_doctor* d, const char* path,
                                                      cf_error* err);
/* Guarantee: nothrow. */
CF_DOCTOR_API void cf_doctor_report_close(cf_doctor_report* r);

/* cf_doctor_lint_file and cf_doctor_diff_files of reports that are open. False for a
   NULL report.
   Guarantee: basic. */
CF_DOCTOR_API cf_bool cf_doctor_report_lint(const cf_doctor_report* r);
CF_DOCTOR_API cf_bool cf_doctor_report_diff(const cf_doctor_report* a,
                                            const cf_doctor_report* b);

/* What it says of itself; its i-th key; the key of that name; and a key's j-th value,
   the one that ranks highest first. False, and `*out` as it was, for a NULL argument
   and for what is not there.
   Guarantee: nothrow. */
CF_DOCTOR_API cf_bool cf_doctor_report_about(const cf_doctor_report* r,
                                             cf_doctor_about*        out);
CF_DOCTOR_API cf_bool cf_doctor_report_key(const cf_doctor_report* r, size_t i,
                                           cf_doctor_key* out);
CF_DOCTOR_API cf_bool cf_doctor_report_find(const cf_doctor_report* r, const char* key,
                                            size_t n, cf_doctor_key* out);
CF_DOCTOR_API cf_bool cf_doctor_report_value(const cf_doctor_report* r,
                                             const cf_doctor_key* k, size_t j,
                                             cf_doctor_value* out);

/* ------------------------------------------------------------------ *
 * Doctor as the gate a reload passes through
 *
 * The preflight a service runs at startup, run again on every snapshot
 * cf_live is about to hand out, so an edit an hour later is refused as
 * the same mistake would have been at startup - before a reader sees
 * it, with the running configuration left serving:
 *
 *     static cf_doctor_gate gate = CF_DOCTOR_GATE_INIT;
 *     cf_live_options       o    = CF_LIVE_OPTIONS_INIT;
 *     gate.profile = "production";
 *     o.mode       = CF_LIVE_AUTO;
 *     o.build      = build;      o.build_user = &app;
 *     o.check      = cf_doctor_live_check;
 *     o.check_user = &gate;
 *     cf_live* live = cf_live_open_with(&o, &err);
 * ------------------------------------------------------------------ */

/* What the gate refuses on. A struct the program fills and
   cf_doctor_live_check reads, so it begins with `size` and 1.x can
   append a member (D-51): start from CF_DOCTOR_GATE_INIT, which sets
   `size` and leaves every other member NULL - the defaults. */
typedef struct cf_doctor_gate {
    size_t      size;
    const char* profile;  /* linted as; NULL for none                 */
    const char* fail_on;  /* "error" (NULL means it) or "warning"      */
    const char* baseline; /* a baseline file, as --baseline; or NULL  */
    const char* severity; /* a severity file, as --severity; or NULL  */
} cf_doctor_gate;

/* clang-format off */
#define CF_DOCTOR_GATE_INIT {sizeof(cf_doctor_gate), NULL, NULL, NULL, NULL}
/* clang-format on */

/* A cf_live_check_fn: `user` is a cf_doctor_gate, or NULL for the
   defaults. Refuses `next` when a finding reaches `fail_on`, the first
   such finding in `err` - "CFD007 error db.password: ..." with where it
   was set as the error's source. A gate that did not start from
   CF_DOCTOR_GATE_INIT - its size is below 1.0's - refuses every
   snapshot, saying so. */
CF_DOCTOR_API cf_bool cf_doctor_live_check(void* user, const cf_config* running,
                                           const cf_config* next, cf_error* err);

/* The rule catalogue (Doctor.md): each rule's id and what it finds. */
CF_DOCTOR_API size_t      cf_doctor_rule_count(void);
CF_DOCTOR_API const char* cf_doctor_rule_id(size_t i);
CF_DOCTOR_API const char* cf_doctor_rule_text(const char* id);

/* The i-th rule that a predicted report turns off, since nothing was observed, or
   NULL after the last. (2.18)
   Guarantee: nothrow. */
CF_DOCTOR_API const char* cf_doctor_predicted_rule(size_t i);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_DOCTOR_H */
