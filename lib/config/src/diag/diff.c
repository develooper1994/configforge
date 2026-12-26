/*
 * diff.c - what changed between two configurations. C89.
 *
 * The question after a reload, and the one a log line should answer
 * without anyone reading two dumps side by side: which keys changed,
 * from what to what, and where the new value came from. Both key spaces
 * are sorted, so it is one pass over each.
 *
 * A value that stayed the same but now comes from somewhere else is a
 * change too. The configuration means the same thing and its provenance
 * does not, and provenance is what this library is for: a port that was
 * the default and is now written in a file is one edit away from being
 * different, and that file is the one to look at.
 */

#include "configforge/configforge.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_define.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include <string.h>

static cf_bool diff_same_origin(const cf_candidate* x, const cf_candidate* y) {
    if (x->source != y->source) {
        return CF_FALSE;
    }
    if ((x->at == NULL) || (y->at == NULL)) {
        return ((x->at == NULL) && (y->at == NULL)) ? CF_TRUE : CF_FALSE;
    }
    return (strcmp(x->at, y->at) == 0) ? CF_TRUE : CF_FALSE;
}

size_t cf_diff(const cf_config* before, const cf_config* after, cf_diff_fn fn,
               void* ctx) {
    const cf_config*   a = before;
    const cf_config*   b = after;
    const cf_keyspace* ka;
    const cf_keyspace* kb;
    size_t             i = 0;
    size_t             j = 0;
    size_t             na;
    size_t             nb;
    size_t             changes = 0;

    if ((a == NULL) || (b == NULL)) {
        return 0;
    }
    ka = cf_keys(a);
    kb = cf_keys(b);
    na = cf_ks_count(ka);
    nb = cf_ks_count(kb);

    while ((i < na) || (j < nb)) {
        const cf_entry*     ea = (i < na) ? cf_ks_at(ka, i) : NULL;
        const cf_entry*     eb = (j < nb) ? cf_ks_at(kb, j) : NULL;
        const cf_entry*     e;
        const cf_candidate* x = NULL;
        const cf_candidate* y = NULL;
        cf_change           kind;
        int                 cmp = 0;

        /* Each branch tests the pointer it uses, so that what the loop
           condition guarantees is visible to -Wnull-dereference too. */
        if ((ea != NULL) && (eb != NULL)) {
            cmp = cf_cmp_bytes(ea->key, ea->keylen, eb->key, eb->keylen);
        }
        if ((ea != NULL) && ((eb == NULL) || (cmp < 0))) {
            e = ea;
            x = ea->selected;
            ++i;
        } else if ((eb != NULL) && ((ea == NULL) || (cmp > 0))) {
            e = eb;
            y = eb->selected;
            ++j;
        } else if ((ea != NULL) && (eb != NULL)) {
            e = ea;
            x = ea->selected;
            y = eb->selected;
            ++i;
            ++j;
        } else {
            break;
        }

        if (x == NULL) {
            if (y == NULL) {
                continue; /* a key with no value on either side */
            }
            kind = CF_CHANGE_ADDED;
        } else if (y == NULL) {
            kind = CF_CHANGE_REMOVED;
        } else if (!cf_value_equal(&x->value, &y->value)) {
            kind = CF_CHANGE_VALUE;
        } else if (!diff_same_origin(x, y)) {
            kind = CF_CHANGE_ORIGIN;
        } else {
            continue;
        }
        ++changes;
        if ((fn != NULL) && !fn(ctx, e->key, e->keylen, kind, x, y)) {
            break;
        }
    }
    return changes;
}

/* Whether the key is a secret in `a` or in `b`: the entry the key is of, by the
   predicate every output uses (D-84). The walk above passes the key, not
   the entry, so it is found again here in the keyspace it came from. */
static cf_bool diff_secret(const cf_config* a, const cf_config* b, const char* key,
                           size_t klen) {
    /* Of either: what the key was before is no less a secret for a contract that has
       forgotten it. */
    return (cfi_entry_secret(cf_defs(a), cf_ks_find(cf_keys(a), key, klen)) ||
            cfi_entry_secret(cf_defs(b), cf_ks_find(cf_keys(b), key, klen)))
               ? CF_TRUE
               : CF_FALSE;
}

/* ------------------------------------------------------------------ *
 * As text
 * ------------------------------------------------------------------ */

typedef struct diff_text {
    char*            buf;
    size_t           cap;
    size_t           at;
    const cf_config* a;
    const cf_config* b;
} diff_text;

/* The name of the source `k` came from, "?" when there is none.
   cf_live's "key-changed" events name sources the same way. */
const char* cfi_source_name(const cf_config* c, const cf_candidate* k) {
    const cf_source* s = cfi_cand_source(cf_sources(c), k);

    return ((s != NULL) && (s->name != NULL)) ? s->name : "?";
}

/* As explain() shows a value, and redacted as explain() redacts it: a
   reload log is a diagnostic like any other. */
static void diff_put_value(diff_text* t, const cf_value* v, cf_bool secret) {
    char   tmp[CF_KEY_MAX];
    size_t n;

    if (secret != CF_FALSE) {
        t->at = (v->type == CF_TYPE_TEXT)
                    ? cf_fmt_append(t->buf, t->cap, t->at, "<sensitive, %zu bytes>",
                                    v->u.t.n)
                    : cf_fmt_append(t->buf, t->cap, t->at, "<sensitive>");
        return;
    }
    if (v->type == CF_TYPE_TEXT) {
        t->at = cf_fmt_append(t->buf, t->cap, t->at, "\"");
        t->at = cfi_fmt_shown(t->buf, t->cap, t->at, v->u.t.p, v->u.t.n);
        t->at = cf_fmt_append(t->buf, t->cap, t->at, "\"");
        return;
    }
    n = cf_value_to_text(v, tmp, sizeof tmp);
    if (n == 0u) {
        t->at = cf_fmt_append(t->buf, t->cap, t->at, "<unprintable>");
    } else {
        t->at = cf_fmt_append(t->buf, t->cap, t->at, "%s", tmp);
    }
}

static void diff_put_origin(diff_text* t, const cf_config* c, const cf_candidate* k) {
    t->at = cf_fmt_append(t->buf, t->cap, t->at, "%s", cfi_source_name(c, k));
    if (k->at != NULL) {
        t->at = cf_fmt_append(t->buf, t->cap, t->at, " ");
        t->at = cfi_fmt_shown(t->buf, t->cap, t->at, k->at, strlen(k->at));
    }
}

static cf_bool diff_line(void* ctx, const char* key, size_t klen, cf_change kind,
                         const cf_candidate* before, const cf_candidate* after) {
    diff_text* t      = (diff_text*)ctx;
    cf_bool    secret = diff_secret(t->a, t->b, key, klen);

    t->at = cf_fmt_append(t->buf, t->cap, t->at, "%S: ", key, klen);
    switch (kind) {
    case CF_CHANGE_ADDED:
        t->at = cf_fmt_append(t->buf, t->cap, t->at, "added, ");
        diff_put_value(t, &after->value, secret);
        t->at = cf_fmt_append(t->buf, t->cap, t->at, " (");
        diff_put_origin(t, t->b, after);
        t->at = cf_fmt_append(t->buf, t->cap, t->at, ")");
        break;
    case CF_CHANGE_REMOVED:
        t->at = cf_fmt_append(t->buf, t->cap, t->at, "removed, was ");
        diff_put_value(t, &before->value, secret);
        t->at = cf_fmt_append(t->buf, t->cap, t->at, " (");
        diff_put_origin(t, t->a, before);
        t->at = cf_fmt_append(t->buf, t->cap, t->at, ")");
        break;
    case CF_CHANGE_VALUE:
        if (secret != CF_FALSE) {
            /* Not even two lengths: a changed length is a fact about
               the secret, and "changed" is all a log needs. */
            t->at = cf_fmt_append(t->buf, t->cap, t->at, "changed, <sensitive>");
        } else {
            diff_put_value(t, &before->value, CF_FALSE);
            t->at = cf_fmt_append(t->buf, t->cap, t->at, " -> ");
            diff_put_value(t, &after->value, CF_FALSE);
        }
        t->at = cf_fmt_append(t->buf, t->cap, t->at, " (");
        diff_put_origin(t, t->b, after);
        t->at = cf_fmt_append(t->buf, t->cap, t->at, ")");
        break;
    case CF_CHANGE_ORIGIN:
        diff_put_value(t, &after->value, secret);
        t->at = cf_fmt_append(t->buf, t->cap, t->at, ", now from ");
        diff_put_origin(t, t->b, after);
        t->at = cf_fmt_append(t->buf, t->cap, t->at, ", was from ");
        diff_put_origin(t, t->a, before);
        break;
    }
    t->at = cf_fmt_append(t->buf, t->cap, t->at, "\n");
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * As JSON Lines
 * ------------------------------------------------------------------ */

typedef struct diff_json {
    cf_sink          out;
    const cf_config* a;
    const cf_config* b;
} diff_json;

static void diff_json_origin(cf_sink* out, const char* name, const cf_config* c,
                             const cf_candidate* k) {
    cf_sink_fmt(out, ", \"%s\": {\"source\": ", name);
    cf_sink_json_string(out, cfi_source_name(c, k), strlen(cfi_source_name(c, k)));
    if (k->at != NULL) {
        cf_sink_puts(out, ", \"at\": ");
        cf_sink_json_string(out, k->at, strlen(k->at));
    }
    cf_sink_putc(out, '}');
}

static cf_bool diff_json_line(void* ctx, const char* key, size_t klen, cf_change kind,
                              const cf_candidate* before, const cf_candidate* after) {
    static const char* const kinds[] = {"added", "removed", "value", "origin"};
    diff_json*               j       = (diff_json*)ctx;
    cf_bool                  secret  = diff_secret(j->a, j->b, key, klen);

    cf_sink_puts(&j->out, "{\"key\": ");
    cf_sink_json_string(&j->out, key, klen);
    cf_sink_fmt(&j->out, ", \"change\": \"%s\"", kinds[kind]);
    if (secret != CF_FALSE) {
        /* As the text says it: changed, and nothing about to what. */
        cf_sink_puts(&j->out, ", \"sensitive\": true");
    } else {
        if (before != NULL) {
            cf_sink_puts(&j->out, ", \"before\": ");
            cf_sink_json_value(&j->out, &before->value);
        }
        if (after != NULL) {
            cf_sink_puts(&j->out, ", \"after\": ");
            cf_sink_json_value(&j->out, &after->value);
        }
    }
    if (after != NULL) {
        diff_json_origin(&j->out, "from", j->b, after);
    }
    if ((before != NULL) && (kind != CF_CHANGE_VALUE)) {
        diff_json_origin(&j->out, "was_from", j->a, before);
    }
    cf_sink_puts(&j->out, "}\n");
    return CF_TRUE;
}

size_t cf_diff_json(const cf_config* before, const cf_config* after, char* buf,
                    size_t cap) {
    diff_json j;

    cf_sink_init(&j.out, buf, (buf == NULL) ? 0 : cap);
    j.a = before;
    j.b = after;
    (void)cf_diff(before, after, diff_json_line, &j);
    cf_sink_terminate(&j.out);
    return j.out.len;
}

size_t cf_diff_text(const cf_config* before, const cf_config* after, char* buf,
                    size_t cap) {
    const cf_config* a = before;
    const cf_config* b = after;
    diff_text        t;

    /* No buffer is measuring, whatever the capacity says. */
    if (buf == NULL) {
        cap = 0;
    }
    if (cap > 0u) {
        buf[0] = '\0';
    }
    t.buf = buf;
    t.cap = cap;
    t.at  = 0;
    t.a   = a;
    t.b   = b;
    (void)cf_diff(a, b, diff_line, &t);
    if (cap > 0u) {
        buf[(t.at < cap) ? t.at : (cap - 1u)] = '\0';
    }
    return t.at;
}
