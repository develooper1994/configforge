/*
 * edit.c - `configforge codec get`, `set`, `unset` (F-3i) and `uncomment`
 * (F-3j): one value of a document read, changed or removed, or its comments cut,
 * every other byte as it was (D-129, D-226). C89.
 *
 * This file sees the library's internal tier, for the engine of
 * cf_docedit_engine.h: see CMakeLists.txt.
 */

#include "codec.h"

#include "configforge/cf_docedit_engine.h"
#include "configforge/cf_dom.h"
#include "configforge/cf_numeric.h"

#include <stdio.h>
#include <string.h>

#include "codec_output.h"
#include "../say.h"

typedef enum ed_op { ED_GET, ED_SET, ED_UNSET, ED_UNCOMMENT } ed_op;

/* How many arguments each takes. */
static const int ed_takes[] = {2, 3, 2, 1};

typedef struct ed_args {
    const char*  at[3]; /* the file, the key, the value */
    int          n;
    const char*  as;
    const char*  out;
    const char*  type;
    codec_schema by; /* for `get`, which writes nothing */
} ed_args;

static const char* const ed_usage[] = {
    "codec: get <file> <key> [--as <format>] " SCHEMA_USAGE "\n",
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
        } else if (options && op == ED_GET && codec_schema_flag(&a->by, argv[i])) {
            continue;
        } else if (options && op == ED_GET &&
                   codec_schema_option(&a->by, argv[i],
                                       (i + 1 < argc) ? argv[i + 1] : NULL) == 1) {
            ++i;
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
    return (a->n == ed_takes[op] && codec_schema_whole(&a->by, a->as)) ? CF_TRUE
                                                                       : CF_FALSE;
}

/* The node at `key` under `n`: names joined by '.', elements by their index. Of two
   the later, which is the one that a configuration has; an array takes the place of
   what was there, and with it the elements that it has not. */
static const cf_dom_node* ed_find(const cf_dom_node* n, const char* key) {
    const size_t       left  = strlen(key);
    const cf_dom_node* found = NULL;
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
        if (left >= len && (len == 0 || memcmp(key, name, len) == 0)) {
            const cf_dom_node* at = NULL;

            if (key[len] == '\0') {
                at = m;
            }
            if (key[len] == '.') {
                at = ed_find(m, key + len + 1);
            }
            if (at != NULL || (key[len] == '.' && cf_dom_kind(m) == CF_DOM_ARRAY)) {
                found = at;
            }
        }
    }
    return found;
}

/* The key as this command joins its names, of one written as `configforge query` prints
   a path: a position as `[n]`, a name in quotes. One that the document has as it is
   written, or that has neither, is itself; NULL for one that is no such path. */
static const char* ed_key(const char* key, const cf_dom* dom, cf_arena* ar) {
    const char* p    = key;
    char*       made = (char*)cf_arena_alloc(ar, 2u * strlen(key) + 1u);
    size_t      n    = 0u;

    if (strpbrk(key, "[\"") == NULL || ed_find(cf_dom_root(dom), key) != NULL) {
        return key;
    }
    while (made != NULL && *p != '\0') {
        size_t len;

        if (*p == '[') {
            ++p;
            len = strspn(p, "0123456789");
            if (len == 0u || p[len] != ']' || p == key + 1) {
                return NULL;
            }
            made[n++] = '.';
        } else if (*p == '"') {
            /* a name with a dot in it would be read as two */
            ++p;
            len = strcspn(p, "\".\\");
            if (len == 0u || p[len] != '"') {
                return NULL;
            }
        } else {
            len = strcspn(p, "[.\"");
        }
        memcpy(made + n, p, len);
        n += len;
        p += len;
        p += (*p == ']' || *p == '"') ? 1 : 0;
        if (*p == '.') {
            made[n++] = *p++;
        } else if (*p != '[' && *p != '\0') {
            return NULL;
        } else {
            /* a position, or the end */
        }
    }
    if (made != NULL) {
        made[n] = '\0';
    }
    return made;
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

/* The type a value is given when --type says none: text where text is, or in a
   format that has nothing else; else what it reads as. YAML's reader gives every
   plain scalar as its text, so what that one reads as is asked. */
static const char* ed_type(const char* s, const cf_codec* c, const cf_dom_node* now) {
    const cf_bool yaml = (strcmp(c->name, "yaml") == 0) ? CF_TRUE : CF_FALSE;
    const char*   as   = codec_reads_as(s);
    cf_value      v;

    if ((c->caps & CF_CODEC_TYPED) == 0u && !yaml) {
        return "text";
    }
    if (now != NULL && cf_dom_value(now, &v) && v.type == CF_TYPE_TEXT &&
        !(yaml && cfi_dom_textual(now) &&
          strcmp(codec_reads_as(v.u.t.p), "text") != 0)) {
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
    if (!codec_value_as(type, a->at[2], v)) {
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
        fprintf(stderr, "%s: ", cmds[op]);
        tool_line(stderr, err.message);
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
    rc = codec_read(a.at[0], a.as, CODEC_UNPACK, ar, &blob, &c, &how, &method, &a.by);
    if (rc == 0) {
        dom = cf_dom_read(c, &blob, NULL, &err);
        if (dom == NULL) {
            fputs("codec: ", stderr);
            tool_line(stderr, err.message);
            codec_report(&err);
            rc = 1;
        }
    }
    if (rc == 0 && op != ED_UNCOMMENT) {
        const char* const key = ed_key(a.at[1], dom, ar);

        if (key == NULL) {
            fprintf(
                stderr,
                "codec: '%s' is no key: names joined by '.', a position as .n or [n], "
                "a name in quotes without a dot\n",
                a.at[1]);
            rc = 2;
        } else {
            a.at[1] = key;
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
