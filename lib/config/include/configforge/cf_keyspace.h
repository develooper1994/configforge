/*
 * cf_keyspace.h - the flat key space and the provenance chain.
 *
 * The 1.x promise (D-51) covers what a source written by a program uses:
 * cf_key_valid, cf_ks_arena and the cf_ks_add* functions, called from a
 * source's load. The cf_keyspace struct's members, and every other
 * cf_ks_ function, are INTERNAL - exported for ConfigForge Doctor and the
 * tests, and free to change in a minor release. Those functions are
 * declared only under CF_INTERNAL_API (D-51, D-88).
 *
 * This is the core data structure, and the ordering of the design
 * depends on it: the chain is not a diagnostic that was added later,
 * it is what get() reads. A resolver that selected a winner and threw
 * the rest away could not explain itself afterwards.
 */

#ifndef CONFIGFORGE_CF_KEYSPACE_H
#define CONFIGFORGE_CF_KEYSPACE_H

#include "configforge/cf_value.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_error.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ *
 * Keys
 *
 * Canonical form is dotted, lowercase ASCII, and at most CF_KEY_MAX - 1
 * bytes, so that a key and its terminator fit the buffers sized by the
 * limit. Comparison is byte-wise and case-sensitive: case-insensitive
 * keys are Viper's most-reported defect, because they silently collapse
 * two distinct parameters. Derivation to MYAPP_SERVER_PORT and
 * --server-port belongs to the source that needs it, not here.
 * ------------------------------------------------------------------ */

/* Number of dot-separated segments, 0 when the key is invalid.
   Guarantee: nothrow. 0 for an invalid key. */
CF_API size_t cf_key_segments(const char* key, size_t len);

/* Byte-wise, never strcoll: a reproducible snapshot hash depends on a
   reproducible order.
   Guarantee: nothrow. */
CF_API int cf_key_cmp(const char* a, size_t alen, const char* b, size_t blen);

/* ------------------------------------------------------------------ *
 * Provenance
 * ------------------------------------------------------------------ */

typedef enum cf_outcome {
#define CF_OUTCOME_X(sym, name, wins) sym,
#define CF_OUTCOME_LAST_X(sym, name, wins) sym
#include "configforge/cf_outcome.def"
#undef CF_OUTCOME_X
#undef CF_OUTCOME_LAST_X
} cf_outcome;

/* Guarantee: nothrow. "?" for a value that is no outcome. */
CF_API const char* cf_outcome_name(cf_outcome o);

/* Whether a candidate with this outcome may still be selected. The
   resolver asks this instead of listing the losing outcomes, so a new
   one cannot be added and forgotten in the one place it matters.
   Guarantee: strong. A pure check; it changes nothing, and false is also the
   answer for a value that is no outcome. */
CF_NODISCARD CF_API cf_bool cf_outcome_can_win(cf_outcome o);

/* A candidate from a textual source carries the bytes as written; its
   type is decided later, by a definition if one exists and by Tier 0
   inference otherwise. A candidate from a typed source already has a
   type, and a definition that disagrees with it is a mismatch rather
   than something to coerce. Keeping the two apart is what lets JSON
   reject a string where an integer was declared while the environment,
   which has only strings, does not have to. */
#define CF_CAND_TEXTUAL 1u

/* A candidate somebody wrote: text from a file, the environment, the
   command line. References, ${key} (D-10), are read in these and only
   these. Not in a default, which is the program's own code and changes
   with it; and not in a value replayed from a report or loaded from an
   image, which was resolved once already - an escaped $${ that became
   ${ there would otherwise be read the second time round. */
#define CF_CAND_AUTHORED 2u

/* A value with references in it, waiting for them: `written` holds the
   text as written, and the value becomes it with each ${key} replaced
   once precedence has chosen the keys it names. */
#define CF_CAND_TEMPLATE 4u

/* Internal to that pass: its references are being resolved, so meeting
   it again is a cycle. */
#define CF_CAND_EXPANDING 8u

/* The program's own default, from its definition. A per-key policy
   (D-33) says which sources may set a key, and nobody sets a default:
   it is what the key is when no permitted source says otherwise, so a
   policy passes over it rather than refusing it. */
#define CF_CAND_DEFAULT 16u

/* A copy of a value written under a key's old name (CF_DEPRECATED with
   replaced_by), supplying the new key: at the same rank, and below
   anything written under the new name in the same source, because the
   new spelling is the deliberate one. Its place says "(as <old>)". */
#define CF_CAND_RENAMED 32u

/* An aggregate count, not another assignment by its named source. */
#define CF_CAND_LIST_RESULT 64u

/* The kind of refusal is kept in the flag bits from CF_CAND_REFUSAL_SHIFT
   up, as a cf_refusal; read it with CF_CAND_REFUSAL. */
#define CF_CAND_REFUSAL_SHIFT 16
#define CF_CAND_REFUSAL_MASK (15u << CF_CAND_REFUSAL_SHIFT)
#define CF_CAND_REFUSAL(c)                                                             \
    ((cf_refusal)(((c)->flags & CF_CAND_REFUSAL_MASK) >> CF_CAND_REFUSAL_SHIFT))

/* A resolved snapshot is an append base, not another raw contribution
   to which the program's defaults should be added a second time. */
#define CF_CAND_RESOLVED 128u

/* A running restart-only list, held as one resolved snapshot. */
#define CF_CAND_PINNED 256u

/* A candidate of a key nobody defined, whose name is a typo's distance
   from a key defined CF_SENSITIVE (D-84): shown, reasoned about and
   fingerprinted as that secret is. Set by cf_defs_apply. */
#define CF_CAND_SECRET_LIKE 512u

/* A candidate somebody wrote under a source that has the `expr` extension on
   (Y-41-m, D-228): its "${= ...}" is an expression, evaluated once the
   references in it are replaced. */
#define CF_CAND_EXPR 1024u

/* A number past 64 bits or a double, kept as text by
   CF_OVERFLOW_TEXT: the value is its literal. */
#define CF_CAND_NUMBER_TEXT 2048u

/* On every candidate of a key the build has an error for already, where it
   goes on after one (cf_builder_errors): nothing more is asked of the key. */
#define CF_CAND_FAILED 4096u

#if CF_INTERNAL_API
/* On the length that a reader gave an array of a document: no member called
   "count" has it. */
#define CFI_CAND_ARRAY_COUNT 8192u
/* On a value whose user called it "count" where names are the user's (D-290): it is
   the length of nothing. */
#define CFI_CAND_NAMED_COUNT 16384u
/* On a path that has its file's directory in front already (CF_FILE_RELATIVE): a
   configuration derived from this one adds none. */
#define CFI_CAND_PLACED 32768u
#endif

typedef struct cf_candidate {
    int                  source; /* precedence rank; lower wins      */
    unsigned             flags;
    cf_value             value;
    const char*          at; /* location, arena-owned, may be NULL */
    cf_outcome           outcome;
    const char*          reason;  /* set when rejected                */
    const char*          written; /* with references: as written      */
    struct cf_candidate* next;    /* next lower precedence            */
    /* Appended, so the members above keep their places (Y-41-m): with
       CF_CAND_EXPR, the bound of the source that wrote it. */
    size_t expr_max_ops;
    /* Appended too: 1 + the index, in its configuration's sources, of the
       source whose load added it; a derived configuration's inherited value
       keeps the source that first gave it. 0 when no load did (a key space
       filled by hand, a synthesized count). Two sources may share a rank,
       so this, not `source`, says which one it was; 0 falls back to the
       first source of that rank. */
    int origin;
} cf_candidate;

/* Why the contract refused a value, decided where it is refused and
   carried on the candidate, so nothing needs to read it back out of the
   message. For a key marked CF_SENSITIVE the reason is the fixed wording
   of its kind, cf_refusal_text, and nothing else: no value, no length, no
   byte of it. A candidate refused for no kind the contract names, or
   not refused, has CF_REFUSAL_NONE. The report writes the kind's name as
   "reason_kind" beside the reason. */
typedef enum cf_refusal {
    CF_REFUSAL_NONE = 0,
    CF_REFUSAL_TYPE,      /* the value is not of the declared type    */
    CF_REFUSAL_RANGE,     /* a number outside its declared bounds     */
    CF_REFUSAL_ALLOWED,   /* text not among the permitted values      */
    CF_REFUSAL_TOO_SHORT, /* text under its declared minimum length   */
    CF_REFUSAL_TOO_LONG,  /* text over its declared maximum length    */
    CF_REFUSAL_REFERENCE, /* a ${...} that is not a well-formed key   */
    CF_REFUSAL_NO_VALUE,  /* a reference to a key that has no value   */
    CF_REFUSAL_NUMBER,    /* a number the declared type cannot hold   */
    CF_REFUSAL_CHECK,     /* the program's own check, cf_def.check (2.6) */
    CF_REFUSAL_FORMAT,    /* text that is not of cf_def.format (2.8)     */
    CF_REFUSAL_STEP       /* a number that is no multiple of cf_def.step (2.8) */
} cf_refusal;

/* The kind's short name ("range"), as the report writes it, and the fixed
   wording a sensitive key's reason takes ("out of range"). "" and "" for
   CF_REFUSAL_NONE.
   Guarantee: nothrow. "" for a value that is no refusal kind; the comment covers
   cf_refusal_text, which falls back the same way. */
CF_API const char* cf_refusal_name(cf_refusal k);
CF_API const char* cf_refusal_text(cf_refusal k);

/* Candidates are ordered by precedence rank, and within one rank the
   later occurrence comes first: a source that can repeat a key means
   the last assignment to win. */
typedef struct cf_entry {
    const char*   key;
    size_t        keylen;
    cf_candidate* chain;    /* highest precedence first         */
    cf_candidate* selected; /* NULL until resolved              */
} cf_entry;

/* ------------------------------------------------------------------ *
 * Key space
 * ------------------------------------------------------------------ */

/* Construction is two-phase, and the phases use different structures
   because they have different access patterns.

   Loading appends candidates and never searches, so appending is O(1).
   Resolving sorts once and groups, which is O(m log m) in the number
   of candidates. The obvious alternative, keeping the entries sorted
   on every insert, costs a memmove per key and is quadratic overall:
   at fifty thousand keys that is tens of gigabytes of copying, which
   is the difference between a pause and a hang. */
typedef struct cf_cand_rec cf_cand_rec;

/* Evaluates the `n` bytes of one expression (what stands between "${=" and
   its "}", references already replaced) into text in `ar`: a result in
   `*out`/`*outn`, or CF_FALSE with `why` (`whycap` bytes) saying why, and
   `*col` the 1-based column in the expression that it names (0: none). */
typedef cf_bool (*cf_expr_fn)(cf_arena* ar, const char* expr, size_t n, size_t max_ops,
                              const char** out, size_t* outn, char* why, size_t whycap,
                              size_t* col);

typedef struct cf_keyspace {
    cf_arena* arena;

    cf_cand_rec* cands; /* build phase: flat, append-only     */
    size_t       ncand;
    size_t       ccand;

    cf_entry* entries; /* resolved phase: sorted, exact size */
    size_t    count;

    cf_bool      resolved;
    cf_bool      lists_merged;
    const char** original_keys;
    size_t       original_capacity;

    cf_error* refusal; /* why a source refused what it read, or NULL (D-108) */

    /* The sizing mode's limits (D-176), set by cfi_ks_limits: the longest
       key, and the longest value a reader may build in the arena; 0 is the
       build's own (CF_KEY_MAX - 1) for a key and none for a value. */
    size_t key_limit;
    size_t text_limit;

    /* Optional, tighter application ceilings for document flattening. */
    size_t document_depth;
    size_t document_write_depth; /* 0: as document_depth */
    size_t document_budget;

    /* The `expr` extension (Y-41-m): the evaluator a source that has it on
       hands over (the core knows no bridge), the bound on one expression's
       operations for the source being read (0: none; each candidate it adds
       keeps its own copy), and whether that source has it on, which marks
       each candidate it adds with CF_CAND_EXPR. */
    cf_expr_fn expr_eval;
    size_t     expr_max_ops;
    cf_bool    expr_on;
    /* 1 + the index of the source being loaded, 0 between loads: what
       each candidate added records as its origin. Set by the
       configuration around each source's load. */
    int loading;

    /* Each candidate's number literal, by insertion order, as many as
       there is room for candidates (D-241): NULL, and no byte spent,
       unless the builder kept the texts (cfi_ks_keep_numbers). */
    struct cf_number_lit* number_text;

    /* CF_NUMBERS_* of cf_serialize.h, from the builder's options: what the
       flattener's sink asks of a reader, and what a text converted here is
       held to (D-241). */
    unsigned numbers;
} cf_keyspace;

/* Internal append plan: source-local bounds and final offsets, a part a
   source, named by its rank and origin together.
   A negative length means the source's count was refused; included is
   false below a resolved snapshot's boundary. */
typedef struct cf_list_part {
    int      source;
    cf_i64   length;
    cf_i64   offset;
    cf_bool  included;
    int      priority;
    unsigned flags;
    int      origin; /* the source's, as its candidates carry it */
} cf_list_part;

#if CF_INTERNAL_API
CF_NODISCARD CF_API cf_bool cf_ks_init(cf_keyspace* ks, cf_arena* arena, size_t hint);
#endif /* CF_INTERNAL_API */

/* The arena everything in this space lives in. Sources that have to
   read a document into memory borrow it, so a configuration remains
   one arena and one release.
   Guarantee: nothrow. NULL for a NULL space. */
CF_API cf_arena* cf_ks_arena(const cf_keyspace* ks);

/* Record a candidate. Keys and text are copied into the arena, so the
   caller's buffers need not outlive the call. Candidates may arrive in
   any order; the chain is kept ordered by precedence.
   Guarantee: basic. The space stays valid and holds what was added before; a failed
   call adds no candidate, and the arena keeps the copies it made until it is
   released. False for a NULL or resolved space, an invalid key, or no room. */
CF_NODISCARD CF_API cf_bool cf_ks_add(cf_keyspace* ks, const char* key, size_t keylen,
                                      int source, const cf_value* value,
                                      const char* at);

/* Record a candidate as written, leaving its type to be decided.
   Guarantee: basic. As cf_ks_add. */
CF_NODISCARD CF_API cf_bool cf_ks_add_text(cf_keyspace* ks, const char* key,
                                           size_t keylen, int source, const char* text,
                                           size_t textlen, const char* at);

/* Record a typed candidate that somebody wrote - a JSON string, say -
   so the reserved syntax applies to it as it does to raw text.
   Guarantee: basic. As cf_ks_add. */
CF_NODISCARD CF_API cf_bool cf_ks_add_authored(cf_keyspace* ks, const char* key,
                                               size_t keylen, int source,
                                               const cf_value* value, const char* at);

/* Guarantee: basic. As cf_ks_add. */
CF_NODISCARD CF_API cf_bool cf_ks_add_resolved(cf_keyspace* ks, const char* key,
                                               size_t keylen, int source,
                                               const cf_value* value, const char* at);

/* Internal to live reload, not exported as a source API. */
cf_bool cfi_ks_add_pinned(cf_keyspace* ks, const char* key, size_t keylen, int source,
                          const cf_value* value);

/* A guess at how many candidates are coming - from the bytes of a
   document about to be read (about a line a key), or from the last
   generation's count - so the array is sized once rather than doubled
   its way there (D-76). Only a guess: a heap arena only (a fixed one has
   a budget the caller chose, and is not spent on a guess), never more
   than a cap, and a refusal or a wrong guess - too small, too large,
   zero - leaves everything as it was; the doubling stays the fallback.
   Candidates already held are counted: `more` is what is still to come. */
void cfi_ks_expect(cf_keyspace* ks, size_t more);

/* Internal to derive: each candidate's origin `o` (1 to `n`) becomes
   map[o - 1]. */
void cfi_ks_map_origins(cf_keyspace* ks, const int* map, size_t n);

/* Internal to the ordered TOML read: source offsets are temporary. */
void    cfi_ks_mark_order(cf_keyspace* ks, size_t first, size_t offset);
cf_bool cfi_ks_finish_order(cf_keyspace* ks, size_t first, size_t end, cf_bool commit);

/* Internal: a source that has no state of its own to keep its error in (the
   environment, the arguments, the pairs, the defaults) leaves the reason it
   refused with the key space, and the builder reads it when the load fails.
   Only a refusal of what was read (CF_E_SOURCE) is kept, the first, copied
   into the arena; NULL for none. */
void cfi_ks_refuse(cf_keyspace* ks, const cf_error* err);

/* Internal: the longest key this key space takes (a mode's limit, or the
   build's CF_KEY_MAX - 1), and the sizing mode's limits for it: 0 for the
   build's own. */
size_t          cfi_ks_key_limit(const cf_keyspace* ks);
void            cfi_ks_limits(cf_keyspace* ks, size_t key_limit, size_t text_limit);
const cf_error* cfi_ks_refusal(const cf_keyspace* ks);
void            cfi_ks_expect_lines(cf_keyspace* ks, const char* text, size_t n);

/* Internal (D-241): keep the numbers' literals from now on; CF_FALSE when
   the arena has no room. A number with its literal, recorded as
   cf_ks_add_authored records it, the literal kept when the space keeps
   them. A candidate's literal and whether a typed reader gave it (else it
   is the text a textual source wrote); NULL for none. Setting one copies
   `text` into the arena. */
cf_bool cfi_ks_keep_numbers(cf_keyspace* ks);
cf_bool cfi_ks_add_number(cf_keyspace* ks, const char* key, size_t keylen, int source,
                          const cf_value* value, const char* text, size_t len,
                          const char* at);
const char* cfi_ks_number_text(const cf_keyspace* ks, const cf_candidate* c,
                               cf_bool* typed);
cf_bool cfi_ks_set_number_text(cf_keyspace* ks, const cf_candidate* c, const char* text,
                               size_t len);

/* Record a definition's default (CF_CAND_DEFAULT).
   Guarantee: basic. As cf_ks_add. */
CF_NODISCARD CF_API cf_bool cf_ks_add_default(cf_keyspace* ks, const char* key,
                                              size_t keylen, int source,
                                              const cf_value* value);

#if CF_INTERNAL_API
CF_NODISCARD cf_bool cfi_ks_add_array_count(cf_keyspace* ks, const char* key,
                                            size_t keylen, int source,
                                            const cf_value* value);
#endif

/* Before resolution: every candidate of `from` offered to `to` as well,
   CF_CAND_RENAMED. The old key keeps its own, for code that still reads
   it. False when there is no room. */
#if CF_INTERNAL_API
CF_NODISCARD CF_API cf_bool cf_ks_rename(cf_keyspace* ks, const char* from,
                                         size_t fromlen, const char* to, size_t tolen);
CF_NODISCARD CF_API cf_bool cf_ks_rename_list(cf_keyspace* ks, const char* from,
                                              size_t fromlen, const char* to,
                                              size_t tolen);

/* A hook run on each copy cf_ks_rename_with makes, before it is pushed. It
   may change the copy's value and flags. */
#define CF_KS_CONV_OK 1      /* `c` was converted                       */
#define CF_KS_CONV_SKIP 0    /* leave this candidate out of the new key */
#define CF_KS_CONV_FAIL (-1) /* stop: the hook holds the error          */
typedef int (*cf_ks_convert_fn)(void* ctx, cf_candidate* c);

/* As cf_ks_rename, with `conv` (or NULL) called on each copy; a converted
   copy's place says "(from <old>, converted)". False on no room and on a FAIL
   of the hook, which the caller tells apart by the error it set in `ctx`. */
CF_NODISCARD CF_API cf_bool cf_ks_rename_with(cf_keyspace* ks, const char* from,
                                              size_t fromlen, const char* to,
                                              size_t tolen, cf_ks_convert_fn conv,
                                              void* ctx);
#endif /* CF_INTERNAL_API */

/* Record a copy of another key space's candidate, at its rank, with what
   it was - textual, a default, the template it was made from - and not
   what it was waiting for: it is not read for references again, unless it
   was refused for them, and then it is refused again.
   Guarantee: strong. The candidate is added with its `written` text or not at all;
   false leaves the key space as it was. */
CF_NODISCARD CF_API cf_bool cf_ks_add_candidate(cf_keyspace* ks, const char* key,
                                                size_t keylen, const cf_candidate* c);

/* Internal snapshot replay, in original insertion order and at the
   source-local keys of appended lists. Derived counts are not replayed. */
#if CF_INTERNAL_API
CF_NODISCARD CF_API cf_bool cf_ks_replay(cf_keyspace* ks, const cf_keyspace* base);
#endif /* CF_INTERNAL_API */

/* Internal: plans are collected before this changes the key index.
   Resolve once after applying all plans. */
#if CF_INTERNAL_API
CF_NODISCARD CF_API cf_bool cf_ks_append_list(cf_keyspace* ks, const char* key,
                                              size_t keylen, const cf_list_part* parts,
                                              size_t count, const cf_candidate* result,
                                              cf_error* err);
#endif /* CF_INTERNAL_API */

/* Original source-local key for a candidate from this space, or NULL
   when it was not moved. The candidate must belong to this keyspace. */
/* The source-local key before remapping, or NULL if it never moved.
   c must be an owned candidate of this space, not a copied descriptor. */
#if CF_INTERNAL_API
CF_API const char* cf_ks_original_key(const cf_keyspace* ks, const cf_candidate* c);
#endif /* CF_INTERNAL_API */

/* Record a candidate that failed conversion or validation. It never
   wins, and it is never erased: explain() has to be able to say that
   the environment did supply a value and why it was refused. */
#if CF_INTERNAL_API
CF_NODISCARD CF_API cf_bool cf_ks_reject(cf_keyspace* ks, const char* key,
                                         size_t keylen, int source,
                                         const cf_value* value, const char* at,
                                         const char* reason);
#endif /* CF_INTERNAL_API */

/* Sort the candidates, group them into entries, and mark the
   highest-precedence non-rejected candidate of each as selected.
   Lookup is available afterwards, not before. */
/* Internal: what wins for `key` among the candidates that are in by now, before
   cf_ks_resolve; NULL for none. A null is passed over where it says nothing. A walk
   over all of them. */
const cf_candidate* cfi_ks_leading(const cf_keyspace* ks, const char* key,
                                   size_t keylen, cf_bool nullable);

/* Sorts and groups the candidates. Returns false when there was no room
   to do it, which is not the same as an empty configuration: the caller
   must distinguish, or a target out of memory gets a snapshot with no
   keys and nothing to say why. */
#if CF_INTERNAL_API
CF_NODISCARD CF_API cf_bool cf_ks_resolve(cf_keyspace* ks);
#endif /* CF_INTERNAL_API */

/* Candidates appended so far, which is what an out-of-room message
   should name: the caller sized a buffer, not a key count. */
#if CF_INTERNAL_API
CF_API size_t cf_ks_candidate_count(const cf_keyspace* ks);
#endif /* CF_INTERNAL_API */

/* Tier 0 typing. Every textual candidate that no definition claimed
   gets a type by inference, which is deliberately timid: see D-24.

   This is a separate pass rather than something the sources do,
   because a source cannot know whether a definition exists for the key
   it just read. Running it before the definitions were applied would
   mean inferring first and overriding afterwards, which is how a
   declared type ends up losing to a guess. */
#if CF_INTERNAL_API
CF_API void cf_ks_infer_untyped(cf_keyspace* ks);
#endif /* CF_INTERNAL_API */

/* Mutable access, for the passes that legitimately change outcomes:
   applying definitions marks candidates rejected. Casting away const
   at the call site would work and would also hide which passes write,
   so the write path is named instead. */
#if CF_INTERNAL_API
CF_API cf_entry* cf_ks_at_mut(cf_keyspace* ks, size_t i);
#endif /* CF_INTERNAL_API */

/* Recompute the selected candidate of every entry. Needed after
   anything that changes an outcome, which in practice means after the
   definitions have been applied and some winners have been refused. */
#if CF_INTERNAL_API
CF_API void cf_ks_reselect(cf_keyspace* ks);
#endif /* CF_INTERNAL_API */

/* Binary search over the resolved entries. NULL when absent, and NULL
   before cf_ks_resolve: a half-built space has no answer to give, and
   returning a provisional one would be worse than returning none. */
#if CF_INTERNAL_API
CF_API const cf_entry* cf_ks_find(const cf_keyspace* ks, const char* key,
                                  size_t keylen);
#endif /* CF_INTERNAL_API */

/* An item of a sorted table against the key looked for: below 0 when the item
   sorts first, 0 when it is the key. */
#if CF_INTERNAL_API
typedef int (*cfi_near_cmp)(const void* table, size_t i, const char* key,
                            size_t keylen);

/* Internal: a default whose valid key and whose text stay as long as the key space. */
CF_NODISCARD cf_bool cfi_ks_add_kept_default(cf_keyspace* ks, const char* key,
                                             size_t keylen, int source,
                                             const cf_value* value);

/* Resolves again a key space whose candidates from `first` on are defaults added since
   it was resolved, with ks->resolved cleared by hand and `was` its ks->cands from
   before: where they are in the order of their keys each goes into its place, and
   nothing is sorted. Otherwise as cf_ks_resolve, and as that it fails for memory. */
CF_NODISCARD CF_API cf_bool cfi_ks_take_defaults(cf_keyspace* ks, size_t first,
                                                 const cf_cand_rec* was);
/* The key among `n` sorted items, asked first where the last one was: a walk
   over two sorted tables then costs a comparison a key and not a search. Any
   order of keys is answered right. *walk is the walk's, 0 at first. */
CF_NODISCARD cf_bool cfi_near(const void* table, size_t n, cfi_near_cmp cmp,
                              const char* key, size_t keylen, size_t* walk,
                              size_t* found);

/* cf_ks_find by that. */
CF_API const cf_entry* cfi_ks_near(const cf_keyspace* ks, const char* key,
                                   size_t keylen, size_t* walk);
#endif /* CF_INTERNAL_API */

/* Index of the first key that is not less than `key`, which is where a
   prefix scan starts. Returns cf_ks_count when every key sorts before
   it. The space is sorted, so this is a binary search and a prefix scan
   costs O(log n) plus the matches rather than a walk. */
#if CF_INTERNAL_API
CF_API size_t cf_ks_lower_bound(const cf_keyspace* ks, const char* key, size_t keylen);
#endif /* CF_INTERNAL_API */

/* Whether the keys below the first `glen` bytes of `group`, whose next byte is
   the '.', are an array, as every writer decides it: 0 to n-1, a `count` of n
   and nothing else. A table that only has a `count` is none. Internal:
   `gen build`. */
#if CF_INTERNAL_API
CF_NODISCARD CF_API cf_bool cfi_ks_is_array(const cf_keyspace* ks, const char* group,
                                            size_t glen);
#endif /* CF_INTERNAL_API */

/* The selected value, or NULL when the key is absent or every
   candidate was rejected. */
#if CF_INTERNAL_API
CF_API const cf_value* cf_ks_get(const cf_keyspace* ks, const char* key, size_t keylen);

CF_API size_t          cf_ks_count(const cf_keyspace* ks);
CF_API const cf_entry* cf_ks_at(const cf_keyspace* ks, size_t i);
#endif /* CF_INTERNAL_API */

/* Verifies the ordering invariant the design depends on. */
#if CF_INTERNAL_API
CF_NODISCARD CF_API cf_bool cf_ks_is_sorted(const cf_keyspace* ks);
#endif /* CF_INTERNAL_API */

/* Order-independent digest over the resolved space. Two runs that
   produce the same configuration produce the same digest, on every
   platform and in both portability modes. This is the determinism
   requirement made checkable. */
#if CF_INTERNAL_API
CF_API cf_u64 cf_ks_digest(const cf_keyspace* ks);
/* The same without the keys whose value has the rank `rank`: with the
   defaults' rank, what an image written with CF_IMAGE_CONFIGURED holds. */
cf_u64 cfi_ks_digest_except(const cf_keyspace* ks, int rank);
/* The digest `h` with one more key and its value, in the keys' order; it
   starts as the digest of a NULL key space. */
cf_u64 cfi_ks_digest_add(cf_u64 h, const char* key, size_t keylen, const cf_value* v);
#endif /* CF_INTERNAL_API */

/* FNV-1a over one value's canonical text: what a value-blind report
   says of a secret, so that "did it change" has an answer and "what is
   it" has none. Not cryptographic, and not presented as one. */
#if CF_INTERNAL_API
CF_API cf_u64 cf_ks_value_digest(const cf_value* v);
#endif /* CF_INTERNAL_API */

/* A digest as a report writes it, "fnv1a:" and sixteen hex digits, in
   `buf` as far as `cap` allows; the length it needs, 22. */
#if CF_INTERNAL_API
CF_API size_t cf_ks_digest_text(cf_u64 h, char* buf, size_t cap);
#endif /* CF_INTERNAL_API */

/* SipHash-2-4 of `n` bytes under the 16-byte `key` (D-85). INTERNAL:
   exported for the tests' vectors. */
#if CF_INTERNAL_API
CF_API cf_u64 cf_siphash24(const unsigned char* key, const void* p, size_t n);
#endif /* CF_INTERNAL_API */

/* SHA-256 (FIPS 180-4), what a fingerprint that decides is made with
   (D-184). INTERNAL: the context's three steps are exported
   for the tests' vectors, as cf_siphash24 is, so a shared build's tests
   link them; the steps are the fingerprint's (cf_fp_state). In lib/config,
   not lib/base, because the serialization library ships lib/base's headers
   and has no fingerprint. */
#if CF_INTERNAL_API
typedef struct cfi_sha256 {
    cf_u32        h[8];
    cf_u64        len; /* bytes given so far */
    size_t        fill;
    unsigned char buf[64];
} cfi_sha256;

CF_API void cfi_sha256_init(cfi_sha256* s);
CF_API void cfi_sha256_update(cfi_sha256* s, const void* data, size_t n);
CF_API void cfi_sha256_final(cfi_sha256* s, unsigned char out[32]);
#endif /* CF_INTERNAL_API */

/* The SHA-256 of the `n` bytes at `p`, as its 32 bytes: what names the exact content of
   a file or of a configuration that was written. (2.18)
   Guarantee: nothrow. */
CF_API void cf_sha256(const void* p, size_t n, unsigned char out[32]);

/* The digest a report and the fingerprint stand for a secret's value:
   cf_ks_digest_text(cf_ks_value_digest(v)) when `key` is NULL, else
   "sip24:<id>:<16 hex digits>" (D-85). Into `buf` as far as `cap`
   allows; the length it needs, at most 31. */
#if CF_INTERNAL_API
CF_API size_t cf_ks_secret_digest_text(const cf_value* v, const unsigned char* key,
                                       char* buf, size_t cap);
#endif /* CF_INTERNAL_API */

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_KEYSPACE_H */
