/*
 * usage.c - the --help text, from the contract.
 *
 * A definition already holds what a --help line says: the flags (its
 * aliases and its key), the type or the permitted spellings, the
 * description, the default, the range and the environment name. A
 * program that writes its --help by hand keeps a second list of the
 * same keys, which drifts. This writes it from the first.
 *
 * The layout is one block a definition, in the order the set holds them
 * (by key); the exact text is that of card N-6 (docs/plan/Done.md), and
 * held by test_help. Nothing here wraps a line or asks the terminal.
 * Measure-or-write through cf_sink, as cf_schema and cf_explain are.
 */

#include "configforge/configforge.h"
#include "configforge/cf_define.h"
#include "configforge/cf_entry.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include <string.h>

#define USAGE_INDENT "        "
#define USAGE_ENV_MAX 256

/* One line of details: its indent before the first item, "; " before
   each of the others. */
typedef struct usage_items {
    cf_sink* out;
    cf_bool  any;
} usage_items;

static void item(usage_items* u, const char* text) {
    cf_sink_puts(u->out, u->any ? "; " : USAGE_INDENT);
    u->any = CF_TRUE;
    cf_sink_puts(u->out, text);
}

/* A value as the contract would write it in a file: text in double
   quotes (no escaping), everything else as cf_value_to_text. */
static void put_value(cf_sink* out, const cf_value* v) {
    char tmp[CF_VALUE_TEXT_MAX + 1];

    if (v->type == CF_TYPE_TEXT) {
        cf_sink_putc(out, '"');
        cf_sink_write(out, v->u.t.p, v->u.t.n);
        cf_sink_putc(out, '"');
        return;
    }
    if (cf_value_to_text(v, tmp, sizeof tmp) > 0u) {
        cf_sink_puts(out, tmp);
    }
}

static void put_range(usage_items* u, const cf_def* d) {
    char text[CF_RANGE_TEXT_MAX];

    if (d->has_range && ((d->type == CF_TYPE_INT) || (d->type == CF_TYPE_REAL))) {
        item(u, "range ");
        cf_sink_puts(u->out, cf_def_range_text(d, text, sizeof text));
    }
}

/* A key as a person types it: the "*" of a table in a list is a number. */
static void put_key(cf_sink* out, const char* key) {
    const char* p;

    for (p = key; *p != '\0'; ++p) {
        if (*p == '*') {
            cf_sink_puts(out, "<n>");
        } else {
            cf_sink_putc(out, *p);
        }
    }
}

static void put_flags(cf_sink* out, const cf_def* d, const char* typed) {
    size_t i;

    cf_sink_puts(out, "  ");
    for (i = 0; (d->aliases != NULL) && (d->aliases[i] != NULL); ++i) {
        cf_sink_puts(out, (strlen(d->aliases[i]) == 1u) ? "-" : "--");
        cf_sink_puts(out, d->aliases[i]);
        cf_sink_puts(out, ", ");
    }
    cf_sink_puts(out, "--");
    put_key(out, typed);
    if ((d->flags & (unsigned)CF_COUNTED) != 0u) {
        cf_sink_puts(out, "[=<int>]");
    } else if (d->type != CF_TYPE_BOOL) {
        cf_sink_puts(out, " <");
        if ((d->allowed != NULL) && (d->allowed[0] != NULL)) {
            for (i = 0; d->allowed[i] != NULL; ++i) {
                if (i > 0u) {
                    cf_sink_putc(out, '|');
                }
                cf_sink_puts(out, d->allowed[i]);
            }
        } else {
            cf_sink_puts(out, cf_type_name(d->type));
        }
        cf_sink_putc(out, '>');
        if (d->list_mode != CF_LIST_NONE) {
            cf_sink_puts(out, "...");
        }
    } else {
        /* a flag has no value to show */
    }
    cf_sink_putc(out, '\n');
}

/* The first line behind the program: " serve [options] <from> [<to>] [<files>...]"
   (D-295, D-296). */
static void put_arguments(cf_sink* out, const cf_defset* ds, const char* scope) {
    const cf_def*      next = cfi_command_at(ds, scope, strlen(scope));
    const cf_argument* a;
    const char*        p;
    size_t             i;

    for (p = scope; *p != '\0'; p += i + 1u) { /* each name has its dot */
        i = strcspn(p, ".");
        cf_sink_fmt(out, " %S", p, i);
    }
    cf_sink_puts(out, " [options]");
    if (next != NULL) {
        for (i = 0; next->allowed[i] != NULL; ++i) {
            cf_sink_puts(out, (i == 0u) ? " <" : "|");
            cf_sink_puts(out, next->allowed[i]);
        }
        cf_sink_puts(out, "> ...");
    }
    for (a = ds->arguments; a != NULL; a = a->next) {
        const cf_def* d = cf_defset_find(ds, a->key, strlen(a->key));
        const cf_bool must =
            ((d != NULL) && ((d->flags & CF_REQUIRED) != 0u)) ? CF_TRUE : CF_FALSE;

        if (cfi_command_in(ds, scope, a->key) == CFI_COMMAND_IN) {
            cf_sink_puts(out, must ? " <" : " [<");
            cf_sink_puts(out, cfi_command_short(ds, scope, a->key));
            cf_sink_puts(out, a->rest ? ">..." : ">");
            cf_sink_puts(out, must ? "" : "]");
        }
    }
}

/* Which argument gives the key, if one does. */
static void put_argument(usage_items* u, const cf_defset* ds, const cf_def* d) {
    const cf_argument* a = ds->arguments;
    cf_i64             n = 1;

    while ((a != NULL) && (strcmp(a->key, d->key) != 0)) {
        n += cfi_command_never(ds, a->key, d->key) ? 0 : 1;
        a = a->next;
    }
    if (a != NULL) {
        cf_value turn;

        cf_value_int(&turn, n);
        item(u, a->rest ? "the arguments from " : "argument ");
        put_value(u->out, &turn);
    }
}

static void put_description(cf_sink* out, const char* text) {
    if ((text == NULL) || (text[0] == '\0')) {
        return;
    }
    cf_sink_puts(out, USAGE_INDENT);
    for (; *text != '\0'; ++text) {
        cf_sink_putc(out, *text);
        if (*text == '\n') {
            cf_sink_puts(out, USAGE_INDENT);
        }
    }
    cf_sink_putc(out, '\n');
}

static void put_details(cf_sink* out, const cf_defset* ds, const cf_def* d,
                        const cf_keymap* env) {
    const cf_env_name* own = cfi_env_next(ds, d->key, NULL);
    usage_items        u;
    char               name[USAGE_ENV_MAX];

    u.out = out;
    u.any = CF_FALSE;
    if ((d->flags & CF_REQUIRED) != 0u) {
        item(&u, "required");
    }
    if (d->has_default && (d->list_mode == CF_LIST_NONE) &&
        ((d->flags & CF_SENSITIVE) == 0u)) {
        item(&u, "default ");
        put_value(out, &d->default_value);
    }
    put_range(&u, d);
    if ((d->type == CF_TYPE_TEXT) && (d->max_len != 0u)) {
        cf_value lo;
        cf_value hi;

        cf_value_int(&lo, (cf_i64)d->min_len);
        cf_value_int(&hi, (cf_i64)d->max_len);
        item(&u, "length ");
        put_value(out, &lo);
        cf_sink_puts(out, "..");
        put_value(out, &hi);
    }
    if (d->step != 0) {
        cf_value step;

        cf_value_int(&step, d->step);
        item(&u, "a multiple of ");
        put_value(out, &step);
    }
    if (d->format != CF_FORMAT_NONE) {
        item(&u, "format ");
        cf_sink_puts(out, cfi_text_format_name(d->format));
    }
    if (d->list_mode != CF_LIST_NONE) {
        item(&u, ((d->flags & (unsigned)CF_UNIQUE) != 0u)
                     ? "repeatable, each value once"
                     : "repeatable");
    }
    if ((d->flags & (unsigned)CF_COUNTED) != 0u) {
        item(&u, "counted");
    }
    if ((d->flags & (unsigned)CF_COMMAND) != 0u) {
        item(&u, "the command");
    }
    put_argument(&u, ds, d);
    if ((d->flags & (unsigned)CF_FILE_RELATIVE) != 0u) {
        item(&u, "in a file, relative to it");
    }
    if ((d->flags & CF_DEPRECATED) != 0u) {
        if (d->replaced_by != NULL) {
            item(&u, "deprecated, use --");
            cf_sink_puts(out, d->replaced_by);
        } else {
            item(&u, "deprecated");
        }
    }
    if ((env != NULL) && (cf_keymap_from_key(env, d->key, strlen(d->key), CF_FALSE,
                                             name, sizeof name) > 0u)) {
        item(&u, "env ");
        put_key(out, name);
    }
    for (; own != NULL; own = cfi_env_next(ds, d->key, own)) {
        item(&u, "env ");
        cf_sink_puts(out, own->name);
    }
    if ((d->flags & CF_SENSITIVE) != 0u) {
        item(&u, "sensitive");
    }
    if (u.any != CF_FALSE) {
        cf_sink_putc(out, '\n');
    }
}

size_t cf_usage(const cf_config* c, const char* program, const char* env_prefix,
                char* buf, size_t cap) {
    const cf_defset* ds;
    cf_keymap        map;
    cf_sink          out;
    char             scope[CF_KEY_MAX];
    size_t           i;
    size_t           n;

    if (c == NULL) {
        if ((buf != NULL) && (cap > 0u)) {
            buf[0] = '\0';
        }
        return 0;
    }
    ds = cf_defs(c);
    n  = cf_defset_count(ds);

    cf_sink_init(&out, buf, cap);
    cf_sink_puts(&out, "Usage: ");
    cf_sink_puts(&out, (program != NULL) ? program : "program");
    cfi_command_scope(ds, cf_keys(c), scope, sizeof scope);
    put_arguments(&out, ds, scope);
    cf_sink_puts(&out, "\n");
    if (n > 0u) {
        cf_sink_puts(&out, "\nOptions:\n");
    }
    if (env_prefix != NULL) {
        cf_keymap_init(&map, CF_KEYMAP_ENV, env_prefix);
    }
    for (i = 0; i < n; ++i) {
        const cf_def* d = cf_defset_at(ds, i);

        if ((cfi_command_in(ds, scope, d->key) == CFI_COMMAND_APART) ||
            (((d->flags & (unsigned)CF_COMMAND) != 0u) &&
             (cfi_command_at(ds, scope, strlen(scope)) != d))) {
            continue; /* of another command, or the choice that is made */
        }
        put_flags(&out, d, cfi_command_short(ds, scope, d->key));
        put_description(&out, d->description);
        put_details(&out, ds, d, (env_prefix != NULL) ? &map : NULL);
    }
    cf_sink_terminate(&out);
    return out.len;
}
