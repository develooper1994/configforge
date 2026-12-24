/*
 * alias.c - `configforge alias set|list|remove`, and a name of the user's that
 * stands for a command of ours and its first arguments (C-45, D-261). C89.
 *
 * The file is the user's alone: never one of the directory the
 * program runs in, nor of a document it reads. A name is a line, and each argument
 * a line after it that a tab begins, with \\, \n and \r for a backslash and the ends
 * of a line; a line of '#' is a comment. No shell reads any of it.
 */

#include "../control.h"
#include "front.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The most a file of names may hold. */
#define ALIAS_FILE_MAX 1048576UL

static const char al_unread[] = "configforge: the file of aliases cannot be read\n";

static int al_memory(void) {
    fputs("configforge: out of memory\n", stderr);
    return 2;
}

/* The end of the line at `p`: its '\n', or `end`. */
static char* al_line_end(char* p, const char* end) {
    char* nl = (char*)memchr(p, '\n', (size_t)(end - p));

    return (nl != NULL) ? nl : p + (end - p);
}

/* ------------------------------------------------------------------ *
 * The file
 * ------------------------------------------------------------------ */

/* The whole file, with a NUL after it, malloc'd, and its size; "" when it is not
   there, and NULL when it cannot be read, with the reason on stderr. */
static char* al_read(size_t* n) {
    int    none = 0;
    FILE*  f    = front_alias_open(&none);
    size_t cap  = 4096u;
    char*  text = NULL;

    *n = 0;
    if (f == NULL && !none) {
        /* Not an empty one: a change would write over what is in it. */
        fputs(al_unread, stderr);
        return NULL;
    }
    text = (char*)malloc(cap + 1u);
    if (text == NULL) {
        if (f != NULL) {
            (void)fclose(f);
        }
        (void)al_memory();
        return NULL;
    }
    while (f != NULL) {
        const size_t got = fread(text + *n, 1u, cap - *n, f);

        *n += got;
        if (got == 0u) {
            break;
        }
        if (*n == cap) {
            char* more =
                (cap < ALIAS_FILE_MAX) ? (char*)realloc(text, cap * 2u + 1u) : NULL;
            if (more == NULL) {
                fputs("configforge: the file of aliases is too large\n", stderr);
                (void)fclose(f);
                free(text);
                return NULL;
            }
            text = more;
            cap *= 2u;
        }
    }
    if (f != NULL) {
        const int bad = ferror(f);

        (void)fclose(f);
        if (bad != 0 || memchr(text, '\0', *n) != NULL) {
            fputs(al_unread, stderr);
            free(text);
            return NULL;
        }
    }
    text[*n] = '\0';
    return text;
}

/* An alias in the text of the file: from its name to the line after its last
   argument. */
typedef struct al_entry {
    char*  from;
    char*  to;
    size_t name; /* its length */
    int    args;
} al_entry;

/* The next entry at or after *p, and *p past it: 1, 0 when there is none, -1 for a
   line that is no part of one, with the reason on stderr. */
static int al_next(const char* text, char** p, const char* end, al_entry* e) {
    char* at = *p;

    while (at < end && (*at == '#' || *at == '\n' || *at == '\r')) {
        at = al_line_end(at, end);
        at += (at < end) ? 1 : 0;
    }
    if (at == end) {
        *p = at;
        return 0;
    }
    e->from = at;
    e->to   = al_line_end(at, end);
    e->name = (size_t)(e->to - at);
    if (e->name != 0u && at[e->name - 1u] == '\r') { /* an editor's line end */
        --e->name;
    }
    e->args = 0;
    e->to += (e->to < end) ? 1 : 0;
    while (e->to < end && *e->to == '\t') {
        e->to = al_line_end(e->to, end);
        e->to += (e->to < end) ? 1 : 0;
        ++e->args;
    }
    *p = e->to;
    if (e->args == 0 || !front_is_name(at, e->name)) {
        unsigned long line = 1;
        const char*   c;

        for (c = text; c < at; ++c) {
            line += (*c == '\n') ? 1u : 0u;
        }
        fprintf(stderr,
                "configforge: line %lu of the aliases is no name with its "
                "arguments after it\n",
                line);
        return -1;
    }
    return 1;
}

static int al_find(char* text, size_t n, const char* name, al_entry* e) {
    const size_t len = strlen(name);
    char*        p   = text;
    int          got;

    do {
        got = al_next(text, &p, text + n, e);
    } while (got == 1 && !(e->name == len && memcmp(e->from, name, len) == 0));
    return got;
}

/* The arguments of `e`, unescaped where they stand, which is in the file's text;
   the table is malloc'd, NULL when there is no memory. */
static char** al_args(const al_entry* e) {
    char** args = (char**)malloc(((size_t)e->args + 1u) * sizeof *args);
    char*  p    = al_line_end(e->from, e->to) + 1;
    int    i;

    if (args == NULL) {
        return NULL;
    }
    for (i = 0; i < e->args; ++i) {
        char* end  = al_line_end(p, e->to);
        char* next = end + ((end < e->to) ? 1 : 0);
        char* out  = p;

        args[i] = p;
        if (end[-1] == '\r') {
            --end;
        }
        for (++p; p < end; ++p) { /* past the tab */
            char c = *p;

            if (c == '\\' && p + 1 < end) {
                ++p;
                c = *p;
                if (c == 'n') {
                    c = '\n';
                } else if (c == 'r') {
                    c = '\r';
                } else {
                    /* itself */
                }
            }
            *out++ = c;
        }
        *out = '\0';
        p    = next;
    }
    args[i] = NULL;
    return args;
}

/* ------------------------------------------------------------------ *
 * An alias used
 * ------------------------------------------------------------------ */

/* The options of our programs that may be given more than once. */
static int al_repeats(const char* s) {
    static const char* const names[] = {"--part",     "--to",       "--set",
                                        "--set-text", "--set-json", "--remove",
                                        "--move",     "--file"};
    size_t                   i;

    for (i = 0; i < sizeof names / sizeof names[0]; ++i) {
        if (strcmp(s, names[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

/* The first option of `argv` that `saved` has too and that is given once, or NULL. */
static const char* al_twice(char** saved, int argc, char** argv) {
    int i;

    for (i = 2; i < argc && strcmp(argv[i], "--") != 0; ++i) {
        char** s;

        if (strncmp(argv[i], "--", 2) != 0 || al_repeats(argv[i])) {
            continue;
        }
        for (s = saved; *s != NULL && strcmp(*s, "--") != 0; ++s) {
            if (strcmp(*s, argv[i]) == 0) {
                return argv[i];
            }
        }
    }
    return NULL;
}

int front_alias_run(int argc, char** argv, int* rc) {
    size_t   n;
    char*    text = al_read(&n);
    char**   args = NULL;
    al_entry e;
    int      got;

    *rc = 2;
    if (text == NULL) {
        return 1;
    }
    got = al_find(text, n, argv[1], &e);
    if (got == 1) {
        args = al_args(&e);
    }
    if (got == 0) {
        /* no alias: the caller says what it is not */
    } else if (args == NULL) {
        if (got == 1) {
            (void)al_memory();
        }
    } else if (!front_is_ours(args[0])) {
        fprintf(stderr,
                "configforge: the alias '%s' is of '%s', which is no command of "
                "ConfigForge\n",
                argv[1], args[0]);
    } else {
        const char* const twice = al_twice(args, argc, argv);

        if (twice != NULL) {
            fprintf(stderr, "configforge: the alias '%s' gives %s itself\n", argv[1],
                    twice);
        } else {
            *rc = front_start(args, e.args, argc, argv);
        }
    }
    free((void*)args);
    free(text);
    return (got == 0) ? 0 : 1;
}

/* ------------------------------------------------------------------ *
 * The command
 * ------------------------------------------------------------------ */

static int al_usage(void) {
    fputs("configforge: alias set <name> -- <command> [<argument>...]\n"
          "             alias list\n"
          "             alias remove <name>\n",
          stderr);
    return 2;
}

/* One argument for the eye: in quotes unless it is plain, with no byte a terminal
   obeys. */
static void al_show(const char* s) {
    static const char plain[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                "0123456789-_./=:,+@%~";
    const int         bare    = (s[0] != '\0' && s[strspn(s, plain)] == '\0') ? 1 : 0;
    const size_t      n       = strlen(s);
    size_t            i;

    if (bare) {
        printf(" %s", s);
        return;
    }
    fputs(" \"", stdout);
    for (i = 0; i < n; ++i) {
        const unsigned char c = (unsigned char)s[i];

        if (c == '"' || c == '\\') {
            printf("\\%c", (int)c);
        } else if (tool_is_control(s, i, n)) {
            printf("\\x%02x", (unsigned)c);
        } else {
            putchar((int)c);
        }
    }
    putchar('"');
}

static int al_list(void) {
    size_t   n;
    char*    text = al_read(&n);
    char*    p    = text;
    al_entry e;
    int      got = 1;

    if (text == NULL) {
        return 2;
    }
    while ((got = al_next(text, &p, text + n, &e)) == 1) {
        char** args = al_args(&e);
        int    i;

        if (args == NULL) {
            free(text);
            return al_memory();
        }
        printf("%.*s =", (int)e.name, e.from);
        for (i = 0; i < e.args; ++i) {
            al_show(args[i]);
        }
        putchar('\n');
        free((void*)args);
    }
    free(text);
    return (got == 0) ? 0 : 2;
}

/* `s` with its escapes into `out` (NULL: measured), a tab before it and the end of
   its line after. */
static size_t al_put(char* out, const char* s) {
    size_t n = 0;

#define AL_BYTE(c)                                                                     \
    do {                                                                               \
        if (out != NULL) {                                                             \
            out[n] = (c);                                                              \
        }                                                                              \
        ++n;                                                                           \
    } while (0)
    AL_BYTE('\t');
    for (; *s != '\0'; ++s) {
        if (*s == '\\' || *s == '\n' || *s == '\r') {
            AL_BYTE('\\');
            AL_BYTE((*s == '\n') ? 'n' : ((*s == '\r') ? 'r' : '\\'));
        } else {
            AL_BYTE(*s);
        }
    }
    AL_BYTE('\n');
#undef AL_BYTE
    return n;
}

/* The file with `name` and its `argc` arguments in the place of the entry of that
   name, or at the end; with `argc` 0 without it. Every other byte stays. */
static int al_change(const char* name, int argc, char** argv) {
    size_t       n;
    char*        text = al_read(&n);
    const size_t len  = strlen(name);
    size_t       need;
    size_t       at;
    char*        out;
    al_entry     e;
    int          got;
    int          i;
    int          rc = 2;

    if (text == NULL) {
        return 2;
    }
    got = al_find(text, n, name, &e);
    if (got < 0 || (got == 0 && argc == 0)) {
        if (got == 0) {
            fprintf(stderr, "configforge: no alias is called '%s'\n", name);
        }
        free(text);
        return 2;
    }
    if (got == 0) {
        e.from = text + n;
        e.to   = e.from;
    }
    need = n + len + 3u;
    for (i = 0; i < argc; ++i) {
        need += al_put(NULL, argv[i]);
    }
    out = (char*)malloc(need);
    if (out == NULL) {
        free(text);
        return al_memory();
    }
    at = (size_t)(e.from - text);
    memcpy(out, text, at);
    out[at] = '\0';
    if (argc != 0) {
        /* `need` has room for it: said for an analyzer that does not add up. */
        if (at != 0u && at < need && out[at - 1u] != '\n') {
            out[at++] = '\n';
        }
        memcpy(out + at, name, len);
        at += len;
        out[at++] = '\n';
        for (i = 0; i < argc; ++i) {
            at += al_put(out + at, argv[i]);
        }
    }
    memcpy(out + at, e.to, n - (size_t)(e.to - text));
    at += n - (size_t)(e.to - text);
    if (at > ALIAS_FILE_MAX) {
        fputs("configforge: the file of aliases would be too large\n", stderr);
    } else {
        rc = front_alias_write(out, at) ? 0 : 2;
    }
    free(out);
    free(text);
    return rc;
}

static int al_set(int argc, char** argv) {
    char program[FRONT_PROGRAM_MAX];

    if (argc < 3 || strcmp(argv[1], "--") != 0) {
        return al_usage();
    }
    if (!front_is_name(argv[0], strlen(argv[0]))) {
        fprintf(stderr, "configforge: '%s' is not a command name\n", argv[0]);
        return 2;
    }
    front_program(program, argv[0]);
    if (front_is_ours(argv[0]) || strcmp(argv[0], "alias") == 0 ||
        strcmp(argv[0], "help") == 0 || front_has(program)) {
        fprintf(stderr, "configforge: '%s' is a command already\n", argv[0]);
        return 2;
    }
    if (!front_is_ours(argv[2])) {
        fprintf(stderr,
                "configforge: '%s' is no command of ConfigForge, and an alias is of "
                "one\n",
                argv[2]);
        return 2;
    }
    return al_change(argv[0], argc - 2, argv + 2);
}

int front_alias(int argc, char** argv) {
    if (argc >= 1 && strcmp(argv[0], "set") == 0) {
        return al_set(argc - 1, argv + 1);
    }
    if (argc == 1 && strcmp(argv[0], "list") == 0) {
        return al_list();
    }
    if (argc == 2 && strcmp(argv[0], "remove") == 0) {
        return al_change(argv[1], 0, NULL);
    }
    return al_usage();
}
