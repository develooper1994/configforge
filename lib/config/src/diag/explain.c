/*
 * explain.c - rendering the provenance chain. C89.
 */

#include "configforge/cf_explain.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_define.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_port.h"
#include "configforge/cf_source.h"
#include "configforge/cf_value.h"

#include <string.h>

#define CF_COL_SOURCE 12
#define CF_COL_VALUE 22

static const cf_source* candidate_origin(const cf_source_view* sv,
                                         const cf_candidate*   c) {
    const cf_source* result = NULL;

    if ((sv != NULL) && (c != NULL)) {
        if ((c->origin > 0) && ((size_t)c->origin <= sv->count)) {
            const cf_source* origin = sv->items[(size_t)c->origin - 1u];
            if ((origin != NULL) && (origin->rank == c->source)) {
                result = origin;
            }
        }
    }
    return result;
}

const cf_source* cfi_cand_source(const cf_source_view* sv, const cf_candidate* c) {
    const cf_source* result = candidate_origin(sv, c);

    if ((result == NULL) && (sv != NULL) && (c != NULL)) {
        size_t i;
        for (i = 0; i < sv->count; ++i) {
            const cf_source* item = sv->items[i];
            if ((item != NULL) && (item->rank == c->source)) {
                result = item;
                break;
            }
        }
    }
    return result;
}

/* Whether `s` may have given `c`: the source its origin names, or, with no
   origin (an inherited value, a default), any source of its rank, so that
   no source of that rank is called absent on a guess. */
static cf_bool cand_from(const cf_source_view* sv, const cf_candidate* c,
                         const cf_source* s) {
    cf_bool result = CF_FALSE;

    if (c->source == s->rank) {
        const cf_source* origin = candidate_origin(sv, c);
        result = ((origin == NULL) || (origin == s)) ? CF_TRUE : CF_FALSE;
    }
    return result;
}

/* To column `to`, and always by at least one space: a source name or a
   value as wide as its column ran into the next one - "features.inifalse"
   - which is a column nobody can read. */
static size_t pad(char* buf, size_t cap, size_t at, size_t to) {
    if (to <= at) {
        to = at + 1u;
    }
    while (at < to) {
        if ((at + 1u) < cap) {
            buf[at] = ' ';
        }
        ++at;
    }
    return at;
}

static size_t explain_value(char* buf, size_t cap, size_t at, const cf_value* v,
                            cf_bool secret) {
    char   tmp[CF_KEY_MAX];
    size_t n;

    if (secret != CF_FALSE) {
        return (v->type == CF_TYPE_TEXT)
                   ? cf_fmt_append(buf, cap, at, "<sensitive, %zu bytes>", v->u.t.n)
                   : cf_fmt_append(buf, cap, at, "<sensitive>");
    }
    if (v->type == CF_TYPE_TEXT) {
        /* From the value itself: a text may be longer than any room here. */
        at = cf_fmt_append(buf, cap, at, "\"");
        at = cfi_fmt_shown(buf, cap, at, v->u.t.p, v->u.t.n);
        return cf_fmt_append(buf, cap, at, "\"");
    }
    n = cf_value_to_text(v, tmp, sizeof tmp);
    if (n == 0u) {
        return cf_fmt_append(buf, cap, at, "<unprintable>");
    }
    return cf_fmt_append(buf, cap, at, "%s", tmp);
}

static cf_bool is_secret(const cf_defset* ds, const cf_entry* e) {
    return cfi_entry_secret(ds, e);
}

static size_t explain_entry(const cf_keyspace* ks, const cf_entry* e,
                            const cf_source_view* sv, const cf_defset* ds, char* buf,
                            size_t cap, size_t at) {
    const cf_candidate* c;
    size_t              line;
    cf_bool             secret = is_secret(ds, e);

    at = cf_fmt_append(buf, cap, at, "%s", e->key);
    if (e->selected != NULL) {
        at = cf_fmt_append(buf, cap, at, " = ");
        at = explain_value(buf, cap, at, &e->selected->value, secret);
        at = cf_fmt_append(buf, cap, at, "  (%s)\n",
                           cf_type_name(e->selected->value.type));
    } else {
        at = cf_fmt_append(buf, cap, at, " = <no value>\n");
    }

    for (c = e->chain; c != NULL; c = c->next) {
        const cf_source* s        = cfi_cand_source(sv, c);
        const char*      original = cf_ks_original_key(ks, c);

        at   = cf_fmt_append(buf, cap, at, "  ");
        line = at;
        at   = cf_fmt_append(buf, cap, at, "%s", (s != NULL) ? s->name : "?");
        at   = pad(buf, cap, at, line + CF_COL_SOURCE);

        line = at;
        at   = explain_value(buf, cap, at, &c->value, secret);
        at   = pad(buf, cap, at, line + CF_COL_VALUE);

        at = cf_fmt_append(buf, cap, at, "%s", cf_outcome_name(c->outcome));
        if (c->reason != NULL) {
            at = cf_fmt_append(buf, cap, at, ": ");
            at = cfi_fmt_shown(buf, cap, at, c->reason, strlen(c->reason));
        }
        if (original != NULL) {
            at = cf_fmt_append(buf, cap, at, ", written as %s", original);
        }
        /* A value made from others says what it was made from; each key
           it names explains its own part. Not for a secret, whose
           template may hold literal parts of it. */
        if ((c->written != NULL) && ((c->flags & CF_CAND_TEMPLATE) == 0u) && !secret) {
            at = cf_fmt_append(buf, cap, at, ", from \"");
            at = cfi_fmt_shown(buf, cap, at, c->written, strlen(c->written));
            at = cf_fmt_append(buf, cap, at, "\"");
        }
        if (c->at != NULL) {
            at = cf_fmt_append(buf, cap, at, "   ");
            at = cfi_fmt_shown(buf, cap, at, c->at, strlen(c->at));
        }
        at = cf_fmt_append(buf, cap, at, "\n");
    }

    /* Sources with no candidate for this key are listed too. "cli: not
       present" is how a reader learns which option they could pass,
       and a chain that only shows what exists cannot answer "why is
       my flag not taking effect". */
    if (sv != NULL) {
        size_t j;
        for (j = 0; j < sv->count; ++j) {
            const cf_source* s       = sv->items[j];
            int              present = 0;

            if (s == NULL) {
                continue;
            }
            for (c = e->chain; c != NULL; c = c->next) {
                if (cand_from(sv, c, s) == CF_TRUE) {
                    present = 1;
                    break;
                }
            }
            if (!present) {
                at   = cf_fmt_append(buf, cap, at, "  ");
                line = at;
                at   = cf_fmt_append(buf, cap, at, "%s", s->name);
                at   = pad(buf, cap, at, line + CF_COL_SOURCE);
                at   = cf_fmt_append(buf, cap, at, "not present\n");
            }
        }
    }
    return at;
}

size_t cf_ks_explain(const cf_keyspace* ks, const cf_source_view* sv, const char* key,
                     size_t keylen, char* buf, size_t cap) {
    return cf_ks_explain_redacted(ks, sv, NULL, key, keylen, buf, cap);
}

size_t cf_ks_inspect(const cf_keyspace* ks, const cf_source_view* sv, char* buf,
                     size_t cap) {
    return cf_ks_inspect_redacted(ks, sv, NULL, buf, cap);
}

size_t cf_ks_explain_redacted(const cf_keyspace* ks, const cf_source_view* sv,
                              const cf_defset* ds, const char* key, size_t keylen,
                              char* buf, size_t cap) {
    const cf_entry* e = cf_ks_find(ks, key, keylen);
    size_t          at;

    /* No buffer is measuring, whatever the capacity says. */
    if (buf == NULL) {
        cap = 0;
    }
    if ((buf != NULL) && (cap > 0u)) {
        buf[0] = '\0';
    }
    if (e == NULL) {
        return 0;
    }
    at = explain_entry(ks, e, sv, ds, buf, cap, 0);
    if ((buf != NULL) && (cap > 0u)) {
        buf[(at < cap) ? at : (cap - 1u)] = '\0';
    }
    return at;
}

size_t cf_ks_inspect_redacted(const cf_keyspace* ks, const cf_source_view* sv,
                              const cf_defset* ds, char* buf, size_t cap) {
    size_t at = 0;
    size_t i;

    if (buf == NULL) {
        cap = 0;
    }
    if ((buf != NULL) && (cap > 0u)) {
        buf[0] = '\0';
    }
    if (ks == NULL) {
        return 0;
    }
    for (i = 0; i < cf_ks_count(ks); ++i) {
        at = explain_entry(ks, cf_ks_at(ks, i), sv, ds, buf, cap, at);
    }

    /* Two different findings, and conflating them wastes the more
       important one.

       A source that supplied nothing is usually just empty: a command
       line with no options, or a file that does not exist. Worth a
       quiet line, because it is also what a misspelled environment
       prefix looks like.

       A source that supplied values and won none of them is the
       dangerous case. Someone is editing a file that has no effect,
       and nothing else in a configuration system would ever say so. */
    if ((sv != NULL) && (sv->count > 0u)) {
        unsigned short supplied[CF_MAX_SOURCES];
        unsigned short wins[CF_MAX_SOURCES];
        size_t         first;
        size_t         j;

        /* The counters are a window of CF_MAX_SOURCES sources, not a
           limit: each window runs the same scan for its own sources and
           appends its notes, so every source is named, in order. */
        for (first = 0; first < sv->count; first += CF_MAX_SOURCES) {
            size_t nsrc = sv->count - first;

            if (nsrc > CF_MAX_SOURCES) {
                nsrc = CF_MAX_SOURCES;
            }
            (void)memset(supplied, 0, sizeof supplied);
            (void)memset(wins, 0, sizeof wins);

            for (i = 0; i < cf_ks_count(ks); ++i) {
                const cf_entry*     e = cf_ks_at(ks, i);
                const cf_candidate* c;
                for (c = e->chain; c != NULL; c = c->next) {
                    for (j = 0; j < nsrc; ++j) {
                        if ((sv->items[first + j] != NULL) &&
                            (cand_from(sv, c, sv->items[first + j]) == CF_TRUE)) {
                            if (supplied[j] < 0xFFFFu) {
                                ++supplied[j];
                            }
                            if ((c->outcome == CF_OUT_SELECTED) &&
                                (wins[j] < 0xFFFFu)) {
                                ++wins[j];
                            }
                            /* With no origin, every source of the rank may
                               have given it: none is called empty. */
                            if (c->origin > 0) {
                                break;
                            }
                        }
                    }
                }
            }
            for (j = 0; j < nsrc; ++j) {
                if (sv->items[first + j] == NULL) {
                    continue;
                }
                if (supplied[j] == 0u) {
                    at = cf_fmt_append(buf, cap, at,
                                       "note: source '%s' supplied nothing\n",
                                       sv->items[first + j]->name);
                } else if (wins[j] == 0u) {
                    at = cf_fmt_append(buf, cap, at,
                                       "note: source '%s' supplied %u values and "
                                       "won none; every one is shadowed\n",
                                       sv->items[first + j]->name,
                                       (unsigned)supplied[j]);
                } else {
                    /* every other case needs nothing */
                }
            }
        }
    }

    if ((buf != NULL) && (cap > 0u)) {
        buf[(at < cap) ? at : (cap - 1u)] = '\0';
    }
    return at;
}
