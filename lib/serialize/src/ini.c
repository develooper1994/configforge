/*
 * ini.c - the built-in INI subset. C89.
 *
 * This is the codec that exists in every build profile, including
 * freestanding, and it is the one inside the amalgamation. That is why
 * it is written here rather than vendored: the grammar is small, and
 * no available C parser is both streaming and allocation-free.
 *
 *     # comment          ; comment
 *     [section]          [section.sub]
 *     key = value        key=value
 *     key = "value"      quotes are stripped, not required
 *     ports[] = 80       one element more of the array `ports`
 *     ports[] = 443
 *     ports[1] = 8443    the element at index 1
 *
 * Arrays are written as INI writes them where it writes them at all -
 * PHP's parse_ini_file, the reader with arrays that most INI files are
 * written for (D-60) - not in a syntax made up here: `name[]` appends,
 * `name[i]` sets element i. The `name[]` lines of one array are
 * consecutive; a second run of them further down would restart the
 * count and overwrite the first, so it is refused with both lines named.
 * INI has no form for an array of tables, of arrays, or an empty one,
 * and those are refused on writing by name; a table is a section.
 *
 * Values are emitted as text. INI carries no types, so the definition
 * decides, and Tier 0 inference decides when there is no definition.
 *
 * A value that holds a line break is not written. INI has no escape for
 * one, the line would end at it, and a file that reads back as something
 * else than what was written is worse than an error that says which key.
 */

#include "doc_sink_internal.h"
#include "ini_internal.h"
#include "configforge/cf_text.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"

#include <string.h>
#include <stddef.h>

#if CF_WITH_INI

typedef struct ini_scan {
    const char*   p;
    const char*   end;
    const char*   file;
    cf_text_track tr;
} ini_scan;

/* INI treats only LF as a line break: retain CR for the existing trim. */
static const char* ini_lf_end(const char* p, const char* end) {
    const char* q = (p < end) ? (const char*)memchr(p, '\n', (size_t)(end - p)) : NULL;

    return (q != NULL) ? q : end;
}

/* A section header becomes a key prefix, so its segments must be legal
   keys. Rejecting here rather than at cf_ks_add means the error can
   point at the line. */
static cf_bool ini_emit_path(const cf_doc_sink* out, const char* path, size_t n,
                             int* depth, cf_error* err, const char* file,
                             unsigned int line, size_t offset) {
    const int max_depth = CF_MAX_DEPTH - 1;
    cf_bool   result    = CF_TRUE;
    size_t    i         = 0;

    while (*depth > 0) {
        if (!out->end(out->ctx)) {
            /* The consumer said no; a refusal still says where. */
            return cf_text_fail(err, CF_E_SOURCE, file, line, 0, CF_REASON_STORAGE,
                                "the document could not be recorded");
        }
        --*depth;
    }
    while (i < n) {
        size_t j = i;
        while (j < n && path[j] != '.') {
            ++j;
        }
        if (j == i) {
            return cf_text_fail_at(err, CF_E_KEY, file, line, 0, offset, CF_REASON_KEY,
                                   "empty section segment");
        }
        if (*depth >= max_depth) {
            result = cf_text_fail_at(err, CF_E_SOURCE, file, line, 0, offset,
                                     CF_REASON_DEPTH, "tables are nested too deeply");
            break;
        }
        if (!out->begin_table(out->ctx, path + i, j - i)) {
            return cf_text_fail_at(err, CF_E_KEY, file, line, 0, offset, CF_REASON_KEY,
                                   "'%S' is not a valid key segment", path + i, j - i);
        }
        ++*depth;
        i = (j < n) ? j + 1 : j;
    }
    return result;
}

/* `name[]` (an element appended, *index 0) or `name[i]` (*index i+1):
   the length of `name`, or 0 when `key` is neither. */
size_t cfi_ini_bracket(const char* key, size_t klen, size_t* index) {
    size_t open = 0, i;

    if (klen < 3 || key[klen - 1] != ']') {
        return 0;
    }
    while (open < klen && key[open] != '[') {
        ++open;
    }
    if (open == 0 || open >= klen - 1) {
        return 0;
    }
    if (open + 2 == klen) {
        *index = 0;
        return open; /* name[] */
    }
    for (i = open + 1; i < klen - 1; ++i) {
        if (key[i] < '0' || key[i] > '9') {
            return 0;
        }
    }
    if (key[open + 1] == '0' && klen - open - 2 > 1) {
        return 0; /* "01" is not an index */
    }
    *index = 1;
    return open;
}

/* An open run of `name[]` lines: the array the sink has begun. */
typedef struct ini_run {
    const char*  name; /* in the blob, which outlives the decode */
    size_t       n;
    cf_bool      open;
    cf_bool      noted; /* its name is in the section's table */
    unsigned int line;  /* where it began */
} ini_run;

static cf_bool ini_run_close(ini_run* r, const cf_doc_sink* out) {
    if (!r->open) {
        return CF_TRUE;
    }
    r->open = CF_FALSE;
    return out->end(out->ctx);
}

/* The line, before `upto` and after `from`, of an earlier `name[] =` in
   the same section, or 0. The blob is in memory, so looking back at it
   needs no memory of its own; it is what the reader does when the sink
   lends no workspace for the names below, and what they must agree with. */
static unsigned int ini_earlier_run(const char* from, const char* upto,
                                    unsigned int first_line, const char* name,
                                    size_t n) {
    const char*  p    = from;
    unsigned int line = first_line;

    while (p < upto) {
        const char* eol = p;
        const char* k;
        size_t      kl;
        while (eol < upto && *eol != '\n') {
            ++eol;
        }
        kl = cf_text_trim(p, (size_t)(eol - p), &k);
        if (kl > n + 2 && memcmp(k, name, n) == 0 && k[n] == '[' && k[n + 1] == ']') {
            const char* q = k + n + 2;
            while (q < eol && (*q == ' ' || *q == '\t')) {
                ++q;
            }
            if (q < eol && *q == '=') {
                return line;
            }
        }
        p = (eol < upto) ? eol + 1 : eol;
        ++line;
    }
    return 0;
}

/* The array names a section has had, so that a run's start asks a hash
   and not every line above it: the look back costs the whole section
   each time, and a section of distinct names made reading quadratic.
   A name is where it lies in the blob, so nothing is copied. The table
   lives in the sink's workspace (cf_doc_sink.reserve_work); a sink that
   lends none, or runs out, sends the reader back to the look back, which
   answers the same. A slot belongs to the section numbered `gen`, so a
   header forgets the names by counting, not by clearing the table. */
typedef struct ini_name {
    size_t       at; /* the name's offset in the blob */
    size_t       gen;
    unsigned int line; /* its first line, as the look back finds it */
    unsigned int n;
} ini_name;

typedef struct ini_names {
    const cf_doc_sink* out;
    const char*        base;
    ini_name*          slot;
    size_t             cap;  /* a power of two; 0 until the first name */
    size_t             used; /* in this section */
    size_t             gen;
    cf_bool            off;
    size_t             seed; /* what every hash of a name starts from */
} ini_names;

static void ini_names_init(ini_names* t, const cf_doc_sink* out, const char* base) {
    t->out  = out;
    t->base = base;
    t->slot = NULL;
    t->cap  = 0;
    t->used = 0;
    t->gen  = 1;
    t->off  = CF_TRUE;
    t->seed = cf_text_seed(t);
    if (cfi_doc_sink_has_work(out)) {
        t->off = CF_FALSE;
    }
}

/* The slot holding `name` in this section, or the free one where it
   would go. Nothing leaves a section's table, so a probe ends at the
   first slot that is not this section's. */
static ini_name* ini_names_slot(const ini_names* t, const char* name, size_t n) {
    size_t i = cf_text_hash(t->seed, name, n) & (t->cap - 1);

    for (;;) {
        ini_name* x = &t->slot[i];
        if (x->gen != t->gen ||
            ((size_t)x->n == n && memcmp(t->base + x->at, name, n) == 0)) {
            return x;
        }
        i = (i + 1) & (t->cap - 1);
    }
}

/* The line where `name[]` first came in this section, or 0. */
static unsigned int ini_names_line(const ini_names* t, const char* name, size_t n) {
    const ini_name* x;

    if (t->cap == 0) {
        return 0;
    }
    x = ini_names_slot(t, name, n);
    return (x->gen == t->gen) ? x->line : 0;
}

/* Twice the room, this section's names moved over. What was outgrown
   stays where the sink put it until the decode is over. */
static cf_bool ini_names_grow(ini_names* t) {
    size_t          c      = (t->cap == 0) ? 16 : t->cap * 2, i;
    const ini_name* old    = t->slot;
    size_t          oldcap = t->cap;
    ini_name*       slot;

    if (c > (size_t)-1 / sizeof *slot) {
        return CF_FALSE;
    }
    slot = (ini_name*)t->out->reserve_work(t->out->ctx, c * sizeof *slot);
    if (slot == NULL) {
        return CF_FALSE;
    }
    memset(slot, 0, c * sizeof *slot);
    t->slot = slot;
    t->cap  = c;
    for (i = 0; i < oldcap; ++i) {
        if (old[i].gen == t->gen) {
            *ini_names_slot(t, t->base + old[i].at, old[i].n) = old[i];
        }
    }
    return CF_TRUE;
}

static void ini_names_add(ini_names* t, const char* name, size_t n, unsigned int line) {
    ini_name* x;

    if (t->off) {
        return;
    }
    if ((t->used + 1) * 2 > t->cap && !ini_names_grow(t)) {
        t->off = CF_TRUE;
        return;
    }
    x = ini_names_slot(t, name, n);
    if (x->gen != t->gen) {
        x->at   = (size_t)(name - t->base);
        x->gen  = t->gen;
        x->line = line;
        x->n    = (unsigned int)n;
        ++t->used;
    }
}

/* Whether the look back would see this line: it takes `name[]` followed
   by spaces or tabs and the '=', and the key's trim also passes over a
   carriage return there, so a line written `p[]<CR>=` is a run it does
   not find. The table remembers only what the look back would see. */
static cf_bool ini_names_seen(const char* after, const char* eq) {
    while (after < eq) {
        if (*after != ' ' && *after != '\t') {
            return CF_FALSE;
        }
        ++after;
    }
    return CF_TRUE;
}

static cf_bool ini_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    ini_scan     s;
    int          depth = 0;
    ini_run      run;
    ini_names    names;
    const char*  section_start;
    unsigned int section_line = 1;
    char   flat_inl[CF_KEY_MAX]; /* name[i] as name.i: grown where the mode allows */
    char*  flat   = flat_inl;
    size_t fcap   = sizeof flat_inl;
    size_t klimit = cf_sink_key_limit(out);

    run.name  = NULL;
    run.open  = CF_FALSE;
    run.noted = CF_FALSE;
    run.n     = 0;
    ini_names_init(&names, out, in->p);
    s.p    = in->p + cf_blob_skip_bom(in);
    s.end  = in->p + in->n;
    s.file = (in->name != NULL) ? in->name : "<ini>";
    cf_text_track_init(&s.tr, s.p);
    section_start = s.p;

    if (!out->begin_table(out->ctx, NULL, 0)) {
        cf_error_set(err, CF_E_SOURCE, NULL, s.file, "sink refused");
        cf_error_place(err, CF_REASON_STORAGE, 0, 0);
        return CF_FALSE;
    }

    while (s.p < s.end) {
        s.p = cf_text_blanks(CF_BLANK_INI, s.p, s.end);
        if (s.p >= s.end) {
            break;
        }
        if (*s.p == '\n') {
            ++s.p;
            cf_text_track_line(&s.tr, s.p);
            continue;
        }
        if (*s.p == '#' || *s.p == ';') {
            s.p = ini_lf_end(s.p, s.end);
            continue;
        }

        if (*s.p == '[') {
            const char* start;
            const char* trimmed;
            size_t      n;

            if (!ini_run_close(&run, out)) {
                return cf_text_fail(err, CF_E_SOURCE, s.file, s.tr.line, 0,
                                    CF_REASON_STORAGE,
                                    "the document could not be recorded");
            }
            ++s.p;
            start = s.p;
            while (s.p < s.end && *s.p != ']' && *s.p != '\n') {
                ++s.p;
            }
            if (s.p >= s.end || *s.p != ']') {
                return cf_text_fail_at(err, CF_E_SOURCE, s.file, s.tr.line, 0,
                                       (size_t)(s.p - in->p), CF_REASON_TRUNCATED,
                                       "section header is not closed");
            }
            n = cf_text_trim(start, (size_t)(s.p - start), &trimmed);
            ++s.p;
            if (n == 0) {
                return cf_text_fail_at(err, CF_E_SOURCE, s.file, s.tr.line, 0,
                                       (size_t)(start - 1 - in->p), CF_REASON_SYNTAX,
                                       "empty section header");
            }
            if (!ini_emit_path(out, trimmed, n, &depth, err, s.file, s.tr.line,
                               (size_t)(start - 1 - in->p))) {
                return CF_FALSE;
            }
            s.p = cf_text_blanks(CF_BLANK_INI, s.p, s.end);
            if (s.p < s.end && *s.p != '\n' && *s.p != '#' && *s.p != ';') {
                return cf_text_fail_at(err, CF_E_SOURCE, s.file, s.tr.line, 0,
                                       (size_t)(s.p - in->p), CF_REASON_SYNTAX,
                                       "trailing text after a section "
                                       "header");
            }
            s.p           = ini_lf_end(s.p, s.end);
            section_start = s.p;
            section_line  = s.tr.line;
            ++names.gen;
            names.used = 0;
            continue;
        }

        {
            const char*  kstart = s.p;
            const char*  eq;
            const char*  key;
            const char*  val;
            size_t       klen, vlen;
            cf_value     v;
            cf_loc       at;
            unsigned int col = cf_text_track_col(&s.tr, s.p);

            while (s.p < s.end && *s.p != '=' && *s.p != '\n') {
                ++s.p;
            }
            if (s.p >= s.end || *s.p != '=') {
                return cf_text_fail_at(err, CF_E_SOURCE, s.file, s.tr.line, 0,
                                       (size_t)(s.p - in->p), CF_REASON_SYNTAX,
                                       "expected 'key = value'");
            }
            klen = cf_text_trim(kstart, (size_t)(s.p - kstart), &key);
            eq   = s.p;
            ++s.p;

            {
                const char* vstart = s.p;
                s.p                = ini_lf_end(s.p, s.end);
                vlen               = cf_text_trim(vstart, (size_t)(s.p - vstart), &val);
            }
            /* Quotes are stripped when they wrap the whole value.
               They are never required, so a value that merely contains
               a quote is left alone. */
            if (vlen >= 2 && ((val[0] == '"' && val[vlen - 1] == '"') ||
                              (val[0] == '\'' && val[vlen - 1] == '\''))) {
                ++val;
                vlen -= 2;
            }
            if (klen == 0) {
                return cf_text_fail_at(err, CF_E_SOURCE, s.file, s.tr.line, 0,
                                       (size_t)(kstart - in->p), CF_REASON_KEY,
                                       "empty key");
            }

            at.file = s.file;
            at.line = s.tr.line;
            at.col  = col;
            cf_value_text(&v, val, vlen);

            {
                size_t index = 0;
                size_t nlen  = cfi_ini_bracket(key, klen, &index);

                if (nlen > 0 && index == 0) {
                    /* name[]: one more element of the run, or a new run */
                    if (!run.open || run.n != nlen ||
                        memcmp(run.name, key, nlen) != 0) {
                        unsigned int earlier;
                        if (!ini_run_close(&run, out)) {
                            return cf_text_fail(err, CF_E_SOURCE, s.file, s.tr.line, 0,
                                                CF_REASON_STORAGE,
                                                "the document could not be recorded");
                        }
                        earlier = names.off ? ini_earlier_run(section_start, kstart,
                                                              section_line, key, nlen)
                                            : ini_names_line(&names, key, nlen);
                        if (earlier != 0) {
                            return cf_text_fail_at(
                                err, CF_E_SOURCE, s.file, s.tr.line, 0,
                                (size_t)(kstart - in->p), CF_REASON_STRUCTURE,
                                "'%S[]' again after line %u; an array's "
                                "lines go together, or name each index",
                                key, nlen, earlier);
                        }
                        if (nlen > klimit || !out->begin_array(out->ctx, key, nlen)) {
                            return cf_text_fail_at(
                                err, CF_E_KEY, s.file, s.tr.line, 0,
                                (size_t)(kstart - in->p), CF_REASON_KEY,
                                "'%S' is not a valid key", key, nlen);
                        }
                        run.name  = key;
                        run.n     = nlen;
                        run.open  = CF_TRUE;
                        run.noted = CF_FALSE;
                        run.line  = s.tr.line;
                    }
                    if (!run.noted && ini_names_seen(key + klen, eq)) {
                        ini_names_add(&names, key, nlen, s.tr.line);
                        run.noted = CF_TRUE;
                    }
                    if (!out->scalar(out->ctx, NULL, 0, &v, CF_TRUE, &at)) {
                        return cf_text_fail_at(err, CF_E_KEY, s.file, s.tr.line, 0,
                                               (size_t)(kstart - in->p),
                                               CF_REASON_STORAGE,
                                               "'%S' could not be recorded", key, klen);
                    }
                    continue;
                }
                if (!ini_run_close(&run, out)) {
                    return cf_text_fail(err, CF_E_SOURCE, s.file, s.tr.line, 0,
                                        CF_REASON_STORAGE,
                                        "the document could not be recorded");
                }
                if (nlen > 0) {
                    /* name[i]: the flat name.i every format's element is */
                    if (klen + 1 > klimit + 1u ||
                        !cf_sink_grow(out, &flat, &fcap, 0, klen + 1)) {
                        return cf_text_fail_at(err, CF_E_KEY, s.file, s.tr.line, 0,
                                               (size_t)(kstart - in->p),
                                               CF_REASON_TOO_LONG, "'%S' is too long",
                                               key, klen);
                    }
                    memcpy(flat, key, nlen);
                    flat[nlen] = '.';
                    memcpy(flat + nlen + 1, key + nlen + 1, klen - nlen - 2);
                    key  = flat;
                    klen = klen - 1;
                }
                if (!out->scalar(out->ctx, key, klen, &v, CF_TRUE, &at)) {
                    return cf_text_fail_at(err, CF_E_KEY, s.file, s.tr.line, 0,
                                           (size_t)(kstart - in->p), CF_REASON_KEY,
                                           "'%S' is not a valid key", key, klen);
                }
            }
        }
    }

    if (!ini_run_close(&run, out)) {
        cf_error_set(err, CF_E_SOURCE, NULL, s.file,
                     "%s: the document could not be recorded", s.file);
        cf_error_place(err, CF_REASON_STORAGE, 0, 0);
        return CF_FALSE;
    }
    while (depth > 0) {
        if (!out->end(out->ctx)) {
            cf_error_set(err, CF_E_SOURCE, NULL, s.file,
                         "%s: the document could not be recorded", s.file);
            cf_error_place(err, CF_REASON_STORAGE, 0, 0);
            return CF_FALSE;
        }
        --depth;
    }
    if (!out->end(out->ctx)) {
        cf_error_set(err, CF_E_SOURCE, NULL, s.file,
                     "%s: the document could not be recorded", s.file);
        cf_error_place(err, CF_REASON_STORAGE, 0, 0);
        return CF_FALSE;
    }
    return CF_TRUE;
}

#if CF_WITH_EMIT

const cf_codec cf_codec_ini = {sizeof(cf_codec),
                               "ini",
                               ".ini;.cfg;.conf",
                               CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_SCALAR_ARRAYS |
                                   CF_CODEC_COMPACT,
                               ini_decode,
                               cfi_ini_encoder,
                               sizeof(ini_enc),
                               NULL,
                               NULL,
                               NULL};

#else /* !CF_WITH_EMIT: read only */

const cf_codec cf_codec_ini = {sizeof(cf_codec),
                               "ini",
                               ".ini;.cfg;.conf",
                               CF_CODEC_READ | CF_CODEC_SCALAR_ARRAYS,
                               ini_decode,
                               NULL,
                               0,
                               NULL,
                               NULL,
                               NULL};

#endif /* CF_WITH_EMIT */

#endif /* CF_WITH_INI */
