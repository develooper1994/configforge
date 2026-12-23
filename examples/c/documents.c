/*
 * documents.c - what the `configforge` commands do with documents, from C:
 * each function here is one command (docs/Tools.md, "From C").
 *
 *   documents list
 *   documents detect  <file>
 *   documents check   <file>
 *   documents dump    <file>                as codec textconv
 *   documents format  <file>                as codec format
 *   documents convert <file> <format>       as codec convert --to
 *   documents recode  <file> <encoding>     as codec recode --from
 *   documents encoding <file>               as codec recode --check
 *   documents holds   <format>              what codec pairs is made of
 *   documents diff    <file> <file>         keys, as configforge diff
 *
 * Exit codes: 0 done, 1 refused or different, 2 not a command. The test
 * example.documents runs each beside the command and compares.
 */
#include <configforge/cf_dom.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

static int refused(const cf_error* err) {
    fprintf(stderr, "documents: %s\n", err->message);
    return 1;
}

static int cmd_list(void) {
    size_t i;

    for (i = 0; i < cf_codec_count(); ++i) {
        const cf_codec* c = cf_codec_at(i);
        char            kind[128];

        (void)cf_codec_kind(c, kind, sizeof kind);
        printf("%s: %s\n", c->name, kind);
    }
    return 0;
}

static int cmd_detect(const char* path) {
    cf_error        err = CF_ERROR_INIT;
    cf_detect       how;
    const cf_codec* c = cf_inspect_file(path, NULL, &how, &err);

    if (c == NULL) {
        return refused(&err);
    }
    printf("%s\n", c->name);
    return 0;
}

static int cmd_check(const char* path) {
    cf_error  err = CF_ERROR_INIT;
    cf_detect how;

    return cf_check_file(path, NULL, &how, &err) ? 0 : refused(&err);
}

/* ---- a document as a tree -------------------------------------------- */

static cf_dom* read_tree(const char* path, const cf_codec** codec, cf_error* err) {
    cf_arena* ar  = cf_arena_new(NULL, 0);
    cf_dom*   dom = NULL;
    cf_blob   in;

    *codec = cf_inspect_file(path, NULL, NULL, err);
    if (ar != NULL && *codec != NULL && cf_blob_file(&in, ar, path, err)) {
        dom = cf_dom_read(*codec, &in, NULL, err); /* copies what it keeps */
    }
    cf_arena_free(ar);
    return dom;
}

/* One line a node: its path, what it is, its value as JSON. */
static void dump_node(const cf_dom_node* n, char* path, size_t len, size_t cap) {
    static const char* const kinds[] = {"table", "array"};
    const cf_dom_node*       m;
    size_t                   i = 0;
    cf_value                 v;

    printf("%s\t", (len == 0) ? "." : path);
    if (cf_dom_value(n, &v)) {
        char    text[256];
        cf_sink out;

        cf_sink_init(&out, text, sizeof text);
        cf_sink_json_value(&out, &v);
        cf_sink_terminate(&out);
        printf("%s\t%s\n", cf_type_name(v.type), text);
        return;
    }
    printf("%s\n", kinds[cf_dom_kind(n)]);
    for (m = cf_dom_first(n); m != NULL; m = cf_dom_next(m), ++i) {
        const char* dot  = (len == 0) ? "" : ".";
        const char* name = cf_dom_name(m, NULL);
        size_t      end;

        end = (name != NULL) ? cf_fmt_append(path, cap, len, "%s%s", dot, name)
                             : cf_fmt_append(path, cap, len, "%s%zu", dot, i);
        dump_node(m, path, (end < cap) ? end : cap - 1, cap);
        path[len] = '\0';
    }
}

static int cmd_dump(const char* file) {
    cf_error        err = CF_ERROR_INIT;
    const cf_codec* c;
    cf_dom*         dom = read_tree(file, &c, &err);
    char            path[1024];

    if (dom == NULL) {
        return refused(&err);
    }
    path[0] = '\0';
    dump_node(cf_dom_root(dom), path, 0, sizeof path);
    cf_dom_free(dom);
    return 0;
}

/* To another format, or to its own with `to` NULL. The library refuses what
   the format cannot hold; the command leaves it out and names it, by the bits
   of cf_format_holds. */
static int cmd_convert(const char* path, const char* to) {
    static char     text[65536];
    cf_error        err = CF_ERROR_INIT;
    const cf_codec* c;
    cf_dom*         dom = read_tree(path, &c, &err);
    cf_bool         ok  = CF_FALSE;
    cf_sink         out;

    cf_sink_init(&out, text, sizeof text);
    if (dom != NULL) {
        c = (to != NULL) ? cf_codec_by_name(to) : c;
        if (c == NULL) {
            (void)cf_error_set(&err, CF_E_CAPABILITY, NULL, NULL, "no format '%s'", to);
        } else if (cf_dom_write(dom, c, &out, &err)) {
            ok = !cf_sink_overflowed(&out);
            if (!ok) {
                (void)cf_error_set(&err, CF_E_SOURCE, NULL, path, "more than %zu bytes",
                                   sizeof text);
            }
        }
    }
    cf_dom_free(dom);
    if (!ok) {
        return refused(&err);
    }
    (void)fwrite(text, 1, out.len, stdout);
    return 0;
}

/* ---- bytes ------------------------------------------------------------ */

static int cmd_recode(const char* path, const char* from) {
    cf_error  err = CF_ERROR_INIT;
    cf_arena* ar  = cf_arena_new(NULL, 0);
    unsigned  encoding;
    cf_blob   in;
    int       rc = 1;

    if (ar == NULL || !cf_blob_file(&in, ar, path, &err)) {
        rc = refused(&err);
    } else if (from == NULL) {
        rc = cf_encoding_check(path, in.p, in.n, &err) ? 0 : refused(&err);
    } else if (!cf_encoding_by_name(from, &encoding)) {
        fprintf(stderr, "documents: no encoding '%s'\n", from);
    } else {
        size_t room = 3 * in.n + 1;
        char*  out  = (char*)cf_arena_alloc(ar, room);
        size_t bad  = 0;
        size_t n    = (out == NULL)
                          ? 0
                          : cf_encoding_recode(encoding, in.p, in.n, out, room, &bad);

        if (out == NULL || n == (size_t)-1) {
            fprintf(stderr, "documents: %s: byte %lu is not %s\n", path,
                    (unsigned long)bad, from);
        } else {
            (void)fwrite(out, 1, n, stdout);
            rc = 0;
        }
    }
    cf_arena_free(ar);
    return rc;
}

static int cmd_holds(const char* format) {
    unsigned holds;

    if (!cf_format_holds(format, &holds)) {
        fprintf(stderr, "documents: '%s' is not written\n", format);
        return 1;
    }
    printf("null: %s\n", ((holds & CF_HOLDS_NULL) != 0) ? "yes" : "no");
    printf("arrays of tables: %s\n",
           ((holds & CF_HOLDS_TABLE_ARRAYS) != 0) ? "yes" : "no");
    return 0;
}

/* ---- two documents ---------------------------------------------------- */

static cf_config* load(const char* path) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    /* One source name for both: only the values are compared. */
    (void)cf_builder_file(b, "document", CF_RANK_USER_FILE, path, NULL, 0);
    c = cf_builder_create(b, &err);
    if (c == NULL) {
        (void)refused(&err);
    }
    return c;
}

static cf_bool print_change(void* ctx, const char* key, size_t klen, cf_change kind,
                            const cf_candidate* before, const cf_candidate* after) {
    static const char* const words[]   = {"added", "removed", "changed"};
    int*                     different = (int*)ctx;

    (void)before;
    (void)after;
    if (kind != CF_CHANGE_ORIGIN) { /* the same value on another line */
        *different = 1;
        printf("%s\t%.*s\n", words[kind], (int)klen, key);
    }
    return CF_TRUE;
}

static int cmd_diff(const char* left, const char* right) {
    cf_config* a         = load(left);
    cf_config* b         = (a != NULL) ? load(right) : NULL;
    int        different = 0;

    if (b != NULL) {
        (void)cf_diff(a, b, print_change, &different);
    }
    cf_config_free(b);
    cf_config_free(a);
    return (b == NULL) ? 1 : different;
}

int main(int argc, char** argv) {
    const char* cmd = (argc > 1) ? argv[1] : "";

    if (argc == 2 && strcmp(cmd, "list") == 0) {
        return cmd_list();
    }
    if (argc == 3) {
        if (strcmp(cmd, "detect") == 0) {
            return cmd_detect(argv[2]);
        }
        if (strcmp(cmd, "check") == 0) {
            return cmd_check(argv[2]);
        }
        if (strcmp(cmd, "dump") == 0) {
            return cmd_dump(argv[2]);
        }
        if (strcmp(cmd, "format") == 0) {
            return cmd_convert(argv[2], NULL);
        }
        if (strcmp(cmd, "encoding") == 0) {
            return cmd_recode(argv[2], NULL);
        }
        if (strcmp(cmd, "holds") == 0) {
            return cmd_holds(argv[2]);
        }
    }
    if (argc == 4) {
        if (strcmp(cmd, "convert") == 0) {
            return cmd_convert(argv[2], argv[3]);
        }
        if (strcmp(cmd, "recode") == 0) {
            return cmd_recode(argv[2], argv[3]);
        }
        if (strcmp(cmd, "diff") == 0) {
            return cmd_diff(argv[2], argv[3]);
        }
    }
    fputs("usage: documents <command> <file> [...]\n", stderr);
    return 2;
}
