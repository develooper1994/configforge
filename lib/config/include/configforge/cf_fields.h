/*
 * cf_fields.h - a program's own struct, filled from one table (D-256).
 *
 *     typedef struct settings {
 *         char           host[64];
 *         unsigned short port;
 *         cf_i64         timeout_ms;
 *         cf_bool        tls;
 *         char           token[80];
 *     } settings;
 *
 *     static const cf_field fields[] = {
 *         CF_FIELD_TEXT(settings, host, "server.host", "0.0.0.0"),
 *         CF_FIELD_UINT(settings, port, "server.port", 8080, 1, 65535),
 *         CF_FIELD_DURATION(settings, timeout_ms, "server.timeout", 30000, 1, 3600000),
 *         CF_FIELD_BOOL(settings, tls, "tls", 0),
 *         CF_FIELD_TEXT_WITH(settings, token, "token", NULL, CF_REQUIRED |
 * CF_SENSITIVE, "The access token")
 *     };
 *
 *     settings s;
 *     cf_error err = CF_ERROR_INIT;
 *     if (!cf_load("myapp", argc, argv, CF_FIELDS_OF(fields), &s, &err)) {
 *         fprintf(stderr, "%s\n", err.message);
 *         return 1;
 *     }
 *
 * Nothing is left to free, and no member points anywhere: a text is copied
 * into its array, and one that is longer is refused, never cut. The table is
 * a constant, so it can lie in flash. Each entry is one key of the contract;
 * its key is written out, since C has no name of a member at run time.
 *
 * A member can be in a struct inside the struct:
 * CF_FIELD_UINT(settings, server.port, "server.port", 8080, 1, 65535).
 *
 * Two entries say more of the field before them (2.8, D-276): that it is a list,
 * and that a function of the program's has to take its value.
 *
 *     unsigned short ports[8];
 *     unsigned       ports_count;
 *
 *     static const cf_field_rule local = {is_local, NULL};
 *
 *     CF_FIELD_UINT(settings, ports[0], "ports", 0, 1, 65535),
 *     CF_FIELD_LIST(settings, ports, ports_count),
 *     CF_FIELD_RULE(settings, local),
 *
 * An entry CF_FIELD_ENV(settings, "PORT") behind a field names an environment
 * variable that gives it too, by its whole name (2.8, D-285); there can be more
 * than one, and the first that is set wins. CF_FIELD_FORMAT(settings,
 * CF_FORMAT_URI) behind a text says what it has to be (2.8, D-288), and
 * CF_FIELD_STEP(settings, 512) behind a whole number what it is a multiple of
 * (2.8, D-289).
 *
 * CF_FIELD_ALIAS(settings, "p") behind a field is one more name of its option, -p,
 * and CF_FIELD_ARGUMENT(settings) says that the next argument without a dash gives
 * it (2.9, D-295).
 *
 * And one entry is a list of structs, each filled from a table of its own (2.8,
 * D-277); a build without CF_WITH_MEMBERS refuses it.
 *
 *     upstream up[8];
 *     unsigned up_count;
 *
 *     static const cf_field_table upstream_table = {CF_FIELDS_OF(upstream_fields)};
 *
 *     CF_FIELD_TABLES(settings, up, up_count, "upstream", upstream_table),
 */

#ifndef CONFIGFORGE_CF_FIELDS_H
#define CONFIGFORGE_CF_FIELDS_H

#include "configforge/cf_define.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

struct cf_config;
struct cf_builder;
struct cf_edit;

/* What a member is. An integer has its own width, which its value and its
   range have to fit. */
typedef enum cf_field_kind {
    CF_FIELD_KIND_BOOL = 1, /* an integer type: 1 or 0                    */
    CF_FIELD_KIND_INT,      /* a signed integer type                      */
    CF_FIELD_KIND_UINT,     /* an unsigned one                            */
    CF_FIELD_KIND_DURATION, /* signed, in milliseconds; "1m30s" as text   */
    CF_FIELD_KIND_BYTES,    /* unsigned, in bytes; "512MiB" as text       */
    CF_FIELD_KIND_REAL,     /* float or double                            */
    CF_FIELD_KIND_TEXT,     /* an array of char                           */
    CF_FIELD_KIND_CHOICE,   /* an integer or enum: which of `names` it is */
    CF_FIELD_KIND_LIST,     /* (2.8) the field before is an array's first
                               element: the member is its count, `dflt` the
                               array's offset, `min` an element's size and
                               `max` how many there are                   */
    CF_FIELD_KIND_RULE,     /* (2.8) the field before has a rule: `text` is
                               the address of a cf_field_rule             */
    CF_FIELD_KIND_TABLES,   /* (2.8) a list of structs: as a list, and `text`
                               is the address of a cf_field_table         */
    CF_FIELD_KIND_ENV,      /* (2.8) the variable `text` also gives the field
                               before                                     */
    CF_FIELD_KIND_FORMAT,   /* (2.8) the field before is a text of the format
                               `dflt`, a cf_text_format                   */
    CF_FIELD_KIND_STEP,     /* (2.8) and a whole number that is a multiple of
                               `dflt`                                     */
    CF_FIELD_KIND_NAME,     /* (2.9) in the table of a map's structs, an array
                               of char: the name the user gave             */
    CF_FIELD_KIND_ALIAS,    /* (2.9) the option `text` also gives the field
                               before                                     */
    CF_FIELD_KIND_ARGUMENT  /* (2.9) and the next argument without a dash */
} cf_field_kind;

/* One key and the member it fills; made by the macros below, whose order of
   members is theirs to know. */
typedef struct cf_field {
    const char*   key;
    cf_field_kind kind;
    size_t        offset; /* of the member in the struct                   */
    size_t        size;   /* of the member                                 */
    unsigned      flags;  /* CF_REQUIRED: no default; CF_SENSITIVE, ...    */
    const char*   description;
    cf_i64        dflt;
    cf_i64        min; /* min == max == 0: the member's whole width      */
    cf_i64        max;
    const char*   text;       /* a text's default; NULL and not required: "",
                                 and no value is none                            */
    const char* const* names; /* a choice's, NULL after the last           */
#if CF_WITH_REAL
    double real;
    double real_min; /* both 0: no range                                   */
    double real_max;
#endif
} cf_field;

/* A function of the program's that takes a field's value or refuses it (2.8,
   D-269); of a list, each element. `user` is borrowed, as the rule is, and must
   outlive the configuration. */
typedef struct cf_field_rule {
    cf_check_fn check;
    void*       user;
} cf_field_rule;

/* The table that each struct of a list is filled from (2.8): {CF_FIELDS_OF(t)}.
   Its keys are those of the element: "host" for "upstream.*.host". */
typedef struct cf_field_table {
    const cf_field* fields;
    size_t          count;
    size_t          each;
} cf_field_table;

/* The table, its length and the size of an entry, as the functions below take
   them: an entry can get more members, and a program that was built before has
   the shorter one. */
#define CF_FIELDS_OF(table)                                                            \
    (table), (sizeof(table) / sizeof((table)[0])), sizeof((table)[0])

/* clang-format off */
/* NOLINTBEGIN(bugprone-macro-parentheses) */
#if CF_WITH_REAL
#define CF_FIELD_NO_REAL_ , 0.0, 0.0, 0.0
#else
#define CF_FIELD_NO_REAL_
#endif

/* The member's size, once it is a type the entry can fill: GCC and Clang
   refuse another by the name below. No C89 expression can tell a char array
   from a char*, so elsewhere a pointer the size of an array is not seen. */
#if CF_GNUC && !defined(__cplusplus)
#define CF_FIELD_TYPE_(S, m) __typeof__(((S*)0)->m)
#define CF_FIELD_CHECK_(S, m, name, is)                                                \
    (sizeof(((S*)0)->m) + 0u * sizeof(struct { int name : ((is) ? 1 : -1); }))
#define CF_FIELD_WHOLE_(S, m)                                                          \
    CF_FIELD_CHECK_(S, m, this_member_is_no_integer, (CF_FIELD_TYPE_(S, m))0.5 == 0 || \
                        sizeof(((S*)0)->m) == 1u)
#define CF_FIELD_SIGNED_(S, m)                                                         \
    CF_FIELD_CHECK_(S, m, this_member_is_no_signed_integer,                            \
                    (CF_FIELD_TYPE_(S, m))0.5 == 0 && (CF_FIELD_TYPE_(S, m))-1 < 1)
#define CF_FIELD_UNSIGNED_(S, m)                                                       \
    CF_FIELD_CHECK_(S, m, this_member_is_no_unsigned_integer,                          \
                    (CF_FIELD_TYPE_(S, m))0.5 == 0 && (CF_FIELD_TYPE_(S, m))-1 > 1)
#define CF_FIELD_FLOATING_(S, m)                                                       \
    CF_FIELD_CHECK_(S, m, this_member_is_no_float_or_double,                           \
                    __builtin_types_compatible_p(CF_FIELD_TYPE_(S, m), float) ||       \
                        __builtin_types_compatible_p(CF_FIELD_TYPE_(S, m), double))
#define CF_FIELD_ARRAY_(S, m)                                                          \
    CF_FIELD_CHECK_(S, m, this_member_is_no_array_of_char,                             \
                    __builtin_types_compatible_p(CF_FIELD_TYPE_(S, m)*,                \
                                                 char (*)[sizeof(((S*)0)->m)]))
#else
#define CF_FIELD_WHOLE_(S, m) sizeof(((S*)0)->m)
#define CF_FIELD_SIGNED_(S, m) sizeof(((S*)0)->m)
#define CF_FIELD_UNSIGNED_(S, m) sizeof(((S*)0)->m)
#define CF_FIELD_FLOATING_(S, m) sizeof(((S*)0)->m)
#define CF_FIELD_ARRAY_(S, m) sizeof(((S*)0)->m)
#endif
#define CF_FIELD_WHOLE_OF_(S, m, kind, size, key, dflt, min, max, flags, about)        \
    { (key), (kind), offsetof(S, m), (size), (flags), (about), (cf_i64)(dflt),         \
      (cf_i64)(min), (cf_i64)(max), NULL, NULL CF_FIELD_NO_REAL_ }

/* CF_FIELD_X(struct, member, key, default, ...): with the default, not required
   and with no description. CF_FIELD_X_WITH takes both after the rest; with
   CF_REQUIRED in the flags the default is not looked at. */
#define CF_FIELD_BOOL_WITH(S, m, key, dflt, flags, about)                              \
    CF_FIELD_WHOLE_OF_(S, m, CF_FIELD_KIND_BOOL, CF_FIELD_WHOLE_(S, m), key,           \
                       (dflt) ? 1 : 0, 0, 0, flags, about)
#define CF_FIELD_INT_WITH(S, m, key, dflt, min, max, flags, about)                     \
    CF_FIELD_WHOLE_OF_(S, m, CF_FIELD_KIND_INT, CF_FIELD_SIGNED_(S, m), key, dflt,     \
                       min, max, flags, about)
#define CF_FIELD_UINT_WITH(S, m, key, dflt, min, max, flags, about)                    \
    CF_FIELD_WHOLE_OF_(S, m, CF_FIELD_KIND_UINT, CF_FIELD_UNSIGNED_(S, m), key, dflt,  \
                       min, max, flags, about)
#define CF_FIELD_DURATION_WITH(S, m, key, dflt, min, max, flags, about)                \
    CF_FIELD_WHOLE_OF_(S, m, CF_FIELD_KIND_DURATION, CF_FIELD_SIGNED_(S, m), key,      \
                       dflt, min, max, flags, about)
#define CF_FIELD_BYTES_WITH(S, m, key, dflt, min, max, flags, about)                   \
    CF_FIELD_WHOLE_OF_(S, m, CF_FIELD_KIND_BYTES, CF_FIELD_UNSIGNED_(S, m), key, dflt, \
                       min, max, flags, about)
#define CF_FIELD_TEXT_WITH(S, m, key, dflt, flags, about)                              \
    { (key), CF_FIELD_KIND_TEXT, offsetof(S, m), CF_FIELD_ARRAY_(S, m), (flags),       \
      (about), 0, 0, 0, (dflt), NULL CF_FIELD_NO_REAL_ }
#define CF_FIELD_CHOICE_WITH(S, m, key, dflt, names, flags, about)                     \
    { (key), CF_FIELD_KIND_CHOICE, offsetof(S, m), CF_FIELD_WHOLE_(S, m), (flags),     \
      (about), (cf_i64)(dflt), 0, 0, NULL, (names) CF_FIELD_NO_REAL_ }
#if CF_WITH_REAL
#define CF_FIELD_REAL_WITH(S, m, key, dflt, min, max, flags, about)                    \
    { (key), CF_FIELD_KIND_REAL, offsetof(S, m), CF_FIELD_FLOATING_(S, m), (flags),    \
      (about), 0, 0, 0, NULL, NULL, (dflt), (min), (max) }
#define CF_FIELD_REAL(S, m, key, dflt, min, max)                                       \
    CF_FIELD_REAL_WITH(S, m, key, dflt, min, max, 0u, NULL)
#endif

#define CF_FIELD_BOOL(S, m, key, dflt) CF_FIELD_BOOL_WITH(S, m, key, dflt, 0u, NULL)
#define CF_FIELD_INT(S, m, key, dflt, min, max)                                        \
    CF_FIELD_INT_WITH(S, m, key, dflt, min, max, 0u, NULL)
#define CF_FIELD_UINT(S, m, key, dflt, min, max)                                       \
    CF_FIELD_UINT_WITH(S, m, key, dflt, min, max, 0u, NULL)
#define CF_FIELD_DURATION(S, m, key, dflt, min, max)                                   \
    CF_FIELD_DURATION_WITH(S, m, key, dflt, min, max, 0u, NULL)
#define CF_FIELD_BYTES(S, m, key, dflt, min, max)                                      \
    CF_FIELD_BYTES_WITH(S, m, key, dflt, min, max, 0u, NULL)
#define CF_FIELD_TEXT(S, m, key, dflt) CF_FIELD_TEXT_WITH(S, m, key, dflt, 0u, NULL)
/* `names` is a constant array of texts with NULL after the last; the member is
   the index of the one the key has. */
#define CF_FIELD_CHOICE(S, m, key, dflt, names)                                        \
    CF_FIELD_CHOICE_WITH(S, m, key, dflt, names, 0u, NULL)

/* The field before this entry, whose member is written as the array's first
   element, `m[0]`, is a list: `m` is the array and `n`, an unsigned integer, how
   many elements it has got; the rest of the array is zero. More than fit are
   refused, never cut. A comma parts the elements in the environment, and
   the command line repeats the option. With no source the list is empty: the field's own default is not looked at. With
   CF_REQUIRED in its flags the list has to be set, if to an empty one. */
#define CF_FIELD_LIST(S, m, n)                                                         \
    { NULL, CF_FIELD_KIND_LIST, offsetof(S, n), CF_FIELD_UNSIGNED_(S, n), 0u, NULL,    \
      (cf_i64)offsetof(S, m), (cf_i64)sizeof(((S*)0)->m[0]),                           \
      (cf_i64)(sizeof(((S*)0)->m) / sizeof(((S*)0)->m[0])),                            \
      NULL, NULL CF_FIELD_NO_REAL_ }
/* The field before this entry has `rule`, a cf_field_rule that is a constant. */
#define CF_FIELD_RULE(S, rule)                                                         \
    { NULL, CF_FIELD_KIND_RULE, 0u, 0u, 0u, NULL, 0, 0, 0,                             \
      (const char*)&(rule).check, NULL CF_FIELD_NO_REAL_ }
/* The field before this entry is also given by the variable `name`: "PORT". */
#define CF_FIELD_ENV(S, name)                                                          \
    { NULL, CF_FIELD_KIND_ENV, 0u, 0u, 0u, NULL, 0, 0, 0, (name),                      \
      NULL CF_FIELD_NO_REAL_ }
/* The field before this entry has one more option, `name`, without dashes: "p". */
#define CF_FIELD_ALIAS(S, name)                                                        \
    { NULL, CF_FIELD_KIND_ALIAS, 0u, 0u, 0u, NULL, 0, 0, 0, (name),                    \
      NULL CF_FIELD_NO_REAL_ }
/* The next argument without a dash gives the field before this entry; an array takes
   all that are left. */
#define CF_FIELD_ARGUMENT(S)                                                           \
    { NULL, CF_FIELD_KIND_ARGUMENT, 0u, 0u, 0u, NULL, 0, 0, 0, NULL,                   \
      NULL CF_FIELD_NO_REAL_ }
/* The text before this entry, or each of a list of them, is of `format`, a
   cf_text_format: CF_FORMAT_IPV4. */
#define CF_FIELD_FORMAT(S, format)                                                     \
    { NULL, CF_FIELD_KIND_FORMAT, 0u, 0u, 0u, NULL, (cf_i64)(format), 0, 0, NULL,      \
      NULL CF_FIELD_NO_REAL_ }
/* The whole number before this entry, or each of a list of them, is a multiple of
   `n`, which is 1 or more. */
#define CF_FIELD_STEP(S, n)                                                            \
    { NULL, CF_FIELD_KIND_STEP, 0u, 0u, 0u, NULL, (cf_i64)(n), 0, 0, NULL,             \
      NULL CF_FIELD_NO_REAL_ }
/* The array `m` of structs, `n` of which there are, from the list of tables
   `key`; `table` is a cf_field_table that is a constant. An element has its
   fields' defaults and what they require. More than fit are refused; with no
   source the list is empty, and CF_REQUIRED, the one flag it may have, asks for
   one that is set. An element's table has no list of structs in it.
   With a key that ends in a name of the user's, "server.<name>" (2.9, D-290), the
   structs are the tables of a map, in the order of their names, and `table` has
   one CF_FIELD_NAME. A field of the key "" is then the value of the name itself,
   "labels.<name>": it is the table's one field beside the name, and its default is
   not looked at. A map has no flags. */
#define CF_FIELD_TABLES_WITH(S, m, n, key, table, flags, about)                        \
    { (key), CF_FIELD_KIND_TABLES, offsetof(S, n), CF_FIELD_UNSIGNED_(S, n), (flags),  \
      (about), (cf_i64)offsetof(S, m), (cf_i64)sizeof(((S*)0)->m[0]),                  \
      (cf_i64)(sizeof(((S*)0)->m) / sizeof(((S*)0)->m[0])),                            \
      (const char*)&(table).fields, NULL CF_FIELD_NO_REAL_ }
#define CF_FIELD_TABLES(S, m, n, key, table)                                           \
    CF_FIELD_TABLES_WITH(S, m, n, key, table, 0u, NULL)
/* In the table of a map's structs, the array of char that takes the name. */
#define CF_FIELD_NAME(S, m)                                                            \
    { NULL, CF_FIELD_KIND_NAME, offsetof(S, m), CF_FIELD_ARRAY_(S, m), 0u, NULL, 0, 0, \
      0, NULL, NULL CF_FIELD_NO_REAL_ }
/* NOLINTEND(bugprone-macro-parentheses) */
/* clang-format on */

/* The struct from the command line, the environment and the defaults, the
   sources of cf_app; a key the table does not have is refused. For files and
   other sources, the two functions below around a builder of one's own.
   Guarantee: strong. `out` is written only when every field was read; CF_FALSE,
   with `err` set, otherwise. */
CF_NODISCARD CF_API cf_bool cf_load(const char* name, int argc, char* const* argv,
                                    const cf_field* fields, size_t count, size_t each,
                                    void* out, cf_error* err);

/* A definition for each field. CF_FALSE for an entry that contradicts itself -
   a range its member cannot hold, a default with no name - which
   cf_builder_create then says, as of any definition.
   Guarantee: basic. The fields before the wrong one are defined. */
CF_API cf_bool cf_fields_define(struct cf_builder* b, const cf_field* fields,
                                size_t count, size_t each);

/* Each field from a configuration.
   Guarantee: strong. `out` is written only when every field was read; CF_FALSE,
   with `err` naming the key and where its value was set, otherwise. */
CF_NODISCARD CF_API cf_bool cf_fields_read(const struct cf_config* c,
                                           const cf_field* fields, size_t count,
                                           size_t each, void* out, cf_error* err);

/* The two above with every key of the table under `under`, NULL for none: one table
   for the structs of "cache.a" and "cache.b" (2.9, D-292). A variable that a
   CF_FIELD_ENV names is that one variable wherever the table is.
   Guarantee: basic. As cf_fields_define. */
CF_EXPERIMENTAL(2, 9) cf_bool cf_fields_define_under(struct cf_builder* b,
                                                     const char*        under,
                                                     const cf_field*    fields,
                                                     size_t count, size_t each);
/* Guarantee: strong. As cf_fields_read. */
CF_NODISCARD CF_EXPERIMENTAL(2, 9) cf_bool cf_fields_read_under(
    const struct cf_config* c, const char* under, const cf_field* fields, size_t count,
    size_t each, void* out, cf_error* err);

/* The struct `in` written back (2.9, D-297): each field whose value is not the one of
   the configuration that `e` was begun from is set in `e`, and cf_edit_commit writes
   them. A field that did not change stays out, so it keeps the source it has. Of a
   list that changed every element is set, with those it no longer has unset; an empty
   text where the key has no value is no change. A member that cannot be a value - a
   text with no NUL in it, a count beyond the array, an index past a choice's names,
   a map's name that is no part of a key - is refused, and the range, the rules and
   the policy are cf_edit_commit's to ask, as of every edit.
   Guarantee: basic. After a refusal `e` holds what it was given before and
   cf_edit_commit refuses it with the same error. */
CF_EXPERIMENTAL(2, 9) cf_bool cf_fields_edit(struct cf_edit* e, const char* under,
                                             const cf_field* fields, size_t count,
                                             size_t each, const void* in,
                                             cf_error* err);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_FIELDS_H */
