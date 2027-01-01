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
 *
 * Read as a stream (M-8), one line is had whole before it is read, in the
 * window over the feed or gathered when it is longer, and a comment goes by in
 * pieces. The names of a section's arrays are then copied, since the lines
 * they are on are gone.
 */

#include "codecs_internal.h"
#include "doc_sink_internal.h"
#include "ini_internal.h"
#include "window_internal.h"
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
    cfi_text    t;
    const char* file;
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
        while ((j < n) && (path[j] != '.')) {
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
        i = (j < n) ? (j + 1u) : j;
    }
    return result;
}

/* `name[]` (an element appended, *index 0) or `name[i]` (*index i+1):
   the length of `name`, or 0 when `key` is neither. */
size_t cfi_ini_bracket(const char* key, size_t klen, size_t* index) {
    size_t open = 0;
    size_t i;

    if ((klen < 3u) || (key[klen - 1u] != ']')) {
        return 0;
    }
    while ((open < klen) && (key[open] != '[')) {
        ++open;
    }
    if ((open == 0u) || (open >= (klen - 1u))) {
        return 0;
    }
    if ((open + 2u) == klen) {
        *index = 0;
        return open; /* name[] */
    }
    for (i = open + 1u; i < (klen - 1u); ++i) {
        if ((key[i] < '0') || (key[i] > '9')) {
            return 0;
        }
    }
    if ((key[open + 1u] == '0') && ((klen - open - 2u) > 1u)) {
        return 0; /* "01" is not an index */
    }
    *index = 1;
    return open;
}

/* An open run of `name[]` lines: the array the sink has begun. */
typedef struct ini_run {
    const char*  name; /* in the blob, which outlives the decode, or `copy` */
    size_t       n;
    cf_bool      open;
    cf_bool      noted; /* its name is in the section's table */
    unsigned int line;  /* where it began */
    cfi_gather   copy;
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
        while ((eol < upto) && (*eol != '\n')) {
            ++eol;
        }
        kl = cf_text_trim(p, (size_t)(eol - p), &k);
        if ((kl > (n + 2u)) && (memcmp(k, name, n) == 0) && (k[n] == '[') &&
            (k[n + 1u] == ']')) {
            const char* q = k + n + 2;
            while ((q < eol) && ((*q == ' ') || (*q == '\t'))) {
                ++q;
            }
            if ((q < eol) && (*q == '=')) {
                return line;
            }
        }
        p = (eol < upto) ? (eol + 1) : eol;
        ++line;
    }
    return 0;
}

/* The array names a section has had, so that a run's start asks a hash
   and not every line above it: the look back costs the whole section
   each time, and a section of distinct names made reading quadratic.
   A name is where it lies in the blob, so nothing is copied; a stream's
   are copied, one after another, and `base` is where. The table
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
    cf_bool            copies;
    cfi_gather         copy;
    size_t             copied; /* bytes of it, in this section */
} ini_names;

static void ini_names_init(ini_names* t, const cf_doc_sink* out, const char* base,
                           cf_bool copies) {
    (void)memset(t, 0, sizeof *t);
    t->copies = copies;
    t->out    = out;
    t->base   = base;
    t->gen    = 1;
    t->off    = CF_TRUE;
    t->seed   = cf_text_seed(t);
    if (cfi_doc_sink_has_work(out) != CF_FALSE) {
        t->off = CF_FALSE;
    }
}

/* The slot holding `name` in this section, or the free one where it
   would go. Nothing leaves a section's table, so a probe ends at the
   first slot that is not this section's. */
static ini_name* ini_names_slot(const ini_names* t, const char* name, size_t n) {
    size_t i = cf_text_hash(t->seed, name, n) & (t->cap - 1u);

    for (;;) {
        ini_name* x = &t->slot[i];
        if ((x->gen != t->gen) ||
            (((size_t)x->n == n) && (memcmp(t->base + x->at, name, n) == 0))) {
            return x;
        }
        i = (i + 1u) & (t->cap - 1u);
    }
}

/* The line where `name[]` first came in this section, or 0. */
static unsigned int ini_names_line(const ini_names* t, const char* name, size_t n) {
    const ini_name* x;

    if (t->cap == 0u) {
        return 0;
    }
    x = ini_names_slot(t, name, n);
    return (x->gen == t->gen) ? x->line : 0;
}

/* Twice the room, this section's names moved over. What was outgrown
   stays where the sink put it until the decode is over. */
static cf_bool ini_names_grow(ini_names* t) {
    size_t          c = (t->cap == 0u) ? 16 : (t->cap * 2u);
    size_t          i;
    const ini_name* old    = t->slot;
    size_t          oldcap = t->cap;
    ini_name*       slot;

    if (c > ((size_t)-1 / sizeof *slot)) {
        return CF_FALSE;
    }
    slot = (ini_name*)t->out->reserve_work(t->out->ctx, c * sizeof *slot);
    if (slot == NULL) {
        return CF_FALSE;
    }
    (void)memset(slot, 0, c * sizeof *slot);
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

    if (t->off != CF_FALSE) {
        return;
    }
    if ((((t->used + 1u) * 2u) > t->cap) && !ini_names_grow(t)) {
        t->off = CF_TRUE;
        return;
    }
    if (t->copies != CF_FALSE) {
        if (!cf_sink_grow(t->out, &t->copy.p, &t->copy.cap, t->copied, t->copied + n)) {
            t->off = CF_TRUE;
            return;
        }
        t->base = t->copy.p;
    }
    x = ini_names_slot(t, name, n);
    if (x->gen != t->gen) {
        if (t->copies != CF_FALSE) {
            (void)memcpy(t->copy.p + t->copied, name, n);
            name = t->copy.p + t->copied;
            t->copied += n;
        }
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
        if ((*after != ' ') && (*after != '\t')) {
            return CF_FALSE;
        }
        ++after;
    }
    return CF_TRUE;
}

/* A line ends before its LF. The parameters are cfi_text_ends'.
   NOLINTNEXTLINE(readability-non-const-parameter) */
static cf_bool ini_line_ends(const char* p, size_t n, size_t* i, unsigned* state) {
    (void)state;
    *i = (size_t)(ini_lf_end(p + *i, p + n) - p);
    return (*i < n) ? CF_TRUE : CF_FALSE;
}

/* A name that is refused, and where; what it is may be a value's text. Apart, so that
   the loop over the lines keeps its registers. */
static CF_NOINLINE cf_bool ini_name_refused(const ini_scan* s, const char* at,
                                            cf_reason reason, const char* what,
                                            cf_error* err) {
    return cf_text_fail_at(err, CF_E_KEY, s->file, s->t.tr.line, 0,
                           cfi_text_offset(&s->t, at), (int)reason, "%s", what);
}

/* cf_text_trim, where the text has at most one space before it and one behind it:
   nearly all of a key's and a value's. */
CF_INLINE size_t ini_trim(const char* p, size_t n, const char** out) {
    if ((n > 1u) && (*p == ' ')) {
        ++p;
        --n;
    }
    if ((n > 1u) && (p[n - 1u] == ' ')) {
        --n;
    }
    if ((n != 0u) && ((unsigned char)*p > (unsigned char)' ') &&
        ((unsigned char)p[n - 1u] > (unsigned char)' ')) {
        *out = p;
        return n;
    }
    return cf_text_trim(p, n, out);
}

/* Past the line feed at the cursor and the white space behind it, most often none. */
CF_INLINE void ini_blanks(cfi_text* t) {
    if ((t->p < t->end) && (*t->p == '\n')) {
        ++t->p;
        cf_text_track_line(&t->tr, t->p);
    }
    /* Where two bytes in a row are white space, more are likely. */
    if (((t->end - t->p) >= 2) && ((unsigned char)t->p[0] <= (unsigned char)' ') &&
        ((unsigned char)t->p[1] <= (unsigned char)' ')) {
        t->p = cfi_text_blank_run(&t->tr, t->p, t->end);
    }
    if ((t->p < t->end) && ((unsigned char)*t->p <= (unsigned char)' ')) {
        t->p = cf_text_blanks(CF_BLANK_INI, t->p, t->end);
    }
}

/* The document, its text at s->t. */
static cf_bool ini_document(ini_scan* s, const cf_doc_sink* out, cf_error* err) {
    int          depth = 0;
    ini_run      run;
    ini_names    names;
    const char*  section_start;
    unsigned int section_line = 1;
    char   flat_inl[CF_KEY_MAX]; /* name[i] as name.i: grown where the mode allows */
    char*  flat   = flat_inl;
    size_t fcap   = sizeof flat_inl;
    size_t klimit = cf_sink_key_limit(out);

    (void)memset(&run, 0, sizeof run);
    ini_names_init(&names, out, s->t.base, cfi_streamed(s->t.w));
    section_start = s->t.p;

    if (!out->begin_table(out->ctx, NULL, 0)) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, s->file, "sink refused");
        cf_error_place(err, CF_REASON_STORAGE, 0, 0);
        return CF_FALSE;
    }

    for (;;) {
        ini_blanks(&s->t);
        if (cfi_text_short(&s->t) != CF_FALSE) {
            cfi_text_more(&s->t, (size_t)CFI_TEXT_AHEAD);
            continue;
        }
        if (s->t.p >= s->t.end) {
            break;
        }
        if (*s->t.p == '\n') {
            ++s->t.p;
            cf_text_track_line(&s->t.tr, s->t.p);
            continue;
        }
        if ((*s->t.p == '#') || (*s->t.p == ';')) {
            s->t.p = ini_lf_end(s->t.p, s->t.end);
            while ((s->t.p >= s->t.end) && cfi_text_short(&s->t)) {
                cfi_text_more(&s->t, (size_t)CFI_TEXT_AHEAD);
                s->t.p = ini_lf_end(s->t.p, s->t.end);
            }
            continue;
        }
        if (cfi_streamed(s->t.w) &&
            !cfi_text_hold(&s->t, out, ini_line_ends, 0u, err)) {
            return CF_FALSE;
        }

        if (*s->t.p == '[') {
            const char* start;
            const char* trimmed;
            size_t      n;

            if (!ini_run_close(&run, out)) {
                return cf_text_fail(err, CF_E_SOURCE, s->file, s->t.tr.line, 0,
                                    CF_REASON_STORAGE,
                                    "the document could not be recorded");
            }
            ++s->t.p;
            start = s->t.p;
            while ((s->t.p < s->t.end) && (*s->t.p != ']') && (*s->t.p != '\n')) {
                ++s->t.p;
            }
            if ((s->t.p >= s->t.end) || (*s->t.p != ']')) {
                return cf_text_fail_at(err, CF_E_SOURCE, s->file, s->t.tr.line, 0,
                                       cfi_text_offset(&s->t, s->t.p),
                                       CF_REASON_TRUNCATED,
                                       "section header is not closed");
            }
            n = cf_text_trim(start, (size_t)(s->t.p - start), &trimmed);
            ++s->t.p;
            if (n == 0u) {
                return cf_text_fail_at(err, CF_E_SOURCE, s->file, s->t.tr.line, 0,
                                       cfi_text_offset(&s->t, start - 1),
                                       CF_REASON_SYNTAX, "empty section header");
            }
            if (!ini_emit_path(out, trimmed, n, &depth, err, s->file, s->t.tr.line,
                               cfi_text_offset(&s->t, start - 1))) {
                return CF_FALSE;
            }
            s->t.p = cf_text_blanks(CF_BLANK_INI, s->t.p, s->t.end);
            if ((s->t.p < s->t.end) && (*s->t.p != '\n') && (*s->t.p != '#') &&
                (*s->t.p != ';')) {
                return cf_text_fail_at(err, CF_E_SOURCE, s->file, s->t.tr.line, 0,
                                       cfi_text_offset(&s->t, s->t.p), CF_REASON_SYNTAX,
                                       "trailing text after a section "
                                       "header");
            }
            s->t.p        = ini_lf_end(s->t.p, s->t.end);
            section_start = s->t.p;
            section_line  = s->t.tr.line;
            ++names.gen;
            names.used   = 0;
            names.copied = 0;
            continue;
        }

        {
            const char* const kstart = s->t.p;
            const char* const end    = s->t.end; /* the line is held: neither moves */
            const char* const vend   = ini_lf_end(kstart, end);
            const char*  eq = (const char*)memchr(kstart, '=', (size_t)(vend - kstart));
            const char*  key;
            const char*  val;
            size_t       klen;
            size_t       vlen;
            cf_value     v;
            cf_loc       at;
            unsigned int col = cfi_text_col(&s->t, s->t.p);

            s->t.p = (eq != NULL) ? eq : vend;
            if (eq == NULL) {
                return cf_text_fail_at(err, CF_E_SOURCE, s->file, s->t.tr.line, 0,
                                       cfi_text_offset(&s->t, s->t.p), CF_REASON_SYNTAX,
                                       "expected 'key = value'");
            }
            klen = ini_trim(kstart, (size_t)(eq - kstart), &key);
            {
                const char* const vstart = &eq[1];

                s->t.p = vend;
                vlen   = ini_trim(vstart, (size_t)(vend - vstart), &val);
            }
            /* Quotes are stripped when they wrap the whole value.
               They are never required, so a value that merely contains
               a quote is left alone. */
            if ((vlen >= 2u) && (((val[0] == '"') && (val[vlen - 1u] == '"')) ||
                                 ((val[0] == '\'') && (val[vlen - 1u] == '\'')))) {
                ++val;
                vlen -= 2u;
            }
            if (klen == 0u) {
                return cf_text_fail_at(err, CF_E_SOURCE, s->file, s->t.tr.line, 0,
                                       cfi_text_offset(&s->t, kstart), CF_REASON_KEY,
                                       "empty key");
            }

            at.file = s->file;
            at.line = s->t.tr.line;
            at.col  = col;
            cf_value_text(&v, val, vlen);

            {
                size_t index = 0;
                size_t nlen =
                    (key[klen - 1u] == ']') ? cfi_ini_bracket(key, klen, &index) : 0u;

                if ((nlen > 0u) && (index == 0u)) {
                    /* name[]: one more element of the run, or a new run */
                    if (!run.open || (run.n != nlen) ||
                        (memcmp(run.name, key, nlen) != 0)) {
                        unsigned int earlier;
                        if (!ini_run_close(&run, out)) {
                            return cf_text_fail(err, CF_E_SOURCE, s->file, s->t.tr.line,
                                                0, CF_REASON_STORAGE,
                                                "the document could not be recorded");
                        }
                        if (names.off && names.copies) {
                            return cf_error_set(err, CF_E_MEMORY, NULL, s->file,
                                                "no room for the names of a "
                                                "section's arrays");
                        }
                        earlier = names.off ? ini_earlier_run(section_start, kstart,
                                                              section_line, key, nlen)
                                            : ini_names_line(&names, key, nlen);
                        if (earlier != 0u) {
                            return cf_text_fail_at(
                                err, CF_E_SOURCE, s->file, s->t.tr.line, 0,
                                cfi_text_offset(&s->t, kstart), CF_REASON_STRUCTURE,
                                "'%S[]' again after line %u; an array's "
                                "lines go together, or name each index",
                                key, nlen, earlier);
                        }
                        if ((nlen > klimit) || !out->begin_array(out->ctx, key, nlen)) {
                            return ini_name_refused(s, kstart, CF_REASON_KEY,
                                                    "a name that is not a valid key",
                                                    err);
                        }
                        run.name = key;
                        if (names.copies != CF_FALSE) {
                            if (!cf_sink_grow(out, &run.copy.p, &run.copy.cap, 0,
                                              nlen)) {
                                return cf_error_set(err, CF_E_MEMORY, NULL, s->file,
                                                    "no room for an array's name");
                            }
                            (void)memcpy(run.copy.p, key, nlen);
                            run.name = run.copy.p;
                        }
                        run.n     = nlen;
                        run.open  = CF_TRUE;
                        run.noted = CF_FALSE;
                        run.line  = s->t.tr.line;
                    }
                    if (!run.noted && ini_names_seen(key + klen, eq)) {
                        ini_names_add(&names, key, nlen, s->t.tr.line);
                        run.noted = CF_TRUE;
                    }
                    if (!out->scalar(out->ctx, NULL, 0, &v, CF_TRUE, &at)) {
                        return cf_text_fail_at(err, CF_E_KEY, s->file, s->t.tr.line, 0,
                                               cfi_text_offset(&s->t, kstart),
                                               CF_REASON_STORAGE,
                                               "'%S' could not be recorded", key, klen);
                    }
                    continue;
                }
                if (!ini_run_close(&run, out)) {
                    return cf_text_fail(err, CF_E_SOURCE, s->file, s->t.tr.line, 0,
                                        CF_REASON_STORAGE,
                                        "the document could not be recorded");
                }
                if (nlen > 0u) {
                    /* name[i]: the flat name.i every format's element is */
                    if (((klen + 1u) > (klimit + 1u)) ||
                        !cf_sink_grow(out, &flat, &fcap, 0, klen + 1u)) {
                        return ini_name_refused(s, kstart, CF_REASON_TOO_LONG,
                                                "a name that is too long", err);
                    }
                    (void)memcpy(flat, key, nlen);
                    flat[nlen] = '.';
                    (void)memcpy(flat + nlen + 1, key + nlen + 1, klen - nlen - 2u);
                    key  = flat;
                    klen = klen - 1u;
                }
                if (!out->scalar(out->ctx, key, klen, &v, CF_TRUE, &at)) {
                    return ini_name_refused(s, kstart, CF_REASON_KEY,
                                            "a name that is not a valid key", err);
                }
            }
        }
    }

    if (cfi_text_failed(&s->t) != CF_FALSE) {
        return CF_FALSE;
    }
    if (!ini_run_close(&run, out)) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, s->file,
                           "%s: the document could not be recorded", s->file);
        cf_error_place(err, CF_REASON_STORAGE, 0, 0);
        return CF_FALSE;
    }
    while (depth > 0) {
        if (!out->end(out->ctx)) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, s->file,
                               "%s: the document could not be recorded", s->file);
            cf_error_place(err, CF_REASON_STORAGE, 0, 0);
            return CF_FALSE;
        }
        --depth;
    }
    if (!out->end(out->ctx)) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, s->file,
                           "%s: the document could not be recorded", s->file);
        cf_error_place(err, CF_REASON_STORAGE, 0, 0);
        return CF_FALSE;
    }
    return CF_TRUE;
}

static cf_bool ini_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    ini_scan s;

    cfi_text_open(&s.t, in);
    s.file = (in->name != NULL) ? in->name : "<ini>";
    return ini_document(&s, out, err);
}

#if CF_WITH_STREAM
/* The same document from a feed. */
static cf_bool ini_decode_stream(const cf_codec* self, cf_feed* in,
                                 const cf_doc_sink* out, cf_error* err) {
    cfi_window w;
    ini_scan   s;

    (void)self;
    if (!cfi_window_sink(&w, in, out, err)) {
        return CF_FALSE;
    }
    cfi_window_utf8(&w);
    if (!cfi_text_stream(&s.t, &w)) {
        return CF_FALSE;
    }
    s.file = (in->name != NULL) ? in->name : "<feed>";
    return ini_document(&s, out, err);
}
#define INI_STREAM ini_decode_stream
#else
#define INI_STREAM NULL
#endif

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
                               INI_STREAM,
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
                               INI_STREAM,
                               NULL};

#endif /* CF_WITH_EMIT */

#endif /* CF_WITH_INI */
