/*
 * gen.c - configforge-gen, the contract's program: a JSON Schema
 * contract written as C calls, and files held to it.
 *
 *     configforge gen --schema <schema> [--lang <lang>] [--name <name>] [--out <file>]
 *     configforge gen check --schema <schema> <file>...
 *     configforge gen build --schema <schema> --source <file>=<rank>... --target <t>
 *     configforge gen schema --from <file> [--as <format>] [--title <t>] [--out <file>]
 *     configforge gen hover --schema <schema> --report <report> [--out <file>]
 *     configforge gen --version
 *
 * The work is contract.c's; this file reads the first argument.
 */

#include "../args.h"
#include "../stdout_done.h"
#include "gen.h"

#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

static int usage(void) {
    fputs("ConfigForge gen: the contract, and code from it\n\n", stderr);
    fputs("  configforge gen --schema <schema> [--lang <lang>] [--name "
          "<name>] "
          "[--out <file>] [--env-prefix <prefix> (man only)]\n",
          stderr);
    fputs("                                 the contract as code, C by default\n",
          stderr);
    fputs("  configforge gen check --schema <schema> <file>...\n", stderr);
    fputs("                                 files against the contract\n", stderr);
    fputs("  configforge gen build --schema <schema> --source <file>=<rank> ... "
          "--target <target> [--out <file>]\n",
          stderr);
    fputs("                                 the files made one image, report or file\n",
          stderr);
    fputs("  configforge gen schema --from <file> [--as <format>] [--title <t>] "
          "[--out <file>]\n",
          stderr);
    fputs("                                 a draft contract from a sample file\n",
          stderr);
    fputs("  configforge gen hover --schema <schema> --report <report> "
          "[--out <file>]\n",
          stderr);
    fputs("                                 the schema with a report's origins in "
          "its hover text\n",
          stderr);
    fputs("  configforge gen --version\n\n", stderr);
    fputs(
        "Exit codes: 0 done, and for check and build the files hold to the contract;\n",
        stderr);
    fputs("1 a file does not; 2 unusable input.\n", stderr);
    return 2;
}

static int gen_command(int argc, char** argv) {
    if (argc >= 2 && strcmp(argv[1], "check") == 0) {
        return gen_check(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "build") == 0) {
        return gen_build(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "schema") == 0) {
        return gen_schema(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "hover") == 0) {
        return gen_hover(argc - 2, argv + 2);
    }
    /* The version, and the commit it was built from when the build knew
       it, as Doctor prints them. */
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        const char* id = cf_build_id();
        printf("ConfigForge gen %s%s%s%s\n", cf_version(), (id[0] != '\0') ? " (" : "",
               id, (id[0] != '\0') ? ")" : "");
        return 0;
    }
    if (argc >= 2 && strncmp(argv[1], "--", 2) == 0) {
        return gen_code(argc, argv);
    }
    return usage();
}

int main(int argc, char** argv) {
    return tool_stdout_done("gen", tool_run(argc, argv, gen_command));
}
