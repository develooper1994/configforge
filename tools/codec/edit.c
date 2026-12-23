/*
 * edit.c - `configforge codec get`, `set`, `unset` (F-3i) and `uncomment`
 * (F-3j): one value of a document read, changed or removed, or its comments cut,
 * every other byte as it was (D-129, D-226). C89.
 *
 * This file alone of the program sees the library's internal tier, for the
 * engine of cf_docedit_engine.h: see CMakeLists.txt.
 */

#include "codec.h"

#include "configforge/cf_docedit_engine.h"
#include "configforge/cf_dom.h"
#include "configforge/cf_numeric.h"

#include <stdio.h>
#include <string.h>

#include "codec_output.h"

typedef enum ed_op { ED_GET, ED_SET, ED_UNSET, ED_UNCOMMENT } ed_op;

/* How many arguments each takes. */
static const int ed_takes[] = {2, 3, 2, 1};

typedef struct ed_args {
    const char* at[3]; /* the file, the key, the value */
    int         n;
    const char* as;
    const char* out;
    const char* type;
} ed_args;

static const char* const ed_usage[] = {
    "codec: get <file> <key> [--as <format>]\n",
    ("codec: set <file> <key> <value> [--type text|int|real|bool|null] [--as <format>] "
     "[--out <file>]\n"),
    "codec: unset <file> <key> [--as <format>] [--out <file>]\n",
    "codec: uncomment <file> [--as <format>] [--out <file>]\n"};

/* The options once each, before or after the rest; past `--` all is the rest. */
static cf_bool ed_parse(int argc, char** argv, ed_op op, ed_args* a) {
    cf_bool options = CF_TRUE;
    int     i;

    memset(a, 0, sizeof *a);
    for (i = 0; i < argc; ++i) {
        const char** slot = NULL;

        if (options && strcmp(argv[i], "--") == 0) {
            options = CF_FALSE;
            continue;
        }
        if (options && strcmp(argv[i], "--as") == 0) {
            slot = &a->as;
        } else if (options && op != ED_GET && strcmp(argv[i], "--out") == 0) {
            slot = &a->out;
        } else if (options && op == ED_SET && strcmp(argv[i], "--type") == 0) {
            slot = &a->type;
        } else if ((options && strncmp(argv[i], "--", 2) == 0) ||
                   a->n >= ed_takes[op]) {
            return CF_FALSE;
        } else {
            a->at[a->n++] = argv[i];
        }
        if (slot != NULL) {
            if (*slot != NULL || i + 1 >= argc) {
                return CF_FALSE;
            }
            *slot = argv[++i];
        }
    }
    return (a->n == ed_takes[op]) ? CF_TRUE : CF_FALSE;
}

/* The node at `key` under `n`: names joined by '.', elements by their index. */
static const cf_dom_node* ed_find(const cf_dom_node* n, const char* key) {
    const cf_dom_node* m;
    unsigned long      i = 0;

    for (m = cf_dom_first(n); m != NULL; m = cf_dom_next(m), ++i) {
        char        index[32];
        size_t      len;
        const char* name = cf_dom_name(m, &len);

        if (cf_dom_kind(n) == CF_DOM_ARRAY) {
            (void)sprintf(index, "%lu", i);
            name = index;
            len  = strlen(index);
        }
        if (strncmp(key, name, len) == 0) {
            const cf_dom_node* at = NULL;

            if (key[len] == '\0') {
                return m;
            }
            if (key[len] == '.') {
                at = ed_find(m, key + len + 1);
            }
            if (at != NULL) {
                return at;
            }
        }
    }
    return NULL;
}

static int ed_get(const char* key, const cf_dom* dom) {
    const cf_dom_node* n = ed_find(cf_dom_root(dom), key);
    cf_value           v;

    if (n == NULL) {
        fprintf(stderr, "codec get: key not found: %s\n", key);
        return 1;
    }
    if (!cf_dom_value(n, &v)) {
        fprintf(stderr, "codec get: %s is %s\n", key,
                (cf_dom_kind(n) == CF_DOM_ARRAY) ? "an array" : "a table");
        return 1;
    }
    if (v.type == CF_TYPE_TEXT) {
        fwrite(v.u.t.p, 1, v.u.t.n, stdout);
    } else {
        char   text[CF_VALUE_TEXT_MAX];
        size_t n_text = cf_value_to_text(&v, text, sizeof text);

        fwrite(text, 1, n_text, stdout);
    }
    putchar('\n');
    return 0;
}

/* `s` as a value of the type called `type`; CF_FALSE when it is none. */
static cf_bool ed_as(const char* type, const char* s, cf_value* v) {
    const size_t n = strlen(s);
    cf_i64       i;

    if (strcmp(type, "text") == 0) {
        cf_value_text(v, s, n);
        return CF_TRUE;
    }
    if (strcmp(type, "null") == 0) {
        cf_value_null(v);
        return (strcmp(s, "null") == 0) ? CF_TRUE : CF_FALSE;
    }
    if (strcmp(type, "bool") == 0) {
        cf_value_bool(v, (strcmp(s, "true") == 0) ? CF_TRUE : CF_FALSE);
        return (strcmp(s, "true") == 0 || strcmp(s, "false") == 0) ? CF_TRUE : CF_FALSE;
    }
    if (strcmp(type, "int") == 0) {
        if (!cf_text_to_i64(s, n, &i, NULL)) {
            return CF_FALSE;
        }
        cf_value_int(v, i);
        return CF_TRUE;
    }
#if CF_WITH_REAL
    {
        double d;

        if (cf_text_to_f64(s, n, &d, NULL)) {
            cf_value_real(v, d);
            return CF_TRUE;
        }
    }
#endif
    return CF_FALSE;
}

/* What a scalar's text reads as. */
static const char* ed_reads_as(const char* s) {
    if (strcmp(s, "null") == 0 || strcmp(s, "~") == 0 || s[0] == '\0') {
        return "null";
    }
    if (strcmp(s, "true") == 0 || strcmp(s, "false") == 0) {
        return "bool";
    }
    switch (cf_infer_scalar(s, strlen(s))) {
    case CF_SCALAR_INT:
        return "int";
    case CF_SCALAR_REAL:
        return "real";
    case CF_SCALAR_BOOL:
    case CF_SCALAR_TEXT:
        break;
    }
    return "text";
}

/* The type a value is given when --type says none: text where text is, or in a
   format that has nothing else; else what it reads as. YAML's reader gives every
   plain scalar as its text, so what that one reads as is asked. */
static const char* ed_type(const char* s, const cf_codec* c, const cf_dom_node* now) {
    const cf_bool yaml = (strcmp(c->name, "yaml") == 0) ? CF_TRUE : CF_FALSE;
    const char*   as   = ed_reads_as(s);
    cf_value      v;

    if ((c->caps & CF_CODEC_TYPED) == 0u && !yaml) {
        return "text";
    }
    if (now != NULL && cf_dom_value(now, &v) && v.type == CF_TYPE_TEXT &&
        !(yaml && cfi_dom_textual(now) && strcmp(ed_reads_as(v.u.t.p), "text") != 0)) {
        return "text";
    }
    /* Only `null` is one: an empty argument and `~` are text. */
    return (strcmp(as, "null") == 0 && strcmp(s, "null") != 0) ? "text" : as;
}

/* The value the command line gives: 0, or 2 with the reason on stderr. */
static int ed_value(const ed_args* a, const cf_codec* c, const cf_dom* dom,
                    cf_value* v) {
    static const char* const types[] = {"text", "int", "real", "bool", "null"};
    const char*              type    = a->type;
    size_t                   i       = 0;

    if (type == NULL) {
        type = ed_type(a->at[2], c, ed_find(cf_dom_root(dom), a->at[1]));
    }
    while (i < sizeof types / sizeof types[0] && strcmp(type, types[i]) != 0) {
        ++i;
    }
    if (i >= sizeof types / sizeof types[0]) {
        fprintf(stderr, "codec set: no type '%s': text, int, real, bool or null\n",
                type);
        return 2;
    }
    if (!ed_as(type, a->at[2], v)) {
        fprintf(stderr, "codec set: '%s' is not a value of type %s\n", a->at[2], type);
        return 2;
    }
    return 0;
}

/* The document with the change, written: the exit code. */
static int ed_change(const ed_args* a, ed_op op, const cf_codec* c, const cf_blob* in,
                     const cf_dom* dom, const char* method, cf_arena* ar) {
    static const char* const cmds[] = {"codec get", "codec set", "codec unset",
                                       "codec uncomment"};
    const cf_doc_editor*     ed     = cfi_doc_editor_for(c);
    const char*              to     = (a->out != NULL) ? a->out : a->at[0];
    const char*              bytes;
    static cf_error          err = CF_ERROR_INIT; /* the frames stay under 2 KB */
    cf_doc_change            ch;
    char*                    out;
    size_t                   n;
    int                      rc = 0;

    memset(&ch, 0, sizeof ch);
    ch.key = a->at[1];
    ch.op  = (op == ED_SET) ? CF_DOC_SET : CF_DOC_UNSET;
    if (op == ED_SET) {
        rc = ed_value(a, c, dom, &ch.value);
        if (rc != 0) {
            return rc;
        }
    }
    if (!((op == ED_UNCOMMENT)
              ? cfi_docedit_bare(c, ed, in, NULL, 0u, NULL, &out, &n, &err)
              : cfi_docedit(c, ed, in, &ch, 1u, NULL, &out, &n, &err))) {
        fprintf(stderr, "%s: %s\n", cmds[op], err.message);
        /* The document reads, so a source's error is the check's. */
        return (err.code == (int)CF_E_MEMORY)   ? 2
               : (err.code == (int)CF_E_SOURCE) ? 3
                                                : 1;
    }
    /* As it was packed, or as the output's name says. */
    bytes = out;
    if (a->out != NULL) {
        rc = codec_pack_method(NULL, (strcmp(to, "-") == 0) ? NULL : to, &method);
    } else if (method != NULL) {
        rc = codec_pack_method(method, NULL, &method);
    } else {
        /* neither */
    }
    if (rc == 0) {
        rc = codec_pack(method, ar, &bytes, &n);
    }
    if (rc == 0) {
        rc = codec_write_bytes((strcmp(to, "-") == 0) ? NULL : to, bytes, n);
    }
    cf_default_allocator()->release(cf_default_allocator()->ctx, out);
    return rc;
}

static int ed_run(int argc, char** argv, ed_op op) {
    ed_args         a;
    static cf_error err    = CF_ERROR_INIT;
    const cf_codec* c      = NULL;
    const char*     method = NULL;
    cf_dom*         dom    = NULL;
    cf_arena*       ar;
    cf_blob         blob;
    cf_detect       how;
    int             rc;

    if (!ed_parse(argc, argv, op, &a)) {
        fputs(ed_usage[op], stderr);
        return 2;
    }
    if (op != ED_GET && a.out == NULL && strcmp(a.at[0], "-") == 0) {
        fputs("codec: standard input is not written back; say --out\n", stderr);
        return 2;
    }
    ar = cf_arena_new(NULL, 0);
    if (ar == NULL) {
        fputs("codec: out of memory\n", stderr);
        return 2;
    }
    rc = codec_read(a.at[0], a.as, CODEC_UNPACK, ar, &blob, &c, &how, &method);
    if (rc == 0) {
        dom = cf_dom_read(c, &blob, NULL, &err);
        if (dom == NULL) {
            fprintf(stderr, "codec: %s\n", err.message);
            codec_report(&err);
            rc = 1;
        }
    }
    if (rc == 0) {
        rc = (op == ED_GET) ? ed_get(a.at[1], dom)
                            : ed_change(&a, op, c, &blob, dom, method, ar);
    }
    cf_dom_free(dom);
    cf_arena_free(ar);
    return rc;
}

int codec_get(int argc, char** argv) {
    return ed_run(argc, argv, ED_GET);
}

int codec_set(int argc, char** argv) {
    return ed_run(argc, argv, ED_SET);
}

int codec_unset(int argc, char** argv) {
    return ed_run(argc, argv, ED_UNSET);
}

int codec_uncomment(int argc, char** argv) {
    return ed_run(argc, argv, ED_UNCOMMENT);
}
