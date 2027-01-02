/*
 * contract.c - a JSON Schema contract, checked against and written (D-64, D-67).
 *
 *     configforge gen check --schema <schema> <file>...
 *     configforge gen       --schema <schema> [--lang <lang>] [--name
 * <name>] [--out <file>]
 *
 * `check` reads configuration files against the contract as a program
 * built from it would - every key defined, every value of its type and
 * in its range, nothing unknown outside an opened prefix - without
 * writing or running that program: a CI job or a pre-commit hook. The
 * files are sources in the order given, each overriding the ones before.
 *
 * `gen` writes the contract as C: one function that defines every key
 * on a builder with cf_def and cf_builder_define, and opens what the
 * schema opens. A build without the JSON reader - an embedded one - then
 * has the same contract from the same source, and the schema stays the
 * one place it is written. The function reads back through cf_schema as
 * the schema it came from (tests/gen/test_gen.c).
 */

#include "../out_file.h"
#include "diagnostics.h"
#include "gen.h"
#include "spawn.h"

#include <configforge/cf_dom.h>
#include <configforge/cf_platform.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

static int contract_usage(void) {
    fputs("  configforge gen --schema <schema> [--lang <lang>] [--name "
          "<name>] "
          "[--out <file>] [--env-prefix <prefix> (man only)]\n"
          "  configforge gen check --schema <schema> [--report <path>|-] "
          "[--unknown warn|reject] [--all] [--json] <file>...\n",
          stderr);
    return 2;
}

/* ------------------------------------------------------------------ *
 * check
 * ------------------------------------------------------------------ */

/* The report of what the files would configure, marked predicted, written
   whole or not at all to `path` ("-" is standard output). 0, or 2. */
static int check_report(const cf_config* c, const char* path, const char* application) {
    cf_report_info info = CF_REPORT_INFO_INIT;
    cf_error       err  = CF_ERROR_INIT;
    size_t         need;
    char*          buf;
    int            rc = 0;

    info.predicted   = CF_TRUE;
    info.application = application;
    need             = cf_report(c, &info, NULL, 0);
    buf              = (need != 0) ? (char*)malloc(need + 1u) : NULL;
    if (buf == NULL || cf_report(c, &info, buf, need + 1u) != need) {
        free(buf);
        fprintf(stderr, "gen: cannot write the report\n");
        return 2;
    }
    if (strcmp(path, "-") == 0) {
        if (fwrite(buf, 1, need, stdout) != need || fflush(stdout) != 0) {
            fputs("gen: cannot write the report to standard output\n", stderr);
            rc = 2;
        }
    } else if (!cf_file_replace(path, buf, need, NULL, &err)) {
        fprintf(stderr, "gen: %s\n", err.message);
        rc = 2;
    }
    free(buf);
    return rc;
}

/* `check --all`: every error of the files, not the first (D-209). `b` and
   `arena` end here. */
static int check_all(cf_builder* b, cf_arena* arena, const char* schema, int nfiles,
                     cf_bool json) {
    gen_diagnostics list;
    cf_config*      c;
    int             rc;

    memset(&list, 0, sizeof list);
    list.arena = arena;
    if (!gen_diagnostics_ask(&list, b)) {
        list.lost = CF_TRUE;
    }
    c = cf_builder_create(b, NULL);
    if (c == NULL && nfiles > 16) {
        list.unusable = CF_TRUE; /* more files than a builder takes */
    }
    rc = gen_diagnostics_print(&list, json);
    if (c != NULL && !json && rc == 0) {
        printf("ok: %d file(s) hold to %s\n", nfiles, schema);
    }
    cf_config_free(c);
    cf_arena_free(arena);
    return rc;
}

int gen_check(int argc, char** argv) {
    const char*       schema        = NULL;
    const char*       report        = NULL;
    const char*       application   = NULL;
    cf_arena*         schema_arena  = NULL;
    cf_unknown_policy unknown       = CF_UNKNOWN_REJECT;
    cf_bool           unknown_given = CF_FALSE;
    cf_bool           all           = CF_FALSE;
    cf_bool           json          = CF_FALSE;
    cf_builder*       b;
    cf_config*        c;
    cf_error          err    = CF_ERROR_INIT;
    int               nfiles = 0;
    int               i;
    int               rank;

    for (i = 0; i < argc; ++i) {
        const char* arg = argv[i];
        if (arg == NULL) {
            return contract_usage();
        }
        if (strcmp(arg, "--schema") == 0 && i + 1 < argc && argv[i + 1] != NULL &&
            schema == NULL) {
            schema = argv[++i];
        } else if (strcmp(arg, "--report") == 0 && i + 1 < argc &&
                   argv[i + 1] != NULL && report == NULL) {
            report = argv[++i];
        } else if (strcmp(arg, "--unknown") == 0 && i + 1 < argc &&
                   argv[i + 1] != NULL && !unknown_given) {
            ++i;
            if (strcmp(argv[i], "warn") == 0) {
                unknown = CF_UNKNOWN_WARN;
            } else if (strcmp(argv[i], "reject") != 0) {
                return contract_usage();
            }
            unknown_given = CF_TRUE;
        } else if (strcmp(arg, "--all") == 0) {
            all = CF_TRUE;
        } else if (strcmp(arg, "--json") == 0) {
            json = CF_TRUE;
        } else if (strncmp(arg, "--", 2) == 0) {
            return contract_usage();
        } else {
            ++nfiles;
        }
    }
    if (schema == NULL || nfiles == 0 || (report != NULL && (all || json))) {
        return contract_usage(); /* a report has every refusal already */
    }
    if (report != NULL || all || json) {
        schema_arena = cf_arena_new(NULL, 0);
        if (schema_arena == NULL) {
            fprintf(stderr, "gen: cannot start\n");
            return 2;
        }
    }
    /* A schema that cannot be read is unusable input, not a finding
       about the files. */
    b = gen_builder(schema, schema_arena, (report != NULL) ? &application : NULL,
                    unknown, &err);
    if (b == NULL) {
        fprintf(stderr, "gen: %s\n", err.message);
        cf_arena_free(schema_arena);
        return 2;
    }
    /* Each file has a rank of its own, the later file one lower so that
       it still wins: a candidate holds its source's rank, and the report
       names the source by that rank, so two files at one rank would both
       be named after the first, as cf_builder_app_files has it. The builder refuses a
       17th source, so the ranks run from CF_RANK_USER_FILE down to 5, above
       CF_RANK_CLI. */
    rank = CF_RANK_USER_FILE;
    for (i = 0; i < argc; ++i) {
        const char* arg = argv[i];
        if (arg == NULL) {
            cf_builder_abort(b);
            cf_arena_free(schema_arena);
            return contract_usage();
        }
        if (strcmp(arg, "--schema") == 0 || strcmp(arg, "--report") == 0 ||
            strcmp(arg, "--unknown") == 0) {
            ++i;
        } else if (strncmp(arg, "--", 2) != 0) {
            cf_builder_file(b, arg, rank, arg, NULL, 0);
            --rank;
        }
    }
    if (all || json) {
        return check_all(b, schema_arena, schema, nfiles, json);
    }
    if (report != NULL) {
        (void)cf_builder_predict(b, CF_PREDICT_REFUSED);
    }
    c = cf_builder_create(b, &err);
    if (c == NULL) {
        if (report != NULL) {
            fprintf(stderr, "gen: %s\n", err.message);
            cf_arena_free(schema_arena);
            return 2;
        }
        /* A file that cannot be read (the refusal names no line) and more
           files than the builder's sixteen are unusable input, not a
           finding about them. */
        if ((err.code == CF_E_SOURCE && err.where.line == 0) || nfiles > 16) {
            fprintf(stderr, "gen: %s\n", err.message);
            return 2;
        }
        gen_error_print(&err);
        return 1;
    }
    if (report != NULL) {
        int rc = check_report(c, report, application);

        cf_config_free(c);
        cf_arena_free(schema_arena);
        return rc;
    }
    printf("ok: %d file(s) hold to %s\n", nfiles, schema);
    cf_config_free(c);
    return 0;
}

/* ------------------------------------------------------------------ *
 * gen
 * ------------------------------------------------------------------ */

/* Bytes in their order, a beginning before what is longer. */
static int gen_bytes_cmp(const char* a, size_t alen, const char* b, size_t blen) {
    const int c = memcmp(a, b, (alen < blen) ? alen : blen);

    return (c != 0) ? c : (alen > blen) - (alen < blen);
}

/* Text as a C string literal: every byte that is not printable ASCII,
   and '"', '\\' and '?' (a trigraph's start), as a three-digit octal
   escape, which no following digit can extend. */
static void c_string(FILE* out, const char* p, size_t n) {
    size_t i;

    fputc('"', out);
    for (i = 0; i < n; ++i) {
        unsigned char ch = (unsigned char)p[i];
        if (ch < 0x20u || ch >= 0x7Fu || ch == '"' || ch == '\\' || ch == '?') {
            fprintf(out, "\\%03o", (unsigned)ch);
        } else {
            fputc((int)ch, out);
        }
    }
    fputc('"', out);
}

static void c_text(FILE* out, const char* s) {
    c_string(out, s, strlen(s));
}

/* A cf_i64 as an expression C89 compiles everywhere: no long long
   literal, and no literal that does not fit a 32-bit long. */
static void c_i64(FILE* out, cf_i64 v) {
    cf_u64 mag;

    if (v == CF_I64_MIN) {
        fputs("CF_I64_MIN", out);
        return;
    }
    if (v == CF_I64_MAX) {
        fputs("CF_I64_MAX", out);
        return;
    }
    if (v >= -2147483647 && v <= 2147483647) {
        fprintf(out, "(cf_i64)%ld", (long)v);
        return;
    }
    mag = (v < 0) ? (cf_u64)(-v) : (cf_u64)v;
    fprintf(out, "%s(((cf_i64)%luUL << 31) | (cf_i64)%luUL)", (v < 0) ? "-" : "",
            (unsigned long)(mag >> 31), (unsigned long)(mag & 0x7FFFFFFFu));
}

static const char* c_type(cf_type t) {
    switch (t) {
    case CF_TYPE_BOOL:
        return "CF_TYPE_BOOL";
    case CF_TYPE_INT:
        return "CF_TYPE_INT";
    case CF_TYPE_REAL:
        return "CF_TYPE_REAL";
    case CF_TYPE_TEXT:
        return "CF_TYPE_TEXT";
    case CF_TYPE_NULL:
    default:
        return NULL;
    }
}

/* One value assigned through the cf_value constructors. */
static cf_bool c_value(FILE* out, const char* target, const cf_value* v) {
    switch (v->type) {
    case CF_TYPE_BOOL:
        fprintf(out, "    cf_value_bool(%s, %s);\n", target,
                v->u.b ? "CF_TRUE" : "CF_FALSE");
        return CF_TRUE;
    case CF_TYPE_INT:
        fprintf(out, "    cf_value_int(%s, ", target);
        c_i64(out, v->u.i);
        fputs(");\n", out);
        return CF_TRUE;
#if CF_WITH_REAL
    case CF_TYPE_REAL:
        fprintf(out, "    cf_value_real(%s, %.17g);\n", target, v->u.r);
        return CF_TRUE;
#endif
    case CF_TYPE_TEXT:
        fprintf(out, "    cf_value_text(%s, ", target);
        c_string(out, v->u.t.p, v->u.t.n);
        fprintf(out, ", (size_t)%luu);\n", (unsigned long)v->u.t.n);
        return CF_TRUE;
    case CF_TYPE_NULL:
#if !CF_WITH_REAL
    case CF_TYPE_REAL:
#endif
    default:
        return CF_FALSE;
    }
}

static void c_flags(FILE* out, unsigned flags) {
    static const struct {
        unsigned    bit;
        const char* name;
    } names[] = {{CF_REQUIRED, "CF_REQUIRED"},
                 {CF_SENSITIVE, "CF_SENSITIVE"},
                 {CF_DEPRECATED, "CF_DEPRECATED"},
                 {CF_TRANSIENT, "CF_TRANSIENT"},
                 {CF_RESTART, "CF_RESTART"},
                 {CF_UNIQUE, "CF_UNIQUE"},
                 {CF_FILE_RELATIVE, "CF_FILE_RELATIVE"},
                 {CF_COUNTED, "CF_COUNTED"},
                 {CF_COMMAND, "CF_COMMAND"},
                 {CF_HIDDEN, "CF_HIDDEN"},
                 {CF_NULLABLE, "CF_NULLABLE"},
                 {CF_NOT_SECRET, "CF_NOT_SECRET"}};
    size_t   i;
    unsigned rest = flags;
    cf_bool  any  = CF_FALSE;

    fputs("    d.flags = ", out);
    for (i = 0; i < sizeof names / sizeof names[0]; ++i) {
        if ((flags & names[i].bit) != 0) {
            fprintf(out, "%s%s", any ? " | " : "", names[i].name);
            rest &= ~names[i].bit;
            any = CF_TRUE;
        }
    }
    if (rest != 0) {
        fprintf(out, "%s%uu", any ? " | " : "", rest);
    }
    fputs(";\n", out);
}

/* A NULL-terminated list of text, declared at the function's top. */
static void c_list_decl(FILE* out, const char* what, size_t i,
                        const char* const* list) {
    if (list == NULL) {
        return;
    }
    fprintf(out, "    static const char* const %s_%lu[] = {", what, (unsigned long)i);
    for (; *list != NULL; ++list) {
        c_text(out, *list);
        fputs(", ", out);
    }
    fputs("NULL};\n", out);
}

/* The call that adds relation `i`, whose others c_list_decl declared. */
static void c_relation(FILE* out, const cf_contract_fact* r, size_t i) {
    size_t                   count  = 0;
    static const char* const kind[] = {"CF_REL_REQUIRES", "CF_REL_AT_LEAST",
                                       "CF_REL_ONE_OF",   "CF_REL_IF_EQUALS",
                                       "CF_REL_MATCHES",  "CF_REL_AT_MOST_ONE"};

    while (r->others != NULL && r->others[count] != NULL) {
        ++count;
    }
    fprintf(out, "\n    ok = ok && cf_builder_relation(b, %s, ",
            kind[(int)r->relation - (int)CF_REL_REQUIRES]);
    c_text(out, r->key);
    fprintf(out, ", related_%lu, %lu, ", (unsigned long)i, (unsigned long)count);
    if (r->text != NULL) {
        c_text(out, r->text);
    } else {
        fputs("NULL", out);
    }
    fputs(", NULL);\n", out);
}

/* What the generated file defines to check each definition at compile
   time, by the language it is compiled as (D-75), one line each. */
static const char* const gen_checks[] = {
    "/* Each definition is checked by the compiler where the language can",
    "   (D-75): its key by the library's rule from C++11; from C11 its",
    "   key's length, an int default against its range and a text default",
    "   against its length. cf_builder_create checks all of it, in every",
    "   language. */",
    "#ifdef __cplusplus",
    "#include <configforge/configforge.hpp>",
    "#endif",
    "#if defined(__cplusplus) && CF_CPP11",
    "#define CF_GEN_BAD_ \"configforge: not a canonical key\"",
    "#define CF_GEN_OUT_ \"configforge: a default outside its own range\"",
    "#define CF_GEN_TXT1_ \"configforge: a text default longer than its max_len, \"",
    "#define CF_GEN_TXT_ CF_GEN_TXT1_ \"or shorter than its min_len\"",
    "#define CF_GEN_IN_(d, lo, hi) ((lo) <= (d) && (d) <= (hi))",
    "#define CF_GEN_MAX_(t, hi) ((hi) == 0 || sizeof(t) <= (hi) + 1)",
    "#define CF_GEN_FIT_(t, lo, hi) (sizeof(t) > (lo) && CF_GEN_MAX_(t, hi))",
    "#define CF_GEN_KEY(k) static_assert(cf::key_is_valid(k), CF_GEN_BAD_)",
    "#define CF_GEN_INT(d, lo, hi) static_assert(CF_GEN_IN_(d, lo, hi), CF_GEN_OUT_)",
    "#define CF_GEN_REAL(d, lo, hi) static_assert(CF_GEN_IN_(d, lo, hi), CF_GEN_OUT_)",
    "#define CF_GEN_LEN(t, l, h) static_assert(CF_GEN_FIT_(t, l, h), CF_GEN_TXT_)",
    "#elif CF_HAVE_C11 && !defined(__cplusplus)",
    "#define CF_GEN_KEY(k) CF_C11_KEY_(k)",
    "#define CF_GEN_INT(d, lo, hi) CF_C11_RANGE_(d, lo, hi)",
    "#define CF_GEN_REAL(d, lo, hi) ((void)0)",
    "#define CF_GEN_LEN(t, lo, hi) CF_C11_LEN_(t, lo, hi)",
    "#else",
    "#define CF_GEN_KEY(k) ((void)0)",
    "#define CF_GEN_INT(d, lo, hi) ((void)0)",
    "#define CF_GEN_REAL(d, lo, hi) ((void)0)",
    "#define CF_GEN_LEN(t, lo, hi) ((void)0)",
    "#endif",
    "",
    NULL};

static const char* const gen_undefs[] = {
    "#undef CF_GEN_KEY",  "#undef CF_GEN_INT",   "#undef CF_GEN_REAL",
    "#undef CF_GEN_LEN",  "#undef CF_GEN_BAD_",  "#undef CF_GEN_OUT_",
    "#undef CF_GEN_TXT_", "#undef CF_GEN_TXT1_", "#undef CF_GEN_IN_",
    "#undef CF_GEN_MAX_", "#undef CF_GEN_FIT_",  NULL};

static void c_lines(FILE* out, const char* const* lines) {
    for (; *lines != NULL; ++lines) {
        fputs(*lines, out);
        fputc('\n', out);
    }
}

/* The checks the compiler can make of one definition (D-75): an int or
   real default against its range, a text default against its length
   bounds. A list's defaults are checked by cf_define, as each is made. */
static void c_checks(FILE* out, const cf_def* d) {
    const cf_value* v = &d->default_value;

    if (!d->has_default || d->list_mode != CF_LIST_NONE) {
        return;
    }
    if (d->type == CF_TYPE_INT && d->has_range) {
        fputs("    CF_GEN_INT(", out);
        c_i64(out, v->u.i);
        fputs(", ", out);
        c_i64(out, d->imin);
        fputs(", ", out);
        c_i64(out, d->imax);
        fputs(");\n", out);
    }
#if CF_WITH_REAL
    if (d->type == CF_TYPE_REAL && d->has_range) {
        fprintf(out, "    CF_GEN_REAL(%.17g, %.17g, %.17g);\n", v->u.r, d->rmin,
                d->rmax);
    }
#endif
    if (d->type == CF_TYPE_TEXT && (d->min_len != 0 || d->max_len != 0)) {
        fputs("    CF_GEN_LEN(", out);
        c_string(out, v->u.t.p, v->u.t.n);
        fprintf(out, ", (size_t)%luu, (size_t)%luu);\n", (unsigned long)d->min_len,
                (unsigned long)d->max_len);
    }
}

/* Keep a custom name inside one generated comment. */
static void gen_unit_comment(FILE* out, const cf_unit* unit, const char* start,
                             const char* end) {
    const char* p;

    if (unit == NULL) {
        return;
    }
    fputs(start, out);
    for (p = unit->name; *p != '\0'; ++p) {
        const unsigned char ch = (unsigned char)*p;
        const cf_bool       delimiter =
            (ch == '*' && p[1] == '/') || (ch == '/' && p[1] == '*');

        fputc(ch < 32u || delimiter ? '_' : (int)ch, out);
    }
    fputs(end, out);
}

/* A definition's key for the compiler's check, whose rule is a key's: with an
   index where a member of a list's tables has its `*`, and a name for a
   `<name>`. */
static void c_checked_key(FILE* out, const char* key) {
    char   checked[CF_KEY_MAX];
    size_t i;

    for (i = 0; key[i] != '\0' && i + 1u < sizeof checked; ++i) {
        const cf_bool angle = (key[i] == '<' || key[i] == '>') ? CF_TRUE : CF_FALSE;

        checked[i] = (char)((key[i] == '*') ? '0' : (angle ? 'x' : key[i]));
    }
    checked[i] = '\0';
    c_text(out, checked);
}

/* What one definition says, past cf_def_init's zeros. */
static cf_bool c_define(FILE* out, size_t i, const cf_def* d) {
    char   target[64];
    size_t k;

    fprintf(out, "\n    cf_def_init(&d, %s, ", c_type(d->type));
    c_text(out, d->key);
    fputs(");\n    CF_GEN_KEY(", out);
    c_checked_key(out, d->key);
    fputs(");\n", out);
    if (d->flags != 0) {
        c_flags(out, d->flags);
    }
    if (d->on_invalid == CF_INVALID_FALLBACK) {
        fputs("    d.on_invalid = CF_INVALID_FALLBACK;\n", out);
    }
    if (d->description != NULL) {
        fputs("    d.description = ", out);
        c_text(out, d->description);
        fputs(";\n", out);
    }
    if (d->replaced_by != NULL) {
        fputs("    d.replaced_by = ", out);
        c_text(out, d->replaced_by);
        fputs(";\n", out);
    }
    if (d->has_range && d->type == CF_TYPE_INT) {
        fputs("    d.has_range = CF_TRUE;\n    d.imin = ", out);
        c_i64(out, d->imin);
        fputs(";\n    d.imax = ", out);
        c_i64(out, d->imax);
        fputs(";\n", out);
    }
    if (d->step != 0) {
        fputs("    d.step = ", out);
        c_i64(out, d->step);
        fputs(";\n", out);
    }
    if (d->unit == cf_unit_duration_get()) {
        fputs("    d.unit = cf_unit_duration_get();\n", out);
    } else if (d->unit == cf_unit_size_get()) {
        fputs("    d.unit = cf_unit_size_get();\n", out);
    } else if (d->unit != NULL) {
        fputs("    d.unit = NULL;", out);
        gen_unit_comment(out, d->unit, " /* unit: ", " */");
        fputc('\n', out);
    }
#if CF_WITH_REAL
    if (d->has_range && d->type == CF_TYPE_REAL) {
        fprintf(
            out,
            "    d.has_range = CF_TRUE;\n    d.rmin = %.17g;\n    d.rmax = %.17g;\n",
            d->rmin, d->rmax);
    }
#endif
    if (d->min_len != 0) {
        fprintf(out, "    d.min_len = (size_t)%luu;\n", (unsigned long)d->min_len);
    }
    if (d->max_len != 0) {
        fprintf(out, "    d.max_len = (size_t)%luu;\n", (unsigned long)d->max_len);
    }
    if (d->format != CF_FORMAT_NONE) {
        fprintf(out, "    d.format = (cf_text_format)%d; /* %s */\n", (int)d->format,
                cf_text_format_name(d->format));
    }
    if (d->allowed != NULL) {
        fprintf(out, "    d.allowed = allowed_%lu;\n", (unsigned long)i);
    }
    if (d->aliases != NULL) {
        fprintf(out, "    d.aliases = aliases_%lu;\n", (unsigned long)i);
    }
    if (d->policy != NULL) {
        fprintf(out, "    d.policy = policy_%lu;\n", (unsigned long)i);
    }
    if (d->list_mode != CF_LIST_NONE) {
        fprintf(out, "    d.list_mode = %s;\n",
                (d->list_mode == CF_LIST_APPEND) ? "CF_LIST_APPEND"
                                                 : "CF_LIST_REPLACE");
    }
    if (d->list_separator != '\0') {
        fprintf(out, "    d.list_separator = (char)%d;\n", (int)d->list_separator);
    }
    if (d->has_default) {
        fputs("    d.has_default = CF_TRUE;\n", out);
        if (d->list_mode == CF_LIST_NONE) {
            if (!c_value(out, "&d.default_value", &d->default_value)) {
                return CF_FALSE;
            }
        } else {
            for (k = 0; k < d->list_default_count; ++k) {
                sprintf(target, "&list_%lu[%lu]", (unsigned long)i, (unsigned long)k);
                if (!c_value(out, target, &d->list_defaults[k])) {
                    return CF_FALSE;
                }
            }
            if (d->list_default_count > 0) {
                fprintf(out, "    d.list_defaults = list_%lu;\n", (unsigned long)i);
            }
            fprintf(out, "    d.list_default_count = (size_t)%luu;\n",
                    (unsigned long)d->list_default_count);
        }
    }
    c_checks(out, d);
    fputs("    ok = ok && cf_builder_define(b, &d);\n", out);
    return CF_TRUE;
}

static int gen_word_cmp(const void* word, const void* entry) {
    return strcmp((const char*)word, *(const char* const*)entry);
}

/* C's keywords, `main`, and the macros the generated file's include
   defines, none of which can name its function; sorted. */
static const char* const gen_c_reserved[] = {"alignas",
                                             "alignof",
                                             "asm",
                                             "auto",
                                             "bool",
                                             "break",
                                             "case",
                                             "cf_codec_compose",
                                             "cf_def_init",
                                             "cf_file_source_options_init",
                                             "cf_get",
                                             "cf_tlv_codec",
                                             "char",
                                             "const",
                                             "constexpr",
                                             "continue",
                                             "default",
                                             "do",
                                             "double",
                                             "else",
                                             "enum",
                                             "errno",
                                             "extern",
                                             "false",
                                             "float",
                                             "for",
                                             "fortran",
                                             "goto",
                                             "if",
                                             "inline",
                                             "int",
                                             "linux",
                                             "long",
                                             "main",
                                             "nullptr",
                                             "offsetof",
                                             "register",
                                             "restrict",
                                             "return",
                                             "short",
                                             "signed",
                                             "sizeof",
                                             "static",
                                             "static_assert",
                                             "struct",
                                             "switch",
                                             "thread_local",
                                             "true",
                                             "typedef",
                                             "typeof",
                                             "typeof_unqual",
                                             "union",
                                             "unix",
                                             "unsigned",
                                             "va_arg",
                                             "va_copy",
                                             "va_end",
                                             "va_start",
                                             "void",
                                             "volatile",
                                             "while"};

/* Letters, digits and '_', not a digit first. */
static cf_bool c_word(const char* s) {
    size_t i;
    if (s[0] == '\0' || cf_is_digit((unsigned char)s[0])) {
        return CF_FALSE;
    }
    for (i = 0; s[i] != '\0'; ++i) {
        if (!cf_is_alnum((unsigned char)s[i]) && s[i] != '_') {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* A C identifier, as the function's name must be. */
static cf_bool c_identifier(const char* s) {
    return c_word(s) && bsearch(s, (const void*)gen_c_reserved,
                                sizeof gen_c_reserved / sizeof gen_c_reserved[0],
                                sizeof gen_c_reserved[0], gen_word_cmp) == NULL;
}

/* The schema's file name, for the generated file's comment: no
   directories, which are the machine's, and nothing that would end the
   comment. */
static void c_comment_name(FILE* out, const char* path) {
    const char* base = path;
    const char* p;

    for (p = path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    for (p = base; *p != '\0'; ++p) {
        const unsigned char ch = (unsigned char)*p;

        /* A `//` comment ends with its line, whatever the reader takes as one. */
        fputc(((p[0] == '*' && p[1] == '/') || ch < 0x20u || ch == 0x7Fu) ? '_'
                                                                          : (int)ch,
              out);
    }
}

/* The definitions, as the calls that make them: what a function of the
   generated file holds from its declarations to its `return`. C++ compiles
   every line of it and ends it as a bool (`cxx`), the one line that
   differs. */
static int gen_c_body(FILE* out, const cf_contract* ct, cf_bool cxx) {
    size_t                        n = cf_contract_count(ct);
    size_t                        i;
    static const cf_contract_fact first = CF_CONTRACT_FACT_INIT;
    cf_contract_fact              f     = CF_CONTRACT_FACT_INIT;

    for (i = 0; i < n; ++i) {
        const cf_def* d = cf_contract_at(ct, i);
        c_list_decl(out, "allowed", i, d->allowed);
        c_list_decl(out, "aliases", i, d->aliases);
        c_list_decl(out, "policy", i, d->policy);
        if (d->has_default && d->list_mode != CF_LIST_NONE &&
            d->list_default_count > 0) {
            fprintf(out, "    cf_value list_%lu[%lu];\n", (unsigned long)i,
                    (unsigned long)d->list_default_count);
        }
    }
    for (i = 0; cf_contract_next(ct, CF_CONTRACT_RELATION, &f); ++i) {
        c_list_decl(out, "related", i, f.others);
    }
    if (n > 0) {
        fputs("    cf_def  d;\n", out);
    }
    fputs("    cf_bool ok = CF_TRUE;\n", out);
    for (i = 0; i < n; ++i) {
        const cf_def* d = cf_contract_at(ct, i);
        if (c_type(d->type) == NULL || !c_define(out, i, d)) {
            fprintf(stderr, "gen: '%s' has a value this generator cannot write\n",
                    d->key);
            return 2;
        }
    }
    if (gen_has(ct, CF_CONTRACT_OPEN)) {
        fputc('\n', out);
    }
    f = first;
    while (cf_contract_next(ct, CF_CONTRACT_OPEN, &f)) {
        fputs("    ok = ok && cf_builder_open(b, ", out);
        c_text(out, f.key);
        fputs(");\n", out);
    }
    f = first;
    while (cf_contract_next(ct, CF_CONTRACT_ENV, &f)) {
        fputs("\n    ok = ok && cf_builder_env_name(b, ", out);
        c_text(out, f.key);
        fputs(", ", out);
        c_text(out, f.text);
        fputs(");\n", out);
    }
    f = first;
    while (cf_contract_next(ct, CF_CONTRACT_ARGUMENT, &f)) {
        fputs("\n    ok = ok && cf_builder_argument(b, ", out);
        c_text(out, f.key);
        fputs(");\n", out);
    }
    f = first;
    while (cf_contract_next(ct, CF_CONTRACT_TABLE, &f)) {
        fputs("\n    ok = ok && cf_builder_describe(b, ", out);
        c_text(out, f.key);
        fputs(", ", out);
        c_text(out, f.text);
        fputs(");\n", out);
    }
    f = first;
    for (i = 0; cf_contract_next(ct, CF_CONTRACT_RELATION, &f); ++i) {
        c_relation(out, &f, i);
    }
    if (n == 0 && !gen_has(ct, CF_CONTRACT_OPEN)) {
        fputs("    (void)b;\n", out);
    }
    fputs(cxx ? "    return ok != CF_FALSE;\n" : "    return ok;\n", out);
    return 0;
}

/* Whether any key is a real, which a build without reals cannot read. */
static cf_bool gen_has_reals(const cf_contract* ct) {
    size_t i;

    for (i = 0; i < cf_contract_count(ct); ++i) {
        if (cf_contract_at(ct, i)->type == CF_TYPE_REAL) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

static void gen_need_reals(FILE* out) {
    fputs("#if !CF_WITH_REAL\n"
          "#error \"the contract has real keys: build with CF_WITH_REAL\"\n"
          "#endif\n\n",
          out);
}

/* ------------------------------------------------------------------ *
 * The languages (D-95)
 *
 * What `--lang` finds, and nothing else names a language: its name, the
 * extension of its file, the check of the name `--name` gives it, the
 * words it reserves (sorted, against the names the writer makes) and the
 * writer, handed the definitions, the schema's path, `--name` and its own
 * entry.
 * ------------------------------------------------------------------ */

struct gen_lang {
    const char* name;
    /* The extension of its file: named by the table for the tools that name
       the output (W5-G4); nothing in this program reads it yet. */
    /* cppcheck-suppress unusedStructMember */
    const char* extension;
    /* What `--name` is when it is not given. */
    const char* default_name;
    cf_bool (*identifier)(const char* name);
    const char* const* reserved;
    size_t             reserved_count;
    int (*write)(FILE* out, const cf_contract* ct, const char* schema, const char* name,
                 const gen_lang* self);
};

/* The contract as C: one function. */
static int gen_c_file(FILE* out, const cf_contract* ct, const char* schema,
                      const char* name, const gen_lang* self) {
    int rc;

    (void)self;
    fputs("/* The contract of ", out);
    c_comment_name(out, schema);
    fputs(", as calls: written by `configforge gen --schema`.\n"
          "   Regenerate it from the schema rather than editing it. */\n\n"
          "#include <configforge/configforge.h>\n\n",
          out);
    c_lines(out, gen_checks);
    if (gen_has_reals(ct)) {
        gen_need_reals(out);
    }
    fprintf(out, "cf_bool %s(cf_builder* b);\n\ncf_bool %s(cf_builder* b) {\n", name,
            name);
    rc = gen_c_body(out, ct, CF_FALSE);
    if (rc != 0) {
        return rc;
    }
    fputs("}\n", out);
    c_lines(out, gen_undefs);
    return 0;
}

/* ------------------------------------------------------------------ *
 * C++: one header
 *
 * The C body, whole, in a function of the namespace; a Key for each key,
 * to read; and a struct filled through a cf::Binding. The names are made
 * here, from the keys (docs/Tools.md).
 * ------------------------------------------------------------------ */

/* C++'s reserved words, the names the header makes itself, and the macros
   and the type its includes define; sorted. */
static const char* const gen_cxx_reserved[] = {"Contract",
                                               "alignas",
                                               "alignof",
                                               "alloca",
                                               "and",
                                               "and_eq",
                                               "asm",
                                               "auto",
                                               "be16toh",
                                               "be32toh",
                                               "be64toh",
                                               "bind",
                                               "bitand",
                                               "bitor",
                                               "bool",
                                               "break",
                                               "case",
                                               "catch",
                                               "cf",
                                               "cf_codec_compose",
                                               "cf_def_init",
                                               "cf_file_source_options_init",
                                               "cf_i64",
                                               "cf_tlv_codec",
                                               "char",
                                               "char16_t",
                                               "char32_t",
                                               "char8_t",
                                               "class",
                                               "co_await",
                                               "co_return",
                                               "co_yield",
                                               "compl",
                                               "concept",
                                               "const",
                                               "const_cast",
                                               "consteval",
                                               "constexpr",
                                               "constinit",
                                               "continue",
                                               "decltype",
                                               "default",
                                               "define",
                                               "delete",
                                               "do",
                                               "double",
                                               "dynamic_cast",
                                               "else",
                                               "enum",
                                               "errno",
                                               "explicit",
                                               "export",
                                               "extern",
                                               "false",
                                               "float",
                                               "for",
                                               "friend",
                                               "goto",
                                               "htobe16",
                                               "htobe32",
                                               "htobe64",
                                               "htole16",
                                               "htole32",
                                               "htole64",
                                               "if",
                                               "inline",
                                               "int",
                                               "keys",
                                               "le16toh",
                                               "le32toh",
                                               "le64toh",
                                               "linux",
                                               "long",
                                               "mutable",
                                               "namespace",
                                               "new",
                                               "noexcept",
                                               "not",
                                               "not_eq",
                                               "nullptr",
                                               "offsetof",
                                               "operator",
                                               "or",
                                               "or_eq",
                                               "private",
                                               "protected",
                                               "pthread_cleanup_pop",
                                               "pthread_cleanup_pop_restore_np",
                                               "pthread_cleanup_push",
                                               "pthread_cleanup_push_defer_np",
                                               "public",
                                               "register",
                                               "reinterpret_cast",
                                               "requires",
                                               "return",
                                               "short",
                                               "signed",
                                               "sizeof",
                                               "static",
                                               "static_assert",
                                               "static_cast",
                                               "strdupa",
                                               "strndupa",
                                               "struct",
                                               "switch",
                                               "template",
                                               "this",
                                               "thread_local",
                                               "throw",
                                               "true",
                                               "try",
                                               "typedef",
                                               "typeid",
                                               "typename",
                                               "union",
                                               "unix",
                                               "unsigned",
                                               "using",
                                               "va_arg",
                                               "va_copy",
                                               "va_end",
                                               "va_start",
                                               "virtual",
                                               "void",
                                               "volatile",
                                               "wchar_t",
                                               "while",
                                               "xor",
                                               "xor_eq"};

/* The room a name made from a key takes: the key, a `k_` or a `K` before
   it, `Table` or `_` after. */
#define GEN_NAME_MAX (CF_KEY_MAX + 8)

cf_bool gen_c_reserved_word(const char* s) {
    return (bsearch(s, (const void*)gen_c_reserved,
                    sizeof gen_c_reserved / sizeof gen_c_reserved[0],
                    sizeof gen_c_reserved[0], gen_word_cmp) != NULL ||
            bsearch(s, (const void*)gen_cxx_reserved,
                    sizeof gen_cxx_reserved / sizeof gen_cxx_reserved[0],
                    sizeof gen_cxx_reserved[0], gen_word_cmp) != NULL)
               ? CF_TRUE
               : CF_FALSE;
}

cf_bool gen_c_symbol(const char* s) {
    return (c_word(s) && s[0] != '_' && strlen(s) <= GEN_SYMBOL_MAX &&
            !gen_c_reserved_word(s))
               ? CF_TRUE
               : CF_FALSE;
}

/* A namespace's name: an identifier C++ does not reserve. The names the
   header makes inside the namespace may name it too. */
static cf_bool cxx_identifier(const char* s) {
    static const char* const inner[] = {"Contract", "bind", "define", "keys"};
    size_t                   i;

    for (i = 0; i < sizeof inner / sizeof inner[0]; ++i) {
        if (strcmp(s, inner[i]) == 0) {
            return CF_TRUE;
        }
    }
    return c_word(s) && bsearch(s, (const void*)gen_cxx_reserved,
                                sizeof gen_cxx_reserved / sizeof gen_cxx_reserved[0],
                                sizeof gen_cxx_reserved[0], gen_word_cmp) == NULL;
}

static cf_bool gen_reserved(const gen_lang* lang, const char* word) {
    return lang->reserved_count > 0 &&
           bsearch(word, (const void*)lang->reserved, lang->reserved_count,
                   sizeof *lang->reserved, gen_word_cmp) != NULL;
}

/* A key's identifier: its text with '.' and '-' as '_'; `k_` before a
   digit, and in Rust before a `_` alone, which is no name there; `_` after a word
   the language reserves; in Python, `k` before a name that begins and ends with
   "__". */
static void gen_ident(char* dst, const char* s, size_t n, const gen_lang* lang) {
    size_t i;
    size_t o = 0;

    if (n > 0 && cf_is_digit((unsigned char)s[0])) {
        dst[o++] = 'k';
        dst[o++] = '_';
    } else if (n == 1u && s[0] == '_' && strcmp(lang->name, "rust") == 0) {
        dst[o++] = 'k';
    } else {
        /* a letter, or an underscore with more behind it */
    }
    for (i = 0; i < n; ++i) {
        dst[o] = s[i];
        if (s[i] == '.' || s[i] == '-') {
            dst[o] = '_';
        }
        ++o;
    }
    dst[o] = '\0';
    if (gen_reserved(lang, dst)) {
        dst[o++] = '_';
        dst[o]   = '\0';
    } else if (strcmp(lang->name, "python") == 0 && o >= 2 && dst[0] == '_' &&
               dst[1] == '_' && dst[o - 1] == '_' && dst[o - 2] == '_') {
        /* Python keeps the names __x__ for itself: a dataclass field of one
           replaces a method the class needs. */
        memmove(dst + 1, dst, o + 1);
        dst[0] = 'k';
    }
}

static void gen_append(char* dst, const char* tail) {
    memcpy(dst + strlen(dst), tail, strlen(tail) + 1);
}

/* The next place in a key that stands for many, a list's "*" or the "<name>" of
   a map, or NULL. */
static const char* gen_mark(const char* p) {
    return strpbrk(p, "*<");
}

/* What is after such a place: a dot, or the end of the key. */
static const char* gen_past(const char* mark) {
    const char* end;

    if (*mark != '<') {
        return &mark[1];
    }
    end = strchr(mark, '>');
    return (end != NULL) ? &end[1] : &mark[strlen(mark)];
}

/* A struct's name: a key's top segment, or a list's or a map's whole key, in
   CamelCase, '-', '_', '.', '*' and "<name>" taken as breaks; `K` before what is empty
   or starts with a digit, `Table` after one equal to the top struct's name (`top`), `_`
   after a reserved word. */
static void gen_struct_name(char* dst, const char* s, size_t n, const char* top,
                            const gen_lang* lang) {
    size_t  i;
    size_t  o  = 0;
    cf_bool up = CF_TRUE;

    for (i = 0; i < n; ++i) {
        if (s[i] == '-' || s[i] == '_' || s[i] == '.' || s[i] == '*') {
            up = CF_TRUE;
        } else if (s[i] == '<') {
            up = CF_TRUE;
            i  = (size_t)(gen_past(&s[i]) - s) - 1u;
        } else {
            dst[o] = s[i];
            if (up && s[i] >= 'a' && s[i] <= 'z') {
                dst[o] = (char)(s[i] - 32);
            }
            ++o;
            up = CF_FALSE;
        }
    }
    dst[o] = '\0';
    if (o == 0 || cf_is_digit((unsigned char)dst[0])) {
        memmove(dst + 1, dst, o + 1);
        dst[0] = 'K';
    }
    if (strcmp(dst, top) == 0) {
        gen_append(dst, "Table");
    } else if (gen_reserved(lang, dst)) {
        gen_append(dst, "_");
    }
}

/* What the writer knows of each struct below the top, and of each key. */
typedef struct cx_table {
    const char* top; /* the segment, in the first key's text */
    size_t      top_n;
    const char* first_key; /* the first key under it, for what is said */
    size_t      first;     /* and its place among the keys */
    size_t      last;      /* the place of the latest key under it */
    char        member[GEN_NAME_MAX];
    char        type[GEN_NAME_MAX];
} cx_table;

#define CX_TOP ((size_t)-1)

/* A list or a map of tables: a struct, and a field of what it is in. */
typedef struct cx_list {
    const char* key; /* its key, the first n characters of this */
    size_t      n;
    size_t      past;  /* where its tables' members begin: after ".*." */
    size_t      at;    /* the place of the first key under it */
    size_t      owner; /* the list whose tables it is in, or CX_TOP */
    size_t      table; /* the struct it is in where that is none, or CX_TOP */
    size_t      first; /* its tables' own keys, by `next`, or CX_TOP */
    size_t      last;
    size_t      inner;   /* the first list in its tables, or CX_TOP */
    size_t      inmost;  /* the latest one */
    size_t      sibling; /* the next list of its owner, or CX_TOP */
    char        field[GEN_NAME_MAX];
    char        type[GEN_NAME_MAX];
} cx_list;

/* ------------------------------------------------------------------ *
 * The tables of lists, as Rust and Python have them (D-278)
 *
 * Both bindings read a field of such a table by the field's own name, so a
 * table in one is a struct of its own and not a longer name, and a member
 * whose name is no identifier is a comment.
 * ------------------------------------------------------------------ */

typedef enum gt_kind { GT_VALUE = 0, GT_TABLE, GT_LIST, GT_MAP } gt_kind;

typedef struct gt_node {
    const char*   key;    /* the first n characters of this */
    size_t        n;      /* a list's ends before its ".*", a map's its ".<name>" */
    size_t        seg;    /* where its own name begins: its last segment */
    const cf_def* def;    /* a value's, or a list of values' */
    size_t        at;     /* the place of the first key under it */
    size_t        parent; /* CX_TOP for a list in no other */
    size_t        first;  /* what it has, by `next` */
    size_t        last;
    size_t        next;
    gt_kind       kind;
    cf_bool       named; /* a field can have its name */
    cf_bool       needs; /* it has a member without a default */
    char          field[GEN_NAME_MAX];
    char          type[GEN_NAME_MAX];
} gt_node;

typedef struct gt_tree {
    gt_node* nodes; /* each after the one it is in */
    size_t   n;
} gt_tree;

/* A word that is a field's name in Rust as r#word, or none at all. */
static cf_bool gt_rs_raw(const char* word) {
    return strcmp(word, "crate") != 0 && strcmp(word, "self") != 0 &&
           strcmp(word, "super") != 0;
}

/* The field of the segment s[0, n), if it is an identifier of the language. */
static cf_bool gt_field(char* dst, const char* s, size_t n, const gen_lang* lang) {
    cf_bool rust = (strcmp(lang->name, "rust") == 0) ? CF_TRUE : CF_FALSE;

    gen_ident(dst, s, n, lang);
    if (strlen(dst) == n && memcmp(dst, s, n) == 0) {
        return CF_TRUE;
    }
    if (rust && strlen(dst) == n + 1u && memcmp(dst, s, n) == 0) { /* reserved */
        dst[n] = '\0';
        if (strcmp(dst, "contract") == 0) { /* by the module, for a function */
            return CF_TRUE;
        }
        if (gt_rs_raw(dst)) {
            memmove(dst + 2, dst, n + 1u);
            dst[0] = 'r';
            dst[1] = '#';
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* A struct's name; in Rust, not one that the module or settings! reads. */
static void gt_type(char* dst, const char* key, size_t n, const char* top,
                    const gen_lang* lang) {
    static const char* const read[] = {"Box",  "Builder", "Err",    "Key",
                                       "None", "Ok",      "Option", "Result",
                                       "Some", "String",  "Vec"};

    gen_struct_name(dst, key, n, top, lang);
    if (strcmp(lang->name, "rust") == 0) {
        size_t i;

        for (i = 0; i < sizeof read / sizeof read[0]; ++i) {
            if (strcmp(dst, read[i]) == 0) {
                gen_append(dst, "Table");
                break;
            }
        }
    }
}

/* What is in `parent` under this key: a table or a list that is there already,
   or a new node. */
static size_t gt_add(gt_tree* t, size_t parent, gt_kind kind, const cf_def* def,
                     size_t n, size_t seg, size_t at, const char* top,
                     const gen_lang* lang) {
    size_t   i;
    gt_node* k;

    for (i = t->n; kind != GT_VALUE && i > 0u; --i) { /* most often the latest */
        k = &t->nodes[i - 1u];
        if (k->kind == kind && k->n == n && k->parent == parent &&
            memcmp(k->key, def->key, n) == 0) {
            return i - 1u;
        }
    }
    i         = t->n++;
    k         = &t->nodes[i];
    k->key    = def->key;
    k->n      = n;
    k->seg    = seg;
    k->def    = (kind == GT_VALUE) ? def : NULL;
    k->at     = at;
    k->parent = parent;
    k->first  = CX_TOP;
    k->last   = CX_TOP;
    k->next   = CX_TOP;
    k->kind   = kind;
    k->named  = gt_field(k->field, def->key + seg, n - seg, lang);
    if (kind != GT_VALUE) {
        gt_type(k->type, def->key, n, top, lang);
    }
    if (parent != CX_TOP) {
        gt_node* p = &t->nodes[parent];

        for (at = p->first; at != CX_TOP; at = t->nodes[at].next) {
            /* `b` and `b.c`: one name, which the first of them has. */
            const gt_node* o = &t->nodes[at];
            if ((o->kind != GT_VALUE || kind != GT_VALUE) && o->n == n &&
                memcmp(o->key + seg, def->key + seg, n - seg) == 0) {
                k->named = CF_FALSE;
                break;
            }
        }
        if (p->first == CX_TOP) {
            p->first = i;
        } else {
            t->nodes[p->last].next = i;
        }
        p->last = i;
    }
    return i;
}

/* Whether what is past n characters of a key is a name: a map of values. */
static cf_bool gen_values(const char* key, size_t n) {
    return (key[n] == '.' && key[n + 1u] == '<' && *gen_past(&key[n + 1u]) == '\0')
               ? CF_TRUE
               : CF_FALSE;
}

static cf_bool gt_values(const gt_node* g) {
    return (g->kind == GT_VALUE) ? gen_values(g->key, g->n) : CF_FALSE;
}

/* The nodes of one key in the tables of a list or a map; the place of the outermost
   of those, whose field is named by its key from `own` on. */
static size_t gt_key(gt_tree* t, const cf_def* def, size_t own, size_t at,
                     const char* top, const gen_lang* lang) {
    const char* key  = def->key;
    const char* p    = gen_mark(key) - 1;
    size_t      seg  = own;
    size_t      root = CX_TOP;
    size_t      in   = CX_TOP;

    while (p != NULL && !gen_values(key, (size_t)(p - key))) {
        const size_t n = (size_t)(p - key);

        if (p[1] == '*' || p[1] == '<') {
            in  = gt_add(t, in, (p[1] == '*') ? GT_LIST : GT_MAP, def, n, seg, at, top,
                         lang);
            seg = (size_t)(gen_past(&p[1]) - key) + 1u;
        } else {
            in  = gt_add(t, in, GT_TABLE, def, n, seg, at, top, lang);
            seg = n + 1u;
        }
        root = (root == CX_TOP) ? in : root;
        p    = strchr(key + seg, '.');
    }
    (void)gt_add(t, in, GT_VALUE, def, (p != NULL) ? (size_t)(p - key) : strlen(key),
                 seg, at, top, lang);
    return root;
}

/* A member that the binding does not read without a value: none is its default,
   and the contract has one in every table. */
static cf_bool gt_required(const cf_def* d) {
    return ((d->flags & CF_REQUIRED) != 0u && !d->has_default) ? CF_TRUE : CF_FALSE;
}

/* A field that its struct is not made without. A list or a map may be empty. */
static cf_bool gt_needed(const gt_node* g) {
    cf_bool needed = CF_FALSE;

    if (g->named && g->kind == GT_TABLE) {
        needed = g->needs;
    } else if (g->named && g->kind == GT_VALUE && !gt_values(g)) {
        needed = (g->def->list_mode == CF_LIST_NONE) ? gt_required(g->def) : CF_FALSE;
    } else {
        /* a comment, a list or a map */
    }
    return needed;
}

/* What the tables need, once all keys are there: what is in one, and in a table
   in it. */
static void gt_needs(gt_tree* t) {
    size_t i;

    for (i = t->n; i > 0u; --i) {
        const gt_node* k = &t->nodes[i - 1u];
        if (k->parent != CX_TOP && gt_needed(k)) {
            t->nodes[k->parent].needs = CF_TRUE;
        }
    }
}

/* Room for all that the definitions can make; CF_FALSE when there is none. */
static cf_bool gt_start(gt_tree* t, const cf_contract* ct) {
    size_t room = 1;
    size_t i;

    for (i = 0; i < cf_contract_count(ct); ++i) {
        const char* p = gen_mark(cf_contract_at(ct, i)->key);
        if (p != NULL) {
            room += 2u; /* the outermost one, and the value */
            for (; *p != '\0'; ++p) {
                room += (*p == '.') ? 1u : 0u;
            }
        }
    }
    t->n     = 0;
    t->nodes = (gt_node*)calloc(room, sizeof(gt_node));
    return (t->nodes != NULL) ? CF_TRUE : CF_FALSE;
}

/* A node's key, for what is said of it. */
static void gt_said(const gt_node* g, char* out) {
    memcpy(out, g->key, g->n);
    out[g->n] = '\0';
}

/* `# srv.up.*.max-conn: ...`, for what has no field. */
static void gt_comment(FILE* out, const char* mark, const char* key, size_t n) {
    fprintf(out, "    %s ", mark);
    fwrite(key, 1, n, out);
    fputs(": its name is no field's; read it by its key\n", out);
}

typedef struct cx_key {
    const cf_def* def;
    const char*   rest;  /* the key past its top segment: the field's text, */
    size_t        own;   /* whose name is this long: not a map's ".<name>" */
    size_t        table; /* the struct it is in, or CX_TOP */
    size_t        next;  /* the next key of its struct, or CX_TOP */
    size_t        in;    /* the next key of its list's tables, or CX_TOP */
    size_t        list;  /* the list whose tables it is in, or CX_TOP */
    size_t        outer; /* the outermost of those */
    cf_bool       map;   /* its values are a map's */
    int           skip;  /* 0 a value, 1 a list or a map of values, 2 what C++
                            does not read, 3 any of these in a list's or a map's
                            tables, 4 a list that no field can name */
    char full[GEN_NAME_MAX];
    char field[GEN_NAME_MAX];
} cx_key;

typedef struct cx_model {
    const gen_lang* lang;
    const char*     top; /* the top struct's name, which no other struct takes */
    cx_key*         keys;
    cx_table*       tables;
    cx_list*        lists;
    size_t          n;
    size_t          tables_n;
    size_t          lists_n;
    size_t          lists_max;
    gt_tree         tree; /* Python's lists of tables, in place of `lists` */
} cx_model;

static const char* cx_type(cf_type t) {
    switch (t) {
    case CF_TYPE_BOOL:
        return "bool";
    case CF_TYPE_INT:
        return "cf_i64";
    case CF_TYPE_REAL:
        return "double";
    case CF_TYPE_TEXT:
        return "std::string";
    case CF_TYPE_NULL:
    default:
        return NULL;
    }
}

/* Whether no struct has a key, which a program then reads by its key: a name with
   nothing before it or right under another, or whose values are lists. */
static cf_bool gen_by_key(const cf_def* def) {
    const char* seg = def->key;
    const char* p   = strchr(seg, '<');
    cf_bool     no  = CF_FALSE;

    if (p != NULL) {
        for (p = gen_mark(seg); p != NULL && !no; p = gen_mark(seg)) {
            const char* past = gen_past(p);

            no  = (p == seg || (*past == '\0' && def->list_mode != CF_LIST_NONE))
                      ? CF_TRUE
                      : CF_FALSE;
            seg = (*past == '\0') ? past : &past[1];
        }
    }
    return no;
}

/* What is said of a key without a field: why it has none. */
static void gen_unread(FILE* out, const char* key, const cf_def* def,
                       const char* lang) {
    if (gen_by_key(def)) {
        fprintf(out, "%s: under a name that the user picks, read by its key", key);
    } else {
        fprintf(out, "%s: a type %s does not read", key, lang);
    }
}

/* The struct under a key's top segment, made at its first key. */
static size_t cx_table_of(cx_model* m, const char* key, size_t top_n, size_t index) {
    const size_t t  = m->tables_n++;
    cx_table*    tb = &m->tables[t];

    tb->top       = key;
    tb->top_n     = top_n;
    tb->first_key = key;
    tb->first     = index;
    tb->last      = index;
    gen_ident(tb->member, key, top_n, m->lang);
    gen_struct_name(tb->type, key, top_n, m->top, m->lang);
    return t;
}

/* The dot after the top segment, or NULL for a field of the top struct: a key
   of one segment, and a list or a map there with what is in it. */
static const char* cx_dot(const char* key) {
    const char* dot = strchr(key, '.');

    return (dot != NULL && dot[1] != '*' && dot[1] != '<') ? dot : NULL;
}

/* The list key[0, n), whose first key has the place `index`, in the tables of
   `owner` or, where that is CX_TOP, in the struct `table`. */
static size_t cx_list_of(cx_model* m, const char* key, size_t n, size_t owner,
                         size_t table, size_t index) {
    size_t      l;
    cx_list*    li;
    const char* own = key;

    for (l = m->lists_n; l > 0u; --l) { /* most often the latest */
        li = &m->lists[l - 1u];
        if (li->n == n && memcmp(li->key, key, n) == 0) {
            return l - 1u;
        }
    }
    if (m->lists_n == m->lists_max) {
        return CX_TOP; /* never: there is one for each '*' of a key */
    }
    l           = m->lists_n++;
    li          = &m->lists[l];
    li->key     = key;
    li->n       = n;
    li->past    = (size_t)(gen_past(&key[n + 1u]) - key) + 1u;
    li->at      = index;
    li->owner   = owner;
    li->table   = table;
    li->first   = CX_TOP;
    li->inner   = CX_TOP;
    li->sibling = CX_TOP;
    if (owner != CX_TOP) {
        cx_list* o = &m->lists[owner];

        own += o->past;
        if (o->inner == CX_TOP) {
            o->inner = l;
        } else {
            m->lists[o->inmost].sibling = l;
        }
        o->inmost = l;
    } else if (table != CX_TOP) {
        own = cx_dot(key) + 1;
    } else {
        /* its key is its field's */
    }
    gen_ident(li->field, own, n - (size_t)(own - key), m->lang);
    gen_struct_name(li->type, key, n, m->top, m->lang);
    return l;
}

/* The same in Python, whose binding reads a list by the name of its field, in the
   class of its section: a list that no field can name is a comment. */
static void cx_in_tree(cx_model* m, size_t i) {
    cx_key*     k   = &m->keys[i];
    const char* key = k->def->key;
    cf_bool     in  = CF_TRUE;

    if (k->table != CX_TOP) {
        const cx_table* tb = &m->tables[k->table];
        in                 = (strlen(tb->member) == tb->top_n &&
                              memcmp(tb->member, tb->top, tb->top_n) == 0)
                                 ? CF_TRUE
                                 : CF_FALSE;
    }
    if (gen_mark(key) != NULL && !gen_values(key, (size_t)(gen_mark(key) - key) - 1u)) {
        k->outer =
            gt_key(&m->tree, k->def, (size_t)(k->rest - key), i, m->top, m->lang);
        if (!in) {
            m->tree.nodes[k->outer].named = CF_FALSE;
        }
        k->skip = 3;
    } else if (k->map || k->def->list_mode != CF_LIST_NONE) {
        char field[GEN_NAME_MAX];

        k->skip = (in && gt_field(field, k->rest, k->own, m->lang)) ? 1 : 4;
    } else {
        k->skip = 0;
    }
}

/* The lists that the key at `i` is in the tables of, and its place there. */
static void cx_in_lists(cx_model* m, size_t i) {
    cx_key*     k   = &m->keys[i];
    const char* key = k->def->key;
    const char* p;

    k->list  = CX_TOP;
    k->outer = CX_TOP;
    k->own   = strlen(k->rest);
    k->map   = CF_FALSE;
    if (gen_by_key(k->def)) {
        return;
    }
    for (p = strrchr(k->rest, '.'); p != NULL && !k->map; p = NULL) {
        k->map = gen_values(key, (size_t)(p - key));
        k->own = k->map ? (size_t)(p - k->rest) : k->own;
    }
    if (strcmp(m->lang->name, "python") == 0) {
        cx_in_tree(m, i);
        return;
    }
    for (p = gen_mark(key); p != NULL && *gen_past(p) != '\0'; p = gen_mark(p + 1)) {
        k->list = cx_list_of(m, key, (size_t)(p - key) - 1u, k->list, k->table, i);
        if (k->outer == CX_TOP) {
            k->outer = k->list;
        }
    }
    if (k->list != CX_TOP) {
        cx_list* li = &m->lists[k->list];

        k->own -= (size_t)(&key[li->past] - k->rest);
        k->rest = &key[li->past];
        k->in   = CX_TOP;
        if (li->first == CX_TOP) {
            li->first = i;
        } else {
            m->keys[li->last].in = i;
        }
        li->last = i;
    }
}

/* A key of two segments or more: its top segment and its place. */
typedef struct cx_under {
    const char* key;
    size_t      top_n;
    size_t      index;
} cx_under;

static int cx_under_cmp(const void* a, const void* b) {
    const cx_under* x   = (const cx_under*)a;
    const cx_under* y   = (const cx_under*)b;
    const int       cmp = gen_bytes_cmp(x->key, x->top_n, y->key, y->top_n);

    if (cmp != 0) {
        return cmp;
    }
    return (x->index > y->index) - (x->index < y->index);
}

/* The shape: a key of one segment is a field of the top struct, of two
   or more a field of its top segment's struct (two levels, as far as a
   Binding reaches), in the order the keys come. CF_FALSE without memory. */
static cf_bool cx_shape(cx_model* m, const cf_contract* ct) {
    cx_under* under = (cx_under*)calloc(m->n > 0 ? m->n : 1, sizeof *under);
    size_t    i, n = 0, head = 0;

    if (under == NULL) {
        return CF_FALSE;
    }
    for (i = 0; i < m->n; ++i) {
        const char* key  = cf_contract_at(ct, i)->key;
        const char* dot  = cx_dot(key);
        m->keys[i].table = CX_TOP;
        if (dot != NULL) {
            under[n].key   = key;
            under[n].top_n = (size_t)(dot - key);
            under[n].index = i;
            ++n;
        }
    }
    qsort(under, n, sizeof *under, cx_under_cmp);
    /* Each key under a top segment first holds the place of the segment's
       first key. */
    for (i = 0; i < n; ++i) {
        if (i == 0 || gen_bytes_cmp(under[head].key, under[head].top_n, under[i].key,
                                    under[i].top_n) != 0) {
            head = i;
        }
        m->keys[under[i].index].table = under[head].index;
    }
    free(under);
    for (i = 0; i < m->n; ++i) {
        cx_key*     k   = &m->keys[i];
        const char* key = (k->def = cf_contract_at(ct, i))->key;
        const char* dot = cx_dot(key);

        k->next = CX_TOP;
        if (dot != NULL) {
            if (k->table == i) {
                k->table = cx_table_of(m, key, (size_t)(dot - key), i);
            } else {
                k->table                               = m->keys[k->table].table;
                m->keys[m->tables[k->table].last].next = i;
                m->tables[k->table].last               = i;
            }
        }
        k->rest = (dot != NULL) ? dot + 1 : key;
        cx_in_lists(m, i);
        gen_ident(k->full, key, strlen(key), m->lang);
        gen_ident(k->field, k->rest, k->own, m->lang);
        if (cx_type(k->def->type) == NULL || gen_by_key(k->def)) {
            k->skip = 2;
        } else if (strcmp(m->lang->name, "python") == 0) {
            /* cx_in_tree() has said it */
        } else if (k->list != CX_TOP) {
            k->skip = 3;
        } else {
            k->skip = (k->map || k->def->list_mode != CF_LIST_NONE) ? 1 : 0;
        }
    }
    return CF_TRUE;
}

static int cx_clash(const cx_model* m, const char* a, const char* b, const char* name) {
    fprintf(stderr, "gen: '%s' and '%s' are both '%s' in %s; rename one\n", a, b, name,
            m->lang->name);
    return 2;
}

/* A name one of the things at `index` has, within a `group`. */
typedef struct gen_name {
    const char* name;
    size_t      group;
    size_t      index;
} gen_name;

static int gen_name_cmp(const void* a, const void* b) {
    const gen_name* x = (const gen_name*)a;
    const gen_name* y = (const gen_name*)b;
    int             cmp;

    if (x->group != y->group) {
        return x->group < y->group ? -1 : 1;
    }
    cmp = strcmp(x->name, y->name);
    if (cmp != 0) {
        return cmp;
    }
    return (x->index > y->index) - (x->index < y->index);
}

/* Lower (*first, *second) to the two things of one name and group that a
   walk over every pair of indices would meet first; CF_TRUE when it did.
   Sorts `names`. */
static cf_bool gen_first_pair(gen_name* names, size_t n, size_t* first,
                              size_t* second) {
    size_t  i;
    cf_bool found = CF_FALSE;

    qsort(names, n, sizeof *names, gen_name_cmp);
    for (i = 1; i < n; ++i) {
        const gen_name* a = &names[i - 1];
        const gen_name* b = &names[i];
        if (a->group == b->group && strcmp(a->name, b->name) == 0 &&
            (a->index < *first || (a->index == *first && b->index < *second))) {
            *first  = a->index;
            *second = b->index;
            found   = CF_TRUE;
        }
    }
    return found;
}

/* What the thing at `index` is called among `names`. */
static const char* gen_name_of(const gen_name* names, size_t n, size_t index) {
    size_t i;

    for (i = 0; i < n; ++i) {
        if (names[i].index == index) {
            return names[i].name;
        }
    }
    return "";
}

/* The things that have names: the keys, then the lists of tables, then the
   structs of the top segments, then Python's nodes. What the thing at `index` is called
   in what is said of it. */
static void cx_said(const cx_model* m, size_t index, char* out) {
    if (index < m->n) {
        (void)cf_fmt(out, CF_KEY_MAX, "%s", m->keys[index].def->key);
    } else if (index < m->n + m->lists_n) {
        const cx_list* li = &m->lists[index - m->n];

        memcpy(out, li->key, li->n);
        out[li->n] = '\0';
    } else if (index < m->n + m->lists_n + m->tables_n) {
        (void)cf_fmt(out, CF_KEY_MAX, "%s",
                     m->tables[index - m->n - m->lists_n].first_key);
    } else {
        gt_said(&m->tree.nodes[index - m->n - m->lists_n - m->tables_n], out);
    }
}

static void cx_name(gen_name* names, size_t* n, const char* name, size_t group,
                    size_t index) {
    names[*n].name  = name;
    names[*n].group = group;
    names[*n].index = index;
    ++*n;
}

/* Every field, in the struct that has it: the top one's group is CX_TOP, that of
   a top segment's its place, that of a list's tables m->n and its place. */
static size_t cx_fields(const cx_model* m, gen_name* names) {
    size_t n = 0;
    size_t i;

    for (i = 0; i < m->n; ++i) {
        const cx_key* k = &m->keys[i];
        if (k->skip != 2 && k->skip != 4 && (k->skip != 3 || k->list != CX_TOP)) {
            cx_name(names, &n, k->field,
                    (k->list != CX_TOP) ? m->n + k->list : k->table, i);
        }
    }
    for (i = 0; i < m->lists_n; ++i) {
        const cx_list* li = &m->lists[i];
        cx_name(names, &n, li->field,
                (li->owner != CX_TOP) ? m->n + li->owner : li->table, m->n + i);
    }
    for (i = 0; i < m->tables_n; ++i) {
        /* A key makes one table at most, and there is room for one a key.
           NOLINTNEXTLINE(clang-analyzer-security.ArrayBound) */
        cx_name(names, &n, m->tables[i].member, CX_TOP, m->n + m->lists_n + i);
    }
    for (i = 0; i < m->tree.n; ++i) {
        const gt_node* g = &m->tree.nodes[i];
        if (g->parent == CX_TOP && g->named) { /* the others have their own names */
            cx_name(names, &n, g->field, m->keys[g->at].table,
                    m->n + m->lists_n + m->tables_n + i);
        }
    }
    return n;
}

/* Two things of one identifier are refused: keys written whole, fields of one
   struct, and structs. */
static int cx_distinct(const cx_model* m) {
    size_t      first = (size_t)-1, second = (size_t)-1, n = 0, i;
    const char* name  = NULL;
    size_t      room  = m->n + m->lists_n + m->tables_n + m->tree.n;
    gen_name*   names = (gen_name*)calloc(room + 1u, sizeof *names);

    if (names == NULL) {
        fputs("gen: cannot start\n", stderr);
        return 2;
    }
    for (i = 0; i < m->n; ++i) {
        if (m->keys[i].skip == 0) {
            cx_name(names, &n, m->keys[i].full, 0, i);
        }
    }
    if (gen_first_pair(names, n, &first, &second)) {
        name = gen_name_of(names, n, first);
    }
    n = cx_fields(m, names);
    if (gen_first_pair(names, n, &first, &second)) {
        name = gen_name_of(names, n, first);
    }
    n = 0;
    for (i = 0; i < m->lists_n; ++i) {
        cx_name(names, &n, m->lists[i].type, 0, m->n + i);
    }
    for (i = 0; i < m->tables_n; ++i) {
        /* A key makes one table at most, and there is room for one a key.
           NOLINTNEXTLINE(clang-analyzer-security.ArrayBound) */
        cx_name(names, &n, m->tables[i].type, 0, m->n + m->lists_n + i);
    }
    for (i = 0; i < m->tree.n; ++i) {
        if (m->tree.nodes[i].kind != GT_VALUE) {
            cx_name(names, &n, m->tree.nodes[i].type, 0,
                    m->n + m->lists_n + m->tables_n + i);
        }
    }
    if (gen_first_pair(names, n, &first, &second)) {
        name = gen_name_of(names, n, first);
    }
    free(names);
    if (name != NULL) {
        char a[CF_KEY_MAX];
        char b[CF_KEY_MAX];
        char shared[GEN_NAME_MAX];

        (void)cf_fmt(shared, sizeof shared, "%s", name);
        cx_said(m, first, a);
        cx_said(m, second, b);
        return cx_clash(m, a, b, shared);
    }
    return 0;
}

/* A key's default, or its type's zero, as a C++ expression. */
static void cx_default(FILE* out, const cf_def* d) {
    const cf_value* v = &d->default_value;

    switch (d->type) {
    case CF_TYPE_BOOL:
        fputs((d->has_default && v->u.b) ? "true" : "false", out);
        break;
    case CF_TYPE_INT:
        if (d->has_default) {
            c_i64(out, v->u.i);
        } else {
            fputs("(cf_i64)0", out);
        }
        break;
    case CF_TYPE_TEXT:
        if (d->has_default) {
            c_string(out, v->u.t.p, v->u.t.n);
        } else {
            fputs("std::string()", out);
        }
        break;
    case CF_TYPE_REAL:
#if CF_WITH_REAL
        if (d->has_default) {
            fprintf(out, "%.17g", v->u.r);
            break;
        }
#endif
        fputs("0.0", out);
        break;
    case CF_TYPE_NULL:
    default:
        break;
    }
}

static void cx_upper(FILE* out, const char* name) {
    for (; *name != '\0'; ++name) {
        fputc((*name >= 'a' && *name <= 'z') ? (*name - 'a' + 'A') : *name, out);
    }
}

/* A key's line in its struct, or what it says where its field would be. */
static void cx_member(FILE* out, const cx_key* k) {
    const char* type = cx_type(k->def->type);

    if (k->skip == 2) {
        fputs("    /* ", out);
        gen_unread(out, k->rest, k->def, "C++");
        fputs(" */\n", out);
        return;
    }
    if (k->map) {
        fprintf(out, "    std::map<std::string, %s> %s;", type, k->field);
    } else if (k->def->list_mode != CF_LIST_NONE) {
        fprintf(out, "    std::vector<%s> %s;", type, k->field);
    } else {
        fprintf(out, "    %s %s;", type, k->field);
    }
    gen_unit_comment(out, k->def->unit, " /* ", " */");
    fputc('\n', out);
}

static cf_bool cx_is_map(const cx_list* li) {
    return (li->key[li->n + 1u] == '<') ? CF_TRUE : CF_FALSE;
}

static void cx_list_member(FILE* out, const cx_list* li) {
    fprintf(out,
            cx_is_map(li) ? "    std::map<std::string, %s> %s;\n"
                          : "    std::vector<%s> %s;\n",
            li->type, li->field);
}

static void cx_keys(FILE* out, const cx_model* m) {
    size_t i;

    fputs("/* Each key, to read with cf::Config::get; its default is the one a\n"
          "   configuration without the key reads as. */\n"
          "namespace keys {\n",
          out);
    for (i = 0; i < m->n; ++i) {
        const cx_key* k = &m->keys[i];
        if (k->skip == 0) {
            fprintf(out, "const cf::Key<%s> %s(", cx_type(k->def->type), k->full);
            c_text(out, k->def->key);
            fputs(", ", out);
            cx_default(out, k->def);
            fputs(");", out);
            gen_unit_comment(out, k->def->unit, " /* ", " */");
            fputc('\n', out);
        }
    }
    fputs("} /* namespace keys */\n\n", out);
}

/* What a list's tables have, in the order the keys come: the next key at *k, or
   the next list at *l, whichever the schema has first. CX_TOP twice: no more. */
typedef struct cx_walk {
    size_t k;
    size_t l;
} cx_walk;

/* The next one into *key or *list, the other CX_TOP; CF_FALSE at the end. */
static cf_bool cx_next(const cx_model* m, cx_walk* w, size_t* key, size_t* list) {
    *key  = CX_TOP;
    *list = CX_TOP;
    if (w->k != CX_TOP && (w->l == CX_TOP || w->k < m->lists[w->l].at)) {
        *key = w->k;
        w->k = m->keys[w->k].in;
    } else if (w->l != CX_TOP) {
        *list = w->l;
        w->l  = m->lists[w->l].sibling;
    } else {
        return CF_FALSE;
    }
    return CF_TRUE;
}

/* A field of the top struct or of a top segment's: the key at `i`, or the list
   of tables whose first key it is. */
static void cx_field(FILE* out, const cx_model* m, size_t i) {
    const cx_key* k = &m->keys[i];

    if (k->outer == CX_TOP) {
        cx_member(out, k);
    } else if (m->lists[k->outer].at == i) {
        cx_list_member(out, &m->lists[k->outer]);
    } else {
        /* its list is there */
    }
}

static void cx_structs(FILE* out, const cx_model* m) {
    size_t  t;
    size_t  i;
    size_t  l;
    cx_walk w;

    for (t = m->lists_n; t > 0u; --t) { /* a list in a list's tables is after it */
        const cx_list* li = &m->lists[t - 1u];

        fputs("/* A table of \"", out);
        fwrite(li->key, 1, li->n, out);
        fprintf(out, "\". */\nstruct %s {\n", li->type);
        w.k = li->first;
        w.l = li->inner;
        while (cx_next(m, &w, &i, &l)) {
            if (i != CX_TOP) {
                cx_member(out, &m->keys[i]);
            } else {
                cx_list_member(out, &m->lists[l]);
            }
        }
        fputs("};\n\n", out);
    }
    for (t = 0; t < m->tables_n; ++t) {
        fprintf(out, "struct %s {\n", m->tables[t].type);
        for (i = m->tables[t].first; i != CX_TOP; i = m->keys[i].next) {
            cx_field(out, m, i);
        }
        fputs("};\n\n", out);
    }
    fputs("struct Settings {\n", out);
    for (i = 0; i < m->n; ++i) {
        const cx_key* k = &m->keys[i];
        if (k->table == CX_TOP) {
            cx_field(out, m, i);
        } else if (m->tables[k->table].first == i) {
            fprintf(out, "    %s %s;\n", m->tables[k->table].type,
                    m->tables[k->table].member);
        }
    }
    fputs("};\n\n", out);
}

static cf_bool cx_has_lists(const cx_model* m) {
    size_t i;

    for (i = 0; i < m->n; ++i) {
        if (m->keys[i].skip == 1 || m->keys[i].skip == 3) {
            return CF_TRUE;
        }
    }
    return (m->lists_n > 0u) ? CF_TRUE : CF_FALSE;
}

static cf_bool cx_has_maps(const cx_model* m) {
    size_t i;

    for (i = 0; i < m->n; ++i) {
        if (m->keys[i].skip != 2 && strchr(m->keys[i].def->key, '<') != NULL) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

static void cx_bind(FILE* out, const cx_model* m) {
    size_t  i;
    cf_bool any = CF_FALSE;

    fputs("/* The fields of Settings, each from its key:\n"
          "       cf::Binding<N::Settings> b;\n"
          "       N::bind(b);\n"
          "       N::Settings s = b.read(cfg);",
          out);
    if (cx_has_lists(m)) {
        fputs(
            cx_has_maps(m)
                ? "\n   A list or a map is no field of a Binding: read(), below, has "
                  "them all."
                : "\n   A list is no field of a Binding: read(), below, has them all.",
            out);
    }
    fputs(" */\ninline void bind(cf::Binding<Settings>& b) {\n", out);
    for (i = 0; i < m->n; ++i) {
        const cx_key* k = &m->keys[i];
        if (k->skip != 0) {
            continue;
        }
        any = CF_TRUE;
        fputs("    b.field(", out);
        c_text(out, k->def->key);
        if (k->table == CX_TOP) {
            fprintf(out, ", &Settings::%s, ", k->field);
        } else {
            fprintf(out, ", &Settings::%s, &%s::%s, ", m->tables[k->table].member,
                    m->tables[k->table].type, k->field);
        }
        cx_default(out, k->def);
        fputs(");\n", out);
    }
    if (!any) {
        fputs("    (void)b;\n", out);
    }
    fputs("}\n\n", out);
}

/* What reads a list: a function for a value of each type that a list has, one for
   the elements of any, and one for each struct of a list's tables. */
static void cx_read_lists(FILE* out, const cx_model* m) {
    static const cf_type types[] = {CF_TYPE_BOOL, CF_TYPE_INT, CF_TYPE_REAL,
                                    CF_TYPE_TEXT};
    size_t               t;
    size_t               i;
    size_t               l;
    cx_walk              w;

    fputs("/* What read() reads the lists with. */\n"
          "inline std::string element(const std::string& list, size_t i) {\n"
          "    std::string key(cf_array_key(0, 0, list.c_str(), i) + 1u, '\\0');\n"
          "    key.resize(cf_array_key(&key[0], key.size(), list.c_str(), i));\n"
          "    return key;\n"
          "}\n\n",
          out);
    for (t = 0; t < sizeof types / sizeof types[0]; ++t) {
        for (i = 0; i < m->n; ++i) {
            if (m->keys[i].skip != 2 && m->keys[i].def->type == types[t] &&
                (m->keys[i].map || m->keys[i].def->list_mode != CF_LIST_NONE)) {
                break;
            }
        }
        if (i < m->n) {
            const char* type = cx_type(types[t]);
            fprintf(out,
                    "inline void read_at(const cf::Config& c, const std::string& at, "
                    "%s& out) {\n    out = c.get<%s>(at.c_str(), %s());\n}\n\n",
                    type, type, type);
        }
    }
    fputs("template <typename T>\n"
          "inline void read_list(const cf::Config& c, const std::string& list,\n"
          "                      std::vector<T>& out) {\n"
          "    const size_t n = cf_array_count(c.raw(), list.c_str());\n"
          "    out.clear();\n"
          "    for (size_t i = 0; i < n; ++i) {\n"
          "        T e = T();\n"
          "        read_at(c, element(list, i), e);\n"
          "        out.push_back(e);\n"
          "    }\n"
          "}\n\n",
          out);
    if (cx_has_maps(m)) {
        fputs("template <typename T>\n"
              "inline void read_map(const cf::Config& c, const std::string& map,\n"
              "                     std::map<std::string, T>& out) {\n"
              "    cf_iter it;\n"
              "    out.clear();\n"
              "    if (cf_iter_children(&it, c.raw(), map.c_str())) {\n"
              "        while (cf_iter_next(&it)) {\n"
              "            const std::string name(it.name, it.namelen);\n"
              "            T e = T();\n"
              "            read_at(c, map + \".\" + name, e);\n"
              "            out[name] = e;\n"
              "        }\n"
              "    }\n"
              "}\n\n",
              out);
    }
    for (t = m->lists_n; t > 0u; --t) {
        const cx_list* li  = &m->lists[t - 1u];
        cf_bool        any = CF_FALSE;

        fprintf(out,
                "inline void read_at(const cf::Config& c, const std::string& at, %s& "
                "out) {\n",
                li->type);
        w.k = li->first;
        w.l = li->inner;
        while (cx_next(m, &w, &i, &l)) {
            if (l != CX_TOP) {
                fprintf(out, "    read_%s(c, at + \".",
                        cx_is_map(&m->lists[l]) ? "map" : "list");
                fwrite(m->lists[l].key + li->past, 1, m->lists[l].n - li->past, out);
                fprintf(out, "\", out.%s);\n", m->lists[l].field);
                any = CF_TRUE;
            } else if (m->keys[i].skip != 2) {
                const cx_key* k = &m->keys[i];
                if (k->map) {
                    fputs("    read_map(c, at + \".", out);
                    fwrite(k->rest, 1, k->own, out);
                    fprintf(out, "\", out.%s);\n", k->field);
                } else if (k->def->list_mode != CF_LIST_NONE) {
                    fprintf(out, "    read_list(c, at + \".%s\", out.%s);\n", k->rest,
                            k->field);
                } else {
                    fprintf(out, "    out.%s = c.get<%s>((at + \".%s\").c_str(), ",
                            k->field, cx_type(k->def->type), k->rest);
                    cx_default(out, k->def);
                    fputs(");\n", out);
                }
                any = CF_TRUE;
            } else {
                /* a comment in the struct */
            }
        }
        if (!any) {
            fputs("    (void)c;\n    (void)at;\n    (void)out;\n", out);
        }
        fputs("}\n\n", out);
    }
}

/* `s.up` or `s.srv.up`, read from its key. */
static void cx_read_one(FILE* out, const cx_model* m, const char* key, size_t n,
                        size_t table, const char* field) {
    fprintf(out, "    read_%s(c, \"",
            (key[n] != '\0' && key[n + 1u] == '<') ? "map" : "list");
    fwrite(key, 1, n, out);
    fputs("\", s.", out);
    if (table != CX_TOP) {
        fprintf(out, "%s.", m->tables[table].member);
    }
    fprintf(out, "%s);\n", field);
}

static void cx_read(FILE* out, const cx_model* m, const char* name) {
    size_t i;

    if (cx_has_lists(m)) {
        cx_read_lists(out, m);
    }
    fprintf(out,
            "/* All of Settings, %s: `N::Settings s = N::read(cfg);`. */\n"
            "inline Settings read(const cf::Config& c) {\n"
            "    cf::Binding<Settings> b;\n"
            "    %s::bind(b);\n"
            "    Settings s = b.read(c);\n",
            cx_has_maps(m)    ? "its lists and maps with the rest"
            : cx_has_lists(m) ? "its lists with the rest"
                              : "in one call",
            name);
    for (i = 0; i < m->n; ++i) {
        const cx_key* k = &m->keys[i];
        if (k->skip == 1) {
            cx_read_one(out, m, k->def->key, (size_t)(&k->rest[k->own] - k->def->key),
                        k->table, k->field);
        } else if (k->outer != CX_TOP && m->lists[k->outer].at == i) {
            const cx_list* li = &m->lists[k->outer];
            cx_read_one(out, m, li->key, li->n, li->table, li->field);
        } else {
            /* a field of the Binding, or in a list that is read */
        }
    }
    fputs("    return s;\n}\n\n", out);
}

static int cx_emit(FILE* out, const cx_model* m, const cf_contract* ct,
                   const char* schema, const char* name) {
    int rc;

    fputs("/* The contract of ", out);
    c_comment_name(out, schema);
    fputs(", in C++: written by `configforge\n"
          "   gen --schema --lang cpp`. Regenerate it from the schema rather than\n"
          "   editing it. */\n\n#ifndef CF_GEN_",
          out);
    cx_upper(out, name);
    fputs("_HPP\n#define CF_GEN_", out);
    cx_upper(out, name);
    fputs("_HPP\n\n#include <configforge/configforge.hpp>\n\n", out);
    fputs(cx_has_maps(m) ? "#include <map>\n#include <string>\n"
                         : "#include <string>\n",
          out);
    fputs(cx_has_lists(m) ? "#include <vector>\n\n" : "\n", out);
    c_lines(out, gen_checks);
    if (gen_has_reals(ct)) {
        gen_need_reals(out);
    }
    fprintf(out,
            "namespace %s {\n\n"
            "/* Every definition the schema makes, descriptions, enumerations and\n"
            "   lengths with the rest, through the library's own calls. */\n"
            "inline bool define(cf_builder* b) {\n",
            name);
    rc = gen_c_body(out, ct, CF_TRUE);
    if (rc != 0) {
        return rc;
    }
    fputs("}\n\n"
          "/* cf::Builder().define(N::Contract()): a refusal is the builder's,\n"
          "   and create() reports it. */\n"
          "struct Contract {\n"
          "    void defineInto(cf_builder* b) const {\n"
          "        (void)define(b);\n"
          "    }\n"
          "};\n\n",
          out);
    cx_keys(out, m);
    cx_structs(out, m);
    cx_bind(out, m);
    cx_read(out, m, name);
    fprintf(out, "} /* namespace %s */\n\n", name);
    c_lines(out, gen_undefs);
    fputs("\n#endif\n", out);
    return 0;
}

/* The model of a contract's keys and the structs they make, `top` being the
   top struct's name; 2 when it cannot be made or two keys make one name.
   cx_finish frees it either way. */
static int cx_start(cx_model* m, const cf_contract* ct, const gen_lang* lang,
                    const char* top) {
    size_t  room;
    size_t  i;
    cf_bool started;

    m->lang     = lang;
    m->top      = top;
    m->n        = cf_contract_count(ct);
    m->tables_n = 0;
    m->lists_n  = 0;
    room        = 1;
    for (i = 0; i < m->n; ++i) {
        const char* p = cf_contract_at(ct, i)->key;

        while ((p = gen_mark(p)) != NULL) {
            ++room;
            ++p;
        }
    }
    m->lists_max = room;
    m->lists     = (cx_list*)calloc(room, sizeof(cx_list));
    started      = gt_start(&m->tree, ct);
    room         = (m->n > 0) ? m->n : 1;
    m->keys      = (cx_key*)calloc(room, sizeof(cx_key));
    m->tables    = (cx_table*)calloc(room, sizeof(cx_table));
    if (!started || m->keys == NULL || m->tables == NULL || m->lists == NULL) {
        fputs("gen: cannot start\n", stderr);
        return 2;
    }
    if (!cx_shape(m, ct)) {
        fputs("gen: cannot start\n", stderr);
        return 2;
    }
    gt_needs(&m->tree);
    return cx_distinct(m);
}

static void cx_finish(cx_model* m) {
    free(m->keys);
    free(m->tables);
    free(m->lists);
    free(m->tree.nodes);
}

/* The contract as a C++ header. */
static int gen_cxx_file(FILE* out, const cf_contract* ct, const char* schema,
                        const char* name, const gen_lang* self) {
    cx_model m;
    int      rc = cx_start(&m, ct, self, "Settings");

    if (rc == 0) {
        rc = cx_emit(out, &m, ct, schema, name);
    }
    cx_finish(&m);
    return rc;
}

/* ------------------------------------------------------------------ *
 * Rust: one module
 *
 * The schema itself, embedded: the library reads it as it would read the
 * file, so every rule the schema holds is the library's (D-95). What the
 * file adds is read only: a Key for each key, and a settings! struct.
 * ------------------------------------------------------------------ */

/* Rust's reserved words, and the names the module makes itself; sorted. */
static const char* const gen_rs_reserved[] = {
    "SCHEMA", "Self",    "abstract", "as",       "async",    "await",    "become",
    "box",    "break",   "const",    "continue", "contract", "crate",    "do",
    "dyn",    "else",    "enum",     "extern",   "false",    "final",    "fn",
    "for",    "gen",     "if",       "impl",     "in",       "let",      "loop",
    "macro",  "match",   "mod",      "move",     "mut",      "override", "priv",
    "pub",    "ref",     "return",   "self",     "static",   "struct",   "super",
    "trait",  "true",    "try",      "type",     "typeof",   "unsafe",   "unsized",
    "use",    "virtual", "where",    "while",    "yield"};

/* A Rust type name, as `--name` must be: an ASCII letter first, then
   letters, digits and '_', and not a word the language reserves or the
   module makes. */
static cf_bool rs_identifier(const char* s) {
    size_t i;

    if (!cf_is_alpha((unsigned char)s[0])) {
        return CF_FALSE;
    }
    for (i = 0; s[i] != '\0'; ++i) {
        if (!cf_is_alnum((unsigned char)s[i]) && s[i] != '_') {
            return CF_FALSE;
        }
    }
    return bsearch(s, (const void*)gen_rs_reserved,
                   sizeof gen_rs_reserved / sizeof gen_rs_reserved[0],
                   sizeof gen_rs_reserved[0], gen_word_cmp) == NULL;
}

/* Text as a Rust string literal: its bytes as they are, UTF-8 included,
   but '\\' and '"' escaped and any other control byte as \u{..}. `lines`
   keeps a schema's lines as lines (CR LF is LF; a lone CR is \r), which a
   literal may span; without it a line break is \n, for a value that stays
   on its line. */
static void rs_string(FILE* out, const char* p, size_t n, cf_bool lines) {
    size_t i;

    fputc('"', out);
    for (i = 0; i < n; ++i) {
        unsigned char ch = (unsigned char)p[i];
        if (ch == '\\' || ch == '"') {
            fputc('\\', out);
            fputc((int)ch, out);
        } else if (lines && ch == '\r' && i + 1 < n && p[i + 1] == '\n') {
            continue;
        } else if (ch == '\r') {
            fputs("\\r", out);
        } else if (ch == '\n') {
            fputs(lines ? "\n" : "\\n", out);
        } else if (ch < 0x20u && ch != '\t') {
            fputc('\\', out); /* "\\u{" read as a character name by old compilers */
            fprintf(out, "u{%X}", (unsigned)ch);
        } else {
            fputc((int)ch, out);
        }
    }
    fputc('"', out);
}

/* A cf_i64 in decimal, for a language whose integers are wide enough
   (Rust's `i64` writes its extremes as names, in rs_i64). */
static void gen_decimal(FILE* out, cf_i64 v) {
    char   digits[24];
    size_t n = 0;
    cf_u64 mag;

    mag = (v < 0) ? (cf_u64)0 - (cf_u64)v : (cf_u64)v;
    do {
        digits[n] = (char)('0' + (int)(mag % 10u));
        ++n;
        mag /= 10u;
    } while (mag > 0u && n < sizeof digits);
    if (v < 0) {
        fputc('-', out);
    }
    for (; n > 0u; --n) {
        fputc(digits[n - 1u], out);
    }
}

/* A cf_i64 as a Rust i64 expression. */
static void rs_i64(FILE* out, cf_i64 v) {
    if (v == CF_I64_MIN) {
        fputs("i64::MIN", out);
    } else if (v == CF_I64_MAX) {
        fputs("i64::MAX", out);
    } else {
        gen_decimal(out, v);
    }
}

static const char* rs_type(cf_type t) {
    switch (t) {
    case CF_TYPE_BOOL:
        return "bool";
    case CF_TYPE_INT:
        return "i64";
    case CF_TYPE_TEXT:
        return "String";
    case CF_TYPE_REAL:
        return "f64";
    case CF_TYPE_NULL:
    default:
        return NULL;
    }
}

#if CF_WITH_REAL
/* A real as a Rust f64 literal: the fewest digits that are it, from 15 on, and
   always a '.' or an exponent. */
static void rs_real(FILE* out, double v) {
    char buf[48];
    int  digits = 15;

    do {
        sprintf(buf, "%.*g", digits, v);
        ++digits;
    } while (digits <= 17 && strtod(buf, NULL) != v);
    fputs(buf, out);
    if (strpbrk(buf, ".en") == NULL) {
        fputs(".0", out);
    }
}
#endif

static void rs_value(FILE* out, const cf_value* v) {
    switch (v->type) {
    case CF_TYPE_BOOL:
        fputs(v->u.b ? "true" : "false", out);
        break;
    case CF_TYPE_INT:
        rs_i64(out, v->u.i);
        break;
    case CF_TYPE_TEXT:
        rs_string(out, v->u.t.p, v->u.t.n, CF_FALSE);
        break;
    case CF_TYPE_REAL:
#if CF_WITH_REAL
        rs_real(out, v->u.r);
#endif
        break;
    case CF_TYPE_NULL:
    default:
        break;
    }
}

/* A key's default, or its type's zero, as a Rust expression. */
static void rs_default(FILE* out, const cf_def* d) {
    if (d->has_default) {
        rs_value(out, &d->default_value);
    } else {
        fputs((d->type == CF_TYPE_BOOL)   ? "false"
              : (d->type == CF_TYPE_INT)  ? "0"
              : (d->type == CF_TYPE_REAL) ? "0.0"
                                          : "\"\"",
              out);
    }
}

/* The default of a list of values: the schema's, or none. */
static void rs_list(FILE* out, const cf_def* d) {
    size_t i;

    fputs("vec![", out);
    for (i = 0; i < d->list_default_count; ++i) {
        fputs((i > 0u) ? ", " : "", out);
        rs_value(out, &d->list_defaults[i]);
    }
    fputc(']', out);
}

/* What the writer knows of each key: a field of the struct and a constant
   (skip 0), a list or a map of values, which is a field (1), what Rust does not
   read (2), or a member of a list's or a map's tables (3). */
typedef struct rs_key {
    const cf_def* def;
    int           skip;
    cf_bool       map;   /* a map of values, */
    size_t        own;   /* whose key ends here, before its ".<name>" */
    size_t        outer; /* the outermost list's or map's node, or CX_TOP */
    char          field[GEN_NAME_MAX];
    char          constant[GEN_NAME_MAX];
} rs_key;

static void rs_shape(rs_key* keys, gt_tree* tree, size_t n, const cf_contract* ct,
                     const char* top, const gen_lang* lang) {
    size_t i;
    size_t j;

    for (i = 0; i < n; ++i) {
        rs_key*     k = &keys[i];
        const char* mark;

        k->def   = cf_contract_at(ct, i);
        k->outer = CX_TOP;
        k->map   = CF_FALSE;
        k->own   = strlen(k->def->key);
        mark     = gen_mark(k->def->key);
        if (gen_by_key(k->def) || rs_type(k->def->type) == NULL) {
            k->skip = 2;
        } else if (mark != NULL && *gen_past(mark) == '\0') {
            k->skip = 1;
            k->map  = CF_TRUE;
            k->own  = (size_t)(mark - k->def->key) - 1u;
        } else if (mark != NULL) {
            gt_node* root;

            k->skip     = 3;
            k->outer    = gt_key(tree, k->def, 0, i, top, lang);
            root        = &tree->nodes[k->outer];
            root->named = CF_TRUE; /* its field has its whole key beside it */
            gen_ident(root->field, root->key, root->n, lang);
        } else {
            k->skip = (k->def->list_mode != CF_LIST_NONE) ? 1 : 0;
        }
        gen_ident(k->field, k->def->key, k->own, lang);
        for (j = 0; k->field[j] != '\0'; ++j) {
            char ch = k->field[j];
            /* Not a conditional expression: its char operands become int. */
            k->constant[j] = ch;
            if (ch >= 'a' && ch <= 'z') {
                k->constant[j] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ"[ch - 'a'];
            }
        }
        k->constant[j] = '\0';
        if (gen_reserved(lang, k->constant)) {
            gen_append(k->constant, "_");
        }
    }
}

/* What the key or, past those, the node at `index` is called in what is said. */
static void rs_said(const rs_key* keys, size_t n, const gt_tree* tree, size_t index,
                    char* out) {
    if (index < n) {
        (void)cf_fmt(out, CF_KEY_MAX, "%s", keys[index].def->key);
    } else {
        gt_said(&tree->nodes[index - n], out);
    }
}

/* Two keys of one identifier are refused: a field, a constant and a struct are
   each one thing. */
static int rs_distinct(const rs_key* keys, size_t n, const gt_tree* tree,
                       const gen_lang* lang) {
    size_t    first = (size_t)-1, second = (size_t)-1, i, pass;
    size_t    room = n + tree->n;
    char      shared[GEN_NAME_MAX];
    gen_name* names = (gen_name*)calloc(room + 1u, sizeof *names);

    if (names == NULL) {
        fputs("gen: cannot start\n", stderr);
        return 2;
    }
    for (pass = 0; pass < 3u; ++pass) {
        size_t used = 0;

        for (i = 0; i < n && pass < 2u; ++i) {
            if (keys[i].skip == 0 || (keys[i].skip == 1 && pass == 0u)) {
                cx_name(names, &used, pass == 0u ? keys[i].field : keys[i].constant, 0,
                        i);
            }
        }
        for (i = 0; i < tree->n; ++i) {
            const gt_node* g = &tree->nodes[i];
            if (pass == 0u && g->parent == CX_TOP) {
                cx_name(names, &used, g->field, 0, n + i);
            } else if (pass == 2u && g->kind != GT_VALUE) {
                cx_name(names, &used, g->type, 0, n + i);
            } else {
                /* a member, whose name is its own, or no constant */
            }
        }
        if (gen_first_pair(names, used, &first, &second)) {
            /* The field where that is it, though the constant is as well. */
            (void)cf_fmt(shared, sizeof shared, "%s",
                         (first < n) ? keys[first].field
                                     : gen_name_of(names, used, first));
        }
    }
    free(names);
    if (first != (size_t)-1) {
        char a[CF_KEY_MAX];
        char b[CF_KEY_MAX];

        rs_said(keys, n, tree, first, a);
        rs_said(keys, n, tree, second, b);
        fprintf(stderr, "gen: '%s' and '%s' are both '%s' in %s; rename one\n", a, b,
                shared, lang->name);
        return 2;
    }
    return 0;
}

/* The schema's bytes, in memory the caller frees; NULL when they cannot
   be read. */
static char* gen_slurp(const char* path, size_t* n) {
    FILE*  f = (FILE*)cf_platform_fopen(path, "rb");
    char*  buf;
    size_t cap = 4096;
    size_t len = 0;

    if (f == NULL) {
        return NULL;
    }
    buf = (char*)malloc(cap);
    while (buf != NULL) {
        char* more;

        len += fread(buf + len, 1, cap - len, f);
        if (len < cap) {
            break;
        }
        cap *= 2;
        more = (char*)realloc(buf, cap);
        if (more == NULL) {
            free(buf);
        }
        buf = more;
    }
    (void)fclose(f);
    *n = len;
    return buf;
}

/* The schema's file name, without the directories, which are the
   machine's. */
static const char* gen_base(const char* path) {
    const char* base = path;
    const char* p;

    for (p = path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    return base;
}

/* A constant for each key that one names; the reader of the others is `name`. */
static void rs_keys(FILE* out, const rs_key* keys, size_t n, const char* name) {
    size_t i;

    for (i = 0; i < n; ++i) {
        const rs_key* k = &keys[i];
        if (k->skip != 2 && strchr(k->def->key, '<') != NULL) {
            fprintf(out, "// %s: under a name that the user picks; %s has it\n",
                    k->def->key, name);
        } else if (k->skip == 1) {
            fprintf(out,
                    "// %s: a list; its elements are %s.0, %s.1, ... and %s.count\n",
                    k->def->key, k->def->key, k->def->key, k->def->key);
        } else if (k->skip == 3) {
            fprintf(out, "// %s: in each table of a list, whose number is the *\n",
                    k->def->key);
        } else if (k->skip == 0 && k->def->type == CF_TYPE_REAL) {
            fprintf(out, "// %s: a real, which a Key does not have; %s has it\n",
                    k->def->key, name);
        } else if (k->skip == 2) {
            fputs("// ", out);
            gen_unread(out, k->def->key, k->def, "Rust");
            fputc('\n', out);
        } else {
            fprintf(out, "pub const %s: Key<%s> = Key::new(", k->constant,
                    rs_type(k->def->type));
            c_text(out, k->def->key);
            fputs(", ", out);
            rs_default(out, k->def);
            fputs(");", out);
            gen_unit_comment(out, k->def->unit, " // ", "");
            fputc('\n', out);
        }
    }
}

/* `name: Vec<T>`, with its key where the struct is no list's table. */
static void rs_vec(FILE* out, const char* field, const char* type, const char* key,
                   size_t key_n) {
    fprintf(out, "        pub %s: Vec<%s>", field, (type != NULL) ? type : "()");
    if (key != NULL) {
        fputs(" = ", out);
        rs_string(out, key, key_n, CF_FALSE);
    }
    fputs(" => ", out);
}

/* `name: BTreeMap<String, T>`, in the same way. */
static void rs_map(FILE* out, const char* field, const char* type, const char* key,
                   size_t key_n) {
    fprintf(out, "        pub %s: std::collections::BTreeMap<String, %s>", field,
            (type != NULL) ? type : "()");
    if (key != NULL) {
        fputs(" = ", out);
        rs_string(out, key, key_n, CF_FALSE);
    }
}

/* A member of a table in a list, whose key is its name (D-278). */
static void rs_member(FILE* out, const gt_node* g) {
    const cf_def* d = g->def;

    if (!g->named) {
        fputs("    ", out);
        gt_comment(out, "//", g->key, g->n);
    } else if (g->kind == GT_LIST) {
        rs_vec(out, g->field, g->type, NULL, 0);
        fputs("vec![],\n", out);
    } else if (g->kind == GT_MAP) {
        rs_map(out, g->field, g->type, NULL, 0);
        fputs(",\n", out);
    } else if (g->kind == GT_TABLE) {
        fprintf(out, "        pub %s: %s,\n", g->field, g->type);
    } else if (rs_type(d->type) == NULL) {
        fprintf(out, "        // %s: a type Rust does not read\n", d->key);
    } else {
        if (gt_values(g)) {
            rs_map(out, g->field, rs_type(d->type), NULL, 0);
        } else if (d->list_mode != CF_LIST_NONE) {
            rs_vec(out, g->field, rs_type(d->type), NULL, 0);
            rs_list(out, d);
        } else if (d->has_default) {
            fprintf(out, "        pub %s: %s => ", g->field, rs_type(d->type));
            rs_default(out, d);
        } else {
            fprintf(out,
                    gt_required(d) ? "        pub %s: %s"
                                   : "        pub %s: Option<%s>",
                    g->field, rs_type(d->type));
        }
        fputc(',', out);
        gen_unit_comment(out, d->unit, " // ", "");
        fputc('\n', out);
    }
}

/* A struct for each table in a list, after those it is made of. */
static void rs_tables(FILE* out, const gt_tree* tree) {
    size_t i;
    size_t j;

    for (i = tree->n; i > 0u; --i) {
        const gt_node* g = &tree->nodes[i - 1u];
        if (g->kind != GT_VALUE) {
            fputs("// A table of `", out);
            fwrite(g->key, 1, g->n, out);
            fprintf(out, "`.\nconfigforge::settings! {\n    pub struct %s {\n",
                    g->type);
            for (j = g->first; j != CX_TOP; j = tree->nodes[j].next) {
                rs_member(out, &tree->nodes[j]);
            }
            fputs("    }\n}\n\n", out);
        }
    }
}

static void rs_struct(FILE* out, const rs_key* keys, size_t n, const gt_tree* tree,
                      const char* name) {
    size_t i;

    fprintf(out, "configforge::settings! {\n    pub struct %s {\n", name);
    for (i = 0; i < n; ++i) {
        const rs_key* k = &keys[i];
        if (k->skip == 0) {
            fprintf(out, "        pub %s: %s = ", k->field, rs_type(k->def->type));
            c_text(out, k->def->key);
            fputs(" => ", out);
            rs_default(out, k->def);
        } else if (k->map) {
            rs_map(out, k->field, rs_type(k->def->type), k->def->key, k->own);
        } else if (k->skip == 1) {
            rs_vec(out, k->field, rs_type(k->def->type), k->def->key,
                   strlen(k->def->key));
            rs_list(out, k->def);
        } else if (k->skip == 3 && tree->nodes[k->outer].at == i) {
            const gt_node* g = &tree->nodes[k->outer];
            if (g->kind == GT_MAP) {
                rs_map(out, g->field, g->type, g->key, g->n);
                fputs(",\n", out);
            } else {
                rs_vec(out, g->field, g->type, g->key, g->n);
                fputs("vec![],\n", out);
            }
            continue;
        } else {
            continue;
        }
        fputc(',', out);
        gen_unit_comment(out, k->def->unit, " // ", "");
        fputc('\n', out);
    }
    fputs("    }\n}\n", out);
}

static void rs_emit(FILE* out, const rs_key* keys, size_t n, const gt_tree* tree,
                    const char* schema, const char* name, const char* text,
                    size_t text_n) {
    size_t  i;
    cf_bool any = CF_FALSE;

    for (i = 0; i < n; ++i) {
        any = (any || (keys[i].skip == 0 && keys[i].def->type != CF_TYPE_REAL))
                  ? CF_TRUE
                  : CF_FALSE;
    }
    /* Plain comments: `//!` is an inner attribute, which include! refuses. */
    fputs("// The contract of ", out);
    c_comment_name(out, schema);
    fputs(", in Rust: written by `configforge\n"
          "// gen --schema --lang rust`. Regenerate it from the schema rather\n"
          "// than editing it.\n\n"
          "use configforge::",
          out);
    fputs(any ? "{Builder, Key};\n\n" : "Builder;\n\n", out);
    fputs("/// The schema, the contract's one source: [`contract`] gives it to a\n"
          "/// builder, which reads it as it would read the file.\n"
          "pub const SCHEMA: &str = ",
          out);
    rs_string(out, text, text_n, CF_TRUE);
    fputs(";\n\n/// Every definition the schema makes, on `b`.\n"
          "pub fn contract(b: Builder) -> Builder {\n    b.schema(SCHEMA, ",
          out);
    rs_string(out, gen_base(schema), strlen(gen_base(schema)), CF_FALSE);
    fputs(")\n}\n\n", out);
    rs_keys(out, keys, n, name);
    fputc('\n', out);
    rs_tables(out, tree);
    rs_struct(out, keys, n, tree, name);
}

/* The contract as a Rust module. */
static int gen_rs_file(FILE* out, const cf_contract* ct, const char* schema,
                       const char* name, const gen_lang* self) {
    size_t  n      = cf_contract_count(ct);
    size_t  text_n = 0;
    rs_key* keys   = (rs_key*)calloc((n > 0) ? n : 1, sizeof(rs_key));
    char*   text   = gen_slurp(schema, &text_n);
    int     rc     = 2;
    gt_tree tree;
    cf_bool started = gt_start(&tree, ct);

    if (!started || keys == NULL || text == NULL) {
        fprintf(stderr, "gen: %s\n",
                (!started || keys == NULL) ? "cannot start" : "cannot read the schema");
    } else {
        rs_shape(keys, &tree, n, ct, name, self);
        rc = rs_distinct(keys, n, &tree, self);
        if (rc == 0) {
            rs_emit(out, keys, n, &tree, schema, name, text, text_n);
        }
    }
    free(tree.nodes);
    free(keys);
    free(text);
    return rc;
}

/* ------------------------------------------------------------------ *
 * Python: one module
 *
 * The schema itself, embedded, as Rust's: the library reads it. The module
 * adds dataclasses of cf.setting fields, which only read; the shape is the
 * C++ header's (a class for each top segment, deeper keys flattened).
 * ------------------------------------------------------------------ */

/* Python's reserved words, the names the module makes itself and the type
   names its annotations read (a field of one of those names would be that
   name in the class's own scope); sorted. */
static const char* const gen_py_reserved[] = {
    "False",    "None",      "SCHEMA", "True",   "and",      "as",    "assert",
    "async",    "await",     "bool",   "break",  "cf",       "class", "continue",
    "contract", "dataclass", "def",    "del",    "elif",     "else",  "except",
    "finally",  "float",     "for",    "from",   "global",   "if",    "import",
    "in",       "int",       "is",     "lambda", "nonlocal", "not",   "or",
    "pass",     "raise",     "return", "str",    "try",      "while", "with",
    "yield"};

/* A Python identifier, as `--name` must be: a letter or '_' first, then
   letters, digits and '_', ASCII, and not a word the language reserves or
   the module makes. */
static cf_bool py_identifier(const char* s) {
    size_t i;

    if (!cf_is_alpha((unsigned char)s[0]) && s[0] != '_') {
        return CF_FALSE;
    }
    for (i = 0; s[i] != '\0'; ++i) {
        if (!cf_is_alnum((unsigned char)s[i]) && s[i] != '_') {
            return CF_FALSE;
        }
    }
    return bsearch(s, (const void*)gen_py_reserved,
                   sizeof gen_py_reserved / sizeof gen_py_reserved[0],
                   sizeof gen_py_reserved[0], gen_word_cmp) == NULL;
}

/* Text as the inside of a Python string literal: its bytes as they are, UTF-8
   included (a module's source is UTF-8), but '\\' and '"' escaped, a line
   break, a tab and a carriage return as \n, \t and \r and any other control
   byte as \xNN. */
static void py_escape(FILE* out, const char* p, size_t n) {
    size_t i;

    for (i = 0; i < n; ++i) {
        unsigned char ch = (unsigned char)p[i];
        if (ch == '\\' || ch == '"') {
            fputc('\\', out);
            fputc((int)ch, out);
        } else if (ch == '\n') {
            fputs("\\n", out);
        } else if (ch == '\r') {
            fputs("\\r", out);
        } else if (ch == '\t') {
            fputs("\\t", out);
        } else if (ch < 0x20u || ch == 0x7Fu) {
            fputc('\\', out);
            fprintf(out, "x%02X", (unsigned)ch);
        } else {
            fputc((int)ch, out);
        }
    }
}

static void py_string(FILE* out, const char* p, size_t n) {
    fputc('"', out);
    py_escape(out, p, n);
    fputc('"', out);
}

/* The schema as one literal a line, joined by the parentheses; its line
   feeds stay in the literals, so the text is the file's bytes. */
static void py_schema(FILE* out, const char* text, size_t n) {
    size_t start = 0;
    size_t i;

    if (n == 0u) {
        fputs("SCHEMA = \"\"\n", out);
        return;
    }
    fputs("SCHEMA = (\n", out);
    for (i = 0; i < n; ++i) {
        if (text[i] == '\n' || i + 1u == n) {
            fputs("    ", out);
            py_string(out, text + start, i + 1u - start);
            fputc('\n', out);
            start = i + 1u;
        }
    }
    fputs(")\n", out);
}

static const char* py_type(cf_type t) {
    switch (t) {
    case CF_TYPE_BOOL:
        return "bool";
    case CF_TYPE_INT:
        return "int";
    case CF_TYPE_REAL:
        return "float";
    case CF_TYPE_TEXT:
        return "str";
    case CF_TYPE_NULL:
    default:
        return "object"; /* never written: such a key is a comment */
    }
}

#if CF_WITH_REAL
/* A real as a Python float literal: always with a '.' or an exponent. */
static void py_real(FILE* out, double v) {
    char buf[48];

    sprintf(buf, "%.17g", v);
    fputs(buf, out);
    if (strpbrk(buf, ".en") == NULL) {
        fputs(".0", out);
    }
}
#endif

/* A key's default, or its type's zero, as a Python expression. */
static void py_default(FILE* out, const cf_def* d) {
    const cf_value* v = &d->default_value;

    switch (d->type) {
    case CF_TYPE_BOOL:
        fputs((d->has_default && v->u.b) ? "True" : "False", out);
        break;
    case CF_TYPE_INT:
        if (d->has_default) {
            gen_decimal(out, v->u.i);
        } else {
            fputc('0', out);
        }
        break;
    case CF_TYPE_TEXT:
        if (d->has_default) {
            py_string(out, v->u.t.p, v->u.t.n);
        } else {
            fputs("\"\"", out);
        }
        break;
    case CF_TYPE_REAL:
#if CF_WITH_REAL
        if (d->has_default) {
            py_real(out, v->u.r);
            break;
        }
#endif
        fputs("0.0", out);
        break;
    case CF_TYPE_NULL:
    default:
        break;
    }
}

/* The `range=(lo, hi)` argument of a number that has one. */
static void py_range(FILE* out, const cf_def* d) {
    fputs("range=(", out);
    if (d->type == CF_TYPE_INT) {
        gen_decimal(out, d->imin);
        fputs(", ", out);
        gen_decimal(out, d->imax);
#if CF_WITH_REAL
    } else {
        fprintf(out, "%.17g, %.17g", d->rmin, d->rmax);
#endif
    }
    fputc(')', out);
}

/* The `flags=` argument: the definition's flags, joined by ` | `. */
static void py_flags(FILE* out, unsigned flags) {
    static const struct {
        unsigned    bit;
        const char* name;
    } names[] = {{CF_REQUIRED, "REQUIRED"},
                 {CF_SENSITIVE, "SENSITIVE"},
                 {CF_DEPRECATED, "DEPRECATED"},
                 {CF_TRANSIENT, "TRANSIENT"},
                 {CF_RESTART, "RESTART"},
                 {CF_UNIQUE, "UNIQUE"},
                 {CF_FILE_RELATIVE, "FILE_RELATIVE"},
                 {CF_COUNTED, "COUNTED"},
                 {CF_COMMAND, "COMMAND"},
                 {CF_HIDDEN, "HIDDEN"},
                 {CF_NULLABLE, "NULLABLE"},
                 {CF_NOT_SECRET, "NOT_SECRET"}};
    size_t   i;
    unsigned rest = flags;
    cf_bool  any  = CF_FALSE;

    fputs("flags=", out);
    for (i = 0; i < sizeof names / sizeof names[0]; ++i) {
        if ((flags & names[i].bit) != 0) {
            fprintf(out, "%scf.flag.%s", any ? " | " : "", names[i].name);
            rest &= ~names[i].bit;
            any = CF_TRUE;
        }
    }
    if (rest != 0) {
        fprintf(out, "%s%u", any ? " | " : "", rest);
    }
}

/* The next argument of a cf.setting call: the first follows the default on
   its line, the others each get a line, under the first argument. */
static void py_arg(FILE* out, cf_bool* first, size_t col) {
    size_t i;

    if (*first) {
        fputs(", ", out);
        *first = CF_FALSE;
        return;
    }
    fputs(",\n", out);
    for (i = 0; i < col; ++i) {
        fputc(' ', out);
    }
}

/* The default of a list of values: a factory, of the schema's or of none. Not
   `list`, which in the class's scope is its field of that name. */
static void py_list(FILE* out, const cf_def* d) {
    cf_def one;
    size_t i;

    cf_def_init(&one, d->type, d->key);
    one.has_default = CF_TRUE;
    fputs("lambda: [", out);
    for (i = 0; i < d->list_default_count; ++i) {
        fputs((i > 0u) ? ", " : "", out);
        one.default_value = d->list_defaults[i];
        py_default(out, &one);
    }
    fputc(']', out);
}

/* A list or a map of values, which its binding reads by the field's name. */
static void py_values(FILE* out, const char* field, const cf_def* d, cf_bool map) {
    fprintf(out,
            map ? "    %s: Dict_[str, %s] = Field_(default_factory="
                : "    %s: List_[%s] = Field_(default_factory=",
            field, py_type(d->type));
    if (map) {
        fputs("lambda: {}", out);
    } else {
        py_list(out, d);
    }
    fputs(((d->flags & CF_SENSITIVE) != 0u) ? ", repr=False)" : ")", out);
    gen_unit_comment(out, d->unit, "  # ", "");
    fputc('\n', out);
}

/* A value in a table of a list: its default, None for one that need not be there,
   or neither. */
static void py_plain(FILE* out, const gt_node* g) {
    const cf_def* d      = g->def;
    cf_bool       secret = ((d->flags & CF_SENSITIVE) != 0u) ? CF_TRUE : CF_FALSE;

    if (d->has_default || gt_required(d)) {
        fprintf(out, "    %s: %s", g->field, py_type(d->type));
    } else {
        fprintf(out, "    %s: Optional_[%s]", g->field, py_type(d->type));
    }
    if (!gt_required(d)) {
        fputs(secret ? " = Field_(default=" : " = ", out);
        if (d->has_default) {
            py_default(out, d);
        } else {
            fputs("None", out);
        }
        fputs(secret ? ", repr=False)" : "", out);
    } else if (secret) {
        fputs(" = Field_(repr=False)", out);
    } else {
        /* the type is all */
    }
    gen_unit_comment(out, d->unit, "  # ", "");
    fputc('\n', out);
}

/* A list or a map of tables: a field, or a comment. */
static void py_tables(FILE* out, const gt_node* g) {
    if (g->named && g->kind == GT_MAP) {
        fprintf(out, "    %s: Dict_[str, %s] = Field_(default_factory=lambda: {})\n",
                g->field, g->type);
    } else if (g->named) {
        fprintf(out, "    %s: List_[%s] = Field_(default_factory=lambda: [])\n",
                g->field, g->type);
    } else {
        gt_comment(out, "#", g->key, g->n);
    }
}

/* The class of a list's table, or of a table in one. What has no default is
   first, as a dataclass wants it. */
static void py_table(FILE* out, const gt_tree* tree, const gt_node* g) {
    size_t  i;
    int     pass;
    cf_bool any = CF_FALSE;

    fprintf(out, "\n\n@dataclass\nclass %s:\n", g->type);
    for (pass = 0; pass < 2; ++pass) {
        for (i = g->first; i != CX_TOP; i = tree->nodes[i].next) {
            const gt_node* k     = &tree->nodes[i];
            const cf_bool  needs = gt_needed(k);

            if (needs != (pass == 0)) {
                continue;
            }
            any = (any || k->named) ? CF_TRUE : CF_FALSE;
            if (k->kind == GT_LIST || k->kind == GT_MAP) {
                py_tables(out, k);
            } else if (!k->named) {
                gt_comment(out, "#", k->key, k->n);
            } else if (k->kind == GT_TABLE) {
                fprintf(out,
                        needs ? "    %s: %s\n"
                              : "    %s: %s = Field_(default_factory=%s)\n",
                        k->field, k->type, k->type);
            } else if (gt_values(k) || k->def->list_mode != CF_LIST_NONE) {
                py_values(out, k->field, k->def, gt_values(k));
            } else {
                py_plain(out, k);
            }
        }
    }
    if (!any) {
        fputs("    pass\n", out);
    }
}

/* A key's line in its class, or what it says where its field would be. */
static void py_member(FILE* out, const cx_key* k) {
    const cf_def* d     = k->def;
    cf_bool       first = CF_TRUE;
    size_t        col;

    if (k->skip == 1) {
        py_values(out, k->field, d, k->map);
        return;
    }
    if (k->skip == 4) {
        gt_comment(out, "#", d->key, (size_t)(&k->rest[k->own] - d->key));
        return;
    }
    if (k->skip == 2) {
        fputs("    # ", out);
        gen_unread(out, k->rest, k->def, "Python");
        fputc('\n', out);
        return;
    }
    fprintf(out, "    %s: %s = cf.setting(", k->field, py_type(d->type));
    col = 4u + strlen(k->field) + 2u + strlen(py_type(d->type)) + 3u + 11u;
    py_string(out, d->key, strlen(d->key));
    fputs(", ", out);
    py_default(out, d);
    if (d->has_range && (d->type == CF_TYPE_INT || d->type == CF_TYPE_REAL)) {
        py_arg(out, &first, col);
        py_range(out, d);
    }
    if (d->flags != 0) {
        py_arg(out, &first, col);
        py_flags(out, d->flags);
    }
    if (d->description != NULL) {
        py_arg(out, &first, col);
        fputs("doc=", out);
        py_string(out, d->description, strlen(d->description));
    }
    fputc(')', out);
    gen_unit_comment(out, d->unit, "  # ", "");
    fputc('\n', out);
}

/* One dataclass: the table `t`, or the top class (CX_TOP), whose sections
   come where their first key does. */
static void py_class(FILE* out, const cx_model* m, size_t t, const char* name) {
    size_t  i;
    cf_bool any = CF_FALSE;

    fprintf(out, "\n\n@dataclass\nclass %s:\n", name);
    for (i = 0; i < m->n; ++i) {
        const cx_key* k = &m->keys[i];
        if (k->table == t && k->skip == 3) {
            const gt_node* g = &m->tree.nodes[k->outer];
            if (g->at == i) {
                py_tables(out, g);
                any = (any || g->named) ? CF_TRUE : CF_FALSE;
            }
        } else if (k->table == t) {
            py_member(out, k);
            if (k->skip == 0 || k->skip == 1) {
                any = CF_TRUE;
            }
        } else if (t == CX_TOP && m->tables[k->table].first == i) {
            fprintf(out, "    %s: %s = cf.section(%s)\n", m->tables[k->table].member,
                    m->tables[k->table].type, m->tables[k->table].type);
            any = CF_TRUE;
        }
    }
    if (!any) {
        fputs("    pass\n", out);
    }
}

static void py_emit(FILE* out, const cx_model* m, const char* schema, const char* name,
                    const char* text, size_t text_n) {
    const char* base  = gen_base(schema);
    cf_bool     lists = (m->tree.n > 0u) ? CF_TRUE : CF_FALSE;
    cf_bool     maps  = cx_has_maps(m);
    size_t      t;

    for (t = 0; t < m->n; ++t) {
        lists = (lists || m->keys[t].skip == 1) ? CF_TRUE : CF_FALSE;
    }
    fputs("\"\"\"The contract of ", out);
    py_escape(out, base, strlen(base));
    fprintf(out,
            ", in Python: written by `configforge\n"
            "gen --schema --lang python`. Regenerate it from the schema rather than\n"
            "editing it. Read it with ``cf.read(cfg, %s)``: ``contract`` defines the\n"
            "keys already, so the program must not also call ``cf.define``.\"\"\"\n\n"
            "from __future__ import annotations\n\n"
            "from dataclasses import dataclass%s\n\n"
            "import configforge as cf\n\n",
            name,
            maps    ? ", field as Field_\nfrom typing import Dict as Dict_, "
                      "List as List_, Optional as Optional_"
            : lists ? ", field as Field_\nfrom typing import List as List_, "
                      "Optional as Optional_"
                    : "");
    py_schema(out, text, text_n);
    fputs("\n\ndef contract(b: cf.Builder) -> cf.Builder:\n"
          "    \"\"\"Every definition the schema makes, on ``b``.\"\"\"\n"
          "    return b.schema(SCHEMA, ",
          out);
    py_string(out, base, strlen(base));
    fputs(")\n", out);
    for (t = m->tree.n; t > 0u; --t) {
        if (m->tree.nodes[t - 1u].kind != GT_VALUE) {
            py_table(out, &m->tree, &m->tree.nodes[t - 1u]);
        }
    }
    for (t = 0; t < m->tables_n; ++t) {
        py_class(out, m, t, m->tables[t].type);
    }
    py_class(out, m, CX_TOP, name);
}

/* The contract as a Python module. */
static int gen_py_file(FILE* out, const cf_contract* ct, const char* schema,
                       const char* name, const gen_lang* self) {
    cx_model m;
    size_t   text_n = 0;
    char*    text   = gen_slurp(schema, &text_n);
    int      rc     = (text == NULL) ? 2 : cx_start(&m, ct, self, name);

    if (text == NULL) {
        fputs("gen: cannot read the schema\n", stderr);
        return 2;
    }
    if (rc == 0) {
        py_emit(out, &m, schema, name, text, text_n);
    }
    cx_finish(&m);
    free(text);
    return rc;
}

/* ------------------------------------------------------------------ *
 * The contract as JSON (D-110)
 *
 * What a generator outside the tree is given on its standard input, and
 * what `--lang contract-json` writes: every member always present, an
 * absent value `null`, so a generator never tests for a missing key.
 * ------------------------------------------------------------------ */

/* The member name and its colon, at `depth` levels of two spaces. */
static void cj_member(cf_sink* s, int depth, const char* name) {
    int i;

    for (i = 0; i < depth; ++i) {
        cf_sink_puts(s, "  ");
    }
    cf_sink_putc(s, '"');
    cf_sink_puts(s, name);
    cf_sink_puts(s, "\": ");
}

static void cj_string(cf_sink* s, const char* z) {
    if (z == NULL) {
        cf_sink_puts(s, "null");
    } else {
        cf_sink_json_string(s, z, strlen(z));
    }
}

/* A NULL-terminated list of text on one line; null when there is none. */
static void cj_text_list(cf_sink* s, const char* const* list) {
    cf_bool first = CF_TRUE;

    if (list == NULL) {
        cf_sink_puts(s, "null");
        return;
    }
    cf_sink_putc(s, '[');
    for (; *list != NULL; ++list) {
        if (!first) {
            cf_sink_puts(s, ", ");
        }
        cj_string(s, *list);
        first = CF_FALSE;
    }
    cf_sink_putc(s, ']');
}

/* A count as digits, or null for 0 (no bound). */
static void cj_bound(cf_sink* s, size_t n) {
    char buf[32];

    if (n == 0) {
        cf_sink_puts(s, "null");
        return;
    }
    sprintf(buf, "%lu", (unsigned long)n);
    cf_sink_puts(s, buf);
}

/* One value as JSON; CF_FALSE for one the contract cannot hold: a type a
   definition cannot have, or a real that is not a finite number. */
static cf_bool cj_value(cf_sink* s, const cf_value* v) {
    char   buf[CF_VALUE_TEXT_MAX + 2];
    size_t i;

    switch (v->type) {
    case CF_TYPE_BOOL:
        cf_sink_puts(s, v->u.b ? "true" : "false");
        return CF_TRUE;
    case CF_TYPE_INT:
    case CF_TYPE_REAL:
        if (cf_value_to_text(v, buf, sizeof buf) == 0) {
            return CF_FALSE;
        }
        for (i = 0; buf[i] != '\0'; ++i) {
            if (strchr("0123456789+-.eE", buf[i]) == NULL) {
                return CF_FALSE;
            }
        }
        cf_sink_puts(s, buf);
        return CF_TRUE;
    case CF_TYPE_TEXT:
        cf_sink_json_string(s, v->u.t.p, v->u.t.n);
        return CF_TRUE;
    case CF_TYPE_NULL:
    default:
        return CF_FALSE;
    }
}

static void cj_flags(cf_sink* s, unsigned flags) {
    static const struct {
        unsigned    bit;
        const char* name;
    } names[] = {{CF_REQUIRED, "required"},
                 {CF_SENSITIVE, "sensitive"},
                 {CF_DEPRECATED, "deprecated"},
                 {CF_TRANSIENT, "transient"},
                 {CF_RESTART, "restart"},
                 {CF_UNIQUE, "unique"},
                 {CF_FILE_RELATIVE, "file-relative"},
                 {CF_COUNTED, "counted"},
                 {CF_COMMAND, "command"},
                 {CF_HIDDEN, "hidden"},
                 {CF_NULLABLE, "nullable"},
                 {CF_NOT_SECRET, "not-secret"}};
    size_t  i;
    cf_bool any = CF_FALSE;

    cf_sink_putc(s, '[');
    for (i = 0; i < sizeof names / sizeof names[0]; ++i) {
        if ((flags & names[i].bit) != 0) {
            cf_sink_puts(s, any ? ", " : "");
            cj_string(s, names[i].name);
            any = CF_TRUE;
        }
    }
    cf_sink_putc(s, ']');
}

/* The range of an int or a real, or null: `hi` picks the upper end. */
static cf_bool cj_range(cf_sink* s, const cf_def* d, cf_bool hi) {
    cf_value v;

    if (!d->has_range) {
        cf_sink_puts(s, "null");
        return CF_TRUE;
    }
    if (d->type == CF_TYPE_INT) {
        cf_value_int(&v, hi ? d->imax : d->imin);
#if CF_WITH_REAL
    } else if (d->type == CF_TYPE_REAL) {
        cf_value_real(&v, hi ? d->rmax : d->rmin);
#endif
    } else {
        cf_sink_puts(s, "null");
        return CF_TRUE;
    }
    return cj_value(s, &v);
}

static cf_bool cj_default(cf_sink* s, const cf_def* d) {
    size_t i;

    if (!d->has_default) {
        cf_sink_puts(s, "null");
        return CF_TRUE;
    }
    if (d->list_mode == CF_LIST_NONE) {
        return cj_value(s, &d->default_value);
    }
    cf_sink_putc(s, '[');
    for (i = 0; i < d->list_default_count; ++i) {
        cf_sink_puts(s, (i > 0) ? ", " : "");
        if (!cj_value(s, &d->list_defaults[i])) {
            return CF_FALSE;
        }
    }
    cf_sink_putc(s, ']');
    return CF_TRUE;
}

static void cj_list(cf_sink* s, const cf_def* d) {
    char sep[2];

    if (d->list_mode == CF_LIST_NONE) {
        cf_sink_puts(s, "null");
        return;
    }
    cf_sink_puts(s, "{\n");
    cj_member(s, 4, "mode");
    cj_string(s, (d->list_mode == CF_LIST_APPEND) ? "append" : "replace");
    cf_sink_puts(s, ",\n");
    cj_member(s, 4, "separator");
    sep[0] = d->list_separator;
    sep[1] = '\0';
    cj_string(s, (d->list_separator != '\0') ? sep : NULL);
    cf_sink_puts(s, "\n      }");
}

/* One definition, its members at three levels. */
static cf_bool cj_definition(cf_sink* s, const cf_contract* ct, const cf_def* d) {
    const char*      type  = cf_type_name(d->type);
    cf_contract_fact own   = CF_CONTRACT_FACT_INIT;
    cf_contract_fact given = CF_CONTRACT_FACT_INIT;
    cf_bool          first = CF_TRUE;
    cf_bool          found;

    if ((d->flags & ~(unsigned)CF_DEF_FLAGS) != 0 || d->type == CF_TYPE_NULL
#if !CF_WITH_REAL
        || d->type == CF_TYPE_REAL
#endif
    ) {
        return CF_FALSE;
    }
    cf_sink_puts(s, "    {\n");
    cj_member(s, 3, "key");
    cj_string(s, d->key);
    cf_sink_puts(s, ",\n");
    cj_member(s, 3, "type");
    cj_string(s, type);
    cf_sink_puts(s, ",\n");
    cj_member(s, 3, "description");
    cj_string(s, d->description);
    cf_sink_puts(s, ",\n");
    cj_member(s, 3, "flags");
    cj_flags(s, d->flags);
    cf_sink_puts(s, ",\n");
    cj_member(s, 3, "on_invalid");
    cj_string(s, (d->on_invalid == CF_INVALID_FALLBACK) ? "fallback" : "strict");
    cf_sink_puts(s, ",\n");
    cj_member(s, 3, "replaced_by");
    cj_string(s, d->replaced_by);
    cf_sink_puts(s, ",\n");
    cj_member(s, 3, "default");
    if (!cj_default(s, d)) {
        return CF_FALSE;
    }
    cf_sink_puts(s, ",\n");
    cj_member(s, 3, "min");
    if (!cj_range(s, d, CF_FALSE)) {
        return CF_FALSE;
    }
    cf_sink_puts(s, ",\n");
    cj_member(s, 3, "max");
    if (!cj_range(s, d, CF_TRUE)) {
        return CF_FALSE;
    }
    cf_sink_puts(s, ",\n");
    cj_member(s, 3, "unit");
    cj_string(s, (d->unit != NULL) ? d->unit->name : NULL);
    cf_sink_puts(s, ",\n");
    cj_member(s, 3, "min_length");
    cj_bound(s, d->min_len);
    cf_sink_puts(s, ",\n");
    cj_member(s, 3, "max_length");
    cj_bound(s, d->max_len);
    cf_sink_puts(s, ",\n");
    if (d->step != 0) {
        cf_value step;

        cf_value_int(&step, d->step);
        cj_member(s, 3, "step");
        (void)cj_value(s, &step);
        cf_sink_puts(s, ",\n");
    }
    if (d->format != CF_FORMAT_NONE) {
        cj_member(s, 3, "format");
        cj_string(s, cf_text_format_name(d->format));
        cf_sink_puts(s, ",\n");
    }
    cj_member(s, 3, "allowed");
    cj_text_list(s, d->allowed);
    cf_sink_puts(s, ",\n");
    cj_member(s, 3, "aliases");
    cj_text_list(s, d->aliases);
    while (cf_contract_next(ct, CF_CONTRACT_ENV, &own)) {
        if (strcmp(own.key, d->key) != 0) {
            continue;
        }
        if (first) {
            cf_sink_puts(s, ",\n");
            cj_member(s, 3, "env");
        }
        cf_sink_puts(s, first ? "[" : ", ");
        cj_string(s, own.text);
        first = CF_FALSE;
    }
    cf_sink_puts(s, first ? "" : "]");
    do {
        found = cf_contract_next(ct, CF_CONTRACT_ARGUMENT, &given);
    } while (found && strcmp(given.key, d->key) != 0);
    if (found) {
        cf_value turn;

        cf_value_int(&turn, (cf_i64)given.turn);
        cf_sink_puts(s, ",\n");
        cj_member(s, 3, "argument");
        cf_sink_json_value(s, &turn);
    }
    cf_sink_puts(s, ",\n");
    cj_member(s, 3, "policy");
    cj_text_list(s, d->policy);
    cf_sink_puts(s, ",\n");
    cj_member(s, 3, "list");
    cj_list(s, d);
    cf_sink_puts(s, "\n    }");
    return CF_TRUE;
}

/* The rules across keys, a member that is there when the contract has some. */
static void cj_relations(cf_sink* out, const cf_contract* ct) {
    static const char* const kind[] = {"requires",  "at_least", "one_of",
                                       "if_equals", "matches",  "at_most_one"};
    cf_contract_fact         r      = CF_CONTRACT_FACT_INIT;
    cf_bool                  first  = CF_TRUE;

    while (cf_contract_next(ct, CF_CONTRACT_RELATION, &r)) {
        if (first) {
            cf_sink_puts(out, ",\n");
            cj_member(out, 1, "relations");
        }
        cf_sink_puts(out, first ? "[\n" : ",\n");
        cf_sink_puts(out, "    { \"kind\": ");
        cj_string(out, kind[(int)r.relation - (int)CF_REL_REQUIRES]);
        cf_sink_puts(out, ", \"key\": ");
        cj_string(out, r.key);
        cf_sink_puts(out, ", \"others\": ");
        cj_text_list(out, r.others);
        if (r.value != NULL) {
            cf_sink_puts(out, ", \"value\": ");
            cf_sink_json_value(out, r.value);
        }
        cf_sink_puts(out, " }");
        first = CF_FALSE;
    }
    cf_sink_puts(out, first ? "" : "\n  ]");
}

int gen_contract_json(const cf_contract* ct, const char* schema, const char* name,
                      const char* text, size_t n, cf_sink* out) {
    static const cf_contract_fact first = CF_CONTRACT_FACT_INIT;
    cf_contract_fact              f     = CF_CONTRACT_FACT_INIT;
    size_t                        i;
    size_t                        opens = 0;
    size_t                        count = cf_contract_count(ct);

    cf_sink_puts(out,
                 "{\n  \"format\": \"configforge-contract\",\n  \"version\": 1,\n");
    cj_member(out, 1, "schema");
    cj_string(out, schema);
    cf_sink_puts(out, ",\n");
    cj_member(out, 1, "name");
    cj_string(out, name);
    cf_sink_puts(out, ",\n");
    cj_member(out, 1, "schema_text");
    cf_sink_json_string(out, text, n);
    cf_sink_puts(out, ",\n");
    cj_member(out, 1, "open");
    while (cf_contract_next(ct, CF_CONTRACT_OPEN, &f)) {
        ++opens;
    }
    {
        const char** open = (const char**)malloc((opens + 1u) * sizeof *open);

        if (open == NULL) {
            fprintf(stderr, "gen: no memory for the open prefixes\n");
            return 2;
        }
        f = first;
        for (i = 0; i < opens && cf_contract_next(ct, CF_CONTRACT_OPEN, &f); ++i) {
            open[i] = f.key;
        }
        open[i] = NULL;
        cj_text_list(out, open);
        free((void*)open);
    }
    cj_relations(out, ct);
    cf_sink_puts(out, ",\n");
    cj_member(out, 1, "definitions");
    cf_sink_puts(out, (count > 0) ? "[\n" : "[]");
    for (i = 0; i < count; ++i) {
        const cf_def* d = cf_contract_at(ct, i);

        if (!cj_definition(out, ct, d)) {
            fprintf(stderr, "gen: '%s' has a value the contract JSON cannot hold\n",
                    d->key);
            return 2;
        }
        cf_sink_puts(out, (i + 1 < count) ? ",\n" : "\n");
    }
    cf_sink_puts(out, (count > 0) ? "  ]\n}\n" : "\n}\n");
    return 0;
}

/* The contract's JSON in memory the caller frees, `*len` bytes, measured
   by a first pass and written by a second. NULL, with the reason on
   stderr, when it cannot be had. */
static char* gen_contract_bytes(const cf_contract* ct, const char* schema,
                                const char* name, const char* text, size_t n,
                                size_t* len) {
    cf_sink s;
    char*   buf;

    cf_sink_init(&s, NULL, 0);
    if (gen_contract_json(ct, gen_base(schema), name, text, n, &s) != 0) {
        return NULL;
    }
    buf = (char*)malloc(s.len + 1);
    if (buf == NULL) {
        fputs("gen: out of memory\n", stderr);
        return NULL;
    }
    cf_sink_init(&s, buf, s.len + 1);
    if (gen_contract_json(ct, gen_base(schema), name, text, n, &s) != 0) {
        free(buf);
        return NULL;
    }
    *len = s.len;
    return buf;
}

/* The contract as its JSON: the table's entry for `--lang contract-json`. */
static int gen_json_file(FILE* out, const cf_contract* ct, const char* schema,
                         const char* name, const gen_lang* self) {
    size_t text_n = 0;
    size_t len    = 0;
    char*  text   = gen_slurp(schema, &text_n);
    char*  json;
    int    rc = 2;

    (void)self;
    if (text == NULL) {
        fputs("gen: cannot read the schema\n", stderr);
        return 2;
    }
    json = gen_contract_bytes(ct, schema, name, text, text_n, &len);
    if (json != NULL) {
        /* A stream that did not take it is told of by who closes it. */
        (void)fwrite(json, 1, len, out);
        rc = 0;
    }
    free(json);
    free(text);
    return rc;
}

/* `--name` is whatever the reader of the JSON makes of it. */
static cf_bool gen_any_name(const char* name) {
    (void)name;
    return CF_TRUE;
}

/* man takes its additional option in gen_code, not through the other
   writers' interface. */
static int gen_man_file(FILE* out, const cf_contract* ct, const char* schema,
                        const char* name, const gen_lang* self) {
    (void)schema;
    (void)self;
    return gen_man(out, ct, name, NULL);
}

static const gen_lang gen_langs[] = {
    {"c", ".c", "cf_contract", c_identifier, NULL, 0, gen_c_file},
    {"cpp", ".hpp", "cf_contract", cxx_identifier, gen_cxx_reserved,
     sizeof gen_cxx_reserved / sizeof gen_cxx_reserved[0], gen_cxx_file},
    {"rust", ".rs", "Settings", rs_identifier, gen_rs_reserved,
     sizeof gen_rs_reserved / sizeof gen_rs_reserved[0], gen_rs_file},
    {"python", ".py", "Settings", py_identifier, gen_py_reserved,
     sizeof gen_py_reserved / sizeof gen_py_reserved[0], gen_py_file},
    {"contract-json", ".json", NULL, gen_any_name, NULL, 0, gen_json_file},
    {"bash", ".bash", "program", shell_program_name, NULL, 0, gen_bash_file},
    {"zsh", ".zsh", "program", shell_program_name, NULL, 0, gen_zsh_file},
    {"fish", ".fish", "program", shell_program_name, NULL, 0, gen_fish_file},
    {"powershell", ".ps1", "program", shell_program_name, NULL, 0, gen_powershell_file},
    {"man", ".1", "program", shell_program_name, NULL, 0, gen_man_file},
    {"sample-toml", ".toml", NULL, gen_any_name, NULL, 0, gen_sample_toml},
    {"sample-yaml", ".yaml", NULL, gen_any_name, NULL, 0, gen_sample_yaml},
};

#define GEN_LANGS (sizeof gen_langs / sizeof gen_langs[0])

/* The table's language `--lang` names; NULL when it is none of them. */
static const gen_lang* gen_find(const char* name) {
    size_t i;

    for (i = 0; i < GEN_LANGS; ++i) {
        if (strcmp(gen_langs[i].name, name) == 0) {
            return &gen_langs[i];
        }
    }
    return NULL;
}

/* A name `configforge-gen-<name>` may be run for (D-110): 1 to 64 bytes of
   a-z, 0-9 and -, not starting with -, so `../x` and `Fake` never are. */
static cf_bool gen_lang_name(const char* s) {
    size_t n = strlen(s);
    size_t i;

    if (n == 0 || n > 64 || s[0] == '-') {
        return CF_FALSE;
    }
    for (i = 0; i < n; ++i) {
        if (!(s[i] >= 'a' && s[i] <= 'z') && !(s[i] >= '0' && s[i] <= '9') &&
            s[i] != '-') {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* What there is, and where the program was looked for: `dir` is this
   program's directory, NULL when not known. */
static void gen_no_language(const char* name, const char* dir) {
    size_t i;

    fprintf(stderr, "gen: no language '%s'; there are: ", name);
    for (i = 0; i < GEN_LANGS; ++i) {
        fprintf(stderr, "%s%s", (i > 0) ? ", " : "", gen_langs[i].name);
    }
#if !CF_PLATFORM_POSIX && !CF_PLATFORM_WIN32
    (void)dir;
    fputs("; this platform cannot run another program\n", stderr);
#else
    if (dir != NULL) {
        fprintf(stderr, "; no configforge-gen-%s in %s or on the PATH\n", name, dir);
    } else {
        fprintf(stderr, "; no configforge-gen-%s on the PATH\n", name);
    }
#endif
}

/* The schema as a contract, which the caller frees; NULL, with the reason on
   stderr, when it cannot be had. */
static cf_contract* gen_load(const char* schema) {
    cf_error     err = CF_ERROR_INIT;
    cf_contract* ct  = cf_contract_new(NULL);

    if (ct == NULL || !cf_contract_schema_file(ct, schema, &err)) {
        fprintf(stderr, "gen: %s\n", (ct == NULL) ? "cannot start" : err.message);
        cf_contract_free(ct);
        return NULL;
    }
    return ct;
}

/* What the program said of how it ended, and the exit code it gives. */
static int gen_ended(const char* path, int ran, int code) {
    if (ran == 0) {
        return code;
    }
    if (ran == 1) {
        fprintf(stderr, "gen: cannot run %s\n", path);
        return 2;
    }
#if CF_PLATFORM_WIN32
    fprintf(stderr, "gen: %s stopped with code 0x%08lX\n", path, (unsigned long)code);
#else
    fprintf(stderr, "gen: %s was stopped (signal %d)\n", path, code);
#endif
    return 2;
}

/* A language outside the tree (D-110): the program configforge-gen-<lang>,
   handed the contract as JSON on its standard input and the arguments but
   `--lang` and `--schema` on its own; its exit code is the result. */
static int gen_outside(int argc, char** argv, const char* lang, const char* schema) {
    static const char* const drop[] = {"--lang", "--schema", NULL};
    const char*              name   = NULL;
    char*                    dir    = NULL;
    char*                    exe;
    char*                    text;
    char*                    json;
    size_t                   text_n = 0;
    size_t                   len    = 0;
    cf_contract*             ct;
    int                      code = 0;
    int                      rc;
    int                      i;

    if (!gen_lang_name(lang)) {
        fprintf(stderr, "gen: '%s' is not a language name\n", lang);
        return 2;
    }
    exe = spawn_find(argv[0], lang, &dir);
    if (exe == NULL) {
        gen_no_language(lang, dir);
        free(dir);
        return 2;
    }
    free(dir);
    for (i = 1; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "--name") == 0) {
            name = argv[i + 1];
        }
    }
    ct = gen_load(schema);
    if (ct == NULL) {
        free(exe);
        return 2;
    }
    text = gen_slurp(schema, &text_n);
    if (text == NULL) {
        fputs("gen: cannot read the schema\n", stderr);
        cf_contract_free(ct);
        free(exe);
        return 2;
    }
    json = gen_contract_bytes(ct, schema, name, text, text_n, &len);
    cf_contract_free(ct);
    free(text);
    if (json == NULL) {
        free(exe);
        return 2;
    }
    rc = spawn_run(exe, argc, argv, drop, json, len, &code);
    rc = gen_ended(exe, rc, code);
    free(json);
    free(exe);
    return rc;
}

/* argv is the program's own: argv[0], then --schema, --lang, --name and
   --out, each with its value. */
int gen_code(int argc, char** argv) {
    const char*     schema     = NULL;
    const char*     name       = NULL;
    const char*     path       = NULL;
    const char*     lang       = NULL;
    const char*     env_prefix = NULL;
    const gen_lang* gl;
    cf_contract*    ct;
    cf_error        err = CF_ERROR_INIT;
    FILE*           out = stdout;
    int             rc;
    int             i;

    for (i = 1; i + 1 < argc; i += 2) {
        const char** slot = NULL;
        if (strcmp(argv[i], "--schema") == 0) {
            slot = &schema;
        } else if (strcmp(argv[i], "--lang") == 0) {
            slot = &lang;
        } else if (strcmp(argv[i], "--name") == 0) {
            slot = &name;
        } else if (strcmp(argv[i], "--env-prefix") == 0) {
            slot = &env_prefix;
        } else if (strcmp(argv[i], "--out") == 0) {
            slot = &path;
        }
        if (slot == NULL || *slot != NULL) {
            return contract_usage();
        }
        *slot = argv[i + 1];
    }
    if (lang == NULL) {
        lang = "c";
    }
    if (i != argc || schema == NULL ||
        (env_prefix != NULL && strcmp(lang, "man") != 0)) {
        return contract_usage();
    }
    gl = gen_find(lang);
    if (gl == NULL) {
        return gen_outside(argc, argv, lang, schema);
    }
    if (name == NULL) {
        name = gl->default_name;
    }
    if (!gl->identifier(name)) {
        return contract_usage();
    }
    ct = gen_load(schema);
    if (ct == NULL) {
        return 2;
    }
    if (gl->write == gen_man_file || gl->write == gen_sample_toml ||
        gl->write == gen_sample_yaml) {
        /* As with cf_usage: key order and inherited sensitivity. */
        cf_contract_seal(ct);
    }
    /* `path` is not touched until the whole of the output is made: the writers
       read the schema again, and may fail. */
    if (path != NULL) {
        out = out_file_stage(0);
        if (out == NULL) {
            fprintf(stderr, "gen: cannot write %s\n", path);
            cf_contract_free(ct);
            return 2;
        }
    }
#ifdef _WIN32
    if (out == stdout &&
        (gl->identifier == shell_program_name || gl->write == gen_sample_toml ||
         gl->write == gen_sample_yaml) &&
        _setmode(_fileno(out), _O_BINARY) == -1) {
        fputs("gen: cannot write to standard output\n", stderr);
        cf_contract_free(ct);
        return 2;
    }
#endif
    rc = (env_prefix != NULL) ? gen_man(out, ct, name, env_prefix)
                              : gl->write(out, ct, schema, name, gl);
    if (path != NULL) {
        if (rc != 0) {
            (void)fclose(out);
        } else if (out_file_commit(out, path, &err) != 0) {
            fprintf(stderr, "gen: cannot write %s\n", path);
            rc = 2;
        }
    }
    cf_contract_free(ct);
    return rc;
}

/* ------------------------------------------------------------------ *
 * schema --from
 * ------------------------------------------------------------------ */

/* The bytes of standard input, in memory the caller frees; NULL when it
   cannot be read or there is no room. On Windows a text stream would turn CR LF into
   LF, so the stream is made binary. */
static char* sd_stdin(size_t* n) {
    size_t cap = 4096;
    size_t len = 0;
    char*  buf = (char*)malloc(cap);

#ifdef _WIN32
    (void)_setmode(_fileno(stdin), _O_BINARY);
#endif
    while (buf != NULL) {
        size_t got;

        if (len == cap) {
            char* grown;

            cap *= 2u;
            grown = (char*)realloc(buf, cap);
            if (grown == NULL) {
                free(buf);
                return NULL;
            }
            buf = grown;
        }
        got = fread(buf + len, 1, cap - len, stdin);
        if (got == 0) {
            break;
        }
        len += got;
    }
    if (ferror(stdin)) {
        free(buf);
        return NULL;
    }
    *n = len;
    return buf;
}

static void sd_not_compiled(const char* format) {
    fprintf(stderr, "gen: format '%s' is not compiled into this build; turn on %s\n",
            format, cf_format_option(format));
}

/* The codec `as` names, or the one the path's name and then the bytes
   say (D-73); NULL with the reason on stderr. */
static const cf_codec* sd_codec(const char* path, const char* as, const cf_blob* blob,
                                cf_arena* trial, cf_bool is_stdin) {
    const cf_codec* c;
    cf_detect       d;

    if (as != NULL) {
        c = cf_codec_by_name(as);
        if (c == NULL && cf_format_option(as) != NULL) {
            sd_not_compiled(as);
        } else if (c == NULL) {
            fprintf(stderr, "gen: no format called '%s'\n", as);
        }
        return c;
    }
    c = cf_codec_detect(NULL, 0, blob, is_stdin ? NULL : path, trial, &d);
    if (c != NULL) {
        return c;
    }
    if (d.first != NULL) {
        fprintf(stderr,
                "gen: %s reads as %s and as %s, differently; name its format with "
                "--as\n",
                path, d.first->name, d.second->name);
    } else if (!is_stdin && cf_format_of_path(path) != NULL) {
        sd_not_compiled(cf_format_of_path(path));
    } else {
        fprintf(stderr, "gen: cannot tell the format of %s; name it with --as\n", path);
    }
    return NULL;
}

/* The sample as a tree, which the caller frees; NULL, with the reason on stderr. */
static cf_dom* sd_read(const char* path, const char* as, cf_arena* ar) {
    cf_blob         blob;
    cf_error        err      = CF_ERROR_INIT;
    cf_bool         is_stdin = (strcmp(path, "-") == 0) ? CF_TRUE : CF_FALSE;
    char*           held     = NULL;
    const cf_codec* codec;
    cf_dom*         dom = NULL;

    if (is_stdin) {
        size_t n = 0;

        held = sd_stdin(&n);
        if (held == NULL) {
            fprintf(stderr, "gen: cannot read %s\n", path);
            return NULL;
        }
        cf_blob_mem(&blob, held, n, "stdin");
    } else if (!cf_blob_file(&blob, ar, path, &err)) {
        fprintf(stderr, "gen: cannot read %s\n", path);
        return NULL;
    }
    codec = sd_codec(path, as, &blob, ar, is_stdin);
    if (codec != NULL && (codec->caps & CF_CODEC_READ) == 0) {
        fprintf(stderr, "gen: format '%s' can be written but not read\n", codec->name);
        codec = NULL;
    }
    if (codec != NULL) {
        dom = cf_dom_read(codec, &blob, NULL, &err);
        if (dom == NULL) {
            fprintf(stderr, "gen: %s\n", err.message);
        }
    }
    free(held);
    return dom;
}

/* The walk: the document's events, with the path of each, into what is
   known of each key, and from that the definitions, when the document has
   ended. A value is a definition at its path; an array of one scalar type
   is a list; an array of tables has its tables' members below a `*`, each
   of the type it has in all of them (D-280). What a contract has no type
   for is named on stderr and left out. */
typedef enum sd_shape {
    SD_NULL, /* a null, which says nothing */
    SD_VALUE,
    SD_LIST, /* of values; of CF_TYPE_NULL where `why` says why */
    SD_TABLE,
    SD_TABLES, /* an array of them */
    SD_LEFT    /* left out, and what is under it, for `why` */
} sd_shape;

typedef struct sd_key {
    struct sd_key* next; /* in the order they were met */
    struct sd_key* up;   /* the table or the array it is in, or NULL */
    const char*    key;
    size_t         keylen;
    const char*    why;
    sd_shape       shape;
    cf_type        type;
    cf_bool        used;   /* a definition was made below it */
    cf_bool        joined; /* an integer in one table and a real in another */
} sd_key;

typedef enum sd_kind {
    SD_IN_TABLE,
    SD_IN_ARRAY,
    SD_SKIPPED /* an array in an array, and all in it */
} sd_kind;

typedef struct sd_frame {
    size_t  saved; /* the path's length outside this container */
    sd_kind kind;
    sd_key* rec;   /* the container's; NULL for the document */
    sd_key* first; /* of the outermost array it is in, or NULL */

    /* Of an array: its elements so far, the type of its scalars, and what
       else it has. */
    size_t  index;
    cf_type etype;
    cf_bool evalue;
    cf_bool etable;
    cf_bool earray;
    cf_bool emixed;
} sd_frame;

typedef struct sd_walk {
    cf_arena* ar;
    char      path[CF_KEY_MAX]; /* with a `*` for an index */
    size_t    plen;
    sd_frame  stack[CF_MAX_DEPTH + 4];
    int       depth; /* containers open; the root is the first */
    sd_key*   keys;
    sd_key*   last;
    cf_bool   told; /* the reason is on stderr already */
} sd_walk;

/* `name` after a path, joined by a dot below the root. */
static cf_bool sd_join(char* path, size_t* plen, const char* name, size_t n) {
    size_t need = *plen + ((*plen > 0) ? 1u : 0u) + n;

    if (need >= (size_t)CF_KEY_MAX) {
        return CF_FALSE;
    }
    if (*plen > 0) {
        path[(*plen)++] = '.';
    }
    memcpy(path + *plen, name, n);
    *plen      = need;
    path[need] = '\0';
    return CF_TRUE;
}

/* The path of the next member, or of the next element of an array. */
static cf_bool sd_name(sd_walk* w, const char* name, size_t n) {
    if (w->depth > 0 && w->stack[w->depth - 1].kind == SD_IN_ARRAY) {
        return sd_join(w->path, &w->plen, "*", 1);
    }
    return name == NULL || sd_join(w->path, &w->plen, name, n);
}

static void sd_back(sd_walk* w, size_t plen) {
    w->plen       = plen;
    w->path[plen] = '\0';
}

/* The type a scalar's definition has: the value's, except that text a
   format has no types for is what Tier 0 inference says (D-24). A null
   is CF_TYPE_NULL. */
static cf_type sd_type(const cf_value* v, cf_bool textual) {
    cf_value is;

    if (v->type != CF_TYPE_TEXT || !textual) {
        return v->type;
    }
    /* Refused is what looks like a real and is past the largest. */
    return cf_value_infer(v->u.t.p, v->u.t.n, &is) ? is.type : CF_TYPE_REAL;
}

/* What another table of the array has at `k`, put to what is known of it. */
static void sd_meet(sd_key* k, sd_shape shape, cf_type type, const char* why) {
    if (k->shape == SD_LEFT || shape == SD_NULL) {
        return;
    }
    if (shape == SD_LEFT || k->shape == SD_NULL ||
        (k->shape == SD_LIST && k->type == CF_TYPE_NULL &&
         (shape == SD_LIST || shape == SD_TABLES))) {
        /* The first that says something, or says that there is no type. */
        if (shape != SD_LIST || type != CF_TYPE_NULL || k->shape == SD_NULL) {
            k->shape = shape;
            k->type  = type;
            k->why   = why;
        }
    } else if ((k->shape == SD_TABLES && shape == SD_LIST && type == CF_TYPE_NULL) ||
               (k->shape == shape &&
                (k->type == type || (shape == SD_LIST && type == CF_TYPE_NULL)))) {
        /* nothing new */
    } else if (k->shape == shape &&
               (k->type == CF_TYPE_INT || k->type == CF_TYPE_REAL) &&
               (type == CF_TYPE_INT || type == CF_TYPE_REAL)) {
        k->type   = CF_TYPE_REAL;
        k->joined = CF_TRUE;
    } else {
        k->shape = SD_LEFT;
        k->why   = "the tables of the array have it as two types";
    }
}

/* What the key at the path is: a new record, or in an array that of the tables
   before this one. NULL without memory. */
static sd_key* sd_note(sd_walk* w, sd_shape shape, cf_type type, const char* why) {
    const sd_frame* f = (w->depth > 0) ? &w->stack[w->depth - 1] : NULL;
    sd_key*         k = (f != NULL) ? f->first : NULL;

    for (; k != NULL; k = k->next) {
        if (k->up == f->rec && k->keylen == w->plen &&
            memcmp(k->key, w->path, w->plen) == 0) {
            sd_meet(k, shape, type, why);
            return k;
        }
    }
    k = (sd_key*)cf_arena_calloc(w->ar, sizeof *k);
    if (k == NULL) {
        return NULL;
    }
    k->key = cf_arena_dup(w->ar, w->path, w->plen);
    if (k->key == NULL) {
        return NULL;
    }
    k->keylen = w->plen;
    k->up     = (f != NULL) ? f->rec : NULL;
    k->shape  = shape;
    k->type   = type;
    k->why    = why;
    if (w->last == NULL) {
        w->keys = k;
    } else {
        w->last->next = k;
    }
    w->last = k;
    return k;
}

static cf_bool sd_begin(sd_walk* w, const char* name, size_t n, sd_kind kind) {
    sd_frame* under = (w->depth > 0) ? &w->stack[w->depth - 1] : NULL;
    sd_frame  f;

    if (w->depth >= (int)(sizeof w->stack / sizeof w->stack[0])) {
        return CF_FALSE;
    }
    memset(&f, 0, sizeof f);
    f.saved = w->plen;
    f.kind  = kind;
    f.etype = CF_TYPE_NULL;
    if (under != NULL && under->kind == SD_SKIPPED) {
        f.kind = SD_SKIPPED;
    } else if (under != NULL && under->kind == SD_IN_ARRAY && kind == SD_IN_ARRAY) {
        under->earray = CF_TRUE;
        f.kind        = SD_SKIPPED;
    } else if (under != NULL) {
        if (!sd_name(w, name, n)) {
            return CF_FALSE;
        }
        f.first = under->first;
        if (under->kind == SD_IN_ARRAY) {
            under->etable = CF_TRUE;
            f.rec         = under->rec;
        } else {
            f.rec = sd_note(w, (kind == SD_IN_ARRAY) ? SD_NULL : SD_TABLE, CF_TYPE_NULL,
                            NULL);
            if (f.rec == NULL) {
                return CF_FALSE;
            }
            if (f.first == NULL && kind == SD_IN_ARRAY) {
                f.first = f.rec;
            }
        }
    } else {
        /* the document */
    }
    if (under != NULL) {
        ++under->index;
    }
    w->stack[w->depth++] = f;
    return CF_TRUE;
}

static cf_bool sd_scalar(sd_walk* w, const char* name, size_t n, const cf_value* v,
                         cf_bool textual) {
    sd_frame* under = (w->depth > 0) ? &w->stack[w->depth - 1] : NULL;
    size_t    plen  = w->plen;
    cf_type   type;
    cf_bool   ok = CF_TRUE;

    if (under == NULL || under->kind == SD_SKIPPED) {
        return CF_TRUE;
    }
    if (!sd_name(w, name, n)) {
        return CF_FALSE;
    }
    type = sd_type(v, textual);
    if (under->kind == SD_IN_ARRAY) {
        if (!under->evalue) {
            under->etype = type;
        } else if (under->etype != type) {
            under->emixed = CF_TRUE;
        }
        under->evalue = CF_TRUE;
        ++under->index;
    } else if (type == CF_TYPE_NULL) {
        ok = sd_note(w, SD_NULL, type, "a null, whose type the sample does not show") !=
             NULL;
    } else {
        ok = sd_note(w, SD_VALUE, type, NULL) != NULL;
    }
    sd_back(w, plen);
    return ok;
}

/* What an array that has ended is, put to its record. */
static void sd_array_done(const sd_frame* f) {
    sd_shape    shape = SD_LEFT;
    const char* why   = NULL;

    if (f->etable && !f->evalue && !f->earray) {
#if CF_WITH_MEMBERS
        shape = SD_TABLES;
#else
        why = "an array of tables, and this build was compiled without "
              "CF_WITH_MEMBERS";
#endif
    } else if (f->earray && !f->etable) {
        why = "an array of arrays, which a contract has no type for";
    } else if (f->emixed || f->etable) {
        why = "an array of mixed types, which a contract has no type for";
    } else {
        shape = SD_LIST;
        if (!f->evalue) {
            why = "an empty array, whose element type the sample does not show";
        } else if (f->etype == CF_TYPE_NULL) {
            why = "an array of nulls, whose type the sample does not show";
        } else {
            /* a list of values */
        }
    }
    sd_meet(f->rec, shape, f->etype, why);
}

static void sd_end(sd_walk* w) {
    const sd_frame f = w->stack[--w->depth];

    if (f.kind == SD_IN_ARRAY) {
        sd_array_done(&f);
    }
    sd_back(w, f.saved);
}

/* Whether the name is a key's; says which is not, and where a value has it. */
static cf_bool sd_named(sd_walk* w, const cf_dom_node* node) {
    const cf_loc at   = cf_dom_at(node);
    size_t       n    = 0;
    const char*  name = cf_dom_name(node, &n);

    if (name == NULL || cf_key_valid(name, n)) {
        return CF_TRUE;
    }
    if (w->told) {
        return CF_FALSE;
    }
    if (at.file != NULL && at.line > 0) {
        fprintf(stderr, "gen: %s:%u:%u: ", at.file, at.line, at.col);
    } else {
        fputs("gen: ", stderr);
    }
    fprintf(stderr, "%s%s'%.*s' is no name of a key\n", w->path,
            (w->plen > 0) ? ": " : "", (int)((n < 200u) ? n : 200u), name);
    w->told = CF_TRUE;
    return CF_FALSE;
}

/* Whether a table holds nothing but tables that hold nothing: no key comes of it, and
   nothing is wrong with it but a name that is no key's (w->told). */
static cf_bool sd_hollow(sd_walk* w, const cf_dom_node* n) {
    const cf_dom_node* at = cf_dom_first(n);

    if (cf_dom_kind(n) != CF_DOM_TABLE || !sd_named(w, n)) {
        return CF_FALSE;
    }
    while (at != NULL && sd_hollow(w, at)) {
        at = cf_dom_next(at);
    }
    return at == NULL;
}

/* A table's member, in the order it was met. */
typedef struct sd_member {
    const cf_dom_node* node;
    const char*        name;
    size_t             len;
    size_t             at;
} sd_member;

/* By name, and those of one name as the document has them. */
static int sd_by_name(const void* a, const void* b) {
    const sd_member* x = (const sd_member*)a;
    const sd_member* y = (const sd_member*)b;
    const int        c = gen_bytes_cmp(x->name, x->len, y->name, y->len);

    return (c != 0) ? c : (x->at > y->at) - (x->at < y->at);
}

static cf_bool sd_node(sd_walk* w, const cf_dom_node* n);

/* The members of the tables m[0..n), which are one table that the document gave in
   parts: values, then arrays, then tables, each by name. A value or an array that is
   given twice is the last of them, as a configuration has it. */
static cf_bool sd_members(sd_walk* w, const sd_member* m, size_t n) {
    static const cf_dom_node_kind turn[] = {CF_DOM_SCALAR, CF_DOM_ARRAY, CF_DOM_TABLE};
    sd_member*                    all    = NULL;
    size_t                        count  = 0;
    size_t                        room   = 0;
    size_t                        i, j, k;
    cf_bool                       ok = CF_TRUE;

    for (i = 0; i < n; ++i) {
        const cf_dom_node* at = cf_dom_first(m[i].node);

        for (; at != NULL; at = cf_dom_next(at)) {
            ++room;
        }
    }
    if (room == 0) {
        return CF_TRUE;
    }
    all = (sd_member*)malloc(room * sizeof *all);
    if (all == NULL) {
        return CF_FALSE;
    }
    for (i = 0; i < n; ++i) {
        const cf_dom_node* at = cf_dom_first(m[i].node);

        for (; at != NULL && count < room; at = cf_dom_next(at)) {
            if (sd_hollow(w, at)) {
                continue;
            }
            all[count].node = at;
            all[count].name = cf_dom_name(at, &all[count].len);
            all[count].at   = count;
            ++count;
        }
    }
    qsort(all, count, sizeof *all, sd_by_name);
    for (k = 0; ok && k < sizeof turn / sizeof turn[0]; ++k) {
        for (i = 0; ok && i < count; i = j) {
            const cf_dom_node_kind kind = cf_dom_kind(all[i].node);

            for (j = i + 1u; j < count && all[j].len == all[i].len &&
                             memcmp(all[j].name, all[i].name, all[i].len) == 0 &&
                             cf_dom_kind(all[j].node) == kind;
                 ++j) {
            }
            if (kind != turn[k]) {
                continue;
            }
            if (!sd_named(w, all[i].node)) {
                ok = CF_FALSE;
                continue;
            }
            if (j < count && all[j].len == all[i].len &&
                memcmp(all[j].name, all[i].name, all[i].len) == 0) {
                (void)sd_join(w->path, &w->plen, all[i].name, all[i].len);
                fprintf(stderr, "gen: key '%s' is both a value and a container\n",
                        w->path);
                w->told = CF_TRUE;
                ok      = CF_FALSE;
                continue;
            }
            if (kind != CF_DOM_TABLE) {
                ok = sd_node(w, all[j - 1u].node);
            } else if (!sd_begin(w, all[i].name, all[i].len, SD_IN_TABLE)) {
                ok = CF_FALSE;
            } else {
                ok = sd_members(w, &all[i], j - i);
                sd_end(w);
            }
        }
    }
    free(all);
    return ok;
}

/* One node of the document, and what is in it. */
static cf_bool sd_node(sd_walk* w, const cf_dom_node* n) {
    const cf_dom_node_kind kind = cf_dom_kind(n);
    size_t                 len  = 0;
    const char*            name = cf_dom_name(n, &len);
    cf_bool                ok;

    if (kind == CF_DOM_SCALAR) {
        cf_value v;

        return cf_dom_value(n, &v) && sd_scalar(w, name, len, &v, cf_dom_textual(n));
    }
    if (!sd_begin(w, name, len, (kind == CF_DOM_ARRAY) ? SD_IN_ARRAY : SD_IN_TABLE)) {
        return CF_FALSE;
    }
    if (kind == CF_DOM_ARRAY) {
        const cf_dom_node* at = cf_dom_first(n);

        for (ok = CF_TRUE; ok && at != NULL; at = cf_dom_next(at)) {
            ok = sd_node(w, at);
        }
    } else {
        sd_member one;

        memset(&one, 0, sizeof one);
        one.node = n;
        ok       = sd_members(w, &one, 1);
    }
    sd_end(w);
    return ok;
}

static void sd_left_out(const sd_key* k, const char* why) {
    fprintf(stderr, "gen schema: %s: %s; left out\n", k->key, why);
}

/* Whether what `k` is in is left out, and `k` with it. */
static cf_bool sd_under_left(const sd_key* k) {
    for (k = k->up; k != NULL; k = k->up) {
        if (k->shape == SD_LEFT) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* Whether a key with a `*` has a whole number for a name, which a definition
   with a `*` takes for an index and may not have. */
static cf_bool sd_numbered(const char* key) {
    const char* p = key;

    if (strchr(key, '*') == NULL) {
        return CF_FALSE;
    }
    while (*p != '\0') {
        const size_t digits = strspn(p, "0123456789");
        const size_t n      = strcspn(p, ".");

        if (digits == n) {
            return CF_TRUE;
        }
        p += n + ((p[n] == '.') ? 1u : 0u);
    }
    return CF_FALSE;
}

/* The definitions of what the walk has found: no default, no range, an empty
   description to fill in. */
static cf_bool sd_define(const sd_walk* w, cf_contract* ct, cf_error* err) {
    const sd_key* k;
    sd_key*       up;
    cf_def        d;

    for (k = w->keys; k != NULL; k = k->next) {
        if (k->shape == SD_TABLE || k->shape == SD_TABLES || sd_under_left(k)) {
            continue;
        }
        if (k->shape == SD_LEFT || k->type == CF_TYPE_NULL) {
            sd_left_out(k, k->why);
            continue;
        }
        if (sd_numbered(k->key)) {
            sd_left_out(k, "a name that is a number is an index in the contract of an "
                           "array of tables");
            continue;
        }
        if (k->joined) {
            fprintf(stderr,
                    "gen schema: %s: an integer in one table of the array and a real "
                    "in another; a real, which JSON and TOML write with a point\n",
                    k->key);
        }
        cf_def_init(&d, k->type, k->key);
        d.description = "";
        if (k->shape == SD_LIST) {
            d.list_mode = CF_LIST_REPLACE;
        }
        if (!cf_contract_define(ct, &d, err)) {
            return CF_FALSE;
        }
        for (up = k->up; up != NULL; up = up->up) {
            up->used = CF_TRUE;
        }
    }
    for (k = w->keys; k != NULL; k = k->next) {
        if (k->shape == SD_TABLES && !k->used && !sd_under_left(k)) {
            sd_left_out(k, "an array of tables with no member that has a type");
        }
    }
    return CF_TRUE;
}

/* A file's base name without its extension: the contract's title. */
static const char* sd_title(cf_arena* ar, const char* path) {
    const char* base = path;
    const char* p;
    size_t      n;
    char*       t;

    if (strcmp(path, "-") == 0) {
        return "stdin";
    }
    for (p = path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    n = strlen(base);
    for (p = base + n; p > base + 1; --p) {
        if (p[-1] == '.') {
            n = (size_t)(p - 1 - base);
            break;
        }
    }
    t = (char*)cf_arena_alloc(ar, n + 1u);
    if (t != NULL) {
        memcpy(t, base, n);
        t[n] = '\0';
    }
    return t;
}

static int schema_usage(void) {
    fputs("  configforge gen schema --from <file> [--as <format>] [--title <t>] "
          "[--out <file>]\n",
          stderr);
    return 2;
}

/* The draft, measured and then written, to `path` or standard output. */
static int sd_write(const cf_contract* ct, const char* title, const char* path,
                    cf_arena* ar, cf_error* err) {
    size_t need = cf_contract_write(ct, title, CF_TRUE, NULL, NULL, 0, err);
    char*  buf;
    int    rc;

    if (need == 0) {
        fprintf(stderr, "gen: %s\n", err->message);
        return 2;
    }
    buf = (char*)cf_arena_alloc(ar, need + 1u);
    if (buf == NULL ||
        cf_contract_write(ct, title, CF_TRUE, NULL, buf, need + 1u, err) != need) {
        fprintf(stderr, "gen: %s\n", (buf == NULL) ? "cannot start" : err->message);
        return 2;
    }
    if (path == NULL) {
        rc = (fwrite(buf, 1, need, stdout) != need) ? 2 : 0;
    } else {
        FILE* stage = out_file_stage(1);

        if (stage != NULL && fwrite(buf, 1, need, stage) != need) {
            (void)fclose(stage);
            stage = NULL;
        }
        rc = (stage == NULL || out_file_commit(stage, path, err) != 0) ? 2 : 0;
    }
    if (rc != 0) {
        fprintf(stderr, "gen: cannot write %s\n",
                (path != NULL) ? path : "standard output");
    }
    return rc;
}

int gen_schema(int argc, char** argv) {
    const char*  from  = NULL;
    const char*  as    = NULL;
    const char*  title = NULL;
    const char*  out   = NULL;
    cf_arena*    ar;
    cf_contract* ct;
    cf_dom*      dom;
    sd_walk*     w;
    cf_error     err = CF_ERROR_INIT;
    int          rc;
    int          i;

    for (i = 0; i + 1 < argc; i += 2) {
        const char** slot = NULL;
        if (strcmp(argv[i], "--from") == 0) {
            slot = &from;
        } else if (strcmp(argv[i], "--as") == 0) {
            slot = &as;
        } else if (strcmp(argv[i], "--title") == 0) {
            slot = &title;
        } else if (strcmp(argv[i], "--out") == 0) {
            slot = &out;
        }
        if (slot == NULL || *slot != NULL) {
            return schema_usage();
        }
        *slot = argv[i + 1];
    }
    if (i != argc || from == NULL) {
        return schema_usage();
    }
    ar = cf_arena_new(NULL, 0);
    if (ar == NULL) {
        fprintf(stderr, "gen: cannot start\n");
        return 2;
    }
    dom = sd_read(from, as, ar);
    if (dom == NULL) {
        cf_arena_free(ar);
        return 2;
    }
    ct = cf_contract_new(NULL);
    w  = (sd_walk*)cf_arena_calloc(ar, sizeof *w);
    rc = 2;
    if (ct == NULL || w == NULL) {
        fprintf(stderr, "gen: cannot start\n");
        goto done;
    }
    w->ar = ar;
    if (!sd_node(w, cf_dom_root(dom))) {
        if (!w->told) {
            fprintf(stderr, "gen: '%s' holds a key this build cannot hold\n", from);
        }
        goto done;
    }
    if (!sd_define(w, ct, &err)) {
        fprintf(stderr, "gen: %s\n", err.message);
        goto done;
    }
    cf_contract_seal(ct);
    if (title == NULL) {
        title = sd_title(ar, from);
    }
    rc = sd_write(ct, title, out, ar, &err);
    if (rc == 0) {
        fprintf(stderr,
                "gen schema: a draft from %s: %lu key(s), every one optional, with no "
                "defaults, ranges or descriptions; review it before it is the "
                "contract\n",
                from, (unsigned long)cf_contract_count(ct));
    }
done:
    cf_contract_free(ct);
    cf_dom_free(dom);
    cf_arena_free(ar);
    return rc;
}
