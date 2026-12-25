/*
 * shells.c - completion scripts from a JSON Schema contract (D-118).
 */

#include "gen.h"

#include <configforge/cf_port.h>

#include <stdio.h>
#include <string.h>

#define SHELL_NAME_MAX 64

/* Guarantee: nothrow. Validate a command name shared by the four shells. */
cf_bool shell_program_name(const char* name) {
    size_t i;
    if (!cf_is_alnum((unsigned char)name[0])) {
        return CF_FALSE;
    }
    for (i = 1; name[i] != '\0'; ++i) {
        if (i >= SHELL_NAME_MAX ||
            (!cf_is_alnum((unsigned char)name[i]) && strchr("._-", name[i]) == NULL)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* Guarantee: nothrow. Find the next flag in definition order. */
static const cf_def* shell_next(const cf_defset* ds, size_t* at) {
    while (*at < cf_defset_count(ds)) {
        const cf_def* d = cf_defset_at(ds, *at);
        ++*at;
        /* A member of a list's or a map's tables has a number or a name of the
           user's in it, which no word is. */
        if ((d->flags & CF_DEPRECATED) == 0 && strpbrk(d->key, "*<") == NULL) {
            return d;
        }
    }
    return NULL;
}

/* Guarantee: nothrow. Read the list of spellings of a text key. */
static const char* const* shell_allowed(const cf_def* d) {
    if (d->type == CF_TYPE_TEXT && d->allowed != NULL && d->allowed[0] != NULL) {
        return d->allowed;
    }
    return NULL;
}

/* Guarantee: nothrow. Use the key when the description has no first line. */
static const char* shell_description(const cf_def* d) {
    if (d->description == NULL || d->description[0] == '\0' ||
        d->description[0] == '\n') {
        return d->key;
    }
    return d->description;
}

/* Guarantee: nothrow. Check for a word that needs no quoting or expansion. */
static cf_bool shell_plain_word(const char* s) {
    return *s != '\0' &&
           s[strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
                       "0123456789._-+:@%/=")] == '\0';
}

/* Guarantee: basic. Write a case only when at least one spelling can be used. */
static void bash_cases(FILE* out, const cf_defset* ds) {
    const cf_def* d;
    size_t        at        = 0;
    cf_bool       have_case = CF_FALSE;
    while ((d = shell_next(ds, &at)) != NULL) {
        const char* const* value     = shell_allowed(d);
        cf_bool            have_word = CF_FALSE;
        if (value == NULL) {
            continue;
        }
        for (; *value != NULL; ++value) {
            if (!shell_plain_word(*value)) {
                continue;
            }
            if (!have_case) {
                fputs("    case \"$prev\" in\n", out);
                have_case = CF_TRUE;
            }
            if (!have_word) {
                fprintf(out, "        --%s) COMPREPLY=( $(compgen -W \"", d->key);
                have_word = CF_TRUE;
            } else {
                fputc(' ', out);
            }
            fputs(*value, out);
        }
        if (have_word) {
            fputs("\" -- \"$cur\") ); return 0 ;;\n", out);
        }
    }
    if (have_case) {
        fputs("    esac\n", out);
    }
}

/* Guarantee: basic. Write Bash's completion function and register it. */
int gen_bash_file(FILE* out, const cf_defset* ds, const char* schema, const char* name,
                  const gen_lang* self) {
    char          fn[SHELL_NAME_MAX + 1];
    size_t        i;
    size_t        at = 0;
    const cf_def* d;
    const char*   sep = "";
    (void)schema;
    (void)self;

    for (i = 0; name[i] != '\0'; ++i) {
        fn[i] = name[i];
        if (fn[i] == '-' || fn[i] == '.') {
            fn[i] = '_';
        }
    }
    fn[i] = '\0';
    fprintf(out,
            "# bash completion for %s, written by configforge gen\n"
            "_%s_complete() {\n"
            "    local cur prev\n"
            "    cur=\"${COMP_WORDS[COMP_CWORD]}\"\n"
            "    prev=\"${COMP_WORDS[COMP_CWORD-1]}\"\n",
            name, fn);
    bash_cases(out, ds);
    fputs("    COMPREPLY=( $(compgen -W \"", out);
    while ((d = shell_next(ds, &at)) != NULL) {
        fprintf(out, "%s--%s", sep, d->key);
        sep = " ";
    }
    fprintf(out, "\" -- \"$cur\") )\n}\ncomplete -F _%s_complete %s\n", fn, name);
    return 0;
}

/* Guarantee: basic. Write a byte inside a single-quoted Zsh spec. */
static void zsh_char(FILE* out, char c) {
    if (c == '\'') {
        fputs("'\\''", out);
    } else {
        fputc((unsigned char)c, out);
    }
}

/* Guarantee: basic. Quote a spelling for Zsh's expansion of the action. */
static void zsh_word(FILE* out, const char* s) {
    if (*s == '\0') {
        fputs("'\\'''\\''", out);
    }
    for (; *s != '\0'; ++s) {
        const unsigned char c = (unsigned char)*s;
        if (c == '\n' || c == '\r') {
            fputs(c == '\n' ? "$'\\''\\n'\\''" : "$'\\''\\r'\\''", out);
        } else {
            if (c < 0x80 && !cf_is_alnum(c) && strchr("._-+@%/", c) == NULL) {
                fputc('\\', out);
            }
            zsh_char(out, *s);
        }
    }
}

/* Guarantee: basic. Write Zsh's ordered _arguments specs. */
int gen_zsh_file(FILE* out, const cf_defset* ds, const char* schema, const char* name,
                 const gen_lang* self) {
    size_t        at = 0;
    const cf_def* d;
    (void)schema;
    (void)self;

    fprintf(out, "#compdef %s\n_arguments", name);
    while ((d = shell_next(ds, &at)) != NULL) {
        const char*        s;
        const char* const* value = shell_allowed(d);
        fprintf(out, " \\\n    '--%s%s[", d->key, d->type == CF_TYPE_BOOL ? "" : "=");
        for (s = shell_description(d); *s != '\0' && *s != '\n'; ++s) {
            if (strchr("[]:\\", *s) != NULL) {
                fputc('\\', out);
            }
            if (*s == '%') {
                fputc('%', out);
            }
            zsh_char(out, *s);
        }
        fputc(']', out);
        if (d->type != CF_TYPE_BOOL) {
            fputs(":VALUE:", out);
        }
        if (value != NULL) {
            const char* sep = "";
            fputc('(', out);
            for (; *value != NULL; ++value) {
                fputs(sep, out);
                zsh_word(out, *value);
                sep = " ";
            }
            fputc(')', out);
        }
        fputc('\'', out);
    }
    fputc('\n', out);
    return 0;
}

/* Guarantee: basic. Write a byte inside Fish's outer single-quoted string. */
static void fish_char(FILE* out, char c) {
    if (c == '\'' || c == '\\') {
        fputc('\\', out);
    }
    fputc((unsigned char)c, out);
}

/* Guarantee: basic. Protect each spelling for expansion by complete -a. */
static void fish_word(FILE* out, const char* s) {
    if (shell_plain_word(s)) {
        fputs(s, out);
        return;
    }
    fputc('"', out);
    for (; *s != '\0'; ++s) {
        if (*s == '\r' || *s == '\n') {
            fputc('"', out);
            fish_char(out, '\\');
            fputc(*s == '\n' ? 'n' : 'r', out);
            fputc('"', out);
        } else {
            if (strchr("\\\"$", *s) != NULL) {
                fish_char(out, '\\');
            }
            fish_char(out, *s);
        }
    }
    fputc('"', out);
}

/* Guarantee: basic. Write one Fish completion command per flag. */
int gen_fish_file(FILE* out, const cf_defset* ds, const char* schema, const char* name,
                  const gen_lang* self) {
    size_t        at = 0;
    const cf_def* d;
    (void)schema;
    (void)self;

    while ((d = shell_next(ds, &at)) != NULL) {
        const char*        s;
        const char* const* value = shell_allowed(d);
        fprintf(out, "complete -c %s -l %s -d '", name, d->key);
        for (s = shell_description(d); *s != '\0' && *s != '\n'; ++s) {
            fish_char(out, *s);
        }
        fputc('\'', out);
        if (value != NULL) {
            const char* sep = "";
            fputs(" -x -a '", out);
            for (; *value != NULL; ++value) {
                fputs(sep, out);
                fish_word(out, *value);
                sep = " ";
            }
            fputc('\'', out);
        } else if (d->type != CF_TYPE_BOOL) {
            fputs(" -r", out);
        }
        fputc('\n', out);
    }
    return 0;
}

/* Guarantee: basic. Double ASCII and UTF-8 single-quote characters. */
static void powershell_description(FILE* out, const char* s) {
    while (*s != '\0' && *s != '\n') {
        if (*s == '\'') {
            fputc('\'', out);
        } else if ((unsigned char)s[0] == 0xe2 && (unsigned char)s[1] == 0x80 &&
                   (unsigned char)s[2] >= 0x98 && (unsigned char)s[2] <= 0x9b) {
            (void)fwrite(s, 1, 3, out);
            (void)fwrite(s, 1, 3, out);
            s += 3;
            continue;
        }
        fputc((unsigned char)*s, out);
        ++s;
    }
}

/* Guarantee: basic. Write the native PowerShell option completer. */
int gen_powershell_file(FILE* out, const cf_defset* ds, const char* schema,
                        const char* name, const gen_lang* self) {
    size_t        at = 0;
    const cf_def* d;
    (void)schema;
    (void)self;

    fprintf(out,
            "Register-ArgumentCompleter -Native -CommandName '%s' -ScriptBlock {\n"
            "    param($wordToComplete, $commandAst, $cursorPosition)\n"
            "    $options = @(\n",
            name);
    while ((d = shell_next(ds, &at)) != NULL) {
        fprintf(out, "        ,@('--%s', '", d->key);
        powershell_description(out, shell_description(d));
        fputs("')\n", out);
    }
    fputs("    )\n"
          "    $options | Where-Object { $_[0] -like \"$wordToComplete*\" } | "
          "ForEach-Object {\n"
          "        [System.Management.Automation.CompletionResult]::new("
          "$_[0], $_[0], 'ParameterName', $_[1])\n"
          "    }\n}\n",
          out);
    return 0;
}
