/*
 * embed.c - texts of a document that are documents themselves (embed.h, D-268). C89.
 *
 * An opened document is a table of the tree it was a text of, in that text's place,
 * so that a path goes into it as into any other.
 */

#include "embed.h"
#include "configforge/cf_numeric.h"

#include "codec.h"
#include "edit_out.h"
#include "edit_tree.h"
#include "../say.h"

#include <stdio.h>
#include <string.h>

void em_init(em_set* s, const char* cmd) {
    memset(s, 0, sizeof *s);
    s->cmd = cmd;
}

/* Whether `path` is `in` or goes into it. */
static cf_bool em_within(const char* path, const char* in) {
    const size_t n = strlen(in);

    return (strncmp(path, in, n) == 0 && (path[n] == '/' || path[n] == '\0'))
               ? CF_TRUE
               : CF_FALSE;
}

/* An outer document's path is shorter than one that goes into it, so the rules are in
   the order of their paths' lengths. */
static cf_bool em_add(em_set* s, cf_arena* ar, char* what, cf_bool promote) {
    const char* eq = strrchr(what, '=');
    em_rule**   at = &s->rules;
    em_rule*    r;

    if (eq == NULL || eq[1] == '\0' || *what != '/') {
        return CF_FALSE;
    }
    what[eq - what] = '\0';

    r = (em_rule*)cf_arena_calloc(ar, sizeof *r);
    if (r == NULL) {
        s->nomem = CF_TRUE; /* em_ready says so */
        return CF_TRUE;
    }
    r->path    = what;
    r->format  = eq + 1;
    r->promote = promote;
    while (*at != NULL && strlen((*at)->path) <= strlen(what)) {
        at = &(*at)->next;
    }
    r->next = *at;
    *at     = r;
    return CF_TRUE;
}

int em_option(em_set* s, cf_arena* ar, const char* arg, char* value) {
    if (strcmp(arg, "--decode") == 0 || strcmp(arg, "--promote") == 0) {
        return (value != NULL &&
                em_add(s, ar, value, (arg[2] == 'p') ? CF_TRUE : CF_FALSE))
                   ? 1
                   : -1;
    }
    if (strcmp(arg, "--embedded-depth") != 0) {
        return 0;
    }
    if (value == NULL || s->depth != NULL) {
        return -1;
    }
    s->depth = value;
    return 1;
}

/* `--embedded-depth`'s number: without the option 1 with a rule and 0 without. False
   for what is none. */
static cf_bool em_depth(const em_set* s, unsigned* n) {
    const char* p     = s->depth;
    cf_u64      depth = 0u;

    *n = (s->rules != NULL) ? 1u : 0u;
    if (p == NULL) {
        return CF_TRUE;
    }
    if (strcmp(p, "auto") == 0) {
        *n = EM_DEPTH_MAX;
        return CF_TRUE;
    }
    if (!cf_text_to_u64(p, strlen(p), &depth, NULL) || depth > EM_DEPTH_MAX) {
        return CF_FALSE;
    }
    *n = (unsigned)depth;
    return CF_TRUE;
}

/* One rule's codec and depth, with those before it done. */
static int em_check(const em_set* s, em_rule* r, unsigned most) {
    const em_rule* o;
    int            rc = codec_named(r->format, &r->codec);

    if (rc == 0 && !r->promote) {
        rc = codec_writes(r->codec); /* it is written back as what it was */
    }
    r->depth = 1u;
    for (o = s->rules; rc == 0 && o != r; o = o->next) {
        if (strcmp(o->path, r->path) == 0) {
            fprintf(stderr, "%s: %s is named twice\n", s->cmd, r->path);
            return 2;
        }
        if (em_within(r->path, o->path)) {
            ++r->depth;
        }
    }
    if (rc == 0 && r->depth > most) {
        fprintf(stderr, "%s: %s is %u documents deep, and the embedded depth is %u; ",
                s->cmd, r->path, r->depth, most);
        fprintf(stderr, "--embedded-depth takes a number up to %u, or auto\n",
                EM_DEPTH_MAX);
        rc = 2;
    }
    return rc;
}

int em_ready(em_set* s) {
    unsigned most;
    em_rule* r;

    if (s->nomem) {
        fprintf(stderr, "%s: out of memory\n", s->cmd);
        return 2;
    }
    if (!em_depth(s, &most)) {
        fprintf(stderr, "%s: --embedded-depth takes a number up to %u, or auto\n",
                s->cmd, EM_DEPTH_MAX);
        return 2;
    }
    for (r = s->rules; r != NULL; r = r->next) {
        const int rc = em_check(s, r, most);

        if (rc != 0) {
            return rc;
        }
    }
    fprintf(stderr, "%s: embedded depth: ", s->cmd);
    if (most == 0u) {
        fputs("N=0 (outer document only)\n", stderr);
        return 0;
    }
    if (s->depth != NULL && strcmp(s->depth, "auto") == 0) {
        fprintf(stderr, "N=auto, %u at most", most);
    } else {
        fprintf(stderr, "N=%u", most);
    }
    fprintf(stderr,
            " (each text opened is read once more; at most %lu, and %lu MiB of "
            "them)\n",
            EM_DOCS_MAX, (unsigned long)(EM_BYTES_MAX >> 20));
    return 0;
}

/* `node`, which `rule` says is a document, remembered. */
static em_open* em_note(em_set* s, cf_arena* ar, cv_node* node, const em_rule* rule) {
    em_open* o = (em_open*)cf_arena_calloc(ar, sizeof *o);

    if (o == NULL) {
        fprintf(stderr, "%s: out of memory\n", s->cmd);
        return NULL;
    }
    o->node = node;
    o->rule = rule;
    o->next = s->open;
    s->open = o;
    return o;
}

/* "app.yaml:/data/app.json", what the inner document's messages call it. */
static const char* em_name(cf_arena* ar, const cv_tree* t, const char* path) {
    const char*  outer = (t->file->name != NULL) ? t->file->name : "";
    const size_t n     = strlen(outer);
    const size_t m     = strlen(path);
    char*        name  = (char*)cf_arena_alloc(ar, n + m + 2u);

    if (name != NULL) {
        memcpy(name, outer, n);
        name[n] = ':';
        memcpy(name + n + 1u, path, m);
        name[n + 1u + m] = '\0';
    }
    return name;
}

/* Whether what was read is one line, for a format that can be written as one. */
static void em_line(em_rule* r, const cf_value* v) {
    const char*  p = v->u.t.p;
    const size_t n = v->u.t.n;

    r->end  = (n != 0u && p[n - 1u] == '\n') ? CF_TRUE : CF_FALSE;
    r->line = ((r->codec->caps & CF_CODEC_COMPACT) != 0u && n > 1u &&
               memchr(p, '\n', n - 1u) == NULL)
                  ? CF_TRUE
                  : CF_FALSE;
}

/* The text `n` as the document `r` says it is. */
static int em_read(em_set* s, cv_tree* t, em_rule* r, cv_node* n) {
    static cf_error err = CF_ERROR_INIT; /* the frames stay under 2 KB */
    cv_tree         made;
    cf_blob         blob;
    em_open*        o;
    const char*     name = em_name(t->ar, t, r->path);
    int             rc;

    if (s->docs == EM_DOCS_MAX || n->value.u.t.n > EM_BYTES_MAX - s->bytes) {
        fprintf(stderr,
                "%s: %s is not opened: that would be more than %lu documents or %lu "
                "MiB of them\n",
                s->cmd, r->path, EM_DOCS_MAX, (unsigned long)(EM_BYTES_MAX >> 20));
        return 2;
    }
    ++s->docs;
    s->bytes += n->value.u.t.n;
    cf_blob_mem(&blob, n->value.u.t.p, n->value.u.t.n, (name != NULL) ? name : r->path);
    rc = cv_read_beside(t, &blob, r->codec, &made, &err);
    if (rc != 0) {
        em_refused(s, &err, blob.name, r->codec);
        return rc;
    }
    made.root->name = n->name;
    made.root->nlen = n->nlen;
    if (!cv_adopt(t, n->parent, made.root, n)) {
        fprintf(stderr, "%s: out of memory\n", s->cmd);
        return 2;
    }
    r->opened = CF_TRUE;
    em_line(r, &n->value);
    s->reached = (r->depth > s->reached) ? r->depth : s->reached;
    o          = em_note(s, t->ar, made.root, r);
    if (o == NULL) {
        return 2;
    }
    o->was     = n->value;
    o->textual = n->textual;
    o->whole   = s->anew ? CF_FALSE : CF_TRUE;
    return 0;
}

int em_into(em_set* s, cv_tree* t, cf_bool some) {
    static cf_error err = CF_ERROR_INIT; /* the frames stay under 2 KB */
    em_rule*        r;
    int             rc = 0;

    for (r = s->rules; rc == 0 && r != NULL; r = r->next) {
        cv_node* n = NULL;

        cf_error_clear(&err);
        if (et_find(t, r->path, &n, &err) != 0) {
            if (some && err.code != (int)CF_E_MEMORY) {
                continue; /* em_all asks whether another has it */
            }
            fprintf(stderr, "%s: ", s->cmd);
            tool_line(stderr, err.message);
            return 2;
        }
        if (n->kind == CVN_VALUE && n->value.type == CF_TYPE_TEXT) {
            rc = em_read(s, t, r, n);
        } else if (some && n->kind == CVN_TABLE) {
            r->table = CF_TRUE;
        } else {
            fprintf(stderr, "%s: %s of %s is %s, and only a text is opened\n", s->cmd,
                    r->path, (t->file->name != NULL) ? t->file->name : "the document",
                    et_kind(n));
            rc = 2;
        }
    }
    return rc;
}

int em_all(const em_set* s) {
    const em_rule* r;

    for (r = s->rules; r != NULL; r = r->next) {
        if (!r->opened) {
            fprintf(stderr, "%s: no document has a text at %s\n", s->cmd, r->path);
            return 2;
        }
        if (r->table && !r->promote) {
            fprintf(stderr,
                    "%s: %s is a text in one document and a table in another; "
                    "--promote makes it a table\n",
                    s->cmd, r->path);
            return 2;
        }
    }
    return 0;
}

cf_bool em_follow(em_set* s, const cv_tree* part, const char* path) {
    static cf_error err = CF_ERROR_INIT; /* the frames stay under 2 KB */
    const em_rule*  r;

    for (r = s->rules; r != NULL; r = r->next) {
        cv_node* n = NULL;

        if (r->promote || !em_within(path, r->path) || strcmp(path, r->path) == 0) {
            continue; /* itself taken, it is the node that was opened */
        }
        if (et_find(part, r->path, &n, &err) != 0 ||
            em_note(s, part->ar, n, r) == NULL) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

const cf_codec* em_codec(const em_set* s, const cv_node* n, const cf_codec* outer) {
    for (; n != NULL; n = n->parent) {
        const em_open* o = s->open;

        while (o != NULL && o->node != n) {
            o = o->next;
        }
        if (o != NULL) {
            return o->rule->codec;
        }
    }
    return outer;
}

void em_promoted(const em_set* s, const cf_codec* to) {
    const em_rule* r;

    for (r = s->rules; r != NULL; r = r->next) {
        if (r->promote && r->opened) {
            codec_notes(s->cmd, to, r->codec, r->path);
        }
    }
}

void em_refused(const em_set* s, const cf_error* err, const char* name,
                const cf_codec* codec) {
    fprintf(stderr, "%s: ", s->cmd);
    if (!s->quiet || err->code == (int)CF_E_MEMORY) {
        tool_line(stderr, err->message);
        return;
    }
    fprintf(stderr, "%s:%lu:%lu: this is no %s; what is wrong with it is not shown, ",
            name, (unsigned long)err->where.line, (unsigned long)err->where.col,
            codec->name);
    fputs("since that can quote the document: codec check says it\n", stderr);
}

/* Whether `n` is still in the document `root`. */
static cf_bool em_in(const cv_node* n, const cv_node* root) {
    for (; n != NULL && !n->left_out; n = n->parent) {
        if (n == root) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* Whether the text it was opened from still says all that is in it. */
static cf_bool em_same(const em_open* o, cv_tree* t) {
    static cf_error err = CF_ERROR_INIT; /* the frames stay under 2 KB */
    /* A format that can write a word without quotes means something by them. */
    const cf_bool bare =
        ((o->rule->codec->caps & CF_CODEC_COMPACT) != 0u) ? CF_TRUE : CF_FALSE;
    cv_tree again;
    cf_blob blob;

    if (!o->whole) {
        return CF_FALSE;
    }
    cf_blob_mem(&blob, o->was.u.t.p, o->was.u.t.n, o->rule->path);
    return (cv_read_beside(t, &blob, o->rule->codec, &again, &err) == 0 &&
            et_same(t, again.root, o->node, bare))
               ? CF_TRUE
               : CF_FALSE;
}

/* `out`, written as one line, with the line feed at its end there was. */
static cf_bool em_ended(cf_arena* ar, cf_blob* out) {
    char* p = (char*)cf_arena_alloc(ar, out->n + 1u);

    if (p == NULL) {
        return CF_FALSE;
    }
    memcpy(p, out->p, out->n);
    p[out->n] = '\n';
    out->p    = p;
    ++out->n;
    return CF_TRUE;
}

/* `o` written into its text, as a document of its own meanwhile. */
static int em_write(const em_set* s, const em_open* o, cv_tree* t) {
    cv_node* const n      = o->node;
    cv_node* const parent = n->parent;
    char* const    name   = n->name;
    const size_t   nlen   = n->nlen;
    cv_tree        inner  = *t;
    cf_blob        out;

    if (em_same(o, t)) {
        n->value   = o->was;
        n->textual = o->textual;
    } else {
        int rc;

        codec_notes(s->cmd, o->rule->codec, o->rule->codec, o->rule->path);
        inner.root = n;
        n->parent  = NULL;
        n->name    = NULL;
        n->nlen    = 0u;
        rc         = eo_encode(&inner, o->rule->codec, s->cmd, o->rule->path,
                               o->rule->line ? CF_ENCODE_COMPACT : 0u, &out);
        n->parent  = parent;
        n->name    = name;
        n->nlen    = nlen;
        if (rc == 0 && o->rule->line && o->rule->end && !em_ended(t->ar, &out)) {
            fprintf(stderr, "%s: out of memory\n", s->cmd);
            rc = 2;
        }
        if (rc != 0) {
            return rc;
        }
        cf_value_text(&n->value, out.p, out.n);
        n->textual = CF_FALSE;
    }
    n->kind  = CVN_VALUE;
    n->first = NULL;
    n->last  = NULL;
    return 0;
}

/* The deepest of the documents in `root` that are not texts yet, or NULL. */
static em_open* em_deepest(const em_set* s, const cv_node* root) {
    em_open* most = NULL;
    em_open* o;

    for (o = s->open; o != NULL; o = o->next) {
        if (!o->closed && !o->rule->promote && (most == NULL || o->deep > most->deep) &&
            em_in(o->node, root)) {
            most = o;
        }
    }
    return most;
}

/* An outer document is written when those in it are texts, wherever an operation has
   put them: from the deepest up. */
int em_close(em_set* s, cv_tree* t, const cv_node* root) {
    em_open* o;
    int      rc = 0;

    for (o = s->open; o != NULL; o = o->next) {
        const cv_node* n = o->node;

        for (o->deep = 0ul; n != NULL; n = n->parent) {
            ++o->deep;
        }
    }
    for (o = em_deepest(s, root); rc == 0 && o != NULL; o = em_deepest(s, root)) {
        rc        = em_write(s, o, t);
        o->closed = CF_TRUE;
    }
    return rc;
}

void em_say(const em_set* s) {
    if (s->rules != NULL) {
        fprintf(stderr, "%s: %lu embedded document(s) opened, %u deep\n", s->cmd,
                s->docs, s->reached);
    }
}
