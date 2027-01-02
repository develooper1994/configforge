/* A man page and sample configurations from a contract (D-119). */
#include "gen.h"

#include <configforge/cf_entry.h>

#include <stdlib.h>
#include <string.h>

typedef enum help_format { HELP_MAN, HELP_TOML, HELP_YAML } help_format;

static void roff(FILE* out, const char* s, size_t n, cf_bool line_start,
                 cf_bool uppercase) {
    for (; n != 0; --n) {
        unsigned char c = (unsigned char)*s++;

        if (line_start && (c == '.' || c == '\'')) {
            fputs("\\&", out);
        }
        line_start = c == '\n';
        if (c == '\\') {
            fputs("\\e", out);
        } else if (c == '-') {
            fputs("\\-", out);
        } else {
            fputc(uppercase && c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c, out);
        }
    }
}

/* A key as a person types it: the "*" of a table in a list is a number. */
static void roff_key(FILE* out, const char* key) {
    const char* star = strchr(key, '*');

    for (; star != NULL; star = strchr(key, '*')) {
        roff(out, key, (size_t)(star - key), CF_FALSE, CF_FALSE);
        fputs("<n>", out);
        key = star + 1;
    }
    roff(out, key, strlen(key), CF_FALSE, CF_FALSE);
}

static void indent(FILE* out, size_t depth) {
    for (; depth != 0; --depth) {
        fputs("  ", out);
    }
}

/* The length of the line at `s`, and in *ends that of what ends it, 0 for the text's
   own end: LF, CR, both, and what YAML's readers and others take as an end too, NEL
   (U+0085), LS (U+2028) and PS (U+2029). */
static size_t line_length(const char* s, size_t* ends) {
    size_t n = 0;

    *ends = 0;
    while (s[n] != '\0' && *ends == 0) {
        const unsigned char* const p = (const unsigned char*)s + n;

        if ((p[0] == 0x0Du && p[1] == 0x0Au) || (p[0] == 0xC2u && p[1] == 0x85u)) {
            *ends = 2;
        } else if (p[0] == 0x0Au || p[0] == 0x0Du) {
            *ends = 1;
        } else if (p[0] == 0xE2u && p[1] == 0x80u && (p[2] == 0xA8u || p[2] == 0xA9u)) {
            *ends = 3;
        } else {
            ++n;
        }
    }
    return n;
}

static void description(FILE* out, const char* s, help_format fmt, size_t depth) {
    for (; s != NULL && *s != '\0';) {
        size_t       ends = 0;
        const size_t n    = line_length(s, &ends);

        if (fmt == HELP_MAN) {
            if (n == 0) {
                fputs(".PP", out);
            } else {
                roff(out, s, n, CF_TRUE, CF_FALSE);
            }
        } else {
            indent(out, depth);
            fputs("# ", out);
            (void)fwrite(s, 1, n, out);
        }
        fputc('\n', out);
        s = ends != 0 ? s + n + ends : NULL;
    }
}

/* Plain YAML text must not turn into a structural token or a typed value. */
static cf_bool plain_yaml(const char* s, size_t n) {
    cf_value inferred;
    size_t   i;

    if (n == 0 || strchr(" \t-?:,[]{}#&*!|>'\"%@\x60", s[0]) != NULL ||
        s[n - 1] == ' ' || s[n - 1] == ':' || s[n - 1] == '\t' ||
        (n == 1 && s[0] == '~') ||
        (n == 4 && (memcmp(s, "null", 4) == 0 || memcmp(s, "Null", 4) == 0 ||
                    memcmp(s, "NULL", 4) == 0)) ||
        (cf_value_infer(s, n, &inferred) && inferred.type != CF_TYPE_TEXT)) {
        return CF_FALSE;
    }
    for (i = 0; i < n; ++i) {
        if ((unsigned char)s[i] < 0x20u || s[i] == '#' ||
            (s[i] == ':' && i + 1 < n && s[i + 1] == ' ')) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

static void quoted(FILE* out, const char* s, size_t n) {
    size_t i;

    fputc('"', out);
    for (i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];

        switch (c) {
        case '"':
        case '\\':
            fputc('\\', out);
            fputc(c, out);
            break;
        case '\n':
            fputs("\\n", out);
            break;
        case '\r':
            fputs("\\r", out);
            break;
        case '\t':
            fputs("\\t", out);
            break;
        default:
            if (c < 0x20u || c == 0x7fu) {
                fprintf(out, "\\u%04x", (unsigned)c);
            } else {
                fputc(c, out);
            }
            break;
        }
    }
    fputc('"', out);
}

static void yaml_text(FILE* out, const char* s, size_t n) {
    if (plain_yaml(s, n)) {
        (void)fwrite(s, 1, n, out);
    } else {
        quoted(out, s, n);
    }
}

static void value(FILE* out, const cf_value* v, help_format fmt) {
    char buf[CF_VALUE_TEXT_MAX + 1];

    if (v->type == CF_TYPE_TEXT) {
        if (fmt == HELP_MAN) {
            fputc('"', out);
            roff(out, v->u.t.p, v->u.t.n, CF_FALSE, CF_FALSE);
            fputc('"', out);
        } else if (fmt == HELP_YAML) {
            yaml_text(out, v->u.t.p, v->u.t.n);
        } else {
            quoted(out, v->u.t.p, v->u.t.n);
        }
    } else if (cf_value_to_text(v, buf, sizeof buf) != 0) {
        if (fmt == HELP_MAN) {
            roff(out, buf, strlen(buf), CF_FALSE, CF_FALSE);
        } else {
            fputs(buf, out);
#if CF_WITH_REAL
            if (v->type == CF_TYPE_REAL && strpbrk(buf, ".eE") == NULL) {
                fputs(".0", out);
            }
#endif
        }
    }
}

static cf_bool active(const cf_def* d) {
    return d->has_default && (d->flags & CF_SENSITIVE) == 0;
}

static void inline_list(FILE* out, const cf_def* d, help_format fmt) {
    size_t i;

    fputc('[', out);
    for (i = 0; i < d->list_default_count; ++i) {
        if (i != 0) {
            fputs(", ", out);
        }
        value(out, &d->list_defaults[i], fmt);
    }
    fputc(']', out);
}

static void fact(FILE* out, cf_bool* any, const char* label) {
    fputs(*any ? ". " : ".br\n", out);
    fputs(label, out);
    *any = CF_TRUE;
}

static void range(FILE* out, const cf_def* d, cf_bool* any) {
    char text[CF_RANGE_TEXT_MAX];

    if (d->type == CF_TYPE_INT || d->type == CF_TYPE_REAL) {
        fact(out, any, "Range ");
        (void)cf_def_range_text(d, text, sizeof text);
        roff(out, text, strlen(text), CF_FALSE, CF_FALSE);
    }
}

static void man_details(FILE* out, const cf_contract* ct, const cf_def* d,
                        const cf_keymap* map) {
    cf_contract_fact own = CF_CONTRACT_FACT_INIT;
    cf_bool          any = CF_FALSE;
    char             env[256];

    if ((d->flags & CF_REQUIRED) != 0) {
        fact(out, &any, "Required");
    }
    if (active(d) && d->list_mode == CF_LIST_NONE) {
        fact(out, &any, "Default ");
        value(out, &d->default_value, HELP_MAN);
    }
    if (d->has_range) {
        range(out, d, &any);
    }
    if (d->type == CF_TYPE_TEXT && d->max_len != 0) {
        cf_value lo, hi;

        fact(out, &any, "Length ");
        cf_value_int(&lo, (cf_i64)d->min_len);
        cf_value_int(&hi, (cf_i64)d->max_len);
        value(out, &lo, HELP_MAN);
        fputs("..", out);
        value(out, &hi, HELP_MAN);
    }
    if (d->step != 0) {
        cf_value step;

        fact(out, &any, "A multiple of ");
        cf_value_int(&step, d->step);
        value(out, &step, HELP_MAN);
    }
    if (d->format != CF_FORMAT_NONE) {
        const char* name = cf_text_format_name(d->format);

        fact(out, &any, "Format ");
        roff(out, name, strlen(name), CF_FALSE, CF_FALSE);
    }
    if (d->list_mode != CF_LIST_NONE) {
        fact(out, &any,
             (d->flags & CF_UNIQUE) != 0 ? "Repeatable, each value once"
                                         : "Repeatable");
    }
    if ((d->flags & CF_COUNTED) != 0) {
        fact(out, &any, "Each time the option stands there adds one");
    }
    if ((d->flags & CF_FILE_RELATIVE) != 0) {
        fact(out, &any, "In a file, relative to it");
    }
    if ((d->flags & CF_DEPRECATED) != 0) {
        fact(out, &any, "Deprecated");
        if (d->replaced_by != NULL) {
            fputs(", use \\-\\-", out);
            roff(out, d->replaced_by, strlen(d->replaced_by), CF_FALSE, CF_FALSE);
        }
    }
    if (map != NULL && cf_keymap_from_key(map, d->key, strlen(d->key), CF_FALSE, env,
                                          sizeof env) != 0) {
        fact(out, &any, "Environment ");
        roff_key(out, env);
    }
    while (cf_contract_next(ct, CF_CONTRACT_ENV, &own)) {
        if (own.text != NULL && gen_same(own.key, d->key)) {
            fact(out, &any, "Environment ");
            roff(out, own.text, strlen(own.text), CF_FALSE, CF_FALSE);
        }
    }
    if ((d->flags & CF_SENSITIVE) != 0) {
        fact(out, &any, "Sensitive");
    }
    if (any) {
        fputs(".\n", out);
    }
}

/* One line of the synopsis: the words up to a command, and the arguments of its scope
   (D-295, D-296). */
static void man_line(FILE* out, const cf_contract* ct, const char* name,
                     const char* scope) {
    const cf_def*    next = cf_contract_command(ct, scope);
    cf_contract_fact a    = CF_CONTRACT_FACT_INIT;
    const char*      p;
    size_t           n;

    fputs(".B ", out);
    roff(out, name, strlen(name), CF_FALSE, CF_FALSE);
    for (p = scope; *p != '\0'; p += n + 1) {
        n = strcspn(p, ".");
        fputc(' ', out);
        roff(out, p, n, CF_FALSE, CF_FALSE);
    }
    fputs("\n[options]", out);
    if (next != NULL) {
        for (n = 0; next->allowed[n] != NULL; ++n) {
            fputs(n == 0 ? " \\fB" : "\\fR|\\fB", out);
            roff(out, next->allowed[n], strlen(next->allowed[n]), CF_FALSE, CF_FALSE);
        }
        fputs("\\fR ...", out);
    }
    while (cf_contract_next(ct, CF_CONTRACT_ARGUMENT, &a) && a.key != NULL) {
        const cf_def* d     = cf_contract_find(ct, a.key, strlen(a.key));
        const cf_bool must  = d != NULL && (d->flags & CF_REQUIRED) != 0;
        const char*   typed = cf_contract_typed(ct, scope, a.key);

        if (typed == NULL) {
            continue;
        }
        fputs(must ? " \\fI" : " [\\fI", out);
        roff(out, typed, strlen(typed), CF_FALSE, CF_FALSE);
        fputs("\\fR", out);
        fputs(a.rest ? "..." : "", out);
        fputs(must ? "" : "]", out);
    }
    fputc('\n', out);
}

static void man_synopsis(FILE* out, const cf_contract* ct, const char* name) {
    cf_contract_fact c = CF_CONTRACT_FACT_INIT;
    char             scope[CF_KEY_MAX];
    size_t           i;

    fputs(".SH SYNOPSIS\n", out);
    man_line(out, ct, name, "");
    while (cf_contract_next(ct, CF_CONTRACT_COMMAND, &c) && c.key != NULL) {
        const cf_def* d   = cf_contract_find(ct, c.key, strlen(c.key));
        const char*   dot = strrchr(c.key, '.');
        const size_t  up  = (dot != NULL) ? (size_t)(dot - c.key) + 1u : 0u;

        for (i = 0; d != NULL && d->allowed[i] != NULL; ++i) {
            if (up + strlen(d->allowed[i]) + 2 <= sizeof scope) {
                memcpy(scope, d->key, up);
                cf_fmt(scope + up, sizeof scope - up, "%s.", d->allowed[i]);
                fputs(".br\n", out);
                man_line(out, ct, name, scope);
            }
        }
    }
}

static cf_bool under(const char* key, const char* parent, size_t len) {
    return strncmp(key, parent, len) == 0 && key[len] == '.';
}

/* An option: its names and its value, what it is for, and what the contract knows. */
static void man_option(FILE* out, const cf_contract* ct, const cf_def* d,
                       const cf_keymap* map) {
    size_t j;

    fputs(".TP\n.B ", out);
    for (j = 0; d->aliases != NULL && d->aliases[j] != NULL; ++j) {
        fputs((strlen(d->aliases[j]) == 1u) ? "\\-" : "\\-\\-", out);
        roff(out, d->aliases[j], strlen(d->aliases[j]), CF_FALSE, CF_FALSE);
        fputs(", ", out);
    }
    fputs("\\-\\-", out);
    roff_key(out, d->key);
    if ((d->flags & CF_COUNTED) != 0) {
        fputs("[=\\fIint\\fR]", out);
    } else if (d->type != CF_TYPE_BOOL) {
        const char* type = cf_type_name(d->type);

        fputs(" \\fI", out);
        if (d->allowed != NULL && d->allowed[0] != NULL) {
            for (j = 0; d->allowed[j] != NULL; ++j) {
                if (j != 0) {
                    fputc('|', out);
                }
                roff(out, d->allowed[j], strlen(d->allowed[j]), CF_FALSE, CF_FALSE);
            }
        } else {
            roff(out, type, strlen(type), CF_FALSE, CF_FALSE);
        }
        fputs("\\fR", out);
        if (d->list_mode != CF_LIST_NONE) {
            fputs("...", out);
        }
    }
    fputc('\n', out);
    description(out, d->description, HELP_MAN, 0);
    man_details(out, ct, d, map);
}

/* The options of the table `name`, or of no table that has a text, under its name. */
static void man_options(FILE* out, const cf_contract* ct, const cf_contract_fact* t,
                        const cf_keymap* map) {
    cf_bool first = CF_TRUE;
    size_t  i;

    for (i = 0; i < cf_contract_count(ct); ++i) {
        const cf_def* d    = cf_contract_at(ct, i);
        const char*   over = cf_contract_table_of(ct, d->key);

        if ((d->flags & CF_HIDDEN) != 0 || (t == NULL) != (over == NULL) ||
            (t != NULL && strcmp(over, t->key) != 0)) {
            continue;
        }
        if (first && t != NULL) {
            fputs(".SS ", out);
            roff_key(out, t->key);
            fputc('\n', out);
            /* A command's text stands with the commands. */
            if (gen_command_of(ct, t->key) == NULL) {
                description(out, t->text, HELP_MAN, 0);
            }
        }
        first = CF_FALSE;
        man_option(out, ct, d, map);
    }
}

/* The commands that have a text, each by all of its words. */
static void man_commands(FILE* out, const cf_contract* ct) {
    cf_contract_fact t     = CF_CONTRACT_FACT_INIT;
    cf_bool          first = CF_TRUE;

    while (cf_contract_next(ct, CF_CONTRACT_TABLE, &t) && t.key != NULL) {
        const char* p;

        if (gen_command_of(ct, t.key) == NULL) {
            continue;
        }
        fputs(first ? ".SH COMMANDS\n.TP\n.B " : ".TP\n.B ", out);
        first = CF_FALSE;
        for (p = t.key; *p != '\0'; ++p) {
            roff(out, *p == '.' ? " " : p, 1, CF_FALSE, CF_FALSE);
        }
        fputc('\n', out);
        description(out, t.text, HELP_MAN, 0);
    }
}

int gen_man(FILE* out, const cf_contract* ct, const char* name,
            const char* env_prefix) {
    cf_keymap        map;
    cf_contract_fact t = CF_CONTRACT_FACT_INIT;

    if (env_prefix != NULL) {
        cf_keymap_init(&map, CF_KEYMAP_ENV, env_prefix);
    }
    fputs(".TH ", out);
    roff(out, name, strlen(name), CF_FALSE, CF_TRUE);
    fputs(" 1 \"\" \"ConfigForge\" \"User Commands\"\n.SH NAME\n", out);
    roff(out, name, strlen(name), CF_TRUE, CF_FALSE);
    fputs(" \\- a program configured with ConfigForge\n", out);
    if (gen_has(ct, CF_CONTRACT_ARGUMENT) || gen_has(ct, CF_CONTRACT_COMMAND)) {
        man_synopsis(out, ct, name);
    }
    man_commands(out, ct);
    fputs(".SH OPTIONS\n", out);
    man_options(out, ct, NULL, env_prefix != NULL ? &map : NULL);
    while (cf_contract_next(ct, CF_CONTRACT_TABLE, &t)) {
        man_options(out, ct, &t, env_prefix != NULL ? &map : NULL);
    }
    return 0;
}

static void placeholder(FILE* out, const cf_def* d) {
    if (d->list_mode != CF_LIST_NONE) {
        fputs("[]", out);
    } else if (d->type == CF_TYPE_BOOL) {
        fputs("false", out);
    } else if (d->type == CF_TYPE_INT) {
        fputc('0', out);
#if CF_WITH_REAL
    } else if (d->type == CF_TYPE_REAL) {
        fputs("0.0", out);
#endif
    } else if ((d->flags & CF_SENSITIVE) == 0 && d->allowed != NULL &&
               d->allowed[0] != NULL) {
        quoted(out, d->allowed[0], strlen(d->allowed[0]));
    } else {
        fputs("\"\"", out);
    }
}

static void sample_key(FILE* out, const cf_def* d, const char* key, help_format fmt,
                       size_t depth) {
    cf_bool set = active(d);

    description(out, d->description, fmt, depth);
    if (!set && !d->has_default && (d->flags & CF_REQUIRED) != 0) {
        indent(out, depth);
        fputs("# Required.\n", out);
    }
    indent(out, depth);
    if (!set) {
        fputs("# ", out);
    }
    if (fmt == HELP_YAML) {
        yaml_text(out, key, strlen(key));
        fputc(':', out);
    } else {
        fprintf(out, "%s = ", key);
    }
    if (fmt == HELP_YAML && set && d->list_mode != CF_LIST_NONE &&
        d->list_default_count > 0) {
        size_t i;

        for (i = 0; i < d->list_default_count; ++i) {
            fputc('\n', out);
            indent(out, depth + 1);
            fputs("- ", out);
            value(out, &d->list_defaults[i], fmt);
        }
    } else {
        if (fmt == HELP_YAML) {
            fputc(' ', out);
        }
        if (!set) {
            placeholder(out, d);
        } else if (d->list_mode != CF_LIST_NONE) {
            inline_list(out, d, fmt);
        } else {
            value(out, &d->default_value, fmt);
        }
    }
    fputc('\n', out);
}

/* The tables of a list or a map are shown as one, and commented out: no table is a
   default. */
static cf_bool in_table(const cf_def* d) {
    return strpbrk(d->key, "*<") != NULL;
}

/* A segment of a key as it stands in a sample: a "<name>" is a name like any. */
static size_t sample_segment(const char** segment, const char* end) {
    size_t n = (size_t)(end - *segment);

    if (n > 2u && (*segment)[0] == '<') {
        ++*segment;
        n -= 2u;
    }
    return n;
}

/* key[0, n) in a sample of TOML, without the "*" of a list's tables. */
static void sample_path(FILE* out, const char* key, size_t n) {
    size_t from = 0;

    while (from < n) {
        const char*  segment = key + from;
        const size_t len     = strcspn(segment, ".");
        const char*  end     = segment + ((len < n - from) ? len : n - from);
        const size_t shown   = sample_segment(&segment, end);

        if (*segment != '*') {
            fputs((from != 0) ? "." : "", out);
            fwrite(segment, 1, shown, out);
        }
        from = (size_t)(end - key) + 1u;
    }
}

/* A member's lines, "# " before each, which leaves the sample of its table
   when it is taken away. `dash` is where a table begins in YAML. */
static void sample_member(FILE* out, const cf_def* d, const char* key, help_format fmt,
                          size_t depth, cf_bool dash) {
    const char* s = d->description;

    while (s != NULL && *s != '\0') {
        size_t       ends = 0;
        const size_t n    = line_length(s, &ends);

        fputs("# ", out);
        indent(out, depth);
        fprintf(out, "# %.*s\n", (int)n, s);
        s = (ends != 0) ? s + n + ends : NULL;
    }
    if (!d->has_default && (d->flags & CF_REQUIRED) != 0) {
        fputs("# ", out);
        indent(out, depth);
        fputs("# Required.\n", out);
    }
    fputs("# ", out);
    if (dash) {
        indent(out, depth - 1u);
        fputs("- ", out);
    } else {
        indent(out, depth);
    }
    if (fmt == HELP_YAML) {
        const size_t shown = sample_segment(&key, key + strlen(key));

        yaml_text(out, key, shown);
        fputs(": ", out);
    } else {
        sample_path(out, key, strlen(key));
        fputs(" = ", out);
    }
    if (!active(d)) {
        placeholder(out, d);
    } else if (d->list_mode != CF_LIST_NONE) {
        inline_list(out, d, fmt);
    } else {
        value(out, &d->default_value, fmt);
    }
    fputc('\n', out);
}

static size_t parent_length(const char* key) {
    const char* dot = strrchr(key, '.');

    return dot != NULL ? (size_t)(dot - key) : 0;
}

static void gap(FILE* out, cf_bool* first) {
    if (!*first) {
        fputc('\n', out);
    }
    *first = CF_FALSE;
}

/* The keys that a sample offers: the contract's but the hidden ones. */
typedef struct sample_keys {
    const cf_contract* ct;
    const cf_def**     defs;
    size_t             n;
} sample_keys;

static void sample_roots(FILE* out, const sample_keys* k, help_format fmt,
                         cf_bool* first) {
    size_t i;

    for (i = 0; i < k->n; ++i) {
        const cf_def* d = k->defs[i];

        if (parent_length(d->key) == 0) {
            gap(out, first);
            sample_key(out, d, d->key, fmt, 0);
        }
    }
}

/* The length of `key` up to its "*" or "<name>" number `level`, or 0 when it has
   fewer. A "<name>" at its end is a key and no table, and what is over it stands for
   its table where nothing else does. */
static size_t table_length(const char* key, size_t level) {
    size_t from = 0;
    size_t had  = 0;

    for (;;) {
        const size_t  to  = from + strcspn(key + from, ".");
        const cf_bool one = (key[from] == '*' || key[from] == '<') ? CF_TRUE : CF_FALSE;

        if (one && key[to] == '\0') {
            return (had == 0 && level == 1u) ? from - 1u : 0;
        }
        had += one ? 1u : 0u;
        if (one && had == level) {
            return to;
        }
        if (key[to] == '\0') {
            return 0;
        }
        from = to + 1u;
    }
}

/* "[[up]]", "[[up.path]]" and "[server.name]", an outer one's before those in it;
   what is in a table of a table is written as a dotted key. */
static void sample_toml_tables(FILE* out, const sample_keys* k, cf_bool* first) {
    const size_t n     = k->n;
    size_t       level = 1;
    cf_bool      any   = CF_TRUE;

    for (; any; ++level) {
        size_t i;

        any = CF_FALSE;
        for (i = 0; i < n; ++i) {
            const char*  key = k->defs[i]->key;
            const size_t len = table_length(key, level);
            size_t       j   = 0;

            if (len == 0) {
                continue;
            }
            any = CF_TRUE;
            while (j < i && !under(k->defs[j]->key, key, len)) {
                ++j;
            }
            if (j < i) {
                continue; /* written with that one */
            }
            gap(out, first);
            fputs((key[len - 1u] == '*') ? "# [[" : "# [", out);
            sample_path(out, key, len);
            fputs((key[len - 1u] == '*')   ? "]]\n"
                  : (key[len - 1u] == '>') ? "] # any name\n"
                                           : "] # any names\n",
                  out);
            for (j = i; j < n; ++j) {
                const cf_def* d = k->defs[j];

                if (under(d->key, key, len) && table_length(d->key, level + 1u) == 0 &&
                    !cf_contract_is_length(k->ct, d->key)) {
                    sample_member(out, d, d->key + len + 1, HELP_TOML, 0, CF_FALSE);
                }
            }
        }
    }
}

/* What the table key[0, len) is for, as a comment over it. */
static void table_told(FILE* out, const cf_contract* ct, const char* key, size_t len,
                       help_format fmt, size_t depth) {
    const char* text = cf_contract_told(ct, key, len);

    if (text != NULL) {
        description(out, text, fmt, depth);
    }
}

static int sample_shown(FILE* out, const cf_contract* ct,
                        void (*write)(FILE* out, const sample_keys* k)) {
    const size_t n = cf_contract_count(ct);
    sample_keys  k;
    size_t       i;

    k.ct   = ct;
    k.n    = 0;
    k.defs = (const cf_def**)malloc((n + 1u) * sizeof *k.defs);
    if (k.defs == NULL) {
        fputs("gen: no room for the sample\n", stderr);
        return 2;
    }
    for (i = 0; i < n; ++i) {
        const cf_def* d = cf_contract_at(ct, i);

        if ((d->flags & CF_HIDDEN) == 0) {
            k.defs[k.n++] = d;
        }
    }
    write(out, &k);
    free((void*)k.defs);
    return 0;
}

static void sample_toml(FILE* out, const sample_keys* k) {
    cf_bool first = CF_TRUE;
    size_t  i, n = k->n;

    sample_roots(out, k, HELP_TOML, &first);
    for (i = 0; i < n; ++i) {
        const char* key = k->defs[i]->key;
        size_t      len = parent_length(key);
        size_t      j;

        if (len == 0 || in_table(k->defs[i]) || cf_contract_is_length(k->ct, key)) {
            continue;
        }
        for (j = i; j > 0; --j) {
            const char* prior = k->defs[j - 1]->key;

            if (!under(prior, key, len) || parent_length(prior) == len) {
                break;
            }
        }
        if (j > 0 && under(k->defs[j - 1]->key, key, len)) {
            continue;
        }
        gap(out, &first);
        table_told(out, k->ct, key, len, HELP_TOML, 0);
        fputc('[', out);
        (void)fwrite(key, 1, len, out);
        fputs("]\n", out);
        for (j = i; j < n && under(k->defs[j]->key, key, len); ++j) {
            const cf_def* d = k->defs[j];

            if (parent_length(d->key) == len) {
                if (j != i) {
                    fputc('\n', out);
                }
                sample_key(out, d, d->key + len + 1, HELP_TOML, 0);
            }
        }
    }
    sample_toml_tables(out, k, &first);
}

int gen_sample_toml(FILE* out, const cf_contract* ct, const char* schema,
                    const char* name, const gen_lang* self) {
    (void)schema;
    (void)name;
    (void)self;
    return sample_shown(out, ct, sample_toml);
}

static void yaml_parent(FILE* out, const sample_keys* k, size_t i, const char* key,
                        const char* segment, const char* end, size_t depth,
                        cf_bool dash) {
    size_t  len = (size_t)(end - key);
    cf_bool set = CF_FALSE;

    if (memchr(key, '*', len) != NULL || memchr(key, '<', len) != NULL ||
        strncmp(end, ".*", 2) == 0 || strncmp(end, ".<", 2) == 0) {
        const cf_bool any = (*segment == '<') ? CF_TRUE : CF_FALSE;
        /* the values of names, which have no table of their own to say it */
        const cf_bool names =
            (strncmp(end, ".<", 2) == 0 && strchr(end + 1, '.') == NULL) ? CF_TRUE
                                                                         : CF_FALSE;
        const size_t shown = sample_segment(&segment, end);

        fputs("# ", out);
        if (dash) {
            indent(out, depth - 1u);
            fputs("- ", out);
        } else {
            indent(out, depth);
        }
        yaml_text(out, segment, shown);
        fputs(any ? ": # any name\n" : names ? ": # any names\n" : ":\n", out);
        return;
    }
    table_told(out, k->ct, key, len, HELP_YAML, depth);
    indent(out, depth);
    for (; i < k->n && under(k->defs[i]->key, key, len); ++i) {
        if (active(k->defs[i]) && !in_table(k->defs[i])) {
            set = CF_TRUE;
            break;
        }
    }
    if (!set) {
        /* YAML reads an active header with only comments as a null scalar. */
        fputs("# ", out);
    }
    yaml_text(out, segment, (size_t)(end - segment));
    fputs(":\n", out);
}

static void sample_yaml(FILE* out, const sample_keys* k) {
    const char* prior = "";
    cf_bool     first = CF_TRUE;
    size_t      i;

    sample_roots(out, k, HELP_YAML, &first);
    for (i = 0; i < k->n; ++i) {
        const cf_def* d       = k->defs[i];
        const char*   segment = d->key;
        const char*   end     = strchr(segment, '.');
        size_t        depth   = 0;
        cf_bool       dash    = CF_FALSE;

        if (end == NULL || cf_contract_is_length(k->ct, d->key)) {
            continue;
        }
        gap(out, &first);
        for (; end != NULL; end = strchr(segment, '.')) {
            if (!under(prior, d->key, (size_t)(end - d->key))) {
                if (*segment == '*') {
                    dash = CF_TRUE; /* on the line of its first member */
                } else {
                    yaml_parent(out, k, i, d->key, segment, end, depth, dash);
                    dash = CF_FALSE;
                }
            }
            ++depth;
            segment = end + 1;
        }
        if (in_table(d)) {
            sample_member(out, d, segment, HELP_YAML, depth, dash);
        } else {
            sample_key(out, d, segment, HELP_YAML, depth);
        }
        prior = d->key;
    }
}

int gen_sample_yaml(FILE* out, const cf_contract* ct, const char* schema,
                    const char* name, const gen_lang* self) {
    (void)schema;
    (void)name;
    (void)self;
    return sample_shown(out, ct, sample_yaml);
}
