/*
 * doctor.c - ConfigForge Doctor, the command line.
 *
 * Answers "why is this value what it is?" before deployment rather
 * than after an incident, by comparing two provenance reports.
 *
 * The tool owns the report format, not the resolution logic. It never
 * computes a configuration; it reads what a process already resolved.
 * That is the line that keeps it from becoming a reimplementation of
 * every other ecosystem's precedence rules.
 *
 *     configforge doctor dump    <report>
 *     configforge doctor explain <report> <key>
 *     configforge doctor lint    <report> [options]
 *     configforge doctor diff    <a> <b>  [options]
 *     configforge doctor history <report>... [--key <key>] [options]
 *     configforge doctor blame   <key> <report>... [options]
 *     configforge doctor drift   <report>... [--key <key>]
 *                                [--by-source] [--files-from <list>] [options]
 *
 *     --baseline <file>   findings already accepted, one per line
 *     --severity <file>   this project's severities, one per line
 *     --fail-on <level>   error (default; drift: warning), warning, info or never
 *     --format <name>     text (default), sarif or markdown
 *
 * The rules are the library's (engine.c, cf_doctor.h); this file reads
 * the command line and prints.
 */

#include "../args.h"
#include "../stdout_done.h"
#include "adapters.h"
#include "../../doctor/src/engine.h"
#include "../control.h"
#include "../say.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

/* One field of a line of text output, padded to `width` as printf's
   "%-*s" would be. Text from a report goes to a terminal and a CI log,
   where a line that begins "::" is a GitHub Actions workflow command;
   a control character is written as a visible escape, so nothing a
   report says can start a line of its own. */
static void text_field(const char* t, int width) {
    const size_t len = (t != NULL) ? strlen(t) : 0u;
    size_t       i;
    int          n = 0;

    for (i = 0; i < len; ++i) {
        const unsigned char ch = (unsigned char)t[i];

        if (ch == '\n') {
            fputs("\\n", stdout);
            n += 2;
        } else if (ch == '\r') {
            fputs("\\r", stdout);
            n += 2;
        } else if (ch == '\t') {
            fputs("\\t", stdout);
            n += 2;
        } else if (tool_is_control(t, i, len)) {
            printf("\\x%02x", (unsigned)ch);
            n += 4;
        } else {
            putchar((int)ch);
            ++n;
        }
    }
    for (; n < width; ++n) {
        putchar(' ');
    }
}

static int baseline_stale(const cf_doctor* D) {
    size_t      i;
    const char* rule;
    const char* key;

    for (i = 0; cf_doctor_stale(D, i, &rule, &key); ++i) {
        text_field(rule, 7);
        printf(" %-7s ", "stale");
        text_field(key, 28);
        fputs(" in the baseline and no longer found: either it was fixed or the "
              "rule stopped working\n",
              stdout);
    }
    return (int)i;
}

static void sarif_text(const char* t) {
    for (; *t != '\0'; ++t) {
        unsigned char ch = (unsigned char)*t;
        if (ch == '"' || ch == '\\') {
            putchar('\\');
            putchar((int)ch);
        } else if (ch < 0x20) {
            printf("\\u%04x", (unsigned)ch);
        } else {
            putchar((int)ch);
        }
    }
}

static void sarif_quote(const char* t) {
    putchar('"');
    sarif_text(t);
    putchar('"');
}

static const char* sarif_level(const char* l) {
    return (strcmp(l, "error") == 0)     ? "error"
           : (strcmp(l, "warning") == 0) ? "warning"
                                         : "note";
}

static void predicted_note(const char* id, char* note, size_t cap) {
    (void)cf_fmt(note, cap,
                 "note: %s is off: the report is predicted from files, not observed",
                 id);
}

static void print_predicted_notes(void) {
    size_t      i;
    const char* id;
    for (i = 0; (id = doctor_predicted_rule(i)) != NULL; ++i) {
        char note[128];
        predicted_note(id, note, sizeof note);
        puts(note);
    }
    putchar('\n');
}

static void print_sarif(const cf_doctor* D, const char* report_path,
                        cf_bool predicted) {
    size_t i;

    printf("{\n  \"$schema\": \"https://json.schemastore.org/sarif-2.1.0.json\",\n");
    printf("  \"version\": \"2.1.0\",\n  \"runs\": [{\n");
    printf("    \"tool\": { \"driver\": { \"name\": \"ConfigForge Doctor\", ");
    printf("\"version\": ");
    sarif_quote(cf_version());
    printf(", \"rules\": [");
    for (i = 0; i < cf_doctor_rule_count(); ++i) {
        printf("%s\n      { \"id\": \"%s\", \"shortDescription\": { \"text\": ",
               (i > 0) ? "," : "", cf_doctor_rule_id(i));
        sarif_quote(cf_doctor_rule_text(cf_doctor_rule_id(i)));
        printf(" } }");
    }
    printf("] } },\n");
    if (predicted) {
        const char* id;
        printf("    \"invocations\": [{ \"executionSuccessful\": true, "
               "\"toolExecutionNotifications\": [");
        for (i = 0; (id = doctor_predicted_rule(i)) != NULL; ++i) {
            char note[128];
            predicted_note(id, note, sizeof note);
            printf("%s{ \"level\": \"note\", \"message\": { \"text\": ",
                   i > 0 ? ", " : "");
            sarif_quote(note);
            printf(" } }");
        }
        printf("] }],\n");
    }
    printf("    \"results\": [");
    for (i = 0; i < D->nfound; ++i) {
        const dfinding* f = &D->found[i];
        size_t          plen;
        long            line, column;
        char            uri[256];
        const char*     artifact = report_path;
        char            digest[23];
        cf_u64          hash;

        printf("%s\n      { \"ruleId\": \"%s\", \"level\": \"%s\", \"message\": { "
               "\"text\": ",
               (i > 0) ? "," : "", f->id, sarif_level(f->level));
        putchar('"');
        sarif_text(f->key);
        fputs(": ", stdout);
        sarif_text(f->msg);
        putchar('"');
        printf(" }, \"locations\": [{ \"physicalLocation\": { \"artifactLocation\": { "
               "\"uri\": ");
        /* A file and a line when the value came from one; otherwise the
           report itself, which is still the artifact the finding is
           about. argv[3] is a place, but not one a forge can show. */
        if (doctor_place_of(f->at, &plen, &line, &column) && line > 0 &&
            !(plen == 4 && memcmp(f->at, "argv", 4) == 0) && plen + 1 < sizeof uri) {
            size_t k;
            for (k = 0; k < plen; ++k) {
                /* One cast over the choice: '/' is an int in C. */
                uri[k] = (char)((f->at[k] == '\\') ? '/' : f->at[k]);
            }
            uri[plen] = '\0';
            artifact  = uri;
            sarif_quote(artifact);
            printf(" }, \"region\": { \"startLine\": %ld", line);
            if (column > 0) {
                printf(", \"startColumn\": %ld", column);
            }
            printf(" } } }]");
        } else {
            sarif_quote(report_path);
            printf(" } } }]");
        }
        /* Identity depends on the rule, key and artifact, not a position
           inside it or any part of the finding's message. */
        hash = cf_fingerprint_step(cf_fingerprint_seed(), f->id, strlen(f->id), f->key,
                                   artifact, strlen(artifact));
        (void)cf_ks_digest_text(hash, digest, sizeof digest);
        printf(", \"partialFingerprints\": { \"configforge/v1\": \"%s\" } }",
               digest + 6);
    }
    printf("\n    ]\n  }]\n}\n");
}

/* One table cell: a key, a place or a message is text somebody else
   wrote, and a pull-request comment renders it. A '|' would end the
   cell, '<' open a tag, '*', '_', '`' and '[' format or link; each is
   escaped, and a line break, which would end the row, is a space.
   On a forge a comment does more than render: "@org/team" notifies a
   team and a bare URL becomes a link. The '@' is written as an entity
   followed by a zero-width space, and "://" with one after its colon,
   which is how a mention and an autolink are kept from forming; a
   reader sees the same text. */
static void md_cell(const char* t) {
    for (; t != NULL && *t != '\0'; ++t) {
        unsigned char ch = (unsigned char)*t;
        if (ch == '@') {
            fputs("&#64;&#8203;", stdout);
        } else if (ch == ':' && t[1] == '/' && t[2] == '/') {
            fputs(":&#8203;&#47;&#47;", stdout);
            t += 2;
        } else if (ch == '<') {
            fputs("&lt;", stdout);
        } else if (ch == '>') {
            fputs("&gt;", stdout);
        } else if (ch == '&') {
            fputs("&amp;", stdout);
        } else if (ch == '\n' || ch == '\r' || ch == '\t') {
            putchar(' ');
        } else if (strchr("|\\*_`[]#~", (int)ch) != NULL) {
            putchar('\\');
            putchar((int)ch);
        } else if (ch < 0x20u || ch == 0x7Fu) {
            putchar('?');
        } else if (ch == 0xC2u && (unsigned char)t[1] >= 0x80u &&
                   (unsigned char)t[1] < 0xA0u) {
            putchar('?'); /* one of C1, which a terminal acts on too */
            ++t;
        } else {
            putchar((int)ch);
        }
    }
}

/* For a pull request or a job summary: a heading naming the command and
   its reports, a table, and the count. Values are not in a finding's
   message, so they are not in the table either. */
static void print_markdown(const cf_doctor* D, const char* command, char** reports,
                           int nreports, int stale, const char* fp_a,
                           const char* fp_b) {
    int k;

    printf("### ConfigForge Doctor: %s", command);
    for (k = 0; k < nreports; ++k) {
        fputs(k == 0 ? " " : ", ", stdout);
        md_cell(reports[k]);
    }
    printf("\n\n");
    /* The fingerprints, to match a report to a log line or a trace;
       text from a report, so a cell's escaping, and no code span, in
       which an escape would show. */
    if (fp_a != NULL && fp_b != NULL) {
        if (strcmp(fp_a, fp_b) == 0) {
            fputs("Fingerprint unchanged: ", stdout);
            md_cell(fp_b);
        } else {
            fputs("Fingerprint: ", stdout);
            md_cell(fp_a);
            fputs(" &rarr; ", stdout);
            md_cell(fp_b);
        }
        printf("\n\n");
    } else if (fp_a != NULL && fp_b == NULL && strcmp(command, "lint") == 0) {
        fputs("Fingerprint: ", stdout);
        md_cell(fp_a);
        printf("\n\n");
    }
    if (D->nfound == 0) {
        printf("No new findings.\n");
    } else {
        size_t i;
        printf("| Rule | Level | Key | Where | Finding |\n");
        printf("| ---- | ----- | --- | ----- | ------- |\n");
        for (i = 0; i < D->nfound; ++i) {
            const dfinding* f = &D->found[i];
            printf("| %s | %s | ", f->id, f->level);
            md_cell(f->key);
            fputs(" | ", stdout);
            md_cell(f->at);
            fputs(" | ", stdout);
            md_cell(f->msg);
            printf(" |\n");
        }
    }
    printf("\n**%d new finding(s)**: %d error, %d warning, %d info", D->findings,
           D->errors, D->warnings, D->infos);
    if (D->baselined > 0) {
        printf("; %d accepted by the baseline", D->baselined);
    }
    if (D->unchanged > 0) {
        printf("; %d on what the change did not touch", D->unchanged);
    }
    if (stale > 0) {
        printf("; %d baseline entry(s) no longer match", stale);
    }
    printf("\n");
}

static void print_text(const cf_doctor* D) {
    size_t i;
    for (i = 0; i < D->nfound; ++i) {
        printf("%-7s %-7s ", D->found[i].id, D->found[i].level);
        text_field(D->found[i].key, 28);
        putchar(' ');
        text_field(D->found[i].msg, 0);
        putchar('\n');
    }
}

/* ------------------------------------------------------------------ *
 * Commands
 * ------------------------------------------------------------------ */

/* One candidate as dump and explain list it: source, value - never a
   secret's, which a full report holds - outcome, and place. */
static void cand_line(const rkey* k, const cand* c) {
    fputs("  ", stdout);
    text_field(c->source, 12);
    putchar(' ');
    text_field(doctor_shown(k, c), 22);
    putchar(' ');
    text_field((c->outcome != NULL) ? c->outcome : "selected", 0);
    if (c->at != NULL) {
        fputs("   ", stdout);
        text_field(c->at, 0);
    }
}

/* A key's type after its name, as dump and explain show it. The type is
   a report's word, so it goes through text_field like the rest. */
static void type_field(const rkey* k) {
    if (k->type != NULL) {
        fputs("  (", stdout);
        text_field(k->type, 0);
        putchar(')');
    }
}

static void cmd_dump(const report* r) {
    size_t i, j;

    /* Every field here but the count is text from the report, or a path
       a workflow may have taken from one. */
    text_field(r->path, 0);
    fputs("  mode=", stdout);
    text_field((r->mode != NULL) ? r->mode : "?", 0);
    fputs(" profile=", stdout);
    text_field((r->profile != NULL) ? r->profile : "-", 0);
    printf("  %u keys", (unsigned)r->nkeys);
    if (r->fingerprint != NULL) {
        fputs("  ", stdout);
        text_field(r->fingerprint, 0);
    }
    fputs("\n\n", stdout);

    for (i = 0; i < r->nkeys; ++i) {
        const rkey* k = &r->keys[i];
        char        name[CF_KEY_MAX];
        doctor_key_name(k, name, sizeof name);

        text_field(name, 0);
        type_field(k);
        if (k->sensitive) {
            printf("  [sensitive]");
        }
        printf("\n");
        for (j = 0; j < k->nc; ++j) {
            cand_line(k, &k->c[j]);
            printf("\n");
        }
    }
}

static int cmd_explain(const report* r, const char* key) {
    const rkey* k = doctor_find_key(r, key, strlen(key));
    size_t      j;

    if (k == NULL) {
        fprintf(stderr, "doctor: '%s' is not in %s\n", key, r->path);
        return 2;
    }
    text_field(key, 0);
    type_field(k);
    printf("\n");
    for (j = 0; j < k->nc; ++j) {
        const rsrc* s = doctor_find_source(r, k->c[j].source);

        cand_line(k, &k->c[j]);
        /* The format a document was read as, and how it was chosen. */
        if (s != NULL && s->format != NULL) {
            fputs("   [", stdout);
            text_field(s->format, 0);
            fputs(": ", stdout);
            text_field((s->format_how != NULL) ? s->format_how : "?", 0);
            putchar(']');
        }
        if (k->c[j].reason != NULL) {
            fputs("   ", stdout);
            text_field(doctor_reason(k, &k->c[j]), 0);
        }
        printf("\n");
    }
    return 0;
}

static void help(FILE* to) {
    /* Split across several calls: C90 requires support for string
       literals only up to 509 characters, and one long one is the sort
       of limit that is invisible until a toolchain enforces it. */
    fputs("ConfigForge Doctor\n"
          "\n"
          "  configforge doctor dump    <report>\n"
          "  configforge doctor explain <report> <key>\n"
          "  configforge doctor lint    <report> [options]\n"
          "  configforge doctor diff    <report-a> <report-b> [options]\n"
          "  configforge doctor history <report>... [--key <key>] [options]\n"
          "  configforge doctor blame   <key> <report>... [options]\n"
          "  configforge doctor drift   <report>... [--key <key>] [--by-source]"
          " [--files-from <list>] [--min-reports <n>] [options]\n",
          to);
    fputs(
        "  configforge doctor pull    [--timeout <seconds>] [--max-size <bytes>] "
        "<target>\n"
        "    target: unix:<path>, http://<host>[:<port>][/path], or tcp:<host>:<port>\n"
        "  configforge doctor --version\n"
        "\n",
        to);
    fputs("  configforge doctor import-git [--full]     < git config output\n"
          "  configforge doctor import-spring           < /actuator/env JSON\n"
          "  configforge doctor import-dotnet [--full]  < GetDebugView() text\n"
          "  configforge doctor import-systemd [--full] < systemd-analyze cat-config\n"
          "\n",
          to);
    fputs("  --schema <file>          lint and diff: the keys, too, against the\n"
          "                           contract in this JSON Schema (CFD012)\n",
          to);
    fputs("  --base <file> --only-changed   lint: only what changed since <file>\n"
          "  --baseline <file>  findings already accepted\n"
          "  --severity <file>  this project's severities\n"
          "  --fail-on <level>  error (default; drift: warning), warning, info, never\n"
          "  --format <name>    text (default), sarif or markdown\n"
          "  --redact-all       show no value of any key, as for a secret\n"
          "\n",
          to);
    fputs("Reads provenance reports and never resolves configuration\n"
          "itself: it reads what a process already resolved, which is what\n"
          "keeps it from becoming a second implementation of every\n"
          "ecosystem's precedence rules.\n"
          "\n",
          to);
    fputs("A baseline records findings already accepted, one per line as\n"
          "\"CFD001 server.port\", so that only new ones fail. The\n"
          "commonest way a lint tool dies is two hundred findings on its\n"
          "first run: nobody fixes two hundred things, so everybody turns\n"
          "the tool off and the fifteen that mattered go with the rest.\n"
          "\n",
          to);
    fputs("A severity file says where a project disagrees with a rule's\n"
          "default, one per line: \"CFD010 warning\", \"CFD008 error\n"
          "production\" for one profile, \"CFD011 off\".\n"
          "\n"
          "Exit codes: 0 nothing at the --fail-on level, 1 something at\n"
          "it, 2 unusable input.\n",
          to);
}

static int usage(void) {
    help(stderr);
    return 2;
}

/* A report, or the reason it is not one. */
static cf_bool load(report* r, cf_doctor* D, const char* path) {
    cf_error err = CF_ERROR_INIT;
    if (!doctor_load(r, D, path, &err)) {
        fputs("doctor: ", stderr);
        tool_line(stderr, err.message);
        return CF_FALSE;
    }
    return CF_TRUE;
}

static int run(cf_doctor* D, int argc, char** argv);

#define DRIFT_PATH_CAP 4096

/* Append paths from the list to the positionals. The caller frees the one
   block holding both the pointers and the lines. Beyond the report limit,
   reuse a scratch slot and keep counting for the library's diagnostic. */
static char** read_list(const char* file, char* const* reports, size_t* count) {
    const size_t slots = DRIFT_MAX_REPORTS + 1;
    FILE*        input =
        (strcmp(file, "-") == 0) ? stdin : (FILE*)cf_platform_fopen(file, "rb");
    char**      paths;
    char*       line;
    size_t      n     = 0;
    const char* error = NULL;
    int         ch;

    if (input == NULL) {
        fprintf(stderr, "doctor: cannot read %s\n", file);
        return NULL;
    }
#ifdef _WIN32
    if (input == stdin) {
        (void)_setmode(_fileno(stdin), _O_BINARY);
    }
#endif
    paths = (char**)malloc(slots * (sizeof(*paths) + DRIFT_PATH_CAP));
    if (paths == NULL) {
        if (input != stdin) {
            fclose(input);
        }
        fprintf(stderr, "doctor: no room for report paths\n");
        return NULL;
    }
    for (n = 0; n < *count && n < DRIFT_MAX_REPORTS; ++n) {
        paths[n] = reports[n];
    }
    line = (char*)(paths + slots);
    n    = 0;
    do {
        ch = fgetc(input);
        if (ch != EOF && ch != '\n' && n < DRIFT_PATH_CAP) {
            line[n++] = (char)ch;
            continue;
        }
        if (ch == '\n' && n > 0 && line[n - 1] == '\r') {
            --n;
        }
        if (n == DRIFT_PATH_CAP) {
            error = "a path is longer than 4095 bytes";
            break;
        }
        if (n > 0 && line[0] != '#') {
            if (*count < DRIFT_MAX_REPORTS) {
                line[n]       = '\0';
                paths[*count] = line;
                line += DRIFT_PATH_CAP;
            }
            ++*count;
        }
        n = 0;
    } while (ch != EOF);
    if (ferror(input)) {
        fprintf(stderr, "doctor: cannot read %s\n", file);
        free((void*)paths);
        paths = NULL;
    } else if (error != NULL) {
        fprintf(stderr, "doctor: %s: %s\n", file, error);
        free((void*)paths);
        paths = NULL;
    }
    if (input != stdin) {
        fclose(input);
    }
    return paths;
}

static int doctor_command(int argc, char** argv) {
    cf_doctor* D;
    int        rc;

    /* An adapter writes a report rather than reading one, so it takes no
       report argument and is dispatched before anything expects one. */
    if (argc >= 2 && strcmp(argv[1], "import-git") == 0) {
        return doctor_import_git(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "import-spring") == 0) {
        return doctor_import_spring(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "import-dotnet") == 0) {
        return doctor_import_dotnet(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "import-systemd") == 0) {
        return doctor_import_systemd(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "pull") == 0) {
        return doctor_pull(argc - 2, argv + 2);
    }
    if (argc == 2 && (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
        help(stdout);
        return 0;
    }
    /* The version, and the commit it was built from when the build knew
       it: two Doctors of one version can still differ. */
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        const char* id = cf_build_id();
        printf("ConfigForge Doctor %s%s%s%s\n", cf_version(),
               (id[0] != '\0') ? " (" : "", id, (id[0] != '\0') ? ")" : "");
        return 0;
    }
    if (argc < 3) {
        return usage();
    }
    D = cf_doctor_new();
    if (D == NULL) {
        fprintf(stderr, "doctor: cannot start\n");
        return 2;
    }
    rc = run(D, argc, argv);
    cf_doctor_free(D);
    return rc;
}

int tool_main(int argc, char** argv) {
    return tool_stdout_done("doctor", doctor_command(argc, argv));
}

static int run(cf_doctor* D, int argc, char** argv) {
    report a, b;

    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);

    if (strcmp(argv[1], "dump") == 0) {
        if (argc > 4 || (argc == 4 && strcmp(argv[3], "--redact-all") != 0)) {
            return usage();
        }
        D->redact_all = (argc == 4) ? CF_TRUE : CF_FALSE;
        if (!load(&a, D, argv[2])) {
            doctor_release(&a);
            return 2;
        }
        cmd_dump(&a);
        doctor_release(&a);
        return 0;
    }
    if (strcmp(argv[1], "explain") == 0) {
        int rc;
        if (argc < 4 || argc > 5 ||
            (argc == 5 && strcmp(argv[4], "--redact-all") != 0)) {
            return usage();
        }
        D->redact_all = (argc == 5) ? CF_TRUE : CF_FALSE;
        if (!load(&a, D, argv[2])) {
            doctor_release(&a);
            return 2;
        }
        rc = cmd_explain(&a, argv[3]);
        doctor_release(&a);
        return rc;
    }
    if (strcmp(argv[1], "lint") == 0 || strcmp(argv[1], "diff") == 0 ||
        strcmp(argv[1], "history") == 0 || strcmp(argv[1], "blame") == 0 ||
        strcmp(argv[1], "drift") == 0) {
        cf_bool is_diff    = (strcmp(argv[1], "diff") == 0) ? CF_TRUE : CF_FALSE;
        cf_bool is_history = (strcmp(argv[1], "history") == 0) ? CF_TRUE : CF_FALSE;
        cf_bool is_blame   = (strcmp(argv[1], "blame") == 0) ? CF_TRUE : CF_FALSE;
        cf_bool is_drift   = (strcmp(argv[1], "drift") == 0) ? CF_TRUE : CF_FALSE;
        /* Reports in a row: a sequence, or for drift a set. */
        cf_bool     is_row = (is_history || is_blame || is_drift) ? CF_TRUE : CF_FALSE;
        int         first  = is_diff ? 4 : 3;
        int         pos    = 2; /* the first report */
        const char* key    = NULL;
        const char* list   = NULL;
        char**      listed = NULL;
        char**      paths;
        size_t      n;
        /* A drift is a warning, and "is the set the same" has to be
           answered by the status: so this command fails on a warning. */
        const char* fail_on      = is_drift ? "warning" : "error";
        const char* format       = "text";
        const char* base         = NULL; /* lint --base, with --only-changed */
        cf_bool     only_changed = CF_FALSE;
        int         i;
        int         over = 0;
        int         threshold;

        if (is_diff && argc < 4) {
            return usage();
        }
        /* A sequence is every report up to the first option, oldest
           first; blame names its key before them. A set is the same,
           in no order, and has two at least. */
        if (is_row) {
            if (is_blame) {
                key = argv[2];
                pos = 3;
            }
            first = pos;
            while (first < argc && strncmp(argv[first], "--", 2) != 0) {
                ++first;
            }
            if (is_drift) {
                for (i = first; i < argc; ++i) {
                    if (strcmp(argv[i], "--files-from") == 0 && i + 1 < argc) {
                        break;
                    }
                    if (strcmp(argv[i], "--by-source") != 0 &&
                        strcmp(argv[i], "--redact-all") != 0) {
                        ++i; /* skip the option's value */
                    }
                }
                if (i >= argc && first - pos < 2) {
                    return usage();
                }
            } else if (first == pos) {
                return usage();
            }
        }
        /* Options read before anything runs, so a finding is matched
           as it is produced rather than filtered afterwards. */
        for (i = first; i < argc; ++i) {
            if (strcmp(argv[i], "--only-changed") == 0 && !is_diff && !is_row) {
                only_changed = CF_TRUE; /* a flag: it takes no value */
                continue;
            }
            if (strcmp(argv[i], "--redact-all") == 0) {
                D->redact_all = CF_TRUE; /* so is this one */
                continue;
            }
            if (is_drift && strcmp(argv[i], "--by-source") == 0) {
                cf_doctor_drift_by_source(D, CF_TRUE);
                continue;
            }
            if (i + 1 >= argc) {
                return usage();
            }
            if (strcmp(argv[i], "--base") == 0 && !is_diff && !is_row) {
                base = argv[++i];
            } else if (strcmp(argv[i], "--baseline") == 0) {
                cf_doctor_baseline(D, argv[++i], NULL);
            } else if (strcmp(argv[i], "--schema") == 0 && !is_row) {
                cf_error err = CF_ERROR_INIT;
                if (!cf_doctor_contract_file(D, argv[++i], &err)) {
                    fputs("doctor: ", stderr);
                    tool_line(stderr, err.message);
                    return 2;
                }
            } else if (strcmp(argv[i], "--severity") == 0) {
                cf_error err = CF_ERROR_INIT;
                if (!cf_doctor_severity_file(D, argv[++i], &err)) {
                    fputs("doctor: ", stderr);
                    tool_line(stderr, err.message);
                    return 2;
                }
            } else if (strcmp(argv[i], "--fail-on") == 0) {
                fail_on = argv[++i];
                if (strcmp(fail_on, "never") != 0 && !doctor_level_known(fail_on)) {
                    return usage();
                }
            } else if (strcmp(argv[i], "--format") == 0) {
                format = argv[++i];
                if (strcmp(format, "text") != 0 && strcmp(format, "sarif") != 0 &&
                    strcmp(format, "markdown") != 0) {
                    return usage();
                }
            } else if ((is_history || is_drift) && strcmp(argv[i], "--key") == 0) {
                key = argv[++i];
            } else if (is_drift && strcmp(argv[i], "--min-reports") == 0) {
                long m = strtol(argv[++i], NULL, 10);
                if (m < 2) {
                    return usage();
                }
                D->unread_min = (size_t)m;
            } else if (is_drift && strcmp(argv[i], "--files-from") == 0) {
                list = argv[++i];
            } else {
                return usage();
            }
        }
        threshold = doctor_level_rank(fail_on);
        /* The two go together: one without the other says nothing. */
        if ((base != NULL) != only_changed) {
            return usage();
        }
        if (only_changed) {
            cf_error err = CF_ERROR_INIT;
            if (!cf_doctor_only_changed_file(D, base, &err)) {
                fputs("doctor: ", stderr);
                tool_line(stderr, err.message);
                return 2;
            }
        }

        paths = argv + pos;
        n     = (size_t)(first - pos);
        if (list != NULL) {
            listed = read_list(list, paths, &n);
            if (listed == NULL) {
                return 2;
            }
            paths = listed;
        }
        if (is_row) {
            cf_error err = CF_ERROR_INIT;
            /* argv as the library takes it: C converts char** to
               const char* const* only when told to. */
            const char* const* seq = (const char* const*)paths;
            cf_bool ok = is_history ? cf_doctor_history_files(D, seq, n, key, &err)
                         : is_drift ? cf_doctor_drift_files(D, seq, n, key, &err)
                                    : cf_doctor_blame_files(D, seq, n, key, &err);
            if (!ok) {
                fputs("doctor: ", stderr);
                tool_line(stderr, err.message);
                free((void*)listed);
                return 2;
            }
            if (is_drift && D->note[0] != '\0') {
                fprintf(stderr, "doctor: note: %s\n", D->note);
            }
        } else {
            if (!load(&a, D, argv[2]) || (is_diff && !load(&b, D, argv[3]))) {
                doctor_release(&a);
                doctor_release(&b);
                return 2;
            }
            if (is_diff) {
                doctor_diff_reports(&a, &b);
            } else {
                doctor_lint_reports(&a);
            }
        }

        if (strcmp(format, "sarif") != 0 && !is_row && !is_diff && a.predicted) {
            print_predicted_notes();
        }
        if (strcmp(format, "sarif") == 0) {
            /* A sequence's artifact is its latest report, a set's its
               first. */
            print_sarif(D, paths[(is_history || is_blame) ? n - 1 : 0],
                        (!is_row && !is_diff) ? a.predicted : CF_FALSE);
        } else if (strcmp(format, "markdown") == 0) {
            int stale = D->base.loaded ? (int)cf_doctor_stale_count(D) : 0;
            print_markdown(D, argv[1], paths, (int)n, stale, a.fingerprint,
                           is_diff ? b.fingerprint : NULL);
        } else {
            int stale = 0;
            print_text(D);
            if (D->base.loaded) {
                stale = baseline_stale(D);
            }
            printf("\n%d new finding(s): %d error, %d warning, %d info", D->findings,
                   D->errors, D->warnings, D->infos);
            if (D->baselined > 0) {
                printf("; %d accepted by the baseline", D->baselined);
            }
            if (D->unchanged > 0) {
                printf("; %d on what the change did not touch", D->unchanged);
            }
            if (stale > 0) {
                printf("; %d baseline entry(s) no longer match", stale);
            }
            printf("\n");
        }
        free((void*)listed);
        doctor_release(&a);
        doctor_release(&b);

        /* A stale entry does not fail the build. It says the file has
           drifted, and failing on it would make people stop keeping the
           file rather than start pruning it. */
        for (i = 0; (size_t)i < D->nfound; ++i) {
            if (threshold > 0 && doctor_level_rank(D->found[i].level) >= threshold) {
                ++over;
            }
        }
        return (over > 0) ? 1 : 0;
    }
    return usage();
}
