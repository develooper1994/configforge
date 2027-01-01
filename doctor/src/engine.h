/*
 * engine.h - Doctor's engine, shared by the library (engine.c, behind
 * cf_doctor.h) and the command line (doctor.c). Internal: nothing here
 * is installed.
 */

#ifndef CONFIGFORGE_DOCTOR_ENGINE_H
#define CONFIGFORGE_DOCTOR_ENGINE_H

#include <configforge/cf_doctor.h>
#include <configforge/configforge.h>

#define DRIFT_MAX_REPORTS 1024

/* Both arrays come from the report's own arena rather than sitting
   inside the struct. An earlier version held them inline and put 7.7
   megabytes on the stack, which the build's stack budget caught: that
   budget exists so a tool cannot quietly make the library unusable on
   a small target, and it works on the tools too. */

typedef struct cand {
    const char* source;
    const char* value; /* NULL when redacted            */
    const char* at;
    const char* outcome; /* NULL means selected           */
    const char* reason;
    const char* reason_kind; /* NULL from a library before 1.4.1; see doctor_reason */
    const char* digest;
    cf_i64      length;
    cf_bool     world_readable; /* a file every user can read; see CFD007 */
    cf_bool     synthesized;
    cf_bool     is_default; /* the definition's declared default; see CFD017 */
} cand;

typedef struct rkey {
    const char* key;
    size_t      keylen;
    cand*       c;
    size_t      nc;
    const char* selected; /* winning source name           */
    cf_bool     required;
    cf_bool     sensitive;
    cf_bool     hidden; /* sensitive, or --redact-all: no value of it is shown */
    cf_bool     deprecated;
    const char* replaced_by; /* the new name, when it was renamed */
    cf_bool     defined;
    const char* type;
    /* The definition's policy: the sources permitted to supply this
       key, in decreasing precedence. NULL-terminated, NULL if none. */
    const char** policy;
    /* Read coverage: 1 read, 0 never read, -1 the report does not say
       (the program did not track reads). See CFD018. */
    int read;
} rkey;

/* A key by reference, for the index sorted by name: a struct rather
   than a bare pointer, so the array is sized by what it holds. */
typedef struct rkey_ref {
    const rkey* k;
} rkey_ref;

/* One entry of the report's "sources" list. Rank is the library's own:
   lower wins. */
typedef struct rsrc {
    const char* name;
    const char* kind;
    cf_i64      rank;
    /* For a source that read a document: the format it was read as and
       how that was chosen ("named", "extension", "content"). NULL in a
       report from before the library said so. */
    const char* format;
    const char* format_how;
} rsrc;

/* One typed read recorded in the report's "misreads" list. */
typedef struct rmis {
    const char* key;
    const char* kind;
    const char* wanted;
    const char* found;
} rmis;

typedef struct report {
    cf_doctor*  D; /* where its findings go */
    cf_arena*   arena;
    cf_keyspace doc;
    const char* path;
    const char* mode;
    const char* profile;
    cf_bool     predicted;
    const char* fingerprint; /* cf_fingerprint's text, or NULL before 1.1 */
    rkey*       keys;
    size_t      nkeys;
    /* The keys by name, for doctor_find_key's binary search; NULL when
       there was no room, and the search is then the scan it was. diff
       and history look each key of one report up in another, so a scan
       made two 20,000-key reports take seven seconds (bench/). */
    rkey_ref* byname;
    rsrc*     src;
    size_t    nsrc;
    rmis*     mis;
    size_t    nmis;
} report;

/* Findings already accepted, "CFD001 server.port" a line. */
#define MAX_BASELINE 512

#define MAX_BASELINE 512

typedef struct baseline {
    char    id[MAX_BASELINE][16];
    char    key[MAX_BASELINE][CF_KEY_MAX];
    cf_bool matched[MAX_BASELINE];
    size_t  count;
    cf_bool loaded;
} baseline;

/* Where a project disagrees with a rule's default. */
#define MAX_SEVERITY 256

#define MAX_SEVERITY 256

typedef struct severity_line {
    char id[16];
    char level[16];
    char profile[64]; /* empty: every profile */
} severity_line;

/* One finding, as recorded. */
typedef struct dfinding {
    char id[16];
    char level[16];
    char key[CF_KEY_MAX];
    char at[256];
    char msg[512];
    /* What cf_doctor_finding hands out for this one: each finding its
       own, so two can be held at once. */
    cf_finding view;
} dfinding;

/* Everything one run of the rules knows, which the program kept in
   globals while it was only a program: a library has to let two runs
   happen at once. */
struct cf_doctor {
    baseline      base;
    severity_line sev[MAX_SEVERITY];
    size_t        nsev;
    const char*   profile; /* the report being linted, when there is one */
    dfinding*     found;
    size_t        nfound, capfound;
    int           findings, errors, warnings, infos, baselined;

    /* --only-changed (cf_doctor_only_changed_file): the report a change
       is measured from. While a report is linted, `touched` says which of
       its keys differ from the base, and `sources` names the sources of
       those keys, so a finding about a source is kept when the change
       went through it. `unchanged` counts the findings left out. */
    report*       only_base;
    const report* linting;
    cf_bool*      touched;
    const char**  sources;
    size_t        nsources;
    int           unchanged;

    /* cf_doctor_contract_file: what a report is held to beside its own
       definitions. NULL, nothing; the set and its text are in the arena. */
    cf_arena*        contract_arena;
    const cf_defset* contract;

    /* cf_doctor_redact_all: no value of any key is shown. */
    cf_bool redact_all;
    cf_bool by_source;

    /* CFD023: the fewest reports it needs (0: 3), and the one note it
       leaves when it declines. */
    size_t unread_min;
    char   note[200];
};

/* Reading reports. False with `err` set, worded for a person. */
cf_bool doctor_load(report* r, cf_doctor* D, const char* path, cf_error* err);
cf_bool doctor_load_text(report* r, cf_doctor* D, const char* text, size_t n,
                         const char* name, cf_error* err);
void    doctor_release(report* r);

const rkey* doctor_find_key(const report* r, const char* key, size_t n);
/* A candidate's value as a finding or a listing may show it:
   "<redacted>" for a sensitive key, or a value the report left out. */
const char* doctor_shown(const rkey* k, const cand* c);
/* What may be said of why `c` was refused: its reason, or for a
   sensitive key a fixed word, since a report from an older library can
   quote the value in it, unless the report names the reason's kind
   (reason_kind), which says the library wrote it. "invalid" when there
   is none. */
const char* doctor_reason(const rkey* k, const cand* c);
/* The report's entry for the source called `name`, or NULL. */
const rsrc* doctor_find_source(const report* r, const char* name);
cf_bool     doctor_place_of(const char* at, size_t* len, long* pos, long* column);
void        doctor_key_name(const rkey* k, char* buf, size_t cap);

/* The rules over one report, and over two. */
void        doctor_lint_reports(const report* r);
const char* doctor_predicted_rule(size_t index);
void        doctor_diff_reports(const report* a, const report* b);

cf_bool doctor_level_known(const char* l);
int     doctor_level_rank(const char* l);

#endif /* CONFIGFORGE_DOCTOR_ENGINE_H */
