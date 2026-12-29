/*
 * main.c - `configforge <command> ...`, the front door of the tools.
 *
 * Runs `configforge-<command>` with the rest of the arguments, found
 * beside this program first and then on the PATH, as git runs
 * `git-<command>`: the tools are one family, each beside the library it
 * serves, and one name to remember. It decides nothing about a command,
 * and a program a user writes as configforge-<name> is run like the
 * ones that ship (D-99). A name that no program has may be the user's own
 * for one of our commands with its first arguments (alias.c, D-261).
 *
 * Exit codes: the program's own when it ran; 2 when this program
 * refused the command line; 2 when the program is not there or could
 * not be started. A name is lower case letters, digits and hyphens,
 * so that no path and no option is ever run.
 */

#include "../args.h"
#include "../stdout_done.h"
#include "front.h"

#include "configforge/cf_platform.h"
#include "configforge/cf_version.h"

#include <stdio.h>
#include <string.h>

/* In several calls: C90 requires support for string literals only up to
   509 characters. */
static void help(FILE* to) {
    fputs("ConfigForge\n"
          "\n"
          "  configforge doctor <command> ...   reports: explain, dump, lint, diff,\n"
          "                                     history, blame, pull, import-*\n"
          "  configforge gen ...                the contract: check files, write code\n"
          "  configforge codec <command> ...    documents: formats, detect, check,\n"
          "                                     dump, convert, format\n",
          to);
    fputs("  configforge diff ...               compare two documents by value\n"
          "  configforge query ...              one SQL statement, SELECT or UPDATE,\n"
          "                                     over documents and SQLite tables\n"
          "  configforge jq ...                 apply a jq filter to a document\n"
          "\n",
          to);
    fputs("  Edit: files changed by their values, in every format\n"
          "  configforge combine ...            documents merged into one\n"
          "  configforge split ...              one taken apart into files\n"
          "  configforge patch ...              values set, removed and moved\n"
          "  configforge select ...             the values that are named, no other\n"
          "  configforge redact ...             a copy without what is secret\n"
          "  configforge convert ...            one written in another format\n"
          "\n",
          to);
    fputs("  configforge alias ...              names of your own for these commands\n"
          "  configforge help\n"
          "  configforge --version\n"
          "\n",
          to);
    fputs("`configforge <name> ...` runs configforge-<name>, found beside this\n"
          "program or on the PATH, and exits with its exit code.\n",
          to);
}

int front_is_name(const char* s, size_t n) {
    size_t i;
    if (n == 0 || n > FRONT_NAME_MAX || s[0] == '-') {
        return 0;
    }
    for (i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) {
            return 0;
        }
    }
    return 1;
}

/* The commands of configforge-codec that change files, which have no "codec"
   to type before them (D-257). */
static int is_edit(const char* s) {
    return (strcmp(s, "combine") == 0 || strcmp(s, "split") == 0 ||
            strcmp(s, "patch") == 0 || strcmp(s, "select") == 0 ||
            strcmp(s, "redact") == 0 || strcmp(s, "convert") == 0)
               ? 1
               : 0;
}

int front_is_ours(const char* s) {
    return (is_edit(s) || strcmp(s, "doctor") == 0 || strcmp(s, "gen") == 0 ||
            strcmp(s, "codec") == 0 || strcmp(s, "diff") == 0 ||
            strcmp(s, "query") == 0 || strcmp(s, "jq") == 0)
               ? 1
               : 0;
}

void front_program(char program[FRONT_PROGRAM_MAX], const char* name) {
    size_t n;

    /* The name is at most FRONT_NAME_MAX bytes, so this fits. */
    name = is_edit(name) ? "codec" : name;
    n    = strlen(name);
    memcpy(program, "configforge-", 12);
    memcpy(program + 12, name, n);
    n += 12;
#if CF_PLATFORM_WIN32
    memcpy(program + n, ".exe", 4);
    n += 4;
#endif
    program[n] = '\0';
}

int front_start(char** saved, int n, int argc, char** argv) {
    char program[FRONT_PROGRAM_MAX];
    int  own = is_edit(saved[0]) ? 0 : 1; /* the name is the program's */

#ifndef CF_TOOL_WITH_JQ
    if (strcmp(saved[0], "jq") == 0) {
        fputs("configforge: jq support is disabled (build with CF_WITH_JQ=ON)\n",
              stderr);
        return 2;
    }
#endif
    front_program(program, saved[0]);
    return front_run(program, saved + own, n - own, 2, argc, argv);
}

int tool_main(int argc, char** argv) {
    char program[FRONT_PROGRAM_MAX];
    int  rc;

    if (argc < 2) {
        help(stderr);
        return 2;
    }
    if (argc == 2 && (strcmp(argv[1], "help") == 0 || strcmp(argv[1], "--help") == 0 ||
                      strcmp(argv[1], "-h") == 0)) {
        help(stdout);
        return tool_stdout_done("configforge", 0);
    }
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        printf("ConfigForge %s\n", CF_VERSION_STRING);
        return tool_stdout_done("configforge", 0);
    }
    if (!front_is_name(argv[1], strlen(argv[1]))) {
        fprintf(stderr, "configforge: '%s' is not a command name\n", argv[1]);
        return 2;
    }
    front_self(argv[0]);
    if (strcmp(argv[1], "alias") == 0) {
        return tool_stdout_done("configforge", front_alias(argc - 2, argv + 2));
    }
    if (strcmp(argv[1], "jq") == 0) {
        return front_start(argv + 1, 1, argc, argv);
    }
    front_program(program, argv[1]);
    /* A program, ours or another's, is never hidden by an alias. */
    if (!front_is_ours(argv[1]) && !front_has(program) &&
        front_alias_run(argc, argv, &rc)) {
        return rc;
    }
    return front_run(program, NULL, 0, is_edit(argv[1]) ? 1 : 2, argc, argv);
}
