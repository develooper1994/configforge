/*
 * cf_define.h - definitions, the typed contract.
 *
 * A definition is what turns configuration from a bag of strings into
 * a contract. With one present, the definition decides the type and no
 * inference happens at all; without one, Tier 0 inference applies and
 * is deliberately timid.
 *
 * Definitions are also what make the useful diagnostics possible: typo
 * detection needs the set of legal keys, required-parameter checking
 * needs to know what is required, and redaction needs to know what is
 * sensitive. None of that can be recovered from the values alone.
 */

#ifndef CONFIGFORGE_CF_DEFINE_H
#define CONFIGFORGE_CF_DEFINE_H

#include "configforge/cf_keyspace.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    CF_REQUIRED   = 1u << 0, /* absence is an error                  */
    CF_SENSITIVE  = 1u << 1, /* redacted in diagnostics and reports  */
    CF_DEPRECATED = 1u << 2, /* accepted, reported                   */

    /* A command rather than a setting. --cf.explain asks a question; it
       configures nothing, so it must never be written into a file that
       is read back as configuration. */
    CF_TRANSIENT = 1u << 3,

    /* Cannot change while the program runs - a port it listens on, the
       size of a pool it allocated. cf_live keeps the running value and
       reports the new one as waiting for a restart (cf_live.h). */
    CF_RESTART = 1u << 4,

    /* Of a list: no value is in it twice (2.8, D-289). */
    CF_UNIQUE = 1u << 5,

    /* Of a text, or of a list of them: a path that a file gives as a relative one is
       relative to the directory of that file, and is read with it in front: "data" in
       conf/app.toml is conf/data (2.9, D-294). An absolute path, an empty text, and a
       value of any other source or of the definition are as they are. References and
       the rules of the definition come first. */
    CF_FILE_RELATIVE = 1u << 6,

    /* Of an int: each time its option stands on the command line without a value adds
       one, so that --verbose --verbose, -v -v and -vv are 2; --verbose=3 is 3, and
       --no-verbose 0 (2.9, D-295). Any other source gives the number. */
    CF_COUNTED = 1u << 7,

    /* Of a text with `allowed`: the program's commands (2.9, D-296). The first argument
       without a dash is the command, and the table of its name has its keys: after
       `tool serve`, --port is serve.port. What belongs to another command is not
       required, and its short names are not known. The key is at the root, or in a
       command's table, which then has commands of its own: `tool remote add`. */
    CF_COMMAND = 1u << 8,

    /* Not offered: the usage, a man page, a sample and a shell's completion are without
       the key, for a switch of the developers (2.9, D-303). It is read, checked and
       reported like any other, and a schema has it with "x-hidden". */
    CF_HIDDEN = 1u << 9,

    /* A document may have a null here, which says nothing: the key has what the sources
       below say, or its default, or no value (2.9, D-304). One that is required is
       given with it. Of a list, a null in its place, not in it. A schema has "null"
       beside the type. */
    CF_NULLABLE = 1u << 10,

    /* The name says that the value is a secret, and it is none: a "token" of a
       grammar (2.15, D-329). Without it the value of a text named password, token,
       api_key and the like is shown by no diagnostic, CF_SENSITIVE or not. A schema
       has it as "writeOnly": false. CF_SENSITIVE beside it wins. */
    CF_NOT_SECRET = 1u << 11,

    /* Every definition flag this library knows; bits 16 and up are the
       source flags' (cf_source.h). */
    CF_DEF_FLAGS = CF_REQUIRED | CF_SENSITIVE | CF_DEPRECATED | CF_TRANSIENT |
                   CF_RESTART | CF_UNIQUE | CF_FILE_RELATIVE | CF_COUNTED | CF_COMMAND |
                   CF_HIDDEN | CF_NULLABLE | CF_NOT_SECRET
};

typedef enum cf_on_invalid {
    /* Default. A malformed production value must not quietly degrade
       to a development default: that is precisely the implicit
       behaviour this library exists to prevent. */
    CF_INVALID_STRICT = 0,
    /* Opt-in. The value is refused and resolution continues down the
       chain; the refusal stays visible in explain(). */
    CF_INVALID_FALLBACK
} cf_on_invalid;

typedef enum cf_list_mode {
    CF_LIST_NONE = 0,
    CF_LIST_REPLACE,
    CF_LIST_APPEND
} cf_list_mode;

struct cf_unit; /* cf_numeric.h */

/* Turns a value written under a deprecated key into the value of the key
   that replaced it. `in` is the value as the old key declares it (its type);
   set `out` to a value of the new key's type (cf_value_int and the others of
   cf_value.h; a text is copied by the library before this returns) and return
   CF_TRUE, or write a short reason to `why` (`cap` bytes) and return CF_FALSE.
   Pure and cheap: it runs again for every value, at every create and every
   derive. */
typedef cf_bool (*cf_migrate_fn)(const cf_value* in, cf_value* out, void* user,
                                 char* why, size_t cap);

/* A program's own rule for a key's value (D-269): CF_TRUE when `v`, of the
   key's type and inside its declared bounds, is one the program takes; else
   write a short reason to `why` (`cap` bytes) and return CF_FALSE. The reason
   is shown after the key and the place, as the library's own are: "is a port
   below 1024", without the value unless it may be read by anybody. Pure and
   cheap: it runs for every value a source has for the key, at every create,
   derive and reload, and for the default when the key is defined. */
typedef cf_bool (*cf_check_fn)(const cf_value* v, void* user, char* why, size_t cap);

/* Turns the `n` bytes of the text in a "${name::text}" into the text it stands for
   (2.9, D-300): the text decrypted, say. Writes at most `cap` bytes to `out`, no NUL
   after them, sets `need` to how many there are, and returns CF_TRUE; when `need`
   is more than `cap` it is called once more, with room for that many. Else it
   writes a short reason to `why` (`whycap` bytes), which is shown and so must have
   nothing of the text in it, and returns CF_FALSE. `text` has no NUL at its end.
   It runs for each value that is used, at every create, derive and reload. */
typedef cf_bool (*cf_decode_fn)(const char* text, size_t n, char* out, size_t cap,
                                size_t* need, void* user, char* why, size_t whycap);

/* What a decoder gives is no secret: a key that is not CF_SENSITIVE may have it. */
#define CF_DECODES_PLAIN 1u

/* One of them, as cf_builder_decoder was given it. */
typedef struct cf_decoder {
    const struct cf_decoder* next;
    const char*              name;
    cf_decode_fn             fn;
    void*                    user;
    unsigned                 flags;
} cf_decoder;

/* A descriptor rather than a chained builder. C89 has no designated
   initializers, so a positionally filled struct would be fragile and
   one filled only by assignment would be verbose; cf_def_init plus
   field assignment is safe and explicit, and the convenience
   functions below cover the ordinary cases.
   The size field is what lets fields be added later without changing
   a single signature. */
/* What a text denotes, by the name JSON Schema's `format` has for it and by the RFC
   that it points to (2.8, D-288): 2673, 4291, 1123, 3986, 4122, and 3339 twice. An
   address has no zone ("%eth0"), a host no dot at its end, and a URI has a scheme.
   There can be more in a later release. */
typedef enum cf_text_format {
    CF_FORMAT_NONE = 0,
    CF_FORMAT_IPV4,     /* 192.0.2.1            */
    CF_FORMAT_IPV6,     /* 2001:db8::1          */
    CF_FORMAT_HOSTNAME, /* db.example.org       */
    CF_FORMAT_URI,      /* https://example.org/ */
    CF_FORMAT_UUID,     /* eight-4-4-4-12 hexadecimal digits */
    CF_FORMAT_DATE,     /* 2026-12-25           */
    CF_FORMAT_DATE_TIME /* 2026-12-25T10:00:00Z */
} cf_text_format;

typedef struct cf_def {
    size_t        size;
    cf_type       type;
    const char*   key;
    unsigned      flags;
    cf_on_invalid on_invalid;
    const char*   description;
    /* When CF_DEPRECATED: the key that replaced this one. A value written
       under the old name is offered to it, and the old name takes the
       new key's CF_SENSITIVE when the set is sealed, scalar or list, so
       a secret written under the old name is not shown by explain(), a
       report, a diff or a reference that reads the old entry. */
    const char* replaced_by;

    cf_bool  has_default;
    cf_value default_value;

    cf_bool has_range;
    cf_i64  imin;
    cf_i64  imax;
#if CF_WITH_REAL
    double rmin, rmax;
#endif
    size_t min_len; /* CF_TYPE_TEXT */
    size_t max_len; /* CF_TYPE_TEXT */

    /* NULL-terminated list of permitted spellings, for CF_TYPE_TEXT. */
    const char* const* allowed;

    /* NULL-terminated command-line aliases, written without the dashes:
       { "p", "port", NULL } accepts -p and --port. An alias is only
       meaningful with a declaration, which is what makes it
       unambiguous. */
    const char* const* aliases;

    /* Per-parameter policy: source names in decreasing precedence, and
       the only sources permitted to supply this key.

           { "env", "user-file", NULL }

       reads as the specification writes it - "database.password:
       Environment > Local" - and does both jobs at once. A source not
       named may not set the key; the named ones are tried in this order
       rather than the global one, which is how an operator-controlled
       setting survives a command line that tries to override it.

       NULL means the global precedence order, which is what almost
       every key wants. */
    const char* const* policy;

    /* A scalar list still consists of <key>.0, <key>.1, ... and
       <key>.count. `type`, ranges, allowed spellings and length bounds
       describe its elements. NONE retains the scalar contract above.
       REPLACE uses the winning count; APPEND extends lower-precedence
       lists. Both are explicit, never inferred from a text value.

       Environment values split at this ASCII separator, without CSV
       quoting or whitespace trimming. Zero disables splitting. An
       empty environment value is an empty list. Each command-line
       occurrence supplies one element, including an empty text value.

       With has_default, list_defaults[0..list_default_count) is the
       typed default list; a zero count is an empty default. The values
       and their text are copied. default_value is for scalars only. */
    cf_list_mode    list_mode;
    char            list_separator;
    const cf_value* list_defaults;
    size_t          list_default_count;

    /* A unit for a key of type int (D-113, D-222): the built-in
       cf_unit_duration_get() or cf_unit_size_get(), or a cf_unit the program
       defines (cf_numeric.h). A text such as "1h30m" or "512MiB", from any
       source, is read as the int in the unit's base, so the range, the
       default and every read are in that base; explain() shows the number
       and the text as written. A typed source's quoted string is read the
       same way for such a key, and for no other. NULL is no unit. A list of
       ints with a unit converts each element. Any other type, or a unit with
       no parser, is refused by cf_define. A descriptor built by a 1.8 caller
       is shorter than this field, and has none. */
    const struct cf_unit* unit;

    /* A migration (D-122) for a deprecated scalar key with replaced_by: a
       function that turns each value written under this name into the value
       of the new key (timeout_s to timeout_ms), run as the value is copied,
       so every source's value is converted before precedence chooses, and
       explain() says "(from <old>, converted)". NULL moves the value as it
       was. Needs CF_DEPRECATED, replaced_by and a scalar key, or cf_define
       refuses it. A value that holds a reference is refused, not passed on
       unconverted. `migrate_user` is borrowed and must outlive the
       configuration. A descriptor built before these members has none. */
    cf_migrate_fn migrate;
    void*         migrate_user;

    /* A split migration: this scalar gets a converted copy from a
       deprecated scalar definition, without removing that old key.
       Several definitions can use the same old key. The function has
       the same purity and lifetime contract as migrate. */
    const char*   migrate_from_key;
    cf_migrate_fn migrate_from;
    void*         migrate_from_user;

    /* The program's own rule, asked after the type, the range, the length and
       the permitted values (2.6, D-269). A list's is asked of each element.
       What it refuses is refused as an out-of-range value is, `on_invalid`
       included; the reason of a CF_SENSITIVE key stays unsaid. `check_user` is
       borrowed and must outlive the configuration. A schema that is written
       from the contract does not have it. */
    cf_check_fn check;
    void*       check_user;

    /* What a CF_TYPE_TEXT, or each element of a list of them, has to be (2.8,
       D-288). It is a check: the value stays the text that was written. */
    cf_text_format format;

    /* A CF_TYPE_INT, or each element of a list of them, is a multiple of this, from
       1 on; 0 is no such rule (2.8, D-289). */
    cf_i64 step;
} cf_def;

/* Initialise a descriptor: every field zero, `size` the caller's
   sizeof(cf_def), so a library from a later 1.x writes no further than
   the caller's struct reaches (D-51). Call it as cf_def_init, which
   passes that size; cf_def_init_sized is for a binding that lays out
   cf_def itself.
   Guarantee: nothrow. A NULL `d` is ignored; a `size` below 1.0's writes only
   `d->size`, which cf_builder_define then refuses by name. */
CF_API void cf_def_init_sized(cf_def* d, size_t size, cf_type type, const char* key);
#define cf_def_init(d, type, key) cf_def_init_sized((d), sizeof(cf_def), (type), (key))

/* ------------------------------------------------------------------ *
 * Definition set
 * ------------------------------------------------------------------ */

/* The definition model knows that sources exist and nothing about what
   they are, which is the direction the layering requires. */
struct cf_source;
struct cf_list_projection;

/* The default of cf_limit_options.max_open_prefixes (configforge.h): the
   open prefixes a builder holds unless cf_builder_limits says otherwise
   (D-220). A program may use it; it is never removed. */
#define CF_MAX_OPEN_PREFIXES 8

/* The most bytes a value's references may expand to (D-10). A reference
   can name a key that names another twice, so a few lines of
   configuration can double their way to any size: k1 = ${k0}${k0} and
   two dozen more like it is gigabytes. Past this the key is refused, by
   name, before the memory is asked for. A megabyte is far more than a
   setting needs and far less than a program misses. It is not a build
   option like the limits in cf_build_options.h, because it sizes no
   buffer and no frame: nothing outside the library depends on it. */
#define CF_EXPAND_MAX 1048576ul

/* The most bytes all the references in one configuration may expand to
   together. CF_EXPAND_MAX bounds a key, not a file: a value just under
   it, named by ten thousand short lines, is gigabytes with no key over
   the limit. Sixteen of the largest value is room for any configuration
   that means it and a bound on one that does not; it is a multiple of
   the per-key limit rather than of a document's size because references
   draw on every source, so there is no one document to measure. Past it
   the key at which the total was passed is refused, by name. */
#define CF_EXPAND_TOTAL_MAX (16ul * CF_EXPAND_MAX)

/* The steps one match of a pattern may take, by default (D-218):
   cf_builder_pattern_budget has another. */
#define CF_PATTERN_STEPS 1000000ul

/* A rule across keys (2.2, D-211): what cf_builder_relation adds. "Given"
   is given by a source, as CF_REQUIRED has it; a default does not count. */
typedef enum cf_relation {
    CF_REL_REQUIRES    = 1, /* with the key given, every other is            */
    CF_REL_AT_LEAST    = 2, /* the key's number is not below the one other's */
    CF_REL_ONE_OF      = 3, /* of the key and the others, exactly one is     */
    CF_REL_IF_EQUALS   = 4, /* when the key has the value, every other is    */
    CF_REL_MATCHES     = 5, /* the key's text matches a pattern (2.3)        */
    CF_REL_AT_MOST_ONE = 6  /* of the key and the others, one is or none (2.8) */
} cf_relation;

/* INTERNAL (D-51): the definition set the builder keeps. Its members and
   the cf_defset_ and cf_def_ functions over it are exported for
   ConfigForge Doctor and the tests, and outside the 1.x promise, and
   declared only under CF_INTERNAL_API (D-51, D-88); a program defines
   keys through cf_builder_define and the cf_builder_ shorthands. */
struct cf_regex;
struct cfi_names;
struct cf_keyspace;

typedef struct cf_rel {
    struct cf_rel*     next;
    cf_relation        kind;
    const char*        key;
    const char* const* others; /* `count` of them, then NULL */
    size_t             count;
    const char*        text;      /* CF_REL_IF_EQUALS: the value as given;
                                     CF_REL_MATCHES: the pattern; else NULL */
    cf_value               value; /* and read as the key's type */
    const struct cf_regex* regex; /* CF_REL_MATCHES: the pattern, compiled */
    size_t in; /* of the keys "peers.*.a", what "peers.*" has: each such table is
                  held to it (2.9, D-305); 0 for keys that are in none */
} cf_rel;

/* A table of a list or a map, "peers.3", and what stands for it, "peers.*". */
typedef struct cfi_element {
    const char* key;
    size_t      n;
    const char* pattern;
    size_t      patlen;
} cfi_element;

/* A variable that gives a key by a name of its own (D-285). `turn` counts a key's
   from 1: the first wins. */
typedef struct cf_env_name {
    struct cf_env_name* next;
    const char*         key;
    const char*         name;
    size_t              turn;
} cf_env_name;

/* What a table of keys is for, or a command (D-303); by name in byte order. */
typedef struct cf_table_text {
    struct cf_table_text* next;
    const char*           name; /* "server", "servers.*", "remote.add" */
    const char*           text;
} cf_table_text;

/* A key that names the command, and the length of its table with the dot (D-296). */
typedef struct cf_command {
    struct cf_command* next;
    const char*        key;
    size_t             table;
} cf_command;

/* A key that an argument without a dash gives (D-295): `turn` is which one, from 1. */
typedef struct cf_argument {
    struct cf_argument* next;
    const char*         key;
    size_t              turn;
    cf_bool             rest; /* a list, which takes all that are left */
} cf_argument;

typedef struct cf_defset {
    cf_arena* arena;
    cf_def*   defs;
    size_t    count;
    size_t    capacity;
    cf_bool   sealed;

    /* Prefixes exempt from unknown-key rejection.

       A plugin's settings cannot be in the program's contract, because
       the plugin is not in the program either. Without this, Tier 1 and
       a dynamic key space are mutually exclusive - which the first
       example that tried to iterate plugins discovered immediately. */
    const char** open_prefixes; /* grown in the arena, first 8 then doubled */
    size_t       open_count;
    size_t       open_capacity;
    size_t       open_limit;   /* 0: unlimited; cf_defset_init: CF_MAX_OPEN_PREFIXES */
    struct cfi_lists* lists;   /* of values, or NULL */
    struct cfi_lists* tables;  /* whose members have "*" keys, or NULL */
    cf_bool           partial; /* write authorization checks only the supplied keys */
    /* Built before the program runs: a source of its run may still give a
       required key, so one with no value is not refused (gen build, D-206). */
    cf_bool open_run;

    /* Until it is sealed, a hash of each definition's position (plus one;
       0 is empty), so defining N keys checks each against the others in
       constant time rather than N - which made 10,000 definitions take a
       second (bench/). Sealing sorts the definitions and drops it. */
    size_t* index;
    size_t  index_cap;

    const unsigned char* digest_key; /* 16 bytes in the arena, or NULL: FNV-1a (D-85) */
    int fp_kind; /* a cf_fp_kind: 0 FNV-1a, the zeroed default (D-184) */
    const struct cf_digest_fn* digest_fn; /* the program's own, or NULL (D-185) */
    const char*                fp_text;   /* what it gave when the configuration was
                                             created; NULL before that */

    const cf_decoder* decoders; /* the program's (D-300), or NULL */

    int    sizing_mode; /* a cf_sizing: 0 manual, the zeroed default (D-175) */
    size_t sizing_cap;  /* its cap in bytes, 0 for none */
    struct cf_schema_unit* schema_units;
    cf_rel*                relations; /* in the order they were added, or NULL */
    cf_rel*                last_relation;
    cf_bool                members_related; /* one is of a list's or a map's tables */
    /* The CF_REL_MATCHES of them by key: open addressing, under half full. */
    const cf_rel** patterns;
    size_t         patterns_cap;
    size_t         pattern_count;
    unsigned long  pattern_steps; /* most steps of one match; 0: unlimited (D-218) */

    /* Code that only a program that asks for it links (L-33): each is set by
       the call that gives it something to do, and NULL without one. */
    cf_bool (*relate)(const struct cf_keyspace* ks, const struct cf_defset* ds,
                      const struct cfi_names* names, const cfi_element* of,
                      cf_bool   open,
                      cf_error* err); /* cfi_defs_relations, with `relations` */
    cf_bool (*fp_store)(struct cf_defset* ds, const struct cf_keyspace* ks,
                        cf_arena* arena); /* ..._fingerprint_store, with `digest_fn` */

    cf_env_name* env_names; /* in the order they were added, or NULL */
    cf_env_name* last_env_name;
    cf_argument* arguments; /* by their turn, or NULL */
    cf_command*  commands;  /* the CF_COMMAND keys in their order, or NULL */
    cf_bool      shared;    /* two keys may be of two commands: ask at create */
    size_t       env_turns; /* the most that one key has */

    cf_table_text* texts; /* what the tables are for, or NULL */
} cf_defset;

#if CF_INTERNAL_API
CF_NODISCARD CF_API cf_bool cf_defset_init(cf_defset* ds, cf_arena* arena, size_t hint);

/* Copies the descriptor. Rejects a definition that contradicts itself:
   a default outside its own range, an empty enum, a range on a type
   that has none. Those are programming errors and are worth refusing
   at the point they are written. */
CF_NODISCARD CF_API cf_bool cf_define(cf_defset* ds, const cf_def* d, cf_error* err);

CF_NODISCARD CF_API cf_bool cf_def_bool(cf_defset* ds, const char* key, cf_bool dflt,
                                        unsigned flags, cf_error* err);
CF_NODISCARD CF_API cf_bool cf_def_int(cf_defset* ds, const char* key, cf_i64 dflt,
                                       cf_i64 min, cf_i64 max, unsigned flags,
                                       cf_error* err);
CF_NODISCARD CF_API cf_bool cf_def_text(cf_defset* ds, const char* key,
                                        const char* dflt, unsigned flags,
                                        cf_error* err);
#if CF_WITH_REAL
CF_NODISCARD CF_API cf_bool cf_def_real(cf_defset* ds, const char* key, double dflt,
                                        double min, double max, unsigned flags,
                                        cf_error* err);
#endif

/* Sorts for binary lookup; calling twice is harmless. */
CF_API void cf_defset_seal(cf_defset* ds);

/* Exempt a prefix from unknown-key rejection. */
CF_NODISCARD CF_API cf_bool cf_defset_open(cf_defset* ds, const char* prefix,
                                           cf_error* err);

/* Register a named unit before reading a schema. The descriptor and its name
   stay valid for the lifetime of definitions that use it. Duplicate names,
   including duration and size, are refused.
   Guarantee: strong. A refusal leaves the registrations unchanged. */
CF_NODISCARD CF_API cf_bool cf_defset_unit(cf_defset* ds, const struct cf_unit* unit);

/* Definitions from a JSON Schema (draft 2020-12 or 2019-09), the reverse
   of cf_schema_write: an object's properties are keys, a leaf's type,
   range, length, enum, default, x-unit, x-sources (its policy, 2.2), deprecated
   and writeOnly (sensitive) its definition, "required" CF_REQUIRED, an array of scalars
   a list, and additionalProperties true an open prefix, or with a schema in it what
   every name there has, "<key>.<name>" (2.8, D-290). An object's dependentRequired,
   `if` and `then`, `oneOf` of required names, x-configforge-atleast and an allOf of
   these are relations between keys (D-211). `$ref` names a part of the same document,
   which is read in its place, and what is beside null in an anyOf is optional (2.8,
   D-289). A keyword this library does not read - patternProperties, $anchor, another
   anyOf and the rest - is refused by name and place rather than dropped: a constraint
   the program believes in and the library does not enforce is worse than an error. Read
   by the JSON reader, so CF_E_CAPABILITY in a build without CF_WITH_JSON. `name` is
   what errors call the text. (1.2) */
CF_NODISCARD CF_API cf_bool cf_defset_schema(cf_defset* ds, const char* text, size_t n,
                                             const char* name, cf_error* err);
/* The same, from a file. (1.2) */
CF_NODISCARD CF_API cf_bool cf_defset_schema_file(cf_defset* ds, const char* path,
                                                  cf_error* err);

/* Is this key under an exempt prefix? Matches at a segment boundary
   only, so opening "plugins" does not open "pluginsomething". */
CF_NODISCARD CF_API cf_bool cf_defset_is_open(const cf_defset* ds, const char* key,
                                              size_t keylen);

/* Authored descriptors are returned for exact keys. A declared list's
   count and canonical decimal indices return immutable scalar
   projections; an item projection's key is the list root. Enumeration
   still returns only authored descriptors. */
CF_API const cf_def* cf_defset_find(const cf_defset* ds, const char* key,
                                    size_t keylen);
/* The declared list containing a key, including its root. Unlike find,
   this also finds a list whose caller supplied an invalid member name,
   so the apply pass can refuse that member instead of treating it as
   an unrelated, undefined setting. */
CF_API const cf_def* cf_defset_list(const cf_defset* ds, const char* key,
                                    size_t keylen);
/* The fingerprint of `ks` under these definitions (cf_fingerprint): as
   cf_ks_digest, except that a key defined CF_SENSITIVE enters by its
   cf_ks_value_digest text, as a value-blind report shows it, rather
   than by its value. `ds` may be NULL: nothing is sensitive. */
CF_API cf_u64 cf_defset_fingerprint(const cf_defset* ds, const cf_keyspace* ks);

/* A fingerprint of either kind in the making (D-184). Both cover the
   same key/type/value entries; FNV-1a retains its legacy representation,
   and SHA-256 frames each field with its length. Begin with a kind
   (a cf_fp_kind), give each selected entry as cf_fingerprint_step takes
   it, then cf_fp_text writes "fnv1a:" and 16 hex digits (22) or
   "sha256:" and 64 (71) into `buf` as far as `cap` allows and returns
   the length it needs. cf_fp_text ends a SHA-256 state: call it once,
   last. Exported for Doctor, which recomputes a report's.
   Guarantee: nothrow. */
#define CFI_DIGEST_MAX 64   /* a digest's bytes */
#define CFI_FP_TEXT_MAX 146 /* 16 of name, ':', 128 digits, NUL */
typedef struct cf_fp_state {
    int                        kind;
    cf_u64                     fnv;
    cfi_sha256                 sha;
    const struct cf_digest_fn* fn; /* the program's own, or NULL */
} cf_fp_state;
CF_API void   cf_fp_begin(cf_fp_state* s, int kind);
CF_API void   cf_fp_entry(cf_fp_state* s, const char* key, size_t keylen,
                          const char* type, const char* text, size_t n);
CF_API size_t cf_fp_text(cf_fp_state* s, char* buf, size_t cap);
/* The fingerprint of `ks` as text, of the kind `ds` was given
   (cf_builder_fingerprint; FNV-1a when `ds` is NULL). With a function of
   the program's own, the text stored when the configuration was created. */
CF_API size_t cf_defset_fingerprint_text(const cf_defset* ds, const cf_keyspace* ks,
                                         char* buf, size_t cap);
/* Runs the program's function, which `ds` has, over `ks` once and stores its
   text in `arena`. False: no memory. */
cf_bool cfi_defset_fingerprint_store(cf_defset* ds, const cf_keyspace* ks,
                                     cf_arena* arena);
#endif /* CF_INTERNAL_API */
/* The kinds of fingerprint (D-184): FNV-1a tells changes apart and is the
   default; SHA-256 decides - approving a configuration, letting it
   through a gate - where FNV-1a's collisions can be made on purpose. */
typedef enum cf_fp_kind { CF_FP_FNV1A = 0, CF_FP_SHA256 = 1 } cf_fp_kind;

/* A digest function of the program's own for the fingerprint (D-185): an
   HMAC a rule asks for, a microcontroller's hash engine. `size` is the
   struct's own at the call. `name` is what stands before the digits,
   1 to 16 of a-z, 0-9 and '-', and none of the library's own ("fnv1a",
   "sip24", "sha256"). `out_len` is the digest's length, 8 to 64 bytes.
   For each fingerprint the library calls `init` once, `update` with the
   bytes in as many pieces as it likes, and `final` once, which writes
   `out_len` bytes to `out`. */
typedef struct cf_digest_fn {
    size_t      size;
    const char* name;
    size_t      out_len;
    void (*init)(void* ctx);
    void (*update)(void* ctx, const void* p, size_t n);
    void (*final)(void* ctx, unsigned char* out);
    void* ctx;
} cf_digest_fn;

/* The fingerprint a step at a time, for a reader that holds keys as text -
   Doctor, recomputing a report's - and not as a key space: start from the
   seed, then give each selected entry in key order its key, the type name
   (cf_type_name) and the value's text, or for a secret the text of its
   cf_ks_value_digest. cf_defset_fingerprint is these steps over a key
   space, so the two cannot disagree.
   Guarantee: nothrow. A hash of what is given; a NULL key, type or text is empty. */
CF_API cf_u64 cf_fingerprint_seed(void);
CF_API cf_u64 cf_fingerprint_step(cf_u64 h, const char* key, size_t keylen,
                                  const char* type, const char* text, size_t n);
/* Whether `v`, a value of the definition's own type, is one the definition
   permits: CF_REFUSAL_NONE when it is, else the kind (range, allowed
   spelling, length). A value of another type is CF_REFUSAL_NONE. The
   library's own test, with no message and no bound (D-115). A NULL is
   CF_REFUSAL_NONE. (2.18)
   Guarantee: nothrow. Reads the definition and the value. */
CF_API cf_refusal cf_def_refusal(const cf_def* d, const cf_value* v);

/* The range as the messages, the help and the man page show it, `1..65535`;
   an end nobody set, held as the type's smallest or largest number, is left
   out: `3..`, `..65535`. Returns `buf`. (2.18)
   Guarantee: nothrow. */
#define CF_RANGE_TEXT_MAX (2 * CF_VALUE_TEXT_MAX + 2)
CF_API const char* cf_def_range_text(const cf_def* d, char* buf, size_t cap);

/* The name that JSON Schema's `format` has for it, "date-time"; NULL for
   CF_FORMAT_NONE and what is no format. (2.18)
   Guarantee: nothrow. */
CF_API const char* cf_text_format_name(cf_text_format f);

#if CF_INTERNAL_API
CF_API size_t        cf_defset_count(const cf_defset* ds);
CF_API const cf_def* cf_defset_at(const cf_defset* ds, size_t i);

/* Nearest defined key by edit distance, or NULL when nothing is close.
   This is what turns "unknown key server.pot" into "did you mean
   server.port", and it is available only because the definition set is
   a contract rather than documentation. */
CF_API const cf_def* cf_defset_nearest(const cf_defset* ds, const char* key,
                                       size_t keylen, size_t* distance);

#endif /* CF_INTERNAL_API */

/* An existing deprecated scalar that may feed a split. Internal (D-122). */
const cf_def* cfi_split_source(const cf_defset* ds, const char* key);
cf_bool       cfi_split_error(cf_error* err, const char* key);

/* Read textual input as declared, including an integer's optional unit. */
const char* cfi_def_asked(const cf_def* d, const cf_value* v, char* why, size_t cap);
cf_bool     cfi_read_defined_text(const cf_def* d, const cf_text* text, cf_value* out,
                                  const char** why);

/* cf_builder_relation over a definition set. Internal (D-211). */
cf_bool cfi_defset_relation(cf_defset* ds, cf_relation kind, const char* key,
                            const char* const* others, size_t n, const char* value,
                            cf_error* err);

/* The number of CF_SENSITIVE definitions, and in *out a list of them
   from `ar`: NULL when there are none, or `ar` has no room for it.
   Internal. */
size_t cfi_defset_secrets(const cf_defset* ds, cf_arena* ar, const cf_def*** out);

/* The CF_SENSITIVE definition nearest `key` within the cutoff
   cf_defset_nearest uses, or in the table that `key` is, or NULL. With the `n` secrets
   listed in `only`, a name costs `n` comparisons; with `only` NULL every definition is
   walked. *left, unless NULL, is how many names may still be compared letter by letter:
   once it is 0, a name that could be near one is held to be. Internal (D-84). */
const cf_def* cfi_defset_nearest_secret(const cf_defset* ds, const cf_def* const* only,
                                        size_t n, const char* key, size_t keylen,
                                        size_t* left);

/* cf_defset_find for a walk over a key space: cfi_near's *walk. Internal. */
const cf_def* cfi_defset_near(const cf_defset* ds, const char* key, size_t keylen,
                              size_t* walk);

/* Whether a value of `type` at `key` is shown as a secret, `d` being the key's
   definition or NULL: CF_SENSITIVE, or a name that says so (D-329). What a program
   may do with a key is asked of CF_SENSITIVE alone; this is for what is shown.
   Internal. */
cf_bool cfi_named_secret(const cf_def* d, const char* key, size_t keylen, cf_type type);

/* Whether `e` is shown as a secret: cfi_named_secret, or it has no definition
   and is marked CF_CAND_SECRET_LIKE. Internal. */
cf_bool cfi_entry_secret(const cf_defset* ds, const cf_entry* e);

/* A table in a list, members.c. Internal (D-270). */
cf_def* cfi_defset_exact(const cf_defset* ds, const char* key, size_t keylen);

/* What a declared list's length is, and an element of a list of values; the
   list's own key is count.key[0, keylen). */
struct cf_list_projection {
    cf_def count;
    cf_def item;
    size_t keylen;
};

/* Lists by their keys: open addressing, under half full. */
struct cfi_lists {
    struct cf_list_projection** slots;
    size_t                      cap;
    size_t                      count;
    size_t                      maps; /* of them, "server.<name>" (D-290) */
};

cf_bool                          cfi_lists_add(cf_arena* arena, struct cfi_lists** set,
                                               struct cf_list_projection* p);
const struct cf_list_projection* cfi_lists_find(const struct cfi_lists* set,
                                                const char* key, size_t n);

cf_bool cfi_member_key(const char* key);
cf_bool cfi_members_here(const char* key, cf_error* err);
cf_bool cfi_member_key_valid(const char* key, size_t n);
cf_bool cfi_member_map(const cf_defset* ds, const char* key, size_t n);
size_t  cfi_member_pattern(const cf_defset* ds, const char* key, size_t n, char* out,
                           size_t cap);
const cf_def* cfi_defset_in_list(const cf_defset* ds, const char* key, size_t keylen);
const cf_def* cfi_member_find(const cf_defset* ds, const char* key, size_t n);
/* Whether the key is the member that `def`, a definition's key, is of in some element;
   of a contract with maps the answer is no, which is to say that it is not known. */
cf_bool cfi_member_is(const cf_defset* ds, const char* def, const char* key, size_t n);
const char* cfi_member_refused(const cf_def* d);
cf_bool     cfi_member_clash(const cf_defset* ds, const cf_def* d);
cf_bool     cfi_member_prefix_valid(const char* prefix, size_t n);
cf_bool     cfi_member_defined(cf_defset* ds, const char* key);

/* The name of the source candidate `k` of `c` came from, or "?".
   Internal: the diff's lines and cf_live's "key-changed" events. */
struct cf_config;
const char* cfi_source_name(const struct cf_config* c, const cf_candidate* k);

/* The source of candidate `c` in `sv`: the one its origin names, else the
   first of its rank (two sources may share one), else NULL. Internal:
   explain(), the report, `gen build`. */
#if CF_INTERNAL_API
struct cf_source;
struct cf_source_view;
CF_API const struct cf_source* cfi_cand_source(const struct cf_source_view* sv,
                                               const cf_candidate*          c);
#endif

/* ------------------------------------------------------------------ *
 * Applying the contract
 *
 * Run after cf_ks_resolve. Converts every textual candidate to the
 * type its definition names, validates it, and marks failures as
 * rejected with a reason rather than discarding them. Re-selects
 * afterwards, so a rejected winner hands over to the next candidate
 * down the chain only when that is what the definition asked for.
 * ------------------------------------------------------------------ */

typedef enum cf_unknown_policy {
    CF_UNKNOWN_IGNORE = 0, /* shared files legitimately carry others' keys */
    CF_UNKNOWN_WARN,
    CF_UNKNOWN_REJECT
} cf_unknown_policy;

typedef struct cf_apply_report {
    size_t converted;
    size_t rejected;
    size_t unknown;
    size_t deprecated;
    size_t defaults_used;
} cf_apply_report;

/* Turning a candidate's rank into the source name a policy names is the
   one thing the apply pass needs from outside the core. It asks rather
   than taking a cf_source_view, so the core keeps knowing that sources
   exist and nothing about what they are - the same shape as the command
   line's spec, and for the same reason: a test can answer the question
   with no sources existing.

   May be NULL when no key carries a policy. */
/* Renders a policy list as the specification writes it: "env > local".
   Shared because both the rejection message and the coherence check
   below want the same spelling, and two renderings of one thing drift.
   Guarantee: nothrow. Measure-or-write as cf_fmt: the text is cut where `cap` ends,
   a NULL `buf` stores nothing, and a NULL or empty policy gives "". */
CF_API void cf_policy_text(const char* const* policy, char* buf, size_t cap);

typedef struct cf_rank_names {
    const char* (*name_of)(const void* ctx, int rank);
    const void* ctx;
} cf_rank_names;

/* Applies the definitions to the key space: types, defaults, policy, lists, arrays.
   Guarantee: basic. `ks` stays valid but may be applied up to the key that failed
   (the caller drops it, as the builder does); `ds` is untouched, `report` is zeroed
   first, and a NULL `ks` or `ds` fails with `err` set before anything is touched. */
CF_NODISCARD CF_API cf_bool cf_defs_apply(cf_keyspace* ks, const cf_defset* ds,
                                          const cf_rank_names* names,
                                          cf_unknown_policy    unknown,
                                          cf_apply_report* report, cf_error* err);

#if CF_INTERNAL_API
/* How the pass names the source a candidate came from. Two sources may share
   a rank, so a builder answers for the candidate (`of`); a caller with ranks
   only (`ranks`, cf_defs_apply) answers for its rank. Either may be NULL. */
typedef struct cfi_names {
    const char* (*of)(const void* ctx, const cf_candidate* c);
    const void*          ctx;
    const cf_rank_names* ranks;
    struct cfi_errors*   errors; /* cf_builder_errors, or NULL */
} cfi_names;

/* What cf_builder_errors asked of a build, and its errors so far. */
typedef struct cfi_errors {
    cf_bool collect;
    void (*handler)(const cf_error* e, int severity, void* user);
    void*    user;
    size_t   count;
    cf_bool  unread; /* a source could not be read: a key it has is not known */
    cf_error first;
} cfi_errors;

/* After an error in `e`: CF_TRUE when the build goes on, with `e` handed over
   and cleared; CF_FALSE when it stops with `e` (`s` may be NULL). */
cf_bool cfi_errors_keep(cfi_errors* s, cf_error* e);
/* Hands the error that stops the build over. */
void cfi_errors_hand(cfi_errors* s, const cf_error* e);
/* The first refusal of a builder, which cf_builder_create says; `e` is cleared. */
struct cf_builder;
void cfi_builder_refuse(struct cf_builder* b, cf_error* e);
/* The value of a key: CF_E_KEY where there is none, CF_E_CONVERT for one that is not
   of the type. */
CF_NODISCARD cf_code cfi_config_value(const struct cf_config* c, const char* key,
                                      cf_type want, const cf_value** out);
/* `more` definitions come now: the room for them at once, where there is any. */
void cfi_builder_expect(struct cf_builder* b, size_t more);
void cfi_defset_expect(cf_defset* ds, size_t more);
/* The key has an error, and whether it has one. */
void    cfi_entry_fail(cf_entry* e);
cf_bool cfi_entry_failed(const cf_entry* e);
/* Whether a document has a null for the key, and may (CF_OUT_NULL). */
cf_bool cfi_entry_null(const cf_entry* e);
/* Whether `key`, which `d` defines and whose entry, a list's length, is `e`, is said to
   be null, which is all that a key that is required asks. */
cf_bool cfi_said_null(const cf_keyspace* ks, const cf_def* d, const char* key,
                      const cf_entry* e);

/* The name of the source of `c`, or NULL. */
const char* cfi_candidate_name(const cfi_names* names, const cf_candidate* c);

/* The CF_REL_MATCHES of a key, or NULL; and one more, whose key has none.
   False without memory for it. */
const cf_rel* cfi_defset_pattern(const cf_defset* ds, const char* key);
cf_bool       cfi_defset_pattern_add(cf_defset* ds, const cf_rel* r);

/* The name of a format, NULL for none; the format of a name, CF_FORMAT_NONE for one
   that is not known; and whether a text is of it. */
cf_text_format cfi_text_format_named(const char* p, size_t n);
cf_bool        cfi_text_format_holds(cf_text_format f, const char* p, size_t n);

/* One more name of a variable, and the one that is `name`, or NULL. */
/* One more option of `key`, and the argument whose turn is `turn`, 0 for the next. */
cf_bool cfi_defset_alias(cf_defset* ds, const char* key, const char* alias,
                         cf_error* err);
cf_bool cfi_defset_argument(cf_defset* ds, const char* key, size_t turn, cf_error* err);

/* ---- commands (command.c, D-296) ---- */

/* Where a key is for a scope, "" or "serve." or "remote.add.". */
typedef enum cfi_command_place {
    CFI_COMMAND_IN = 0, /* one of its keys                              */
    CFI_COMMAND_BELOW,  /* in the table of a command yet to be given    */
    CFI_COMMAND_APART   /* in the table of a command that was not given */
} cfi_command_place;

/* A definition with CF_COMMAND is one, and what all of them together may be, which is
   known when every key is defined. */
cf_bool cfi_defset_command(cf_defset* ds, const char* key, cf_error* err);
cf_bool cfi_commands_check(const cf_defset* ds, cf_error* err);

/* The key that names the command in scope[0, n), or NULL; whether a name is one of its
   commands; and the scope that the values have. */
CF_API const cf_def* cfi_command_at(const cf_defset* ds, const char* scope, size_t n);
cf_bool              cfi_command_is(const cf_def* d, const char* name, size_t n);
void cfi_command_scope(const cf_defset* ds, const struct cf_keyspace* ks, char* scope,
                       size_t cap);

CF_API cfi_command_place cfi_command_in(const cf_defset* ds, const char* scope,
                                        const char* key);
/* Whether the keys are of two commands of which one is given; and a key as it is typed
   in a scope. */
CF_NODISCARD CF_API cf_bool cfi_command_never(const cf_defset* ds, const char* a,
                                              const char* b);
CF_API const char*          cfi_command_short(const cf_defset* ds, const char* scope,
                                              const char* key);
/* What the table `name` is for. The second refuses a name that is neither a table of a
   key nor a command; the first takes it as it is. */
cf_bool cfi_defset_table(cf_defset* ds, const char* name, const char* text,
                         cf_error* err);
cf_bool cfi_defset_describe(cf_defset* ds, const char* name, const char* text,
                            cf_error* err);
/* The text of the table name[0, n), and of the innermost one that has a text and the
   key in it; or NULL. */
CF_API const cf_table_text* cfi_table_text(const cf_defset* ds, const char* name,
                                           size_t n);
CF_API const cf_table_text* cfi_table_of(const cf_defset* ds, const char* key);
/* Whether a command of the scope has a text; and whether `name` is one of them. */
CF_NODISCARD CF_API cf_bool cfi_commands_told(const cf_defset* ds, const char* scope);
CF_NODISCARD CF_API cf_bool cfi_command_named(const cf_defset* ds, const char* scope,
                                              const char* name);

cf_bool            cfi_defset_env_name(cf_defset* ds, const char* key, const char* name,
                                       cf_error* err);
const cf_env_name* cfi_env_name_find(const cf_defset* ds, const char* name, size_t n);
/* The next name of `key` after `from`, the first for NULL; or NULL. */
CF_API const cf_env_name* cfi_env_next(const cf_defset* ds, const char* key,
                                       const cf_env_name* from);

/* The relations' check, once every winner is chosen: with `open`, a key
   without a value is one that a later source may give, as in a build before
   the run (D-211). Those of the table `of`, or of the keys that are in none. */
cf_bool cfi_defs_relations(const cf_keyspace* ks, const cf_defset* ds,
                           const cfi_names* names, const cfi_element* of, cf_bool open,
                           cf_error* err);
/* The length of the "peers.*" or "<map>.<name>" that `key` is in, the innermost one,
   or 0. */
size_t cfi_member_element(const char* key);

/* CF_RANK_DEFAULT, for what is below cf_source.h. */
#define CFI_DEFAULT_RANK 40

/* The winner of `e` among those that can win: the policy of `d`, which may be
   NULL, or else the rank says which. */
void cfi_entry_choose(cf_entry* e, const cf_def* d, const cfi_names* names,
                      cf_arena* arena);

/* A declared list whose elements are all there, as its length says. */
cf_bool cfi_list_whole(const cf_keyspace* ks, const cf_def* d, const cf_entry* count,
                       cf_bool* default_used, cf_error* err);

/* The bytes of the list that the key is the length of, by the contract: 5 for
   "ports.count"; 0 where it is no length. */
CF_NODISCARD CF_API size_t cfi_defset_length(const cf_defset* ds, const char* key,
                                             size_t n);

/* Whether d is the length of a list of tables: "upstream.count". */
CF_NODISCARD CF_API cf_bool cfi_table_length(const cf_defset* ds, const cf_def* d);

/* The three steps of a contract for tables in lists, run where ds->tables is
   set: before the contract, before arrays are cut, and after; and whether an
   entry is the length of such a list. */
cf_bool cfi_members_defaults(cf_keyspace* ks, const cf_defset* ds, cf_error* err);
void    cfi_members_own(cf_keyspace* ks, const cf_defset* ds, const cfi_names* names);
cf_bool cfi_members_length(const cf_defset* ds, const cf_entry* e);
cf_bool cfi_members_whole(const cf_keyspace* ks, const cf_defset* ds,
                          const cfi_names* names, cf_bool open, cf_apply_report* report,
                          cf_error* err);

/* cf_defs_apply for a builder. `predicted` is for a predicted report only:
   closed unknowns cannot win under REJECT, and missing required keys are
   left unselected. */
cf_bool cfi_defs_apply(cf_keyspace* ks, const cf_defset* ds, const cfi_names* names,
                       cf_unknown_policy unknown, cf_apply_report* report,
                       cf_error* err, cf_bool predicted);
#endif

/* Definition defaults, as an ordinary source. Declared here because
   it is the one source that reads a definition set; it is implemented
   with the others.

   A default is a value from the lowest-precedence source rather than a
   separate mechanism, which is why explain() shows one losing to a
   file with no special case anywhere - and why it has a name to print
   rather than a question mark.
   Guarantee: strong. A NULL `s` fails before anything is touched; otherwise `s` is
   set whole. The definitions are only referred to. */
CF_NODISCARD CF_API cf_bool cf_source_defaults(struct cf_source* s, const char* name,
                                               int rank, const cf_defset* ds);

/* Give the environment source the key list, so it accepts the natural
   single-underscore spelling as well as the escaped one. Without a
   contract only the escaped spelling can be enumerated unambiguously;
   with one, both work and nobody has to type the escape.
   Guarantee: nothrow. Stores the pointer; a NULL `s` is ignored. */
CF_API void cf_source_env_defs(struct cf_source* s, const cf_defset* ds);

/* Give a .env file the same natural names and list separators.
   Guarantee: nothrow. As cf_source_env_defs. */
CF_API void cf_source_dotenv_defs(struct cf_source* s, const cf_defset* ds);

/* Give a file, or a directory of them, the list separators, for a format
   that carries no types (cf_flatten_lists): a declared list splits an
   INI value as it splits the environment's. (1.2)
   Guarantee: nothrow. As cf_source_env_defs. */
CF_API void cf_source_file_defs(struct cf_source* s, const cf_defset* ds);

/* Give the command-line source the key list, which is what unlocks
   --key value, --no-key and aliases. Without it only the = form carries
   a value, because nothing else can be parsed correctly.
   Guarantee: nothrow. As cf_source_env_defs. */
CF_API void cf_source_cli_defs(struct cf_source* s, const cf_defset* ds);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_DEFINE_H */
