/*
 * codec.c - configforge-codec: the serialization library's own program.
 *
 *     configforge codec formats [--format text|markdown]
 *     configforge codec pairs [--format text|markdown]
 *     configforge codec detect <file> [--no-unpack]
 *     configforge codec check <file>... [--as <format>] [--no-unpack] [--jobs <n>]
 *     configforge codec dump <file> [--as <format>] [--no-unpack]
 *     configforge codec textconv <file> [--as <format>]
 *     configforge codec convert <file> --to <format> [--as F] [--out F]
 *         [--strict] [--compact] [--compress gzip|zstd]
 *     configforge codec format <file> [--as <format>] [--out F] [--strict]
 *         [--compact] [--compress gzip|zstd]
 *     configforge codec get <file> <key> [--as <format>]
 *     configforge codec set <file> <key> <value> [--type <type>]
 *         [--as <format>] [--out F]
 *     configforge codec unset <file> <key> [--as <format>] [--out F]
 *     configforge codec uncomment <file> [--as <format>] [--out F]
 *     configforge codec recode <file> --from <encoding> [--out F]
 *     configforge codec recode <file> --check
 *     configforge codec --version
 *
 * What only reads a document takes `--schema <file> --message <name> --as
 * <kind> [--unknown refuse|skip]` as well: a format that needs a schema.
 *
 * It reads documents, in every format the library reads, and never a
 * configuration: no contract, no key space, no layers. It is linked to
 * configforge_serialize alone, and is the proof that the serialization
 * library is enough. C89.
 */

#include "../args.h"
#include "../stdout_done.h"
#include "codec.h"

#include <stdio.h>
#include <string.h>

void codec_report(const cf_error* err) {
    const char* weak = cf_reason_weakness(err->reason);

    if (err->reason == CF_REASON_NONE) {
        return;
    }
    fprintf(stderr, "  reason: %s (%s%s%s)\n", cf_reason_name(err->reason),
            cf_reason_severity(err->reason), (weak[0] != '\0') ? ", " : "", weak);
}

static void help(FILE* to) {
    static const char* const text[] = {
        "ConfigForge codec: documents, in every format the library reads\n",
        "\n",
        "  configforge codec formats [--format text|markdown]\n",
        "  configforge codec list [--tag NAME]... [--match all|any]\n",
        "                         [--support read|write|planned] [--show-tags]\n",
        "                                 the built-in codecs and their kind\n",
        "  configforge codec pairs [--format text|markdown]\n",
        "                                 what each format can hold, and what each\n",
        "                                 pair of formats loses\n",
        "  configforge codec detect <file> [--no-unpack]\n",
        "                                 the format of a file, and how it was told\n",
        "  configforge codec check <file>... [--as <format>] [--no-unpack]\n",
        "                          [--jobs <n>]\n",
        "                                 whether each file is well formed\n",
        "  configforge codec dump <file> [--as <format>] [--no-unpack]\n",
        "                                 every value and table, with its place\n",
        "  configforge codec textconv <file> [--as <format>]\n",
        "                                 one line a key, for Git's textconv\n",
        "                                 driver; a file refused is shown as it is\n",
        "  configforge codec convert <file> --to <format> [--as <format>]\n",
        "                                 [--out <file>] [--strict] [--compact]\n",
        "                                 [--compress gzip|zstd]\n",
        "                                 the document in another format, and\n",
        "                                 what it cannot hold\n",
        "  configforge codec format <file> [--as <format>] [--out <file>] [--strict]\n",
        "                                 [--compact] [--compress gzip|zstd]\n",
        "                                 the document rewritten in its own format\n",
        "  configforge codec format <file> --keep-comments\n",
        "                                 [--as json|json5|toml|yaml]\n",
        "                                 [--write | --out <file>]\n",
        "                                 its white space set right, nothing else\n",
        "  configforge codec get <file> <key> [--as <format>]\n",
        "                                 the value of one key\n",
        "  configforge codec set <file> <key> <value> [--as <format>] [--out <file>]\n",
        "                                 [--type text|int|real|bool|null]\n",
        "                                 the file with that value and every other\n",
        "                                 byte as it was\n",
        "  configforge codec unset <file> <key> [--as <format>] [--out <file>]\n",
        "                                 the file without that key\n",
        "  configforge codec uncomment <file> [--as <format>] [--out <file>]\n",
        "                                 the file without its comments\n",
        "  configforge combine <file> <file>... [--out <file>] [--to <format>]\n",
        "                                 [--on-conflict error|first|last]\n",
        "                                 [--overwrite] [--dry-run]\n",
        "                                 documents merged into one by their values\n",
        "  configforge split <file> --part </path>=<file> [--to <format>]...\n",
        "                                 [--rest <file> [--to <format>]]\n",
        "                                 [--as <format>] [--overwrite] [--dry-run]\n",
        "                                 a document taken apart into files, and\n",
        "                                 nothing of it lost\n",
        "  configforge patch <file> [--set </path>=<value>]\n",
        "                                 [--set-text </path>=<text>]\n",
        "                                 [--set-json </path>=<json>]\n",
        "                                 [--remove </path>]\n",
        "                                 [--move </path>=</path>]\n",
        "                                 [--out <file> | --in-place]\n",
        "                                 [--to <format>]\n",
        "                                 [--as <format>] [--overwrite] [--dry-run]\n",
        "                                 the document with these changes, made in\n",
        "                                 their order: all of them, or none\n",
        "  configforge select <file> --keep </path>... [--out <file>]\n",
        "                                 [--to <format>]\n",
        "                                 [--as <format>] [--overwrite] [--dry-run]\n",
        "                                 the values at these paths and no other\n",
        "  configforge redact <file> [--mask </path>[=<text>]]\n",
        "                                 [--remove </path>]... [--out <file>]\n",
        "                                 [--to <format>]\n",
        "                                 [--as <format>] [--overwrite] [--dry-run]\n",
        "                                 a copy to give away: values that are named\n",
        "                                 made REDACTED or taken out\n",
        "  combine, split, patch, select, redact and codec convert take, too,\n",
        "                                 [--decode </path>=<format>]\n",
        "                                 [--promote </path>=<format>]\n",
        "                                 [--embedded-depth <n>|auto]\n",
        "                                 the text at this path is a document: paths\n",
        "                                 go into it, and it is a text again, or a\n",
        "                                 table with --promote\n",
        "  split, patch, select, redact and codec check, dump, textconv, convert\n",
        "                                 and get take, too,\n",
        "                                 [--schema <file> --message <name>\n",
        "                                 --as protobuf|thrift-binary|\n",
        "                                 thrift-compact|\n",
        "                                 flatbuffers|capnp|capnp-packed\n",
        "                                 [--unknown refuse|skip] [--extensions]]\n",
        "                                 the document is one of a compiled schema\n",
        "  They and codec format take [--max-depth <n>]: a document of more levels,\n",
        "                                 itself the first, is refused; convert and\n",
        "                                 format [--max-write-depth <n>] too, the\n",
        "                                 same number when it is not given\n",
        "  configforge codec recode <file> --from <encoding> [--out <file>]\n",
        "                                 the file's bytes in UTF-8, nothing else\n",
        "                                 changed\n",
        "  configforge codec recode <file> --check\n",
        "                                 whether the file is UTF-8, and if not what\n",
        "                                 it may be\n",
        "  configforge codec repair <file> [--as json|yaml] [--truncated]\n",
        "                                 [--write | --out <file>]\n",
        "                                 a document that does not read, mended\n",
        "                                 where the fault has one meaning\n",
        "  configforge codec train <file>... --out <file> [--size <bytes>]\n",
        "                                 a zstd dictionary from files of one kind\n",
        "  configforge codec --version\n",
        "\n",
        "Exit codes: 0 done (check: every file is well formed), 1 a file is\n",
        "not, or its format cannot be told; 2 unusable input.\n"};
    size_t i;

    for (i = 0; i < sizeof text / sizeof text[0]; ++i) {
        fputs(text[i], to);
    }
}

static int usage(void) {
    help(stderr);
    return 2;
}

static int codec_command(int argc, char** argv) {
    if (argc >= 2 &&
        (strcmp(argv[1], "formats") == 0 || strcmp(argv[1], "list") == 0)) {
        return codec_formats(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "pairs") == 0) {
        return codec_pairs(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "detect") == 0) {
        return codec_detect(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "check") == 0) {
        return codec_check(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "dump") == 0) {
        return codec_dump(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "textconv") == 0) {
        return codec_textconv(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "convert") == 0) {
        return codec_convert(argc - 2, argv + 2, CF_FALSE);
    }
    if (argc >= 2 && strcmp(argv[1], "format") == 0) {
        int i;

        for (i = 2; i < argc; ++i) {
            if (strcmp(argv[i], "--keep-comments") == 0) {
                return codec_tidy(argc - 2, argv + 2);
            }
        }
        return codec_convert(argc - 2, argv + 2, CF_TRUE);
    }
    if (argc >= 2 && strcmp(argv[1], "get") == 0) {
        return codec_get(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "set") == 0) {
        return codec_set(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "unset") == 0) {
        return codec_unset(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "uncomment") == 0) {
        return codec_uncomment(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "combine") == 0) {
        return codec_combine(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "split") == 0) {
        return codec_split(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "patch") == 0) {
        return codec_patch(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "select") == 0) {
        return codec_select(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "redact") == 0) {
        return codec_redact(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "train") == 0) {
        return codec_train(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "recode") == 0) {
        return codec_recode(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "repair") == 0) {
        return codec_repair(argc - 2, argv + 2);
    }
    if (argc == 2 && (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
        help(stdout);
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        printf("ConfigForge codec %s\n", cf_serialize_version());
        return 0;
    }
    return usage();
}

int tool_main(int argc, char** argv) {
    return tool_stdout_done("codec", codec_command(argc, argv));
}
