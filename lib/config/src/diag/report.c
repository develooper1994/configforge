/*
 * report.c - the provenance report, written and replayed. C89.
 *
 * The report is not a diagnostic dump. It is a complete serialisation
 * of the key space, which is what lets the same artifact serve three
 * consumers: Doctor compares two of them, a foreign adapter produces
 * one, and the library itself reads one back as a source.
 *
 * That third use is the reason the schema is worth this much care. A
 * dump could be regenerated when its shape changed; a source format
 * cannot.
 */

#include "configforge/configforge.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_platform.h"
#include "configforge/cf_report.h"
#include "configforge/cf_version.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_define.h"
#include "configforge/cf_error.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_REPORT

/* ------------------------------------------------------------------ *
 * Writing
 *
 * JSON is emitted directly rather than through the codec's event
 * encoder, because a report is not the document the key space
 * describes: it is a description *of* the key space, with a candidate
 * chain under every key. Routing it through cf_doc_emit would mean
 * inventing a document whose shape happens to match the schema, and
 * then keeping two things in step forever.
 * ------------------------------------------------------------------ */

static void report_quote_z(cf_sink* out, const char* z) {
    if (z == NULL) {
        cf_sink_puts(out, "null");
    } else {
        cf_sink_json_string(out, z, strlen(z));
    }
}

static void report_z_field(cf_sink* out, const char* prefix, const char* value) {
    cf_sink_puts(out, prefix);
    report_quote_z(out, value);
}

/* FNV-1a over the value's canonical text, or SipHash-2-4 of it under
   the program's digest key (D-85). Its job is to answer "did this
   secret change" without revealing what it changed to, in a report
   that is meant to be safe to keep; only the keyed one resists being
   tested against guesses. */
static void report_digest(cf_sink* out, const cf_value* v, const cf_defset* ds) {
    char text[32];
    /* The function the fingerprint also takes a secret by: what this
       report shows of one is all the fingerprint does. */
    size_t n = cf_ks_secret_digest_text(v, (ds != NULL) ? ds->digest_key : NULL, text,
                                        sizeof text);
    cf_sink_fmt(out, ", \"digest\": \"%S\"", text, n);
}

static void report_default(cf_sink* out, const cf_def* d) {
    size_t i;
    if (d->list_mode == CF_LIST_NONE) {
        cf_sink_json_value(out, &d->default_value);
        return;
    }
    cf_sink_putc(out, '[');
    for (i = 0; i < d->list_default_count; ++i) {
        if (i != 0) {
            cf_sink_puts(out, ", ");
        }
        cf_sink_json_value(out, &d->list_defaults[i]);
    }
    cf_sink_putc(out, ']');
}

static void report_definition(cf_sink* out, const cf_def* d, const cf_def* list,
                              cf_report_mode mode, cf_bool secret) {
    if (d == NULL) {
        cf_sink_puts(out, "null");
        return;
    }
    cf_sink_fmt(out,
                "{ \"type\": \"%s\", \"required\": %s, \"sensitive\": %s, "
                "\"deprecated\": %s",
                cf_type_name(d->type),
                ((d->flags & CF_REQUIRED) != 0) ? "true" : "false",
                (secret != CF_FALSE) ? "true" : "false",
                ((d->flags & CF_DEPRECATED) != 0) ? "true" : "false");
    if (d->replaced_by != NULL) {
        /* An added field, as "written" is: schema 1 readers skip it. */
        report_z_field(out, ", \"replaced_by\": ", d->replaced_by);
    }
    if (d->has_default && (mode == CF_REPORT_FULL || secret == CF_FALSE)) {
        cf_sink_puts(out, ", \"default\": ");
        report_default(out, d);
    }
    if (list != NULL) {
        report_z_field(out, ", \"list\": { \"key\": ", list->key);
        cf_sink_fmt(out, ", \"merge\": \"%s\", \"separator\": ",
                    list->list_mode == CF_LIST_APPEND ? "append" : "replace");
        if (list->list_separator == 0) {
            cf_sink_puts(out, "null");
        } else {
            char separator[2];
            separator[0] = list->list_separator;
            separator[1] = '\0';
            report_quote_z(out, separator);
        }
        if (list->replaced_by != NULL) {
            report_z_field(out, ", \"replaced_by\": ", list->replaced_by);
        }
        cf_sink_puts(out, " }");
    }
    if (d->has_range && d->type == CF_TYPE_INT) {
        cf_sink_fmt(out, ", \"min\": %I, \"max\": %I", d->imin, d->imax);
    }
    if (d->step != 0) {
        cf_sink_fmt(out, ", \"step\": %I", d->step);
    }
    if (d->unit != NULL && d->unit->name != NULL && d->unit->name[0] != '\0') {
        report_z_field(out, ", \"unit\": ", d->unit->name);
    }
    if (d->description != NULL) {
        report_z_field(out, ", \"description\": ", d->description);
    }
    if (d->policy != NULL) {
        /* The policy travels with the report so an audit can answer
           "what may set this key" without the program that wrote it. */
        int i;
        cf_sink_puts(out, ", \"policy\": [");
        for (i = 0; d->policy[i] != NULL; ++i) {
            if (i > 0) {
                cf_sink_puts(out, ", ");
            }
            report_quote_z(out, d->policy[i]);
        }
        cf_sink_putc(out, ']');
    }
    cf_sink_putc(out, '}');
}

/* The file a location names: "app.ini:14:3" is app.ini. Read from the
   right, so a drive letter keeps its colon. */
static cf_bool report_file_of(const char* at, char* out, size_t cap) {
    size_t n = strlen(at), cut = n, fields = 0;

    while (fields < 2) {
        size_t i = cut;
        while (i > 0 && cf_is_digit((unsigned char)at[i - 1])) {
            --i;
        }
        if (i == cut || i == 0 || at[i - 1] != ':') {
            break;
        }
        cut = i - 1;
        ++fields;
    }
    if (cut == 0 || cut + 1 > cap) {
        return CF_FALSE;
    }
    memcpy(out, at, cut);
    out[cut] = '\0';
    return CF_TRUE;
}

/* For a source that read a document: the format it was read as and how
   that was chosen (D-73) - "named", "extension" or "content". Added to the
   source's entry: schema 1 readers ignore it, and a report without it is
   older. Nothing for any other source, and for a file not yet read. */
static void report_format(cf_sink* out, const cf_source* s) {
    static const char* const how_names[] = {"none", "named", "extension", "content"};
    cf_detect_how            how         = CF_DETECT_NONE;
    const char*              format      = cf_source_file_format(s, &how);
    const char*              encoding    = cf_source_file_encoding(s);
    const char*              compression = cf_source_file_compression(s);

    if (format == NULL || (int)how < 1 || (int)how > 3) {
        return;
    }
    report_z_field(out, ", \"format\": ", format);
    report_z_field(out, ", \"format_how\": ", how_names[(int)how]);
    /* Only when it is not UTF-8, so the report of a UTF-8 file is what it
       was (D-108). */
    if (encoding != NULL && strcmp(encoding, "utf-8") != 0) {
        report_z_field(out, ", \"encoding\": ", encoding);
    }
    if (compression != NULL) {
        report_z_field(out, ", \"compression\": ", compression);
    }
}

static void report_candidate(cf_sink* out, const cf_candidate* c,
                             const cf_source_view* sv, const cf_def* d,
                             cf_report_mode mode, const cf_keyspace* ks,
                             const cf_defset* ds, cf_bool predicted, cf_bool secret) {
    const cf_source* s        = cfi_cand_source(sv, c);
    const char*      original = cf_ks_original_key(ks, c);
    cf_bool          redact   = (mode == CF_REPORT_BLIND) && (secret);
    cf_refusal       refusal  = CF_CAND_REFUSAL(c);
    /* A predicted blind report needs what failed and where, not an
       unusable value. Leave accepted values and observed reports alone. */
    cf_bool mask_refusal = predicted && mode == CF_REPORT_BLIND && d != NULL &&
                           c->outcome == CF_OUT_REJECTED && refusal != CF_REFUSAL_NONE;

    report_z_field(out, "{ \"source\": ", (s != NULL) ? s->name : "?");
    cf_sink_puts(out, ", \"present\": true");
    if ((c->flags & CF_CAND_LIST_RESULT) != 0) {
        cf_sink_puts(out, ", \"synthesized\": true");
    }
    if ((c->flags & CF_CAND_PINNED) != 0) {
        cf_sink_puts(out, ", \"pinned\": true");
    }
    /* Which candidate is a declared default, said by the candidate: the
       source a report names is found by rank, and a caller's own source
       at the defaults' rank, or a derived configuration's stand-in,
       answers to it. An aggregate list count is a result, not a
       default, even when a default fed it. */
    if ((c->flags & CF_CAND_DEFAULT) != 0 && (c->flags & CF_CAND_LIST_RESULT) == 0) {
        cf_sink_puts(out, ", \"declared_default\": true");
    }
    if (original != NULL) {
        report_z_field(out, ", \"written_key\": ", original);
    }

    if (redact) {
        /* Presence, origin, length and a digest. Every value-blind
           Doctor rule works on exactly this, which is how a production
           report can be audited without leaving the secret in it. */
        char   tmp[CF_VALUE_TEXT_MAX];
        size_t n = c->value.type == CF_TYPE_TEXT
                       ? c->value.u.t.n
                       : cf_value_to_text(&c->value, tmp, sizeof tmp);
        cf_sink_fmt(out, ", \"redacted\": true, \"length\": %zu", n);
        report_digest(out, &c->value, ds);
    } else if (!mask_refusal) {
        cf_sink_puts(out, ", \"value\": ");
        cf_sink_json_value(out, &c->value);
        if (secret) {
            /* A full report carries the digest too, so that Doctor never
               has to make one it has no key for. */
            report_digest(out, &c->value, ds);
        }
    }
    if (c->at != NULL) {
        report_z_field(out, ", \"at\": ", c->at);
    }
    /* For a secret that came from a file: whether everyone on the
       machine can read that file. Recorded here because this is the
       only point where the file is at hand - Doctor reads reports from
       other machines and must never look at its own disk to judge them.
       Absent when the platform cannot say. */
    if (d != NULL && secret != CF_FALSE && c->at != NULL && s != NULL &&
        s->vt != NULL &&
        (strcmp(s->vt->kind, "file") == 0 || strcmp(s->vt->kind, "dir") == 0 ||
         strcmp(s->vt->kind, "dotenv") == 0)) {
        char path[CF_PLATFORM_NAME_MAX];
        int  wr = -1;

        if (report_file_of(c->at, path, sizeof path)) {
            char* shown = strrchr(path, '(');

            wr = cf_platform_world_readable(path);
            /* "app.toml.gz (gzip)" is app.toml.gz (D-200). */
            if (wr < 0 && shown != NULL && shown > path + 1 && shown[-1] == ' ') {
                shown[-1] = '\0';
                wr        = cf_platform_world_readable(path);
            }
        }
        if (wr >= 0) {
            cf_sink_fmt(out, ", \"world_readable\": %s", (wr > 0) ? "true" : "false");
        }
    }
    if (c->outcome != CF_OUT_SELECTED) {
        report_z_field(out, ", \"outcome\": ", cf_outcome_name(c->outcome));
    }
    if (c->reason != NULL) {
        report_z_field(
            out, ", \"reason\": ", mask_refusal ? cf_refusal_text(refusal) : c->reason);
        /* The kind, where the library decided one. A reader that sees it
           knows the reason is the library's own for that kind - for a
           sensitive key a fixed wording that quotes nothing - which a
           reason from a 1.4.0 library, or earlier, cannot promise. An
           added field: schema 1 readers ignore it. */
        if (refusal != CF_REFUSAL_NONE) {
            report_z_field(out, ", \"reason_kind\": ", cf_refusal_name(refusal));
        }
    }
    /* What a value with references was written as (D-10), redacted with
       the value it made. An added field: schema 1 readers ignore it. */
    if (c->written != NULL && (c->flags & CF_CAND_TEMPLATE) == 0 && !redact &&
        !mask_refusal) {
        report_z_field(out, ", \"written\": ", c->written);
    }
    cf_sink_putc(out, '}');
}

/* One key's object - its definition, every candidate, the winner - as
   the report writes it under "keys", and as cf_report_key_write writes
   it alone. `e` may be NULL for a key nobody supplied. `read` is 1 or
   0 when the configuration tracks reads, and -1, writing nothing, when
   it does not. */
static void report_key(cf_sink* out, const cf_keyspace* ks, const cf_entry* e,
                       const cf_def* d, const cf_defset* ds, const cf_source_view* sv,
                       cf_report_mode mode, const char* indent, int read,
                       cf_bool predicted) {
    const cf_candidate* c;
    cf_bool             first = CF_TRUE;
    cf_def              projected;
    const cf_def* list = d != NULL ? cf_defset_list(ds, d->key, strlen(d->key)) : NULL;
    cf_bool       secret = CF_FALSE;

    if (e != NULL) {
        secret = cfi_entry_secret(ds, e);
    } else if (d != NULL) {
        secret = cfi_named_secret(d, d->key, strlen(d->key), d->type);
    } else {
        /* neither: a key that is asked for and is not there */
    }
    if (list != NULL && e != NULL && d->list_mode == CF_LIST_NONE &&
        strcmp(d->key, e->key) != 0) {
        projected = *d;
        for (c = e->chain; c != NULL; c = c->next) {
            if ((c->flags & CF_CAND_DEFAULT) != 0) {
                projected.has_default   = CF_TRUE;
                projected.default_value = c->value;
                break;
            }
        }
        d = &projected;
    }
    cf_sink_fmt(out, "{\n%s  \"definition\": ", indent);
    report_definition(out, d, list, mode, secret);
    /* A key nobody defined, kept as the secret its name is a typo of
       (D-84): which one, a key name and not a value. An added field. */
    if (d == NULL && e != NULL && e->chain != NULL &&
        (e->chain->flags & CF_CAND_SECRET_LIKE) != 0) {
        const cf_def* like =
            cfi_defset_nearest_secret(ds, NULL, 0, e->key, e->keylen, NULL);
        if (like != NULL) {
            cf_sink_puts(out, ",\n");
            cf_sink_puts(out, indent);
            report_z_field(out, "  \"like\": ", like->key);
        }
    } else if (d == NULL && secret != CF_FALSE) {
        /* Its own name says so (D-329). */
        cf_sink_puts(out, ",\n");
        cf_sink_puts(out, indent);
        report_z_field(out, "  \"like\": ", e->key);
    } else {
        /* a key that is no secret by its name */
    }
    cf_sink_fmt(out, ",\n%s  \"candidates\": [", indent);

    /* Nothing is dropped from the chain: a shadowed or refused
       candidate is the whole point of the artifact. */
    for (c = (e != NULL) ? e->chain : NULL; c != NULL; c = c->next) {
        if (!first) {
            cf_sink_putc(out, ',');
        }
        cf_sink_fmt(out, "\n%s    ", indent);
        report_candidate(out, c, sv, d, mode, ks, ds, predicted, secret);
        first = CF_FALSE;
    }
    cf_sink_fmt(out, "\n%s  ],\n%s  \"selected\": ", indent, indent);
    if (e != NULL && e->selected != NULL) {
        const cf_source* s = cfi_cand_source(sv, e->selected);
        report_z_field(out, "{ \"source\": ", (s != NULL) ? s->name : "?");
        report_z_field(out, ", \"reason\": ",
                       (e->selected->flags & CF_CAND_LIST_RESULT) != 0
                           ? e->selected->reason
                           : "highest precedence with a usable value");
        cf_sink_puts(out, " }");
    } else {
        cf_sink_puts(out, "null");
    }
    if (read >= 0) {
        cf_sink_fmt(out, ",\n%s  \"read\": %s", indent, read ? "true" : "false");
    }
    cf_sink_fmt(out, "\n%s}", indent);
}

size_t cf_report_key_write(const cf_keyspace* ks, const cf_defset* ds,
                           const cf_source_view* sv, const char* key, size_t keylen,
                           cf_report_mode mode, char* buf, size_t cap) {
    cf_sink         out;
    const cf_entry* e = NULL;
    size_t          i;

    cf_sink_init(&out, buf, cap);
    if (ks == NULL || key == NULL ||
        (mode != CF_REPORT_BLIND && mode != CF_REPORT_FULL)) {
        cf_sink_terminate(&out);
        return 0;
    }
    for (i = 0; i < cf_ks_count(ks); ++i) {
        const cf_entry* x = cf_ks_at(ks, i);
        if (x->keylen == keylen && memcmp(x->key, key, keylen) == 0) {
            e = x;
            break;
        }
    }
    cf_sink_fmt(&out, "{ \"configforge_key\": %d, \"key\": ", CF_REPORT_SCHEMA);
    cf_sink_json_string(&out, key, keylen);
    cf_sink_puts(&out, ", \"value\": ");
    report_key(&out, ks, e, (ds != NULL) ? cf_defset_find(ds, key, keylen) : NULL, ds,
               sv, mode, "", -1, CF_FALSE);
    cf_sink_puts(&out, " }\n");
    cf_sink_terminate(&out);
    return out.len;
}

/* Required definitions with no candidate belong in a predicted report:
   Doctor's existing required-key rule reads selected:null. This writes
   metadata only; it never inserts a value into the configuration. */
static const cf_def* report_next_missing(const cf_keyspace* ks, const cf_defset* ds,
                                         size_t* index) {
    while (*index < cf_defset_count(ds)) {
        const cf_def* d = cf_defset_at(ds, *index);
        size_t        n = strlen(d->key);

        ++*index;
        if ((d->flags & CF_REQUIRED) == 0 || cfi_member_key(d->key) ||
            cf_ks_find(ks, d->key, n) != NULL) {
            continue;
        }
        if (d->list_mode != CF_LIST_NONE) {
            char   key[CF_KEY_MAX];
            size_t length = cf_fmt(key, sizeof key, "%s.count", d->key);

            /* The projected definition on a list's count carries REQUIRED. */
            if (length < sizeof key && cf_ks_find(ks, key, length) != NULL) {
                continue;
            }
        }
        return d;
    }
    return NULL;
}

/* cf_report_info as 1.0 has it: the smallest a caller may pass. A member
   after `generated` is read only where info->size reaches it. */
#define REPORT_INFO_SIZE_1_0 (offsetof(cf_report_info, generated) + sizeof(const char*))
#define REPORT_INFO_SIZE_PREDICTED                                                     \
    (offsetof(cf_report_info, predicted) + sizeof(cf_bool))

size_t cf_report_write(const cf_keyspace* ks, const cf_defset* ds,
                       const cf_source_view* sv, const cf_report_info* info, char* buf,
                       size_t cap) {
    return cfi_report_reads(ks, ds, sv, info, NULL, NULL, buf, cap);
}

size_t cfi_report_reads(const cf_keyspace* ks, const cf_defset* ds,
                        const cf_source_view* sv, const cf_report_info* info,
                        const cf_refcount* reads, const cf_misread_log* misreads,
                        char* buf, size_t cap) {
    cf_sink        out;
    size_t         i;
    cf_report_mode mode;
    cf_bool        predicted;

    cf_sink_init(&out, buf, cap);
    if (ks == NULL || (info != NULL && (info->size < REPORT_INFO_SIZE_1_0 ||
                                        (info->mode != CF_REPORT_BLIND &&
                                         info->mode != CF_REPORT_FULL)))) {
        cf_sink_terminate(&out);
        return 0;
    }
    mode = (info != NULL) ? info->mode : CF_REPORT_BLIND;
    predicted =
        info != NULL && info->size >= REPORT_INFO_SIZE_PREDICTED && info->predicted;

    cf_sink_fmt(&out, "{\n  \"configforge_report\": %d,\n  \"mode\": \"%s\",\n",
                CF_REPORT_SCHEMA, (mode == CF_REPORT_FULL) ? "full" : "blind");
    report_z_field(&out, "  \"profile\": ", (info != NULL) ? info->profile : NULL);
    if (predicted) {
        cf_sink_puts(&out, ",\n  \"predicted\": true");
    }
    report_z_field(&out, ",\n  \"application\": { \"name\": ",
                   (info != NULL) ? info->application : NULL);
    report_z_field(&out, ", \"version\": ", (info != NULL) ? info->app_version : NULL);
    cf_sink_puts(&out, " },\n");

    /* The compiled-in format set, so a report from a restricted build
       is distinguishable from one produced by a full build. Without it
       Doctor would read "this source was unreadable by that build" as
       real drift. */
    /* And the commit it was built from (D-40): two builds of a version
       are told apart. Added beside the version, which no reader of
       schema 1 objects to, so the schema number stays. */
    cf_sink_fmt(&out,
                "  \"library\": { \"version\": \"%s\", \"build\": ", cf_version());
    report_quote_z(&out, cf_build_id());
    report_z_field(&out, ", \"build_profile\": ", cf_build_profile());
    cf_sink_puts(&out, ", \"features\": [");
    for (i = 0; i < cf_codec_count(); ++i) {
        if (i > 0) {
            cf_sink_puts(&out, ", ");
        }
        report_quote_z(&out, cf_codec_at(i)->name);
    }
    /* And its limits (D-37, D-61): a report from a build with longer keys
       or deeper nesting says so, rather than leaving a reader to find a
       key it cannot hold. Beside the others, so schema 1 still holds. */
    cf_sink_fmt(&out,
                "], \"limits\": { \"key\": %d, \"message\": %d, \"path\": %d, "
                "\"depth\": %d }",
                (int)CF_KEY_MAX, (int)CF_MESSAGE_MAX, (int)CF_PATH_MAX,
                (int)CF_MAX_DEPTH);
    report_z_field(&out,
                   " },\n  \"generated\": ", (info != NULL) ? info->generated : NULL);
    /* The configuration's fingerprint (cf_fingerprint_text): one field to match
       a report to a log line or a trace. Added beside the others, which
       no reader of schema 1 objects to. */
    {
        char   fp[CFI_FP_TEXT_MAX];
        size_t len = cf_defset_fingerprint_text(ds, ks, fp, sizeof fp);
        cf_sink_puts(&out, ",\n  \"fingerprint\": \"");
        cf_sink_write(&out, fp, len);
        cf_sink_puts(&out, "\"");
    }
    cf_sink_puts(&out, ",\n");

    cf_sink_puts(&out, "  \"sources\": [");
    if (sv != NULL) {
        for (i = 0; i < sv->count; ++i) {
            if (sv->items[i] == NULL) {
                continue;
            }
            if (i > 0) {
                cf_sink_puts(&out, ", ");
            }
            report_z_field(&out, "{ \"name\": ", sv->items[i]->name);
            cf_sink_fmt(&out, ", \"kind\": \"%s\", \"rank\": %d",
                        (sv->items[i]->vt != NULL) ? sv->items[i]->vt->kind : "?",
                        sv->items[i]->rank);
            report_format(&out, sv->items[i]);
            cf_sink_puts(&out, " }");
        }
    }
    cf_sink_puts(&out, "],\n  \"keys\": {");

    {
        size_t missing = 0;
        size_t walk    = 0;
        size_t nkeys   = cf_ks_count(ks);
        for (i = 0;; ++i) {
            const cf_entry* e;
            const cf_def*   d;
            const char*     key;
            size_t          n;
            int             read = -1;

            if (i < nkeys) {
                e   = cf_ks_at(ks, i);
                key = e->key;
                n   = e->keylen;
                d   = cfi_defset_near(ds, key, n, &walk);
                if (reads != NULL) {
                    read = (cf_ref_get(&reads[i]) != 0) ? 1 : 0;
                }
            } else {
                d = predicted ? report_next_missing(ks, ds, &missing) : NULL;
                if (d == NULL) {
                    break;
                }
                e   = NULL;
                key = d->key;
                n   = strlen(key);
            }
            if (i > 0) {
                cf_sink_putc(&out, ',');
            }
            cf_sink_puts(&out, "\n    ");
            cf_sink_json_string(&out, key, n);
            cf_sink_puts(&out, ": ");
            report_key(&out, ks, e, d, ds, sv, mode, "    ", read, predicted);
        }
    }
    cf_sink_puts(&out, "\n  }");
    if (misreads != NULL) {
        size_t m, n = cfi_misread_count(misreads);

        cf_sink_puts(&out, ",\n  \"misreads\": [");
        for (m = 0; m < n; ++m) {
            const cf_misread_slot* sl = cfi_misread_at(misreads, m);

            cf_sink_puts(&out, (m > 0) ? ",\n    " : "\n    ");
            cf_sink_puts(&out, "{ \"key\": ");
            cf_sink_json_string(&out, sl->key, strlen(sl->key));
            cf_sink_fmt(&out, ", \"kind\": \"%s\", \"wanted\": \"%s\"",
                        (sl->kind == CF_MISREAD_UNDEFINED) ? "undefined" : "type",
                        cf_type_name((cf_type)sl->wanted));
            if (sl->kind == CF_MISREAD_TYPE) {
                cf_sink_fmt(&out, ", \"found\": \"%s\"",
                            cf_type_name((cf_type)sl->found));
            }
            cf_sink_puts(&out, " }");
        }
        cf_sink_puts(&out, (n > 0) ? "\n  ]" : "]");
    }
    cf_sink_puts(&out, "\n}\n");
    cf_sink_terminate(&out);
    return out.len;
}

/* ------------------------------------------------------------------ *
 * JSON Schema
 *
 * The definitions as an editor reads them (Design.md, section 41): a
 * file that names the schema gets completion, inline documentation and
 * validation as it is typed, from the contract the program already
 * declared, with no plugin.
 *
 * Two choices differ from a literal reading of the mapping table.
 * "required" is not written: a key the program requires may come from
 * the environment or the command line, so a file without it is not
 * wrong, and a schema that said so would flag correct files. And a
 * sensitive key's default is not written, for the reason a blind report
 * omits its value.
 * ------------------------------------------------------------------ */

typedef struct schema_ctx {
    const cf_defset* ds;
    cf_sink*         out;
    cf_bool          closed;
    cf_error*        err;
    cf_bool          failed;
    /* cf_schema_write_hover's texts, one per definition in
       cf_defset_at's order, or NULL for cf_schema_write (D-219). */
    const char* const* md;
} schema_ctx;

/* Every definition, then every open prefix, as one sequence: a level of
   the schema is made of both. */
static cf_bool schema_item(const schema_ctx* s, size_t i, const char** key, size_t* n,
                           const cf_def** d) {
    size_t count = cf_defset_count(s->ds);

    if (i < count) {
        *d   = cf_defset_at(s->ds, i);
        *key = (*d)->key;
        *n   = strlen(*key);
        return CF_TRUE;
    }
    i -= count;
    if (i < s->ds->open_count) {
        *d   = NULL;
        *key = s->ds->open_prefixes[i];
        *n   = strlen(*key);
        return CF_TRUE;
    }
    return CF_FALSE;
}

/* Strictly below the prefix (p, plen); everything is below the root. */
static cf_bool schema_under(const char* key, size_t n, const char* p, size_t plen) {
    if (plen == 0) {
        return CF_TRUE;
    }
    return (n > plen && memcmp(key, p, plen) == 0 && key[plen] == '.') ? CF_TRUE
                                                                       : CF_FALSE;
}

static const char* schema_segment(const char* key, size_t n, size_t plen,
                                  size_t* slen) {
    size_t a = (plen == 0) ? 0 : plen + 1;
    size_t b = a;

    while (b < n && key[b] != '.') {
        ++b;
    }
    *slen = b - a;
    return key + a;
}

/* A key against a name of a sealed set, the name followed by `tail` when
   that is not negative: below, at or above it in byte order. */
static int schema_cmp(const char* key, const char* name, size_t len, int tail) {
    const size_t n   = strlen(key);
    const int    cmp = cf_cmp_bytes(key, n < len ? n : len, name, len);

    if (cmp != 0) {
        return cmp;
    }
    if (tail < 0) {
        return (n > len) ? 1 : 0;
    }
    if (n == len || (unsigned char)key[len] < tail) {
        return -1;
    }
    return ((unsigned char)key[len] > tail || n > len + 1) ? 1 : 0;
}

/* The first definition of a sealed set whose key is not below that. */
static size_t schema_lower(const cf_defset* ds, const char* name, size_t len,
                           int tail) {
    size_t lo = 0, hi = ds->count;

    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        if (schema_cmp(ds->defs[mid].key, name, len, tail) < 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

/* The definition of exactly that name in a sealed set, or ds->count, and
   whether any lies under it. */
static size_t schema_named(const cf_defset* ds, const char* name, size_t len,
                           cf_bool* under) {
    const size_t at    = schema_lower(ds, name, len, -1);
    const size_t below = schema_lower(ds, name, len, '.');

    *under = (below < ds->count &&
              schema_under(ds->defs[below].key, strlen(ds->defs[below].key), name, len))
                 ? CF_TRUE
                 : CF_FALSE;
    return (at < ds->count && schema_cmp(ds->defs[at].key, name, len, -1) == 0)
               ? at
               : ds->count;
}

/* A sealed set's definitions under (p, plen) are one run in byte order: the
   smallest segment among them after `last`, a slice of `lastkey` up to its
   end, is found by search. NULL when there is none. */
static const char* schema_next(const cf_defset* ds, const char* p, size_t plen,
                               const char* lastkey, const char* last, size_t lastn,
                               const char** bestkey, size_t* bestn) {
    size_t i = 0;

    if (last != NULL) {
        i = schema_lower(ds, lastkey, (size_t)(last - lastkey) + lastn, -1);
    } else if (plen != 0) {
        i = schema_lower(ds, p, plen, '.');
    }
    while (i < ds->count) {
        const char*  key = ds->defs[i].key;
        const size_t n   = strlen(key);
        const char*  sg;
        size_t       sn, j;

        if (!schema_under(key, n, p, plen)) {
            break;
        }
        sg = schema_segment(key, n, plen, &sn);
        if (last != NULL && cf_cmp_bytes(sg, sn, last, lastn) <= 0) {
            const size_t len = (size_t)(sg - key) + sn;
            i                = (n == len) ? i + 1 : schema_lower(ds, key, len, '.' + 1);
            continue;
        }
        *bestkey = key;
        *bestn   = sn;
        /* A name this one starts with sorts before it, yet its keys sort
           after it where the next byte is below '.', as '-' is. */
        for (j = 1; j < sn; ++j) {
            const size_t len = (size_t)(sg - key) + j;
            cf_bool      under;
            if ((unsigned char)sg[j] < '.' &&
                (last == NULL || cf_cmp_bytes(sg, j, last, lastn) > 0) &&
                (schema_named(ds, key, len, &under) < ds->count || under)) {
                *bestn = j;
                break;
            }
        }
        return sg;
    }
    return NULL;
}

/* What is under that name, when it is the tables of a list: the key of a
   member in them or the prefix that opens them, both as "<name>.*". NULL
   when it is not; *open says whether a prefix opens them. */
static const char* schema_tables(const schema_ctx* s, const char* name, size_t len,
                                 cf_bool* open) {
    const cf_defset* ds    = s->ds;
    const char*      found = NULL;
    size_t           i     = ds->sealed ? schema_lower(ds, name, len, '.') : 0;

    *open = CF_FALSE;
    for (; found == NULL && i < ds->count; ++i) {
        const char* key = ds->defs[i].key;

        if (schema_under(key, strlen(key), name, len) && key[len + 1u] == '*') {
            found = key;
        } else if (ds->sealed) {
            break;
        } else {
            /* unsealed, they are in any order */
        }
    }
    for (i = 0; i < ds->open_count; ++i) {
        const char*  key = ds->open_prefixes[i];
        const size_t n   = strlen(key);

        if (schema_under(key, n, name, len) && key[len + 1u] == '*') {
            found = key;
            *open = (n == len + 2u) ? CF_TRUE : *open;
        }
    }
    return found;
}

static void schema_indent(cf_sink* out, int depth) {
    int i;
    for (i = 0; i < depth; ++i) {
        cf_sink_puts(out, "  ");
    }
}

/* The type of a property, with the null that it may be. */
static void schema_type(cf_sink* out, const char* name, unsigned flags) {
    cf_sink_fmt(out,
                ((flags & (unsigned)CF_NULLABLE) != 0u)
                    ? "{ \"type\": [\"%s\", \"null\"]"
                    : "{ \"type\": \"%s\"",
                name);
}

/* What each command is for, beside its name: the word that editors know. */
static void schema_commands(const schema_ctx* s, const cf_def* d) {
    const char*  dot = strrchr(d->key, '.');
    const size_t at  = (dot != NULL) ? ((size_t)(dot - d->key) + 1u) : 0u;
    char         name[CF_KEY_MAX];
    size_t       i;

    (void)memcpy(name, d->key, at);
    name[at] = '\0';
    if (!cfi_commands_told(s->ds, name)) {
        return;
    }
    cf_sink_puts(s->out, ", \"enumDescriptions\": [");
    for (i = 0u; d->allowed[i] != NULL; ++i) {
        const size_t n = at + cf_fmt(&name[at], sizeof(name) - at, "%s", d->allowed[i]);
        const cf_table_text* told =
            (n < sizeof name) ? cfi_table_text(s->ds, name, n) : NULL;

        cf_sink_puts(s->out, (i == 0u) ? "" : ", ");
        report_quote_z(s->out, (told != NULL) ? told->text : "");
    }
    cf_sink_puts(s->out, "]");
}

/* What the command line has for the key (D-295). */
static void schema_command(const schema_ctx* s, const cf_def* d) {
    const cf_argument* a = s->ds->arguments;

    if ((d->aliases != NULL) && (d->aliases[0] != NULL)) {
        size_t i;

        cf_sink_puts(s->out, ", \"x-alias\": [");
        for (i = 0; d->aliases[i] != NULL; ++i) {
            cf_sink_puts(s->out, (i == 0u) ? "" : ", ");
            report_quote_z(s->out, d->aliases[i]);
        }
        cf_sink_puts(s->out, "]");
    }
    if ((d->flags & (unsigned)CF_COUNTED) != 0u) {
        cf_sink_puts(s->out, ", \"x-counted\": true");
    }
    if ((d->flags & (unsigned)CF_COMMAND) != 0u) {
        cf_sink_puts(s->out, ", \"x-command\": true");
        schema_commands(s, d);
    }
    while ((a != NULL) && (strcmp(a->key, d->key) != 0)) {
        a = a->next;
    }
    if (a != NULL) {
        cf_value turn;

        cf_value_int(&turn, (cf_i64)a->turn);
        cf_sink_puts(s->out, ", \"x-argument\": ");
        (void)cf_sink_json_value(s->out, &turn);
    }
}

/* `md`, when set, is written as "markdownDescription" beside the
   description: what an editor that reads Markdown shows on hover
   (D-219). cf_schema_write never passes one, so its output is as it was. */
static void schema_annotations(const schema_ctx* s, const cf_def* d, const char* md) {
    cf_sink* const     out    = s->out;
    const cf_env_name* own    = cfi_env_next(s->ds, d->key, NULL);
    cf_bool            secret = ((d->flags & CF_SENSITIVE) != 0) ? CF_TRUE : CF_FALSE;

    if (d->description != NULL) {
        report_z_field(out, ", \"description\": ", d->description);
    }
    if (md != NULL) {
        report_z_field(out, ", \"markdownDescription\": ", md);
    }
    if ((d->flags & CF_DEPRECATED) != 0) {
        cf_sink_puts(out, ", \"deprecated\": true");
    }
    if (secret) {
        /* What JSON Schema has for "never shown back": an editor that
           honours it will not echo the value in hints. */
        cf_sink_puts(out, ", \"writeOnly\": true");
    }
    if ((secret == CF_FALSE) && ((d->flags & (unsigned)CF_NOT_SECRET) != 0u)) {
        cf_sink_puts(out, ", \"writeOnly\": false");
    }
    if ((d->flags & (unsigned)CF_FILE_RELATIVE) != 0u) {
        cf_sink_puts(out, ", \"x-file-relative\": true");
    }
    if ((d->flags & (unsigned)CF_HIDDEN) != 0u) {
        cf_sink_puts(out, ", \"x-hidden\": true");
    }
    if (d->policy != NULL && d->policy[0] != NULL) {
        size_t i;

        cf_sink_puts(out, ", \"x-sources\": [");
        for (i = 0; d->policy[i] != NULL; ++i) {
            cf_sink_puts(out, (i == 0) ? "" : ", ");
            report_quote_z(out, d->policy[i]);
        }
        cf_sink_puts(out, "]");
    }
    if (own != NULL) {
        cf_bool first = CF_TRUE;

        cf_sink_puts(out, ", \"x-env\": [");
        for (; own != NULL; own = cfi_env_next(s->ds, d->key, own)) {
            cf_sink_puts(out, first ? "" : ", ");
            report_quote_z(out, own->name);
            first = CF_FALSE;
        }
        cf_sink_puts(out, "]");
    }
    schema_command(s, d);
    if (d->has_default && !secret) {
        cf_sink_puts(out, ", \"default\": ");
        report_default(out, d);
    }
}

/* The key's CF_REL_MATCHES, which is a keyword of its own place. */
static void schema_pattern(schema_ctx* s, const cf_def* d) {
    const cf_rel* r = cfi_defset_pattern(s->ds, d->key);

    if (r != NULL) {
        report_z_field(s->out, ", \"pattern\": ", r->text);
    }
}

static void schema_scalar(schema_ctx* s, const cf_def* d, const char* md) {
    cf_sink* out = s->out;
    schema_type(out, cf_type_json_name(d->type), d->flags);
    if (d->unit != NULL && d->unit->name != NULL && d->unit->name[0] != '\0') {
        report_z_field(out, ", \"x-unit\": ", d->unit->name);
    }
    schema_annotations(s, d, md);
    if (d->has_range && d->type == CF_TYPE_INT) {
        cf_sink_fmt(out, ", \"minimum\": %I, \"maximum\": %I", d->imin, d->imax);
    }
    if (d->step != 0) {
        cf_sink_fmt(out, ", \"multipleOf\": %I", d->step);
    }
#if CF_WITH_REAL
    if (d->has_range && d->type == CF_TYPE_REAL) {
        char lo[CF_F64_DIGITS], hi[CF_F64_DIGITS];
        cf_f64_to_text(d->rmin, lo, sizeof lo);
        cf_f64_to_text(d->rmax, hi, sizeof hi);
        cf_sink_fmt(out, ", \"minimum\": %s, \"maximum\": %s", lo, hi);
    }
#endif
    if (d->type == CF_TYPE_TEXT) {
        if (d->min_len != 0) {
            cf_sink_fmt(out, ", \"minLength\": %zu", d->min_len);
        }
        if (d->max_len != 0) {
            cf_sink_fmt(out, ", \"maxLength\": %zu", d->max_len);
        }
        if (d->format != CF_FORMAT_NONE) {
            report_z_field(out, ", \"format\": ", cfi_text_format_name(d->format));
        }
        schema_pattern(s, d);
        if (d->allowed != NULL) {
            size_t i;
            cf_sink_puts(out, ", \"enum\": [");
            for (i = 0; d->allowed[i] != NULL; ++i) {
                cf_sink_puts(out, (i == 0) ? "" : ", ");
                report_quote_z(out, d->allowed[i]);
            }
            cf_sink_puts(out, "]");
        }
    }
    cf_sink_puts(out, " }");
}

static void schema_leaf(schema_ctx* s, const cf_def* d, const char* md) {
    cf_def item;
    if (d->list_mode == CF_LIST_NONE) {
        schema_scalar(s, d, md);
        return;
    }
    schema_type(s->out, "array", d->flags);
    if ((d->flags & CF_UNIQUE) != 0) {
        cf_sink_puts(s->out, ", \"uniqueItems\": true");
    }
    schema_annotations(s, d, md);
    cf_sink_puts(s->out, ", \"items\": ");
    item             = *d;
    item.list_mode   = CF_LIST_NONE;
    item.has_default = CF_FALSE;
    item.description = NULL;
    item.flags       = 0;
    schema_scalar(s, &item, NULL);
    cf_sink_puts(s->out, " }");
}

/* The type of a list of tables, and what a definition of its length says. */
static void schema_length(schema_ctx* s, const char* name, size_t len) {
    char          key[CF_KEY_MAX];
    const size_t  n = cf_fmt(key, sizeof key, "%S.count", name, len);
    const cf_def* d = (n < sizeof key) ? cfi_defset_exact(s->ds, key, n) : NULL;

    schema_type(s->out, "array", (d != NULL) ? d->flags : 0u);
    if (d != NULL) {
        const char* md = (s->md != NULL) ? s->md[(size_t)(d - s->ds->defs)] : NULL;

        schema_annotations(s, d, md);
        if (d->has_range && d->imin > 0) {
            cf_sink_fmt(s->out, ", \"minItems\": %I", d->imin);
        }
        if (d->has_range && d->imax < CF_I64_MAX) {
            cf_sink_fmt(s->out, ", \"maxItems\": %I", d->imax);
        }
    }
}

/* The schema that asks for `key`, and for its value where there is one: a
   table for every segment before the last, each required, so that an absent
   key does not pass (schema.c reads it back). */
static void schema_term(cf_sink* out, const char* key, const cf_value* value) {
    const size_t n     = strlen(key);
    size_t       plen  = 0;
    size_t       depth = 0;
    size_t       len;
    const char*  sg = schema_segment(key, n, plen, &len);

    while ((size_t)(sg - key) + len < n) {
        cf_sink_puts(out, "{ \"properties\": { ");
        cf_sink_json_string(out, sg, len);
        cf_sink_puts(out, ": ");
        plen = (size_t)(sg - key) + len;
        sg   = schema_segment(key, n, plen, &len);
        ++depth;
    }
    cf_sink_puts(out, "{ ");
    if (value != NULL) {
        cf_sink_puts(out, "\"properties\": { ");
        cf_sink_json_string(out, sg, len);
        cf_sink_puts(out, ": { \"const\": ");
        cf_sink_json_value(out, value);
        cf_sink_puts(out, " } }, ");
    }
    cf_sink_puts(out, "\"required\": [");
    cf_sink_json_string(out, sg, len);
    cf_sink_puts(out, "] }");
    /* back up the tables: the prefix ends before each segment closed */
    for (; depth > 0; --depth) {
        size_t start = plen;

        while (start > 0 && key[start - 1] != '.') {
            --start;
        }
        cf_sink_puts(out, " }, \"required\": [");
        cf_sink_json_string(out, key + start, plen - start);
        cf_sink_puts(out, "] }");
        plen = (start > 0) ? start - 1 : 0;
    }
}

/* A relation as a schema of its own, which stands in the root's allOf: its
   keys may be in any tables. */
static void schema_relation(cf_sink* out, const cf_rel* r) {
    const size_t in = (r->in != 0u) ? (r->in + 1u) : 0u; /* the table that says it */
    size_t       i;

    if (r->kind == CF_REL_AT_LEAST) {
        report_z_field(out, "{ \"x-configforge-atleast\": { \"key\": ", &r->key[in]);
        report_z_field(out, ", \"other\": ", &r->others[0][in]);
        cf_sink_puts(out, " } }");
        return;
    }
    if (r->kind == CF_REL_ONE_OF) {
        cf_sink_puts(out, "{ \"oneOf\": [");
        schema_term(out, &r->key[in], NULL);
        for (i = 0; i < r->count; ++i) {
            cf_sink_puts(out, ", ");
            schema_term(out, &r->others[i][in], NULL);
        }
        cf_sink_puts(out, "] }");
        return;
    }
    if (r->kind == CF_REL_AT_MOST_ONE) {
        /* Not two of them: one schema for each pair. */
        size_t j;

        for (i = 0; i < r->count; ++i) {
            for (j = i; j < r->count; ++j) {
                cf_sink_puts(out, (i == 0 && j == 0) ? "" : ",\n    ");
                cf_sink_puts(out, "{ \"not\": { \"allOf\": [");
                schema_term(out, &((i == 0) ? r->key : r->others[i - 1])[in], NULL);
                cf_sink_puts(out, ", ");
                schema_term(out, &r->others[j][in], NULL);
                cf_sink_puts(out, "] } }");
            }
        }
        return;
    }
    cf_sink_puts(out, "{ \"if\": ");
    schema_term(out, &r->key[in], (r->kind == CF_REL_IF_EQUALS) ? &r->value : NULL);
    cf_sink_puts(out, ", \"then\": ");
    if (r->count > 1) {
        cf_sink_puts(out, "{ \"allOf\": [");
    }
    for (i = 0; i < r->count; ++i) {
        cf_sink_puts(out, (i == 0) ? "" : ", ");
        schema_term(out, &r->others[i][in], NULL);
    }
    cf_sink_puts(out, (r->count > 1) ? "] } }" : " }");
}

/* The relations of the keys in the table p[0, plen), or of those in none. */
static void schema_relations(const schema_ctx* s, const char* p, size_t plen,
                             int depth) {
    const cf_rel* r;
    cf_bool       any = CF_FALSE;

    for (r = s->ds->relations; r != NULL; r = r->next) {
        const cf_def* d = cf_defset_find(s->ds, r->key, strlen(r->key));

        /* A pattern is written with its key. The value of a sensitive key is
           left out, as its default is, and with it what it is compared for. */
        if ((r->in != plen) || (strncmp(r->key, p, plen) != 0) ||
            (r->kind == CF_REL_MATCHES) ||
            ((r->kind == CF_REL_IF_EQUALS) && (d != NULL) &&
             ((d->flags & CF_SENSITIVE) != 0u))) {
            continue;
        }
        cf_sink_puts(s->out, ",\n");
        schema_indent(s->out, depth + (any ? 2 : 1));
        cf_sink_puts(s->out, any ? "" : "\"allOf\": [\n");
        if (!any) {
            schema_indent(s->out, depth + 2);
        }
        schema_relation(s->out, r);
        any = CF_TRUE;
    }
    if (any != CF_FALSE) {
        cf_sink_puts(s->out, "\n");
        schema_indent(s->out, depth + 1);
        cf_sink_puts(s->out, "]");
    }
}

/* The members of the object for the prefix (p, plen): its type, its
   properties in byte order of their names, the relations within it where it is a
   table of a list or a map, and whether it is closed.
   Each property is the smallest name after the previous one, found by
   a scan, so the definitions need not be sealed and no buffer is
   needed for a name: every name is a slice of a key that exists. */
static void schema_object(schema_ctx* s, const char* p, size_t plen, cf_bool open,
                          int depth) {
    cf_sink*    out     = s->out;
    const char* last    = NULL;
    const char* lastkey = NULL;
    size_t      lastn   = 0;
    cf_bool     first   = CF_TRUE;
    /* Once sealed the definitions are sorted and searched; what is left to
       scan is the open prefixes, or everything before that. */
    const size_t         scanned = s->ds->sealed ? cf_defset_count(s->ds) : 0;
    const cf_table_text* told    = (plen > 0u) ? cfi_table_text(s->ds, p, plen) : NULL;

    if (depth >= CF_MAX_DEPTH) {
        if (!s->failed) {
            cf_error_set(s->err, CF_E_KEY, NULL, NULL,
                         "the definitions nest deeper than %d levels", CF_MAX_DEPTH);
        }
        s->failed = CF_TRUE;
        return;
    }
    schema_indent(out, depth + 1);
    cf_sink_puts(out, "\"type\": \"object\",\n");
    if (told != NULL) {
        schema_indent(out, depth + 1);
        report_z_field(out, "\"description\": ", told->text);
        cf_sink_puts(out, ",\n");
    }
    schema_indent(out, depth + 1);
    cf_sink_puts(out, "\"properties\": {");

    for (;;) {
        const char*   best    = NULL;
        const char*   bestkey = NULL;
        size_t        bestn   = 0;
        const char*   tables;
        cf_bool       map;
        const cf_def* leaf   = NULL;
        size_t        leafi  = 0;
        cf_bool       below  = CF_FALSE;
        cf_bool       opened = CF_FALSE;
        size_t        clen;
        size_t        i;
        const char*   key;
        size_t        n;
        const cf_def* d;

        if (s->ds->sealed) {
            best = schema_next(s->ds, p, plen, lastkey, last, lastn, &bestkey, &bestn);
        }
        for (i = scanned; schema_item(s, i, &key, &n, &d); ++i) {
            size_t      sn;
            const char* sg;
            if (!schema_under(key, n, p, plen)) {
                continue;
            }
            sg = schema_segment(key, n, plen, &sn);
            if (last != NULL && cf_cmp_bytes(sg, sn, last, lastn) <= 0) {
                continue;
            }
            if (best == NULL || cf_cmp_bytes(sg, sn, best, bestn) < 0) {
                best    = sg;
                bestn   = sn;
                bestkey = key;
            }
        }
        if (best == NULL) {
            break;
        }
        /* The property's full name is the prefix of the key it came
           from, up to the end of its segment. */
        clen = (size_t)(best - bestkey) + bestn;
        if (s->ds->sealed) {
            const size_t at = schema_named(s->ds, bestkey, clen, &below);
            if (at < s->ds->count) {
                leaf  = &s->ds->defs[at];
                leafi = at;
            }
        }
        for (i = scanned; schema_item(s, i, &key, &n, &d); ++i) {
            if (n == clen && memcmp(key, bestkey, clen) == 0) {
                if (d != NULL) {
                    leaf  = d;
                    leafi = i;
                } else {
                    opened = CF_TRUE;
                }
            } else if (schema_under(key, n, bestkey, clen)) {
                below = CF_TRUE;
            }
        }

        tables = below ? schema_tables(s, bestkey, clen, &opened) : NULL;
        /* "<name>", which nothing stands beside: what each name has (D-290) */
        map = (best[0] == '<') ? CF_TRUE : CF_FALSE;

        if (map) {
            cf_sink_puts(out, "},\n");
            schema_indent(out, depth + 1);
            cf_sink_puts(out, "\"x-name\": ");
            cf_sink_json_string(out, best + 1, bestn - 2u);
            cf_sink_puts(out, ",\n");
            schema_indent(out, depth + 1);
            cf_sink_puts(out, "\"additionalProperties\": ");
        } else {
            cf_sink_puts(out, first ? "\n" : ",\n");
            schema_indent(out, depth + 2);
            cf_sink_json_string(out, best, bestn);
            cf_sink_puts(out, ": ");
        }
        if (leaf != NULL && !below && !opened) {
            schema_leaf(s, leaf, (s->md != NULL) ? s->md[leafi] : NULL);
        } else if (tables != NULL) {
            schema_length(s, bestkey, clen);
            cf_sink_puts(out, ", \"items\": {\n");
            schema_object(s, tables, clen + 2u, (open || opened) ? CF_TRUE : CF_FALSE,
                          depth + 2);
            cf_sink_puts(out, "\n");
            schema_indent(out, depth + 2);
            cf_sink_puts(out, "} }");
        } else {
            cf_sink_puts(out, "{\n");
            schema_object(s, bestkey, clen, (open || opened) ? CF_TRUE : CF_FALSE,
                          depth + 2);
            cf_sink_puts(out, "\n");
            schema_indent(out, depth + 2);
            cf_sink_puts(out, "}");
        }
        if (map) {
            return;
        }
        first   = CF_FALSE;
        last    = best;
        lastkey = bestkey;
        lastn   = bestn;
    }
    if (!first) {
        cf_sink_puts(out, "\n");
        schema_indent(out, depth + 1);
    }
    cf_sink_puts(out, "}");
    /* In a closed schema an opened prefix says so - true is JSON Schema's
       default, but written it survives a round trip through
       cf_defset_schema, which opens what says true. */
    if (s->closed) {
        cf_sink_puts(out, ",\n");
        schema_indent(out, depth + 1);
        cf_sink_puts(out, open ? "\"additionalProperties\": true"
                               : "\"additionalProperties\": false");
    }
    if ((plen > 0u) && ((p[plen - 1u] == '*') || (p[plen - 1u] == '>'))) {
        schema_relations(s, p, plen, depth);
    }
}

static size_t schema_write(const cf_defset* ds, const char* title, cf_bool closed,
                           const char* const* md, char* buf, size_t cap,
                           cf_error* err) {
    cf_sink    out;
    schema_ctx s;

    cf_sink_init(&out, buf, cap);
    if (ds == NULL) {
        cf_sink_terminate(&out);
        cf_error_set(err, CF_E_SOURCE, NULL, NULL, "no definitions to describe");
        return 0;
    }
    s.ds     = ds;
    s.out    = &out;
    s.closed = closed;
    s.err    = err;
    s.failed = CF_FALSE;
    s.md     = md;

    cf_sink_puts(
        &out, "{\n  \"$schema\": \"https://json-schema.org/draft/2020-12/schema\",\n");
    if (title != NULL) {
        report_z_field(&out, "  \"title\": ", title);
        cf_sink_puts(&out, ",\n");
    }
    schema_object(&s, "", 0, CF_FALSE, 0);
    schema_relations(&s, "", 0u, 0);
    cf_sink_puts(&out, "\n}\n");
    cf_sink_terminate(&out);
    if (s.failed) {
        if (buf != NULL && cap > 0) {
            buf[0] = '\0';
        }
        return 0;
    }
    return out.len;
}

size_t cf_schema_write(const cf_defset* ds, const char* title, cf_bool closed,
                       char* buf, size_t cap, cf_error* err) {
    return schema_write(ds, title, closed, NULL, buf, cap, err);
}

size_t cf_schema_write_hover(const cf_defset* ds, const char* title, cf_bool closed,
                             const char* const* md, char* buf, size_t cap,
                             cf_error* err) {
    return schema_write(ds, title, closed, md, buf, cap, err);
}

#else /* !CF_WITH_REPORT */

size_t cf_schema_write(const cf_defset* ds, const char* title, cf_bool closed,
                       char* buf, size_t cap, cf_error* err) {
    (void)ds;
    (void)title;
    (void)closed;
    if ((buf != NULL) && (cap > 0u)) {
        buf[0] = '\0';
    }
    (void)cf_error_set(
        err, CF_E_CAPABILITY, NULL, NULL,
        "a JSON Schema needs CF_WITH_REPORT, and this build was compiled "
        "without it");
    return 0;
}

size_t cf_schema_write_hover(const cf_defset* ds, const char* title, cf_bool closed,
                             const char* const* md, char* buf, size_t cap,
                             cf_error* err) {
    (void)md;
    return cf_schema_write(ds, title, closed, buf, cap, err);
}

size_t cf_report_key_write(const cf_keyspace* ks, const cf_defset* ds,
                           const cf_source_view* sv, const char* key, size_t keylen,
                           cf_report_mode mode, char* buf, size_t cap) {
    (void)ks;
    (void)ds;
    (void)sv;
    (void)key;
    (void)keylen;
    (void)mode;
    if ((buf != NULL) && (cap > 0u)) {
        buf[0] = '\0';
    }
    return 0;
}

/* Compiled without the report: nothing written, and a length of zero,
   which no report has - its opening brace alone is one byte. */
size_t cf_report_write(const cf_keyspace* ks, const cf_defset* ds,
                       const cf_source_view* sv, const cf_report_info* info, char* buf,
                       size_t cap) {
    return cfi_report_reads(ks, ds, sv, info, NULL, NULL, buf, cap);
}

size_t cfi_report_reads(const cf_keyspace* ks, const cf_defset* ds,
                        const cf_source_view* sv, const cf_report_info* info,
                        const cf_refcount* reads, const cf_misread_log* misreads,
                        char* buf, size_t cap) {
    (void)ks;
    (void)ds;
    (void)sv;
    (void)info;
    (void)reads;
    (void)misreads;
    if ((buf != NULL) && (cap > 0u)) {
        buf[0] = '\0';
    }
    return 0;
}

#endif /* CF_WITH_REPORT */

/* ================================================================== *
 * Report Replay
 * ================================================================== */

typedef struct replay_state {
    const char* path;
    unsigned    flags;
    cf_error    err;
    cf_bool     failed;
} replay_state;

/* The replay reader walks the report's own JSON with the ordinary
   codec and the ordinary flattener, into a scratch key space. What
   comes back is a flat map of the report's structure, which is then
   read for the selected value of every key. Parsing the report by hand
   would mean a second JSON reader that has to agree with the first. */
#if CF_WITH_REPORT

static cf_bool replay_load(const cf_source* s, cf_keyspace* ks) {
    replay_state*   st   = (replay_state*)s->ext;
    cf_arena*       ar   = cf_ks_arena(ks);
    const cf_codec* json = cf_codec_by_name("json");
    cf_keyspace     doc;
    cf_flatten      fl;
    cf_blob         blob;
    size_t          i;
    const cf_value* mode;

    st->failed = CF_FALSE;
    cf_error_clear(&st->err);

    if (json == NULL) {
        st->failed = CF_TRUE;
        return cf_error_set(&st->err, CF_E_CAPABILITY, NULL, st->path,
                            "replay needs JSON support; this build was "
                            "compiled without CF_WITH_JSON");
    }
    if (!cf_blob_file(&blob, ar, st->path, &st->err)) {
        if (cfi_source_excused(st->flags, st->path, &st->err)) {
            return CF_TRUE;
        }
        st->failed = CF_TRUE;
        return CF_FALSE;
    }
    if (!cf_ks_init(&doc, ar, 256) || !cf_flatten_init(&fl, &doc, 0)) {
        st->failed = CF_TRUE;
        return cf_error_set(&st->err, CF_E_MEMORY, NULL, st->path,
                            "no room to read '%s'", st->path);
    }
    if (!cf_flatten_decode(&fl, json, &blob, st->path, &st->err)) {
        st->failed = CF_TRUE;
        return CF_FALSE;
    }
    cf_ks_resolve(&doc);

    {
        const cf_value* schema = cf_ks_get(&doc, "configforge_report", 18);
        if (schema == NULL || schema->type != CF_TYPE_INT) {
            st->failed = CF_TRUE;
            return cf_error_set(&st->err, CF_E_SOURCE, NULL, st->path,
                                "'%s' is not a provenance report", st->path);
        }
        if (schema->u.i != CF_REPORT_SCHEMA) {
            st->failed = CF_TRUE;
            return cf_error_set(&st->err, CF_E_SOURCE, NULL, st->path,
                                "report schema %I, this build speaks %d", schema->u.i,
                                CF_REPORT_SCHEMA);
        }
    }
    mode = cf_ks_get(&doc, "mode", 4);
    if (mode == NULL || mode->type != CF_TYPE_TEXT ||
        strcmp(mode->u.t.p, "full") != 0) {
        /* A blind report has no values to replay. Refusing outright is
           the only honest answer: half a configuration would look like
           a whole one. */
        st->failed = CF_TRUE;
        return cf_error_set(&st->err, CF_E_CAPABILITY, NULL, st->path,
                            "'%s' is a value-blind report and cannot be "
                            "replayed; replay needs a full report",
                            st->path);
    }

    /* Every "keys.<key>.candidates.<n>.value" whose candidate carries
       no outcome is the selected one. */
    for (i = 0; i < cf_ks_count(&doc); ++i) {
        const cf_entry* e = cf_ks_at(&doc, i);
        const char*     k = e->key;
        size_t          n = e->keylen;
        size_t          klen;

        if (n < 6 || memcmp(k, "keys.", 5) != 0) {
            continue;
        }
        if (n < 6 + 6 || memcmp(k + n - 6, ".value", 6) != 0) {
            continue;
        }
        k += 5;
        n -= 5 + 6;

        /* Strip ".candidates.<n>" from the end. */
        {
            size_t j = n;
            while (j > 0 && k[j - 1] != '.') {
                --j;
            }
            if (j == 0 || !cf_is_digit((unsigned char)k[j])) {
                continue;
            }
            j -= 1;
            if (j < 11 || memcmp(k + j - 11, ".candidates", 11) != 0) {
                continue;
            }
            klen = j - 11;
        }
        if (klen == 0 || e->selected == NULL) {
            continue;
        }
        /* Only the candidate that won: a replay reproduces what the
           process was running, not every value it considered. */
        {
            char   probe[CF_KEY_MAX];
            size_t plen = e->keylen - 6;
            if (plen + 9 > sizeof probe) {
                continue;
            }
            memcpy(probe, e->key, plen);
            memcpy(probe + plen, ".outcome", 9); /* and its terminator */
            if (cf_ks_find(&doc, probe, plen + 8) != NULL) {
                continue; /* shadowed, refused or truncated */
            }
        }
        if (!cf_ks_add_resolved(ks, k, klen, s->rank, &e->selected->value, st->path)) {
            st->failed = CF_TRUE;
            return cf_error_set(&st->err, CF_E_MEMORY, NULL, st->path,
                                "no room for a replayed key");
        }
    }
    return CF_TRUE;
}

#else /* !CF_WITH_REPORT */

static cf_bool replay_load(const cf_source* s, cf_keyspace* ks) {
    replay_state* st = (replay_state*)s->ext;

    (void)ks;
    st->failed = CF_TRUE;
    return cf_error_set(&st->err, CF_E_CAPABILITY, NULL, st->path,
                        "replaying '%s' needs CF_WITH_REPORT, and this build was "
                        "compiled without it",
                        st->path);
}

#endif /* CF_WITH_REPORT */

static void replay_destroy(cf_source* s) {
    (void)s;
}

static const cf_source_vtable cf_replay_vt = {
    sizeof(cf_source_vtable), "replay", replay_load, replay_destroy, NULL, NULL, NULL};

size_t cf_source_replay_state_size(void) {
    return sizeof(replay_state);
}

cf_bool cf_source_replay(cf_source* s, const char* name, int rank, const char* path,
                         unsigned flags, void* state, size_t state_size) {
    replay_state* st = (replay_state*)state;

    if ((s == NULL) || (path == NULL) || (st == NULL) ||
        (state_size < sizeof(replay_state))) {
        return CF_FALSE;
    }
    (void)memset(st, 0, sizeof *st);
    st->path     = path;
    st->flags    = flags;
    st->err.size = sizeof(cf_error);

    s->vt   = &cf_replay_vt;
    s->name = (name != NULL) ? name : "replay";
    s->rank = rank;
    s->ext  = st;
    s->ref  = NULL;
    return CF_TRUE;
}

const cf_error* cf_source_replay_error(const cf_source* s) {
    const replay_state* st;

    if ((s == NULL) || (s->vt != &cf_replay_vt) || (s->ext == NULL)) {
        return NULL;
    }
    st = (const replay_state*)s->ext;
    return st->failed ? &st->err : NULL;
}
