/*
 * entry.c - key mapping, the entry sink, and the flat lexers. C89.
 */

#include "configforge/cf_entry.h"
#include "configforge/cf_define.h"
#include "configforge/cf_encoding.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include <string.h>

struct cf_list_input {
    const cf_def*         def;
    const char*           key; /* the definition's, or the element's of a table */
    size_t                count;
    const char*           at;
    struct cf_list_input* next;
};

static cf_bool entry_list_count(cf_listsink* out, const char* list, size_t count,
                                const char* at) {
    char     key[CF_KEY_MAX];
    size_t   n = cf_fmt(key, sizeof key, "%s.count", list);
    cf_value v;
    cf_u64   wide = (cf_u64)count; /* a variable: -Wtype-limits, 32-bit size_t */
    if ((n >= sizeof key) || (wide > (cf_u64)CF_I64_MAX)) {
        out->base.failed = CF_TRUE;
        return CF_FALSE;
    }
    cf_value_int(&v, (cf_i64)count);
    return out->base.sink.typed(out->base.sink.ctx, key, n, &v, at);
}

static cf_bool entry_list_item(cf_listsink* out, const char* list, size_t index,
                               const char* value, size_t n, const char* at) {
    char   key[CF_KEY_MAX];
    size_t klen = cf_fmt(key, sizeof key, "%s.%zu", list, index);
    cf_u64 wide = (cf_u64)index; /* a variable: -Wtype-limits, 32-bit size_t */
    if ((klen >= sizeof key) || (wide >= (cf_u64)CF_I64_MAX)) {
        out->base.failed = CF_TRUE;
        return CF_FALSE;
    }
    return out->base.sink.text(out->base.sink.ctx, key, klen, value, n, at);
}

static const cf_def* entry_natural_def(const cf_defset* ds, const char* key,
                                       size_t klen) {
    const cf_def* found = NULL;
    cf_keymap     map;
    size_t        i;
    cf_keymap_init(&map, CF_KEYMAP_ENV, NULL);
    for (i = 0; i < cf_defset_count(ds); ++i) {
        const cf_def* d = cf_defset_at(ds, i);
        char          natural[CF_KEY_MAX];
        char          mapped[CF_KEY_MAX];
        size_t        n;
        size_t        m;

        if ((ds->tables != NULL) && cfi_member_key(d->key)) {
            continue; /* an element is named with its index, and "__" */
        }
        n = cf_keymap_from_key(&map, d->key, strlen(d->key), CF_FALSE, natural,
                               sizeof natural);
        m = cf_keymap_to_key(&map, natural, n, mapped, sizeof mapped);
        if ((n == 0u) || (m != klen) || (memcmp(mapped, key, klen) != 0)) {
            continue;
        }
        if (found != NULL) {
            return NULL;
        }
        found = d;
    }
    return found;
}

static cf_bool entry_list_text(void* ctx, const char* key, size_t klen,
                               const char* value, size_t n, const char* at) {
    cf_listsink*  out = (cf_listsink*)ctx;
    const cf_def* d   = cf_defset_find(out->defs, key, klen);
    const char*   list;
    size_t        count = 0;
    if (!out->repeated) {
        const cf_def* natural =
            (d == NULL) ? entry_natural_def(out->defs, key, klen) : NULL;
        if (out->natural_pass != CF_FALSE) {
            if (natural == NULL) {
                return CF_TRUE;
            }
            d    = natural;
            key  = d->key;
            klen = strlen(key);
        } else if (natural != NULL) {
            return CF_TRUE; /* already recorded by the natural pass */
        } else {
            /* every other case needs nothing */
        }
    }
    if ((d == NULL) || (d->list_mode == CF_LIST_NONE)) {
        return out->base.sink.text(out->base.sink.ctx, key, klen, value, n, at);
    }
    /* In a table of a list the definition is of many: the key is the one. */
    list = cfi_member_key(d->key) ? key : d->key;
    if (out->repeated != CF_FALSE) {
        struct cf_list_input* p;
        for (p = out->lists;
             (p != NULL) && ((p->def != d) || (strcmp(p->key, list) != 0));
             p = p->next) {
        }
        if (p == NULL) {
            p = (struct cf_list_input*)cf_arena_calloc(out->base.ks->arena, sizeof *p);
            if (p == NULL) {
                out->base.failed = CF_TRUE;
                return CF_FALSE;
            }
            p->def = d;
            p->key = cf_arena_dup(out->base.ks->arena, list, strlen(list));
            if (p->key == NULL) {
                out->base.failed = CF_TRUE;
                return CF_FALSE;
            }
            p->next    = out->lists;
            out->lists = p;
        }
        if (!entry_list_item(out, list, p->count, value, n, at)) {
            return CF_FALSE;
        }
        ++p->count;
        p->at = (at != NULL) ? cf_arena_dup(out->base.ks->arena, at, strlen(at)) : NULL;
        if ((at != NULL) && (p->at == NULL)) {
            out->base.failed = CF_TRUE;
            return CF_FALSE;
        }
        return CF_TRUE;
    }
    if (n != 0u) {
        size_t i;
        size_t start = 0;
        for (i = 0; i <= n; ++i) {
            if ((i != n) &&
                ((d->list_separator == 0) || (value[i] != d->list_separator))) {
                continue;
            }
            if (!entry_list_item(out, list, count, value + start, i - start, at)) {
                return CF_FALSE;
            }
            ++count;
            start = i + 1u;
        }
    }
    return entry_list_count(out, list, count, at);
}

static cf_bool entry_list_typed(void* ctx, const char* key, size_t klen,
                                const cf_value* value, const char* at) {
    cf_listsink* out = (cf_listsink*)ctx;
    return out->base.sink.typed(out->base.sink.ctx, key, klen, value, at);
}

cf_bool cf_listsink_init(cf_listsink* out, cf_keyspace* ks, int rank,
                         const cf_defset* defs, cf_bool repeated) {
    if (out == NULL) {
        return CF_FALSE;
    }
    (void)memset(out, 0, sizeof *out);
    if (!cf_keysink_init(&out->base, ks, rank)) {
        return CF_FALSE;
    }
    out->defs       = defs;
    out->repeated   = repeated;
    out->sink.ctx   = out;
    out->sink.text  = entry_list_text;
    out->sink.typed = entry_list_typed;
    return CF_TRUE;
}

const cf_entry_sink* cf_listsink_of(cf_listsink* out) {
    return (out != NULL) ? &out->sink : NULL;
}

cf_bool cf_listsink_finish(cf_listsink* out) {
    const struct cf_list_input* p;
    if ((out == NULL) || out->base.failed) {
        return CF_FALSE;
    }
    for (p = out->lists; p != NULL; p = p->next) {
        if (!entry_list_count(out, p->key, p->count, p->at)) {
            return CF_FALSE;
        }
    }
    out->lists = NULL;
    return CF_TRUE;
}

/* ================================================================== *
 * Key mapping
 * ================================================================== */

void cf_keymap_init(cf_keymap* m, cf_keymap_kind kind, const char* prefix) {
    if (m == NULL) {
        return;
    }
    m->kind   = kind;
    m->prefix = prefix;
}

/* A variable's name as a key: by the map, or the one that it was given to. *passed
   says that the name is not one of this reading's, which is no mistake. */
static size_t variable_key(const cf_keymap* m, const cfi_env_turn* names,
                           const char* raw, size_t n, char* out, size_t cap,
                           cf_bool* passed) {
    const cf_env_name* own = NULL;
    size_t             len = 0u;

    *passed = CF_FALSE;
    if (names != NULL) {
        own = cfi_env_name_find(names->defs, raw, n);
    }
    if (((own != NULL) ? own->turn : 0u) != ((names != NULL) ? names->turn : 0u)) {
        *passed = CF_TRUE;
    } else if (own == NULL) {
        len = cf_keymap_to_key(m, raw, n, out, cap);
    } else {
        len = strlen(own->key);
        if (len < cap) {
            (void)memcpy(out, own->key, len + 1u);
        } else {
            len = 0u;
        }
    }
    return len;
}

size_t cf_keymap_to_key(const cf_keymap* m, const char* raw, size_t n, char* out,
                        size_t cap) {
    size_t plen = ((m != NULL) && (m->prefix != NULL)) ? strlen(m->prefix) : 0;
    size_t i;
    size_t k = 0;

    if ((m == NULL) || (raw == NULL) || (out == NULL) || (cap == 0u)) {
        return 0;
    }
    if ((n < plen) || ((plen > 0u) && (memcmp(raw, m->prefix, plen) != 0))) {
        return 0;
    }
    if (n == plen) {
        return 0;
    }

    if (m->kind == CF_KEYMAP_DIRECT) {
        if ((n - plen + 1u) > cap) {
            return 0;
        }
        (void)memcpy(out, raw + plen, n - plen);
        k      = n - plen;
        out[k] = '\0';
        return cf_key_valid(out, k) ? k : 0;
    }

    for (i = plen; i < n; ++i) {
        char c = raw[i];
        if ((k + 2u) > cap) {
            return 0;
        }
        if ((c == '_') && ((i + 1u) < n) && (raw[i + 1u] == '_')) {
            out[k++] = '.';
            ++i;
            continue;
        }
        out[k++] = (char)cf_to_lower((unsigned char)c);
    }
    out[k] = '\0';
    return cf_key_valid(out, k) ? k : 0;
}

size_t cf_keymap_from_key(const cf_keymap* m, const char* key, size_t n,
                          cf_bool escaped, char* out, size_t cap) {
    size_t plen = ((m != NULL) && (m->prefix != NULL)) ? strlen(m->prefix) : 0;
    size_t i;
    size_t k = 0;

    if ((m == NULL) || (key == NULL) || (out == NULL) || (cap == 0u)) {
        return 0;
    }
    if ((plen + 1u) > cap) {
        return 0;
    }
    if (plen > 0u) {
        (void)memcpy(out, m->prefix, plen);
        k = plen;
    }

    if (m->kind == CF_KEYMAP_DIRECT) {
        if ((k + n + 1u) > cap) {
            return 0;
        }
        (void)memcpy(out + k, key, n);
        k += n;
        out[k] = '\0';
        return k;
    }

    for (i = 0; i < n; ++i) {
        char c = key[i];
        if ((k + 3u) > cap) {
            return 0;
        }
        if (c == '.') {
            out[k++] = '_';
            if (escaped != CF_FALSE) {
                out[k++] = '_';
            }
            continue;
        }
        out[k++] = (char)cf_to_upper((unsigned char)c);
    }
    out[k] = '\0';
    return k;
}

/* ================================================================== *
 * The sink that records into a key space
 * ================================================================== */

static cf_bool keysink_text(void* ctx, const char* key, size_t klen, const char* value,
                            size_t vlen, const char* at) {
    cf_keysink* k = (cf_keysink*)ctx;

    if (!cf_ks_add_text(k->ks, key, klen, k->rank, value, vlen, at)) {
        k->failed = CF_TRUE;
        return CF_FALSE;
    }
    ++k->count;
    return CF_TRUE;
}

static cf_bool keysink_typed(void* ctx, const char* key, size_t klen, const cf_value* v,
                             const char* at) {
    cf_keysink* k = (cf_keysink*)ctx;

    if (!cf_ks_add(k->ks, key, klen, k->rank, v, at)) {
        k->failed = CF_TRUE;
        return CF_FALSE;
    }
    ++k->count;
    return CF_TRUE;
}

cf_bool cf_keysink_init(cf_keysink* k, cf_keyspace* ks, int rank) {
    if ((k == NULL) || (ks == NULL)) {
        return CF_FALSE;
    }
    k->ks         = ks;
    k->rank       = rank;
    k->count      = 0;
    k->failed     = CF_FALSE;
    k->sink.text  = keysink_text;
    k->sink.typed = keysink_typed;
    k->sink.ctx   = k;
    return CF_TRUE;
}

const cf_entry_sink* cf_keysink_of(cf_keysink* k) {
    return (k != NULL) ? &k->sink : NULL;
}

/* ================================================================== *
 * Lexers
 * ================================================================== */

cf_bool cf_lex_env(char* const* environment, const cf_keymap* map,
                   const cf_entry_sink* out, cf_error* err) {
    return cfi_lex_env(environment, map, NULL, out, err);
}

cf_bool cfi_lex_env(char* const* environment, const cf_keymap* map,
                    const cfi_env_turn* names, const cf_entry_sink* out,
                    cf_error* err) {
    char         key[CF_KEY_MAX];
    char         at[CF_KEY_MAX];
    char         origin[CF_KEY_MAX + 8];
    char* const* e;
    const char*  prefix;
    size_t       plen;

    if ((out == NULL) || (map == NULL)) {
        return cf_error_set(err, CF_E_SOURCE, NULL, "env",
                            "nothing to read the environment into");
    }
    if (environment == NULL) {
        return CF_TRUE; /* no environment is not an error */
    }
    prefix = (map->prefix != NULL) ? map->prefix : "";
    plen   = strlen(prefix);
    for (e = environment; *e != NULL; ++e) {
        const char* line = *e;
        const char* eq;
        size_t      namelen;
        size_t      klen;
        cf_bool     passed;

        /* Most variables are other programs': the first byte says so. */
        if ((names == NULL) && (plen != 0u) &&
            ((line[0] != prefix[0]) || (strncmp(line, prefix, plen) != 0))) {
            continue;
        }
        eq = strchr(line, '=');
        if (eq == NULL) {
            continue;
        }
        namelen = (size_t)(eq - line);
        klen    = variable_key(map, names, line, namelen, key, sizeof key, &passed);
        if (klen == 0u) {
            continue;
        }
        /* The location of an environment value is the variable name:
           what a reader would have to change, not the word
           "environment". A name longer than any key - a prefix, and "__"
           for each dot - is cut there; its value is read all the same. */
        if (namelen < sizeof at) {
            (void)memcpy(at, line, namelen);
            at[namelen] = '\0';
        } else {
            (void)memcpy(at, line, sizeof at - 4u);
            (void)memcpy(&at[sizeof at - 4u], "...", 4u);
        }

        /* Only a variable that maps to a key is looked at, so an unrelated
           one never stops a start, and the message names the variable,
           never its value (D-108). */
        (void)cf_fmt(origin, sizeof origin, "env %s", at);
        if (!cf_encoding_check(origin, eq + 1, strlen(eq + 1), err)) {
            return CF_FALSE;
        }
        if (!out->text(out->ctx, key, klen, eq + 1, strlen(eq + 1), at)) {
            return cf_error_set(err, CF_E_MEMORY, key, at, "could not record '%s'",
                                key);
        }
    }
    return CF_TRUE;
}

/* Classification is asked for, never guessed. Tier 0 passes no spec and
   gets the two forms that need no knowledge. */
static cf_cli_kind cli_classify(const cf_cli_spec* spec, const char* key, size_t klen) {
    if ((spec == NULL) || (spec->classify == NULL)) {
        return CF_CLI_UNKNOWN;
    }
    return spec->classify(spec->ctx, key, klen);
}

/* An alias is resolved before anything else, so "-p" and "--port" reach
   the rest of the lexer as the canonical key they stand for. */
static size_t cli_alias(const cf_cli_spec* spec, const char* raw, size_t n, char* out,
                        size_t cap) {
    if ((spec == NULL) || (spec->alias == NULL)) {
        return 0;
    }
    return spec->alias(spec->ctx, raw, n, out, cap);
}

static cf_bool cli_is_option(const char* a) {
    return ((a != NULL) && (a[0] == '-') && (a[1] != '\0')) ? CF_TRUE : CF_FALSE;
}

cf_bool cf_lex_cli(int argc, char* const* argv, const cf_keymap* map,
                   const cf_cli_spec* spec, const cf_entry_sink* out, cf_error* err) {
    char key[CF_KEY_MAX];
    char at[32];
    char origin[32];
    int  i;

    if ((out == NULL) || (map == NULL)) {
        return cf_error_set(err, CF_E_SOURCE, NULL, "cli",
                            "nothing to read the command line into");
    }
    if (argv == NULL) {
        return CF_TRUE;
    }
    for (i = 1; i < argc; ++i) {
        const char* a = argv[i];
        const char* eq;
        const char* val = NULL;
        const char* raw;
        size_t      rawlen;
        size_t      klen;
        cf_cli_kind kind;
        cf_bool     negated = CF_FALSE;
        cf_bool     had_eq;

        if (a == NULL) {
            continue;
        }
        if ((a[0] != '-') || (a[1] == '\0')) {
            continue; /* positional, not configuration */
        }
        if ((a[1] == '-') && (a[2] == '\0')) {
            break; /* "--" ends option parsing */
        }

        if (a[1] == '-') {
            raw = a + 2;
        } else {
            /* A single dash is an alias, and only a declaration can say
               what it stands for. Bundled short flags such as -abc are
               deliberately absent: unbundling them requires knowing that
               every letter is a flag, and being wrong eats a value. */
            raw = a + 1;
        }

        eq     = strchr(raw, '=');
        had_eq = (eq != NULL) ? CF_TRUE : CF_FALSE;
        rawlen = had_eq ? (size_t)(eq - raw) : strlen(raw);
        if (had_eq != CF_FALSE) {
            val = eq + 1;
        }

        klen = cli_alias(spec, raw, rawlen, key, sizeof key);
        if (klen == 0u) {
            klen = cf_keymap_to_key(map, raw, rawlen, key, sizeof key);
        }

        /* --no-key negates a declared flag. Only a declared one: a key
           legitimately named "no-proxy" exists, and without a contract
           there is no way to tell the two apart, so without one the
           literal reading wins. */
        if ((klen == 0u) && (rawlen > 3u) && (memcmp(raw, "no-", 3) == 0)) {
            size_t blen = cf_keymap_to_key(map, raw + 3, rawlen - 3u, key, sizeof key);
            if ((blen != 0u) && (cli_classify(spec, key, blen) == CF_CLI_FLAG)) {
                klen    = blen;
                negated = CF_TRUE;
            }
        } else if (!had_eq && (rawlen > 3u) && (memcmp(raw, "no-", 3) == 0) &&
                   (cli_classify(spec, key, klen) == CF_CLI_UNKNOWN)) {
            size_t blen = 0;
            char   base[CF_KEY_MAX];
            blen = cf_keymap_to_key(map, raw + 3, rawlen - 3u, base, sizeof base);
            if ((blen != 0u) && (cli_classify(spec, base, blen) == CF_CLI_FLAG)) {
                (void)memcpy(key, base, blen + 1u);
                klen    = blen;
                negated = CF_TRUE;
            }
        } else {
            /* every other case needs nothing */
        }

        if (klen == 0u) {
            (void)cf_error_set(err, CF_E_KEY, NULL, "cli",
                               "argv[%d]: '%s' is not a valid option", i, a);
            cf_error_place(err, CF_REASON_KEY, 0, 0);
            return CF_FALSE;
        }

        kind = cli_classify(spec, key, klen);

        if (negated != CF_FALSE) {
            val = "false";
        } else if (!had_eq) {
            if (kind == CF_CLI_VALUE) {
                /* Safe only because a declaration said this option takes
                   a value. Without one the next argument might be the
                   program's, and eating it is the classic way a parser
                   that guesses ruins a command line. */
                if (((i + 1) >= argc) || (argv[i + 1] == NULL) ||
                    cli_is_option(argv[i + 1])) {
                    (void)cf_error_set(err, CF_E_KEY, key, "cli",
                                       "argv[%d]: '%s' needs a value", i, a);
                    cf_error_place(err, CF_REASON_SYNTAX, 0, 0);
                    return CF_FALSE;
                }
                val = argv[++i];
            } else {
                val = "true";
            }
        } else {
            /* every other case needs nothing */
        }

        /* The location is the argument index: it is what identifies the
           occurrence when the same option appears twice. */
        (void)cf_fmt(at, sizeof at, "argv[%d]", i);

        /* An option's value, never a positional argument, which is the
           program's own (D-108). */
        (void)cf_fmt(origin, sizeof origin, "argument %d", i);
        if (!cf_encoding_check(origin, val, strlen(val), err)) {
            return CF_FALSE;
        }
        if (!out->text(out->ctx, key, klen, val, strlen(val), at)) {
            return cf_error_set(err, CF_E_MEMORY, key, at, "could not record '%s'",
                                key);
        }
    }
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * Response files
 * ------------------------------------------------------------------ */

typedef struct argv_build {
    char**    v;
    int       n;
    int       cap;
    cf_arena* arena;
} argv_build;

static cf_bool argv_push(argv_build* b, const char* p, size_t len) {
    char* copy;

    if (b->n == b->cap) {
        int    ncap = 16;
        char** nv;
        if (b->cap >= 16) {
            ncap = b->cap * 2;
        }
        nv = (char**)cf_arena_alloc(b->arena, (size_t)ncap * sizeof(char*));
        if (nv == NULL) {
            return CF_FALSE;
        }
        if (b->n > 0) {
            (void)memcpy((void*)nv, (const void*)b->v, (size_t)b->n * sizeof(char*));
        }
        b->v   = nv;
        b->cap = ncap;
    }
    copy = cf_arena_dup(b->arena, p, len);
    if (copy == NULL) {
        return CF_FALSE;
    }
    b->v[b->n++] = copy;
    return CF_TRUE;
}

cf_bool cf_cli_expand(int argc, char* const* argv, cf_arena* arena, int* out_argc,
                      char*** out_argv, cf_error* err) {
    argv_build b;
    int        i;

    if ((argv == NULL) || (arena == NULL) || (out_argc == NULL) || (out_argv == NULL)) {
        return cf_error_set(err, CF_E_SOURCE, NULL, "cli", "nothing to expand");
    }
    b.v     = NULL;
    b.n     = 0;
    b.cap   = 0;
    b.arena = arena;

    for (i = 0; i < argc; ++i) {
        const char* a = argv[i];
        cf_blob     blob;
        size_t      at = 0;

        if (a == NULL) {
            continue;
        }
        /* Only past argv[0], and never after "--": everything beyond
           that belongs to the program, and an argument that happens to
           start with @ is its business. */
        if ((i == 0) || (a[0] != '@') || (a[1] == '\0')) {
            if (!argv_push(&b, a, strlen(a))) {
                return cf_error_set(err, CF_E_MEMORY, NULL, "cli",
                                    "no room to expand the command line");
            }
            if ((a[0] == '-') && (a[1] == '-') && (a[2] == '\0')) {
                /* Copy the rest verbatim. */
                for (++i; i < argc; ++i) {
                    if ((argv[i] != NULL) && !argv_push(&b, argv[i], strlen(argv[i]))) {
                        return cf_error_set(err, CF_E_MEMORY, NULL, "cli",
                                            "no room to expand");
                    }
                }
                break;
            }
            continue;
        }

        if (!cf_blob_file(&blob, arena, a + 1, err) ||
            !cf_encoding_check(a + 1, blob.p, blob.n, err)) {
            return CF_FALSE;
        }
        while (at < blob.n) {
            size_t      start = at;
            const char* line;
            size_t      len;

            while ((at < blob.n) && (blob.p[at] != '\n')) {
                ++at;
            }
            len = at - start;
            while ((len > 0u) && ((blob.p[start + len - 1u] == '\r') ||
                                  (blob.p[start + len - 1u] == ' ') ||
                                  (blob.p[start + len - 1u] == '\t'))) {
                --len;
            }
            line = blob.p + start;
            while ((len > 0u) && ((*line == ' ') || (*line == '\t'))) {
                ++line;
                --len;
            }
            if (at < blob.n) {
                ++at;
            }
            if ((len == 0u) || (line[0] == '#')) {
                continue;
            }
            if (line[0] == '@') {
                /* A response file that includes another is a command
                   line nobody can follow from the one they typed, and
                   one that includes itself is a loop. */
                (void)cf_error_set(err, CF_E_SOURCE, NULL, a + 1,
                                   "%s: a response file may not include "
                                   "another",
                                   a + 1);
                cf_error_place(err, CF_REASON_UNSUPPORTED, 0, 0);
                return CF_FALSE;
            }
            if (!argv_push(&b, line, len)) {
                return cf_error_set(err, CF_E_MEMORY, NULL, a + 1,
                                    "no room to expand '%s'", a + 1);
            }
        }
    }
    *out_argc = b.n;
    *out_argv = b.v;
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * A .env file
 *
 * An environment written down, so it takes the same key mapping and the
 * escape and the natural spelling behave identically in both.
 * ------------------------------------------------------------------ */

#if CF_WITH_DOTENV

cf_bool cf_lex_dotenv(const char* text, size_t n, const char* origin,
                      const cf_keymap* map, const cf_entry_sink* out, cf_error* err) {
    return cfi_lex_dotenv(text, n, origin, map, NULL, out, err);
}

cf_bool cfi_lex_dotenv(const char* text, size_t n, const char* origin,
                       const cf_keymap* map, const cfi_env_turn* names,
                       const cf_entry_sink* out, cf_error* err) {
    char         key[CF_KEY_MAX];
    char         at[CF_KEY_MAX];
    size_t       i    = 0;
    unsigned int line = 1;

    if (text == NULL || out == NULL || map == NULL) {
        return cf_error_set(err, CF_E_SOURCE, NULL, origin,
                            "nothing to read the file into");
    }
    if (origin == NULL) {
        origin = ".env";
    }
    if (!cf_encoding_check(origin, text, n, err)) {
        return CF_FALSE;
    }
    while (i < n) {
        size_t      start = i;
        size_t      len;
        const char* raw;
        const char* eq;
        const char* name;
        const char* val;
        size_t      namelen, vallen, klen;
        cf_bool     passed;

        while (i < n && text[i] != '\n') {
            ++i;
        }
        len = cf_text_trim(text + start, i - start, &raw);
        if (i < n) {
            ++i;
        }
        if (len == 0 || raw[0] == '#' || raw[0] == ';') {
            ++line;
            continue;
        }
        /* "export KEY=value" is what a shell-sourced file looks like.
           Accepting and ignoring the word costs three lines and saves
           every user who copied their file from somewhere. */
        if (len > 7 && memcmp(raw, "export ", 7) == 0) {
            len = cf_text_trim(raw + 7, len - 7, &raw);
        }

        eq = (const char*)memchr(raw, '=', len);
        if (eq == NULL) {
            return cf_text_fail(err, CF_E_SOURCE, origin, line, 0, CF_REASON_SYNTAX,
                                "expected NAME=value");
        }
        namelen = cf_text_trim(raw, (size_t)(eq - raw), &name);
        vallen  = cf_text_trim(eq + 1, len - (size_t)(eq - raw) - 1, &val);

        if (vallen >= 2 && ((val[0] == '"' && val[vallen - 1] == '"') ||
                            (val[0] == '\'' && val[vallen - 1] == '\''))) {
            ++val;
            vallen -= 2;
        }
        klen = variable_key(map, names, name, namelen, key, sizeof key, &passed);
        if (passed) {
            ++line;
            continue; /* another reading's */
        }
        if (klen == 0) {
            /* Unlike the environment, this file belongs to this program,
               so a name that derives no key is a mistake rather than
               somebody else's variable. */
            return cf_text_fail(err, CF_E_KEY, origin, line, 0, CF_REASON_KEY,
                                "'%S' is not a usable name", name, namelen);
        }
        cf_fmt(at, sizeof at, "%s:%u", origin, line);
        if (!out->text(out->ctx, key, klen, val, vallen, at)) {
            return cf_error_set(err, CF_E_MEMORY, key, at, "could not record '%s'",
                                key);
        }
        ++line;
    }
    return CF_TRUE;
}

#else /* !CF_WITH_DOTENV */

cf_bool cf_lex_dotenv(const char* text, size_t n, const char* origin,
                      const cf_keymap* map, const cf_entry_sink* out, cf_error* err) {
    (void)text;
    (void)n;
    (void)map;
    (void)out;
    return cf_error_set(err, CF_E_CAPABILITY, NULL, origin,
                        "this build was compiled without CF_WITH_DOTENV");
}

#endif /* CF_WITH_DOTENV */
