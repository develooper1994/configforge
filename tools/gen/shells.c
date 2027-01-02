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

/* Guarantee: nothrow. The name as a function of a shell may have it. */
static void shell_function(const char* name, char* fn) {
    size_t i;

    for (i = 0; name[i] != '\0'; ++i) {
        fn[i] = name[i];
        if (name[i] == '-' || name[i] == '.') {
            fn[i] = '_';
        }
    }
    fn[i] = '\0';
}

/* Guarantee: nothrow. Find the next flag in definition order. */
static const cf_def* shell_next(const cf_contract* ct, size_t* at) {
    while (*at < cf_contract_count(ct)) {
        const cf_def* d = cf_contract_at(ct, *at);
        ++*at;
        /* A member of a list's or a map's tables has a number or a name of the
           user's in it, which no word is. */
        if ((d->flags & (CF_DEPRECATED | CF_HIDDEN)) == 0 &&
            strpbrk(d->key, "*<") == NULL) {
            return d;
        }
    }
    return NULL;
}

/* Guarantee: nothrow. Check for a word that needs no quoting or expansion. */
static cf_bool shell_plain_word(const char* s) {
    return *s != '\0' &&
           s[strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
                       "0123456789._-+:@%/=")] == '\0';
}

/* ---- a program with commands (D-296) ----

   Its script asks which commands the words before the cursor name, "" or "serve." or
   "remote.add.", and offers what has a meaning there, as it is typed there. */

/* Guarantee: nothrow. The next scope after `scope` in the order of the definitions, ""
   being the first; CF_FALSE when there is none. `at` and `i` keep the place. */
static cf_bool shell_scope(const cf_contract* ct, cf_contract_fact* at, size_t* i,
                           char* scope, size_t cap) {
    while ((at->at != NULL || cf_contract_next(ct, CF_CONTRACT_COMMAND, at)) &&
           at->key != NULL) {
        const cf_def* d   = cf_contract_find(ct, at->key, strlen(at->key));
        const char*   dot = strrchr(at->key, '.');
        const size_t  up  = (dot != NULL) ? (size_t)(dot - at->key) + 1u : 0u;

        if (d != NULL && d->allowed[*i] != NULL) {
            const size_t n = strlen(d->allowed[*i]);

            if (up + n + 2 <= cap && shell_plain_word(d->allowed[*i])) {
                memcpy(scope, d->key, up);
                memcpy(scope + up, d->allowed[*i], n);
                memcpy(scope + up + n, ".", 2);
                ++*i;
                return CF_TRUE;
            }
            ++*i;
        } else {
            *i = 0;
            if (!cf_contract_next(ct, CF_CONTRACT_COMMAND, at)) {
                return CF_FALSE;
            }
        }
    }
    return CF_FALSE;
}

/* Guarantee: nothrow. The next flag that has a meaning in the scope. */
static const cf_def* shell_next_in(const cf_contract* ct, const char* scope,
                                   size_t* at) {
    const cf_def* d = shell_next(ct, at);

    while (d != NULL && (cf_contract_typed(ct, scope, d->key) == NULL ||
                         (d->flags & CF_COMMAND) != 0)) {
        d = shell_next(ct, at);
    }
    return d;
}

/* Guarantee: basic. The commands that may follow in the scope, each a plain word. */
static void shell_commands(FILE* out, const cf_contract* ct, const char* scope,
                           const char* before) {
    const cf_def* d = cf_contract_command(ct, scope);
    size_t        i;

    for (i = 0; d != NULL && d->allowed[i] != NULL; ++i) {
        if (shell_plain_word(d->allowed[i])) {
            fprintf(out, "%s%s", before, d->allowed[i]);
            before = " ";
        }
    }
}

/* Guarantee: nothrow. What the command `word` of the scope is for, or NULL. */
static const char* shell_told(const cf_contract* ct, const char* scope,
                              const char* word) {
    char         name[CF_KEY_MAX];
    const size_t n = cf_fmt(name, sizeof name, "%s%s", scope, word);
    const char*  t = n < sizeof name ? cf_contract_told(ct, name, n) : NULL;

    return t != NULL && t[0] != '\n' ? t : NULL;
}

/* Guarantee: nothrow. Whether a command that may follow in the scope has a text. */
static cf_bool shell_any_told(const cf_contract* ct, const char* scope) {
    const cf_def* d = cf_contract_command(ct, scope);
    char          name[CF_KEY_MAX];
    size_t        i;

    for (i = 0; d != NULL && d->allowed[i] != NULL; ++i) {
        const size_t n = cf_fmt(name, sizeof name, "%s%s", scope, d->allowed[i]);

        if (n < sizeof name && cf_contract_told(ct, name, n) != NULL) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* Guarantee: basic. Every scope but the first, with `sep` between. */
static void shell_scopes(FILE* out, const cf_contract* ct, const char* sep) {
    cf_contract_fact at      = CF_CONTRACT_FACT_INIT;
    size_t           i       = 0;
    const char*      between = "";
    char             scope[CF_KEY_MAX];

    while (shell_scope(ct, &at, &i, scope, sizeof scope)) {
        fprintf(out, "%s%.*s", between, (int)(strlen(scope) - 1), scope);
        between = sep;
    }
}

/* Guarantee: nothrow. Read the list of spellings of a text key. */
static const char* const* shell_allowed(const cf_def* d) {
    if (d->type == CF_TYPE_TEXT && d->allowed != NULL && d->allowed[0] != NULL) {
        return d->allowed;
    }
    return NULL;
}

/* Guarantee: nothrow. Whether an option stands without a value. */
static cf_bool shell_flag(const cf_def* d) {
    return d->type == CF_TYPE_BOOL || (d->flags & CF_COUNTED) != 0;
}

/* Guarantee: nothrow. Use the key when the description has no first line. */
static const char* shell_description(const cf_def* d) {
    if (d->description == NULL || d->description[0] == '\0' ||
        d->description[0] == '\n') {
        return d->key;
    }
    return d->description;
}

/* Guarantee: basic. Write a case only when at least one spelling can be used. */
static void bash_cases(FILE* out, const cf_contract* ct, const char* scope) {
    const cf_def* d;
    size_t        at        = 0;
    cf_bool       have_case = CF_FALSE;
    while ((d = shell_next_in(ct, scope, &at)) != NULL) {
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
                fprintf(out, "        --%s) COMPREPLY=( $(compgen -W \"",
                        cf_contract_typed(ct, scope, d->key));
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

/* Guarantee: basic. What Bash offers in one scope. */
static void bash_scope(FILE* out, const cf_contract* ct, const char* scope) {
    const cf_def* d;
    size_t        at  = 0;
    const char*   sep = "";

    bash_cases(out, ct, scope);
    fputs("    COMPREPLY=( $(compgen -W \"", out);
    while ((d = shell_next_in(ct, scope, &at)) != NULL) {
        fprintf(out, "%s--%s", sep, cf_contract_typed(ct, scope, d->key));
        sep = " ";
    }
    shell_commands(out, ct, scope, sep);
    fputs("\" -- \"$cur\") )\n", out);
}

/* Guarantee: basic. The scope first, and then what is offered in it. */
static void bash_scopes(FILE* out, const cf_contract* ct) {
    cf_contract_fact at = CF_CONTRACT_FACT_INIT;
    size_t           i  = 0;
    char             scope[CF_KEY_MAX];

    fputs("    local at=\"\" i\n"
          "    for ((i = 1; i < COMP_CWORD; ++i)); do\n"
          "        case \"$at${COMP_WORDS[i]}\" in\n            ",
          out);
    shell_scopes(out, ct, "|");
    fputs(") at=\"$at${COMP_WORDS[i]}.\" ;;\n        esac\n    done\n"
          "    case \"$at\" in\n",
          out);
    while (shell_scope(ct, &at, &i, scope, sizeof scope)) {
        fprintf(out, "    %s)\n", scope);
        bash_scope(out, ct, scope);
        fputs("    return 0 ;;\n", out);
    }
    fputs("    esac\n", out);
}

/* Guarantee: basic. Write Bash's completion function and register it. */
int gen_bash_file(FILE* out, const cf_contract* ct, const char* schema,
                  const char* name, const gen_lang* self) {
    char fn[SHELL_NAME_MAX + 1];
    (void)schema;
    (void)self;

    shell_function(name, fn);
    fprintf(out,
            "# bash completion for %s, written by configforge gen\n"
            "_%s_complete() {\n"
            "    local cur prev\n"
            "    cur=\"${COMP_WORDS[COMP_CWORD]}\"\n"
            "    prev=\"${COMP_WORDS[COMP_CWORD-1]}\"\n",
            name, fn);
    if (gen_has(ct, CF_CONTRACT_COMMAND)) {
        bash_scopes(out, ct);
    }
    bash_scope(out, ct, "");
    fprintf(out, "}\ncomplete -F _%s_complete %s\n", fn, name);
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

/* Guarantee: basic. Quote s[0, n) for Zsh's expansion of the action. */
static void zsh_line(FILE* out, const char* s, size_t n) {
    for (; n != 0; --n) {
        const unsigned char c = (unsigned char)*s;
        if (c == '\n' || c == '\r') {
            fputs(c == '\n' ? "$'\\''\\n'\\''" : "$'\\''\\r'\\''", out);
        } else {
            if (c < 0x80 && !cf_is_alnum(c) && strchr("._-+@%/", c) == NULL) {
                fputc('\\', out);
            }
            zsh_char(out, *s);
        }
        ++s;
    }
}

/* Guarantee: basic. The same of a spelling, which may be empty. */
static void zsh_word(FILE* out, const char* s) {
    if (*s == '\0') {
        fputs("'\\'''\\''", out);
    }
    zsh_line(out, s, strlen(s));
}

/* Guarantee: basic. The commands of a scope, and behind each what it is for. */
static void zsh_commands(FILE* out, const cf_contract* ct, const char* scope) {
    const cf_def* d   = cf_contract_command(ct, scope);
    const char*   sep = "";
    size_t        i;

    fputs(" \\\n    '1:command:((", out);
    for (i = 0; d->allowed[i] != NULL; ++i) {
        const char* told = shell_told(ct, scope, d->allowed[i]);

        if (shell_plain_word(d->allowed[i])) {
            fputs(sep, out);
            zsh_word(out, d->allowed[i]);
            if (told != NULL) {
                fputs("\\:", out);
                zsh_line(out, told, strcspn(told, "\n"));
            }
            sep = " ";
        }
    }
    fputs("))'", out);
}

/* Guarantee: basic. Write Zsh's ordered _arguments specs of one scope. */
static void zsh_scope(FILE* out, const cf_contract* ct, const char* scope) {
    size_t        at = 0;
    const cf_def* d;

    fputs("_arguments", out);
    while ((d = shell_next_in(ct, scope, &at)) != NULL) {
        const char*        s;
        const char* const* value = shell_allowed(d);
        fprintf(out, " \\\n    '--%s%s[", cf_contract_typed(ct, scope, d->key),
                shell_flag(d) ? "" : "=");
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
        if (!shell_flag(d)) {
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
    if (shell_any_told(ct, scope)) {
        zsh_commands(out, ct, scope);
    } else if (cf_contract_command(ct, scope) != NULL) {
        fputs(" \\\n    '1:command:(", out);
        shell_commands(out, ct, scope, "");
        fputs(")'", out);
    } else if (gen_has(ct, CF_CONTRACT_COMMAND)) {
        fputs(" \\\n    '*:file:_files'", out);
    } else {
        /* options only */
    }
    fputc('\n', out);
}

/* Guarantee: basic. Write Zsh's completion; with commands, their words are taken off
   the line before _arguments reads the rest. */
int gen_zsh_file(FILE* out, const cf_contract* ct, const char* schema, const char* name,
                 const gen_lang* self) {
    cf_contract_fact at = CF_CONTRACT_FACT_INIT;
    size_t           i  = 0;
    (void)schema;
    (void)self;

    fprintf(out, "#compdef %s\n", name);
    if (gen_has(ct, CF_CONTRACT_COMMAND)) {
        char scope[CF_KEY_MAX];

        fputs("local at=\"\" i\n"
              "for ((i = 2; i < CURRENT; ++i)); do\n"
              "    case \"$at${words[i]}\" in\n        (",
              out);
        shell_scopes(out, ct, "|");
        fputs(") at=\"$at${words[i]}.\"; words[i]=(); ((--CURRENT)); ((--i)) ;;\n"
              "    esac\ndone\ncase \"$at\" in\n",
              out);
        while (shell_scope(ct, &at, &i, scope, sizeof scope)) {
            fprintf(out, "(%s) ", scope);
            zsh_scope(out, ct, scope);
            fputs("    return ;;\n", out);
        }
        fputs("esac\n", out);
    }
    zsh_scope(out, ct, "");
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

/* Guarantee: basic. A line for each command of a scope, with what it is for. */
static void fish_commands(FILE* out, const cf_contract* ct, const char* name,
                          const char* fn, const char* scope) {
    const cf_def* d = cf_contract_command(ct, scope);
    size_t        i;

    for (i = 0; d->allowed[i] != NULL; ++i) {
        const char* told = shell_told(ct, scope, d->allowed[i]);

        if (shell_plain_word(d->allowed[i])) {
            fprintf(out, "complete -c %s -n '__%s_at \"%s\"' -f -a '%s'", name, fn,
                    scope, d->allowed[i]);
            if (told != NULL) {
                fputs(" -d '", out);
                for (; *told != '\0' && *told != '\n'; ++told) {
                    fish_char(out, *told);
                }
                fputc('\'', out);
            }
            fputc('\n', out);
        }
    }
}

/* Guarantee: basic. Write one Fish completion command per flag of a scope; `fn` is the
   function that knows the scope, or NULL. */
static void fish_scope(FILE* out, const cf_contract* ct, const char* name,
                       const char* fn, const char* scope) {
    size_t        at = 0;
    const cf_def* d;

    if (shell_any_told(ct, scope)) {
        fish_commands(out, ct, name, fn, scope);
    } else if (cf_contract_command(ct, scope) != NULL) {
        fprintf(out, "complete -c %s -n '__%s_at \"%s\"' -f -a '", name, fn, scope);
        shell_commands(out, ct, scope, "");
        fputs("'\n", out);
    }
    while ((d = shell_next_in(ct, scope, &at)) != NULL) {
        const char*        s;
        const char* const* value = shell_allowed(d);
        fprintf(out, "complete -c %s ", name);
        if (fn != NULL) {
            fprintf(out, "-n '__%s_at \"%s\"' ", fn, scope);
        }
        fprintf(out, "-l %s -d '", cf_contract_typed(ct, scope, d->key));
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
        } else if (!shell_flag(d)) {
            fputs(" -r", out);
        }
        fputc('\n', out);
    }
}

/* Guarantee: basic. Write Fish's completion. */
int gen_fish_file(FILE* out, const cf_contract* ct, const char* schema,
                  const char* name, const gen_lang* self) {
    cf_contract_fact at = CF_CONTRACT_FACT_INIT;
    size_t           i  = 0;
    char             fn[SHELL_NAME_MAX + 1];
    (void)schema;
    (void)self;

    if (gen_has(ct, CF_CONTRACT_COMMAND)) {
        char scope[CF_KEY_MAX];

        shell_function(name, fn);
        fprintf(out,
                "function __%s_at\n"
                "    set -l at ''\n"
                "    for word in (commandline -opc)[2..-1]\n"
                "        if contains -- \"$at$word\" ",
                fn);
        shell_scopes(out, ct, " ");
        fputs("\n            set at \"$at$word.\"\n        end\n    end\n"
              "    test \"$at\" = \"$argv[1]\"\nend\n",
              out);
        while (shell_scope(ct, &at, &i, scope, sizeof scope)) {
            fish_scope(out, ct, name, fn, scope);
        }
    }
    fish_scope(out, ct, name, (gen_has(ct, CF_CONTRACT_COMMAND)) ? fn : NULL, "");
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

/* Guarantee: basic. The commands themselves; an option of one has its whole name,
   --serve.port, which it has everywhere. */
static void powershell_commands(FILE* out, const cf_contract* ct) {
    cf_contract_fact at = CF_CONTRACT_FACT_INIT;
    size_t           i  = 0;
    char             scope[CF_KEY_MAX];

    while (shell_scope(ct, &at, &i, scope, sizeof scope) && at.key != NULL) {
        const char* key  = at.key;
        const char* dot  = strrchr(key, '.');
        const char* word = scope + ((dot != NULL) ? (size_t)(dot - key) + 1u : 0u);
        const char* t    = cf_contract_told(ct, scope, strlen(scope) - 1u);

        fprintf(out, "        ,@('%.*s', '", (int)strcspn(word, "."), word);
        powershell_description(out, t != NULL && t[0] != '\n' ? t : key);
        fputs("')\n", out);
    }
}

/* Guarantee: basic. Write the native PowerShell option completer. */
int gen_powershell_file(FILE* out, const cf_contract* ct, const char* schema,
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
    while ((d = shell_next(ct, &at)) != NULL) {
        fprintf(out, "        ,@('--%s', '", d->key);
        powershell_description(out, shell_description(d));
        fputs("')\n", out);
    }
    powershell_commands(out, ct);
    fputs("    )\n"
          "    $options | Where-Object { $_[0] -like \"$wordToComplete*\" } | "
          "ForEach-Object {\n"
          "        [System.Management.Automation.CompletionResult]::new("
          "$_[0], $_[0], 'ParameterName', $_[1])\n"
          "    }\n}\n",
          out);
    return 0;
}
