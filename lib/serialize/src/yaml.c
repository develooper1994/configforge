/*
 * yaml.c - YAML, read through the built-in parser, libfyaml or libyaml,
 * and written by hand. C89, but for the libfyaml half, whose header needs
 * C11.
 *
 * Reading is a parser's events mapped onto the document events, one to
 * one: a mapping is a table, a sequence an array, a scalar a scalar.
 * Three parsers can supply them (D-62, D-69), and only the last part of
 * the reader knows which: the built-in one (yamlparse.c), which reads all
 * of yaml-test-suite as YAML 1.2 says and needs nothing; libfyaml, which
 * does too; and libyaml, which follows YAML 1.1. Writing is a few dozen
 * lines of block style here, because
 * every value this library holds can be written in a handful of forms
 * and a parser's emitter would bring an allocation and a second state
 * machine for them.
 *
 * Anchors and aliases are read (D-63): an anchored node's events are
 * recorded in the sink's workspace and an alias replays them, each value
 * keeping the place it was written, so explain() names the one line it
 * came from; an alias expands to a bounded multiple of the document, in
 * events and in bytes of text, so a "billion laughs" is refused in linear
 * time and memory. The core schema's tags
 * (!!str, !!int, !!float, !!bool, !!null, !!map, !!seq) are honoured.
 * What a configuration has no place for is refused by name:
 *
 *   another tag (!custom) a type of the writing application's
 *   several documents     one file is one configuration
 *   a key that is not a   a configuration key is text
 *   scalar
 *   a top level that is   a configuration is a mapping
 *   not a mapping
 *
 * The decision that matters is about types (D-39). A plain scalar is
 * handed over as text, to be typed by its definition, exactly as an INI
 * value is; a quoted one is text, and says so. YAML 1.1 reads
 * "country: no" as false and "version: 3.10" as 3.1, and which of 1.1
 * and 1.2 a reader follows decides it - the problem every YAML
 * configuration has met. Here the program's contract decides, and the
 * library's one spelling of a boolean (D-24, "true" and "false" only)
 * means "no" is the text "no" under either version and under a
 * definition too. Without a contract, Tier 0 inference applies, as it
 * does to INI, and "3.10" written plain is the number it looks like:
 * quote what is meant as text. The one plain
 * scalar given a type of its own is null - "~", "null", or nothing -
 * which is a value here, as JSON's null is.
 */

#include "codecs_internal.h"
#include "doc_sink_internal.h"
#include "window_internal.h"
#include "yaml_internal.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"

/* Which parser: CF_YAML_LIBFYAML, CF_YAML_LIBYAML, or the built-in one. */
#include "configforge/cf_yamlparse.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"
#include "number_internal.h"

#include <string.h>
#include <stddef.h>

#if CF_WITH_YAML

/* Which parser reads (D-62, D-69): libfyaml or libyaml when the build
   chose one, the built-in one otherwise. */
#if CF_YAML_LIBFYAML
#include <libfyaml.h>
#elif CF_YAML_LIBYAML
#include <yaml.h>
#endif

/* ================================================================== *
 * Decoding
 * ================================================================== */

/* The node a mapping, a sequence or a scalar is, and how many levels are
   open around it. */
typedef struct yaml_level {
    unsigned char is_map;   /* a mapping, or else a sequence           */
    unsigned char want_key; /* in a mapping: the next scalar is a key  */
} yaml_level;

/* One event as this reader needs it, from libyaml or from a recording
   being replayed for an alias. Text points at libyaml's buffer or at the
   recording's pool, and lives until the event is handled. */
enum { YAML_EV_MAP, YAML_EV_SEQ, YAML_EV_SCALAR, YAML_EV_END };

/* A recorded event: what an alias replays. */
typedef struct yaml_rec {
    cf_u32 text; /* in the pool */
    cf_u32 n;
    cf_u32 tag; /* in the pool; ntag 0: none, else with its NUL */
    cf_u32 ntag;
    cf_u32 line;
    cf_u32 col;
    cf_u8  kind;
    cf_u8  plain;
} yaml_rec;

typedef struct yaml_ev {
    int             kind;
    const char*     text; /* a scalar's value */
    size_t          n;
    const char*     tag; /* resolved: NULL, "!" or a full tag */
    cf_bool         plain;
    unsigned        line; /* 1-based */
    unsigned        col;
    size_t          off;  /* the byte offset, (size_t)-1 when the backend has none */
    const yaml_rec* from; /* the recording an alias replays; NULL: the parser's */
} yaml_ev;

/* An anchor: its name in the pool, and the events its node recorded. */
enum { YAML_ANCHOR_OPEN, YAML_ANCHOR_CLOSED, YAML_ANCHOR_COUNTED };
typedef struct yaml_anchor {
    cf_u32 name;
    cf_u32 nlen;
    cf_u32 first;
    cf_u32 count;
    cf_u32 chain; /* the next anchor in the same bucket, + 1 */
    /* One field for two stages, so the anchor table keeps its size:
       while the node is open, the depth it opened at (the scan's depth
       plus one, never negative, as that depth is at least -1); once
       counted, the bytes a replay copies. */
    cf_u32 phase;
    cf_u8  state;
} yaml_anchor;

/* An alias expands to at most this many events per event read, with a
   floor, so a document of aliases of aliases ("a billion laughs") is
   refused in linear time rather than read in exponential. */
#define YAML_ALIAS_FACTOR 64u
#define YAML_ALIAS_FLOOR 4096u

/* And to at most this many bytes of scalar text per byte of the document,
   with a floor. Counting events alone lets one large scalar aliased a few
   thousand times copy gigabytes into the configuration from a megabyte of
   input; every replayed scalar is copied, so its bytes are what memory
   follows. 64 times matches the event rule and leaves room for what
   anchors are for: an anchor of a few kilobytes of shared defaults
   reused dozens of times stays well under it, and the 1 MiB floor lets a
   small document reuse a block freely. A megabyte of input can then
   become at most about 65 MiB of text, not 4 GiB. */
#define YAML_ALIAS_BYTES_FACTOR 64u
#define YAML_ALIAS_BYTES_FLOOR ((size_t)1024u * 1024u)

typedef struct yaml_scan {
    const char*        file;
    const cf_doc_sink* out;
    cf_error*          err;
    yaml_level*        level; /* own_level, or the sink's: most of them */
    yaml_level         own_level[CF_MAX_DEPTH];
    int                most;  /* the levels it allows, the document the first */
    int                depth; /* -1 before the top-level mapping */
    char*              key;   /* key_inl, or a block the sink lent (D-176) */
    size_t             kcap;
    size_t             klimit;  /* the longest a key may be (cf_sink_key_limit) */
    unsigned           numbers; /* CF_NUMBERS_* the sink asked for */
    char               key_inl[CF_KEY_MAX];
    size_t             klen;
    int                documents;
    int                rooted; /* the sink has the top-level mapping */

    /* Anchors, when the sink lends workspace (cf_doc_sink.reserve_work):
       events are recorded while an anchored node is open, and an alias
       replays its anchor's. */
    cf_bool       work;
    yaml_rec*     recs;
    size_t        nrecs;
    size_t        crecs;
    char*         pool;
    size_t        npool;
    size_t        cpool;
    yaml_anchor*  anchors;
    size_t        nanchors;
    size_t        canchors;
    cf_u32*       buckets;
    size_t        nbuckets;
    cf_u32        seed; /* what every hash of an anchor name starts from */
    int*          open; /* anchors whose node is open: own_open, or the sink's */
    int           own_open[CF_MAX_DEPTH + 1];
    int           nopen;
    unsigned long read;
    unsigned long replayed;
    size_t        bytes; /* scalar text replayed, and its bound */
    size_t        max_bytes;
    size_t        size; /* the document's, or how much of a stream is read */
} yaml_scan;

static cf_bool yaml_fail_off(yaml_scan* s, unsigned line, unsigned col, size_t off,
                             int reason, const char* what) {
    return cf_text_fail_at(s->err, CF_E_SOURCE, s->file, line, col, off, reason, "%s",
                           what);
}

static cf_bool yaml_fail_at(yaml_scan* s, unsigned line, unsigned col, int reason,
                            const char* what) {
    return yaml_fail_off(s, line, col, (size_t)-1, reason, what);
}

static cf_bool yaml_no_room(yaml_scan* s) {
    return cf_error_set(s->err, CF_E_MEMORY, NULL, s->file,
                        "no room to record what a YAML anchor names");
}

/* A larger block for one of the recording's arrays, the old one copied.
   What was outgrown stays where the sink put it until decode returns. */
static void* yaml_grow(yaml_scan* s, const void* old, size_t used, size_t* cap,
                       size_t size, size_t need) {
    size_t c = (*cap == 0u) ? 64u : *cap;
    void*  p;
    while (c < need) {
        if (c > (((size_t)-1 / size) / 2u)) {
            return NULL;
        }
        c *= 2u;
    }
    p = s->out->reserve_work(s->out->ctx, c * size);
    if ((p != NULL) && (used > 0u)) {
        (void)memcpy(p, old, used * size);
    }
    if (p != NULL) {
        *cap = c;
    }
    return p;
}

static cf_bool yaml_keep(yaml_scan* s, const char* p, size_t n, cf_u32* at) {
    char* pool;
    if ((s->npool + n) > s->cpool) {
        pool = (char*)yaml_grow(s, s->pool, s->npool, &s->cpool, 1, s->npool + n);
        if ((pool == NULL) || ((s->npool + n) > (cf_u32)-1)) {
            return yaml_no_room(s);
        }
        s->pool = pool;
    }
    if ((n > 0u) && (p != NULL)) {
        (void)memcpy(s->pool + s->npool, p, n);
    }
    *at = (cf_u32)s->npool;
    s->npool += n;
    return CF_TRUE;
}

/* The event, recorded while an anchored node is open. */
static cf_bool yaml_record(yaml_scan* s, const yaml_ev* e) {
    yaml_rec* r;
    if (s->nopen == 0) {
        return CF_TRUE;
    }
    if ((s->nrecs + 1u) > s->crecs) {
        yaml_rec* recs = (yaml_rec*)yaml_grow(s, s->recs, s->nrecs, &s->crecs,
                                              sizeof *recs, s->nrecs + 1u);
        if ((recs == NULL) || ((s->nrecs + 1u) > (cf_u32)-1)) {
            return yaml_no_room(s);
        }
        s->recs = recs;
    }
    r = &s->recs[s->nrecs];
    if (e->from != NULL) {
        *r = *e->from; /* its text is in the pool, and stays there */
        ++s->nrecs;
        return CF_TRUE;
    }
    r->kind  = (cf_u8)e->kind;
    r->plain = (cf_u8)(e->plain ? 1 : 0);
    r->line  = e->line;
    r->col   = e->col;
    r->n     = (cf_u32)e->n;
    r->ntag  = (e->tag != NULL) ? ((cf_u32)strlen(e->tag) + 1u) : 0u;
    if (!yaml_keep(s, e->text, e->n, &r->text) ||
        !yaml_keep(s, e->tag, r->ntag, &r->tag)) {
        return CF_FALSE;
    }
    ++s->nrecs;
    return CF_TRUE;
}

/* The latest anchor of that name, + 1; 0 when there is none. YAML lets a
   name be anchored again, and an alias means the one before it. */
static cf_u32 yaml_find(const yaml_scan* s, const char* p, size_t n) {
    cf_u32 i;
    if (s->nbuckets == 0u) {
        return 0;
    }
    i = s->buckets[(cf_u32)cf_text_hash(s->seed, p, n) & (s->nbuckets - 1u)];
    while (i != 0u) {
        const yaml_anchor* a = &s->anchors[i - 1u];
        if (((size_t)a->nlen == n) && (memcmp(s->pool + a->name, p, n) == 0)) {
            return i;
        }
        i = a->chain;
    }
    return 0;
}

/* The depth an anchored node opens at, for yaml_anchor.phase. */
static cf_u32 yaml_open_at(const yaml_scan* s) {
    const int open_at = s->depth + 1;
    return (open_at > 0) ? (cf_u32)open_at : 0u;
}

/* An anchor on the node about to open: from here its events are kept. */
static cf_bool yaml_anchor_open(yaml_scan* s, unsigned line, unsigned col,
                                const char* name, size_t n) {
    size_t       i;
    yaml_anchor* a;
    cf_u32       h;

    if (!s->work) {
        return yaml_fail_at(
            s, line, col, CF_REASON_STORAGE,
            "an anchor needs reader workspace, which this sink does not "
            "lend (cf_doc_sink.reserve_work)");
    }
    if (s->nopen > s->most) {
        return yaml_fail_at(s, line, col, CF_REASON_DEPTH, "nesting is too deep");
    }
    /* A name anchored again takes over its entry: an alias means the
       latest definition, so the older one can never be found again, and
       an entry per definition would make every lookup in that bucket walk
       them all. An entry whose node is still open is kept - its recording
       is not finished - and the new one goes in front of it; there are no
       more of those than levels of nesting. */
    i = yaml_find(s, name, n);
    if ((i != 0u) && (s->anchors[i - 1u].state != YAML_ANCHOR_OPEN)) {
        a                 = &s->anchors[i - 1u];
        a->first          = (cf_u32)s->nrecs;
        a->count          = 0;
        a->state          = YAML_ANCHOR_OPEN;
        a->phase          = yaml_open_at(s);
        s->open[s->nopen] = (int)(i - 1u);
        ++s->nopen;
        return CF_TRUE;
    }
    if ((s->nanchors + 1u) > s->canchors) {
        size_t       old = s->canchors;
        yaml_anchor* anchors =
            (yaml_anchor*)yaml_grow(s, s->anchors, s->nanchors, &s->canchors,
                                    sizeof *anchors, s->nanchors + 1u);
        cf_u32* buckets;
        if (anchors == NULL) {
            return yaml_no_room(s);
        }
        s->anchors = anchors;
        if (s->canchors != old) {
            /* Rehashed into twice as many buckets as anchors, newest first
               in each chain, so a name anchored again is found first. */
            size_t nb = s->canchors * 2u;
            buckets = (cf_u32*)s->out->reserve_work(s->out->ctx, nb * sizeof *buckets);
            if (buckets == NULL) {
                return yaml_no_room(s);
            }
            (void)memset(buckets, 0, nb * sizeof *buckets);
            for (i = 0; i < s->nanchors; ++i) {
                yaml_anchor* x = &s->anchors[i];
                cf_u32 b   = (cf_u32)cf_text_hash(s->seed, s->pool + x->name, x->nlen) &
                             (cf_u32)(nb - 1u);
                x->chain   = buckets[b];
                buckets[b] = (cf_u32)(i + 1u);
            }
            s->buckets  = buckets;
            s->nbuckets = nb;
        }
    }
    a = &s->anchors[s->nanchors];
    if (!yaml_keep(s, name, n, &a->name)) {
        return CF_FALSE;
    }
    a->nlen       = (cf_u32)n;
    a->first      = (cf_u32)s->nrecs;
    a->count      = 0;
    a->state      = YAML_ANCHOR_OPEN;
    a->phase      = yaml_open_at(s);
    h             = (cf_u32)cf_text_hash(s->seed, name, n) & (cf_u32)(s->nbuckets - 1u);
    a->chain      = s->buckets[h];
    s->buckets[h] = (cf_u32)(s->nanchors + 1u);
    s->open[s->nopen] = (int)s->nanchors;
    ++s->nopen;
    ++s->nanchors;
    return CF_TRUE;
}

/* After an event: each anchored node that just ended has all its events. */
static void yaml_anchor_close(yaml_scan* s) {
    while (s->nopen > 0) {
        yaml_anchor* a   = &s->anchors[s->open[s->nopen - 1]];
        const int    now = s->depth + 1;
        if ((now > 0) && ((cf_u32)now > a->phase)) {
            return;
        }
        a->count = (cf_u32)(s->nrecs - a->first);
        a->state = YAML_ANCHOR_CLOSED;
        --s->nopen;
    }
}

/* The name a node at the current position goes by: the pending key in
   a mapping, nothing in a sequence. */
static cf_bool yaml_name(yaml_scan* s, const yaml_ev* e, const char** name, size_t* n) {
    yaml_level* l = &s->level[s->depth];

    if (!l->is_map) {
        *name = NULL;
        *n    = 0;
        return CF_TRUE;
    }
    if (l->want_key) {
        return yaml_fail_off(
            s, e->line, e->col, e->off, CF_REASON_KEY,
            "a key has to be a scalar: a mapping or a sequence cannot be "
            "a configuration key");
    }
    *name       = s->key;
    *n          = s->klen;
    l->want_key = 1; /* this value answers the pending key */
    return CF_TRUE;
}

#define YAML_CORE "tag:yaml.org,2002:"

/* A tag this reader resolves: none, the non-specific "!", or one of the
   core schema's (YAML 1.2, 10.3). Any other names a type of the writing
   application's, which a configuration has no way to honour. */
static cf_bool yaml_known_tag(yaml_scan* s, const yaml_ev* e, const char* want) {
    if ((e->tag == NULL) || (strcmp(e->tag, "!") == 0)) {
        return CF_TRUE;
    }
    if ((strncmp(e->tag, YAML_CORE, sizeof YAML_CORE - 1u) == 0) && (want != NULL)) {
        const char* t = e->tag + sizeof YAML_CORE - 1;
        if ((strcmp(t, want) == 0) ||
            ((want[0] == '\0') &&
             ((strcmp(t, "str") == 0) || (strcmp(t, "int") == 0) ||
              (strcmp(t, "float") == 0) || (strcmp(t, "bool") == 0) ||
              (strcmp(t, "null") == 0)))) {
            return CF_TRUE;
        }
    }
    /* The tag is not shown: it may be a secret that lacks its quotes. */
    return yaml_fail_off(
        s, e->line, e->col, e->off, CF_REASON_UNSUPPORTED,
        "a tag that this library does not resolve: the core schema's !!str, !!int, "
        "!!float, !!bool, !!null, !!map and !!seq are, and a text that begins with "
        "'!' needs quotes");
}

static cf_bool yaml_open(yaml_scan* s, const yaml_ev* e) {
    cf_bool     is_map = (e->kind == YAML_EV_MAP) ? CF_TRUE : CF_FALSE;
    const char* name   = NULL;
    size_t      n      = 0;
    cf_bool     ok;

    if (!yaml_known_tag(s, e, is_map ? "map" : "seq")) {
        return CF_FALSE;
    }
    if (s->depth < 0) {
        if (!is_map) {
            return yaml_fail_off(
                s, e->line, e->col, e->off, CF_REASON_TOP_LEVEL,
                "a configuration is a mapping at the top, not a sequence");
        }
        ok = s->out->begin_table(s->out->ctx, NULL, 0);
        if (ok != CF_FALSE) {
            s->rooted = 1;
        }
    } else {
        if (!yaml_name(s, e, &name, &n)) {
            return CF_FALSE;
        }
        if ((s->depth + 1) >= s->most) {
            return yaml_fail_off(s, e->line, e->col, e->off, CF_REASON_DEPTH,
                                 "nesting is too deep");
        }
        ok = is_map ? s->out->begin_table(s->out->ctx, name, n)
                    : s->out->begin_array(s->out->ctx, name, n);
    }
    if (!ok) {
        return yaml_fail_off(s, e->line, e->col, e->off, CF_REASON_KEY,
                             "not a valid key");
    }
    ++s->depth;
    s->level[s->depth].is_map   = (unsigned char)(is_map ? 1 : 0);
    s->level[s->depth].want_key = 1;
    return CF_TRUE;
}

/* "~", "null" in any of YAML's three spellings, or nothing at all. */
static cf_bool yaml_is_null(const char* p, size_t n) {
    return ((n == 0u) || ((n == 1u) && (p[0] == '~')) ||
            ((n == 4u) && ((memcmp(p, "null", 4) == 0) || (memcmp(p, "Null", 4) == 0) ||
                           (memcmp(p, "NULL", 4) == 0))))
               ? CF_TRUE
               : CF_FALSE;
}

/* .inf or .nan, signed or not, in the forms YAML 1.2 lists: 0 for neither,
   1 for an infinity, 2 for NaN, which has no sign. */
static int yaml_nonfinite(const char* p, size_t n) {
    static const char* const odd[] = {".inf", ".Inf", ".INF", ".nan", ".NaN", ".NAN"};
    size_t k = ((n > 0u) && ((p[0] == '+') || (p[0] == '-'))) ? 1u : 0u;
    int    i;

    if ((n - k) != 4u) {
        return 0;
    }
    for (i = 0; i < 6; ++i) {
        if ((memcmp(p + k, odd[i], 4) == 0) && ((k == 0u) || (i < 3))) {
            return (i < 3) ? 1 : 2;
        }
    }
    return 0;
}

/* Whether a plain scalar is a number past the range: digits the core
   schema reads as an integer that 64 bits do not hold, or a real past the
   largest double. */
static cf_bool yaml_past_range(const char* p, size_t n) {
    size_t i     = ((n > 0u) && ((p[0] == '+') || (p[0] == '-'))) ? 1u : 0u;
    size_t first = i;
    cf_i64 v     = 0;

    if ((i < n) && (p[i] == '0') && ((i + 1u) < n) &&
        cf_is_digit((unsigned char)p[i + 1u])) {
        return CF_FALSE; /* 007: text, as a number that fits is */
    }
    while ((i < n) && cf_is_digit((unsigned char)p[i])) {
        ++i;
    }
    if (i == n) {
        return ((i > first) && !cf_text_to_i64(p, n, &v, NULL)) ? CF_TRUE : CF_FALSE;
    }
#if CF_WITH_REAL
    {
        double   d     = 0.0;
        unsigned flags = 0u;
        return (!cf_text_to_f64_flags(p, n, &d, NULL, &flags) &&
                (flags & CF_F64_OVERFLOW) != 0u)
                   ? CF_TRUE
                   : CF_FALSE;
    }
#else
    return CF_FALSE;
#endif
}

/* An integer as the core schema writes it: digits, after a sign or none. */
static cf_bool yaml_is_digits(const char* p, size_t n) {
    size_t       i     = ((n > 0u) && ((p[0] == '+') || (p[0] == '-'))) ? 1u : 0u;
    const size_t first = i;

    while ((i < n) && cf_is_digit((unsigned char)p[i])) {
        ++i;
    }
    return ((i == n) && (i > first)) ? CF_TRUE : CF_FALSE;
}

/* A scalar tagged with a core type is that type, as YAML 1.2's core
   schema spells it; a value that is not one is refused, by name. */
static cf_bool yaml_tagged(yaml_scan* s, const yaml_ev* e, cf_value* v, cf_bool* plain,
                           cf_bool* number) {
    const char* t = e->tag + sizeof YAML_CORE - 1;
    *plain        = CF_FALSE;
    if (strcmp(t, "str") == 0) {
        cf_value_text(v, e->text, e->n);
        return CF_TRUE;
    }
    if ((strcmp(t, "null") == 0) && yaml_is_null(e->text, e->n)) {
        cf_value_null(v);
        return CF_TRUE;
    }
    if (strcmp(t, "bool") == 0) {
        static const char* const yes[] = {"true", "True", "TRUE"};
        static const char* const no[]  = {"false", "False", "FALSE"};
        int                      i;
        for (i = 0; i < 3; ++i) {
            if ((e->n == strlen(yes[i])) && (memcmp(e->text, yes[i], e->n) == 0)) {
                cf_value_bool(v, CF_TRUE);
                return CF_TRUE;
            }
            if ((e->n == strlen(no[i])) && (memcmp(e->text, no[i], e->n) == 0)) {
                cf_value_bool(v, CF_FALSE);
                return CF_TRUE;
            }
        }
    }
    if (strcmp(t, "int") == 0) {
        cf_i64 i;
        if (cf_text_to_i64(e->text, e->n, &i, NULL) != CF_FALSE) {
            cf_value_int(v, i);
            return CF_TRUE;
        }
        if (((s->numbers & CF_NUMBERS_TEXT) != 0u) && yaml_is_digits(e->text, e->n) &&
            yaml_past_range(e->text, e->n)) {
            cf_value_text(v, e->text, e->n);
            *number = CF_TRUE;
            return CF_TRUE;
        }
    }
    if (strcmp(t, "float") == 0) {
#if CF_WITH_REAL
        double   d;
        unsigned flags = 0u;
        cf_bool  ok    = cf_text_to_f64_flags(e->text, e->n, &d, NULL, &flags);
        int      odd;
        if ((flags & CF_F64_UNDERFLOW) != 0u &&
            (s->numbers & CF_NUMBERS_NO_UNDERFLOW) != 0u) {
            return yaml_fail_off(s, e->line, e->col, e->off, CF_REASON_NUMBER_RANGE,
                                 CFI_UNDERFLOW_TEXT);
        }
        if (ok) {
            cf_value_real(v, d);
            return CF_TRUE;
        }
        if ((flags & CF_F64_OVERFLOW) != 0u && (s->numbers & CF_NUMBERS_TEXT) != 0u) {
            cf_value_text(v, e->text, e->n);
            *number = CF_TRUE;
            return CF_TRUE;
        }
        odd = yaml_nonfinite(e->text, e->n);
        if (odd != 0 && (s->numbers & CF_NUMBERS_NONFINITE) != 0u) {
            cf_value_real(v, cfi_f64_nonfinite(odd == 2, e->text[0] == '-'));
            return CF_TRUE;
        }
#endif
        /* .inf and .nan: the library keeps reals finite, so the text, for
           a definition to refuse or keep (as TOML's inf is, D-62). */
        if (yaml_nonfinite(e->text, e->n) != 0) {
            cf_value_text(v, e->text, e->n);
            *plain = CF_TRUE;
            return CF_TRUE;
        }
    }
    {
        char what[160];
        (void)cf_fmt(what, sizeof what, "the value is not a !!%s", t);
        return yaml_fail_off(s, e->line, e->col, e->off, CF_REASON_SYNTAX, what);
    }
}

static cf_bool yaml_scalar(yaml_scan* s, const yaml_ev* e) {
    cf_bool     plain  = e->plain;
    cf_bool     number = CF_FALSE;
    yaml_level* l;
    const char* name;
    size_t      nlen;
    cf_value    v;
    cf_loc      at;

    if (!yaml_known_tag(s, e, "")) {
        return CF_FALSE;
    }
    if (s->depth < 0) {
        /* A document that is one scalar - or empty, which libyaml reads
           as a single empty one. */
        if (plain && (e->n == 0u) && (e->tag == NULL)) {
            return CF_TRUE;
        }
        return yaml_fail_off(
            s, e->line, e->col, e->off, CF_REASON_TOP_LEVEL,
            "a configuration is a mapping at the top, not a single value");
    }
    l = &s->level[s->depth];
    if (l->is_map && l->want_key) {
        if (e->n == 0u) {
            return yaml_fail_off(s, e->line, e->col, e->off, CF_REASON_KEY,
                                 "an empty key");
        }
        if (e->n >= s->kcap) {
            if (s->klimit <= ((size_t)CF_KEY_MAX - 1u)) {
                return yaml_fail_off(s, e->line, e->col, e->off, CF_REASON_TOO_LONG,
                                     "the key is too long");
            }
            if (e->n > s->klimit) {
                return yaml_fail_off(s, e->line, e->col, e->off, CF_REASON_BUDGET,
                                     "a key is longer than the sizing cap");
            }
            if (!cf_sink_grow(s->out, &s->key, &s->kcap, 0, e->n + 1u)) {
                return cf_error_set(s->err, CF_E_MEMORY, NULL, s->file,
                                    "no room to read a YAML key");
            }
        }
        (void)memcpy(s->key, e->text, e->n);
        s->key[e->n] = '\0';
        s->klen      = e->n;
        l->want_key  = 0;
        return CF_TRUE;
    }
    if (!yaml_name(s, e, &name, &nlen)) {
        return CF_FALSE;
    }
    if ((e->tag != NULL) && (strcmp(e->tag, "!") != 0)) {
        cf_value_null(&v); /* an analyzer cannot see that a refusal ends here */
        if (!yaml_tagged(s, e, &v, &plain, &number)) {
            return CF_FALSE;
        }
        number = (number || (v.type == CF_TYPE_INT) || (v.type == CF_TYPE_REAL))
                     ? CF_TRUE
                     : CF_FALSE;
    } else if (plain && (e->tag == NULL) && yaml_is_null(e->text, e->n)) {
        cf_value_null(&v);
        plain = CF_FALSE;
#if CF_WITH_REAL
    } else if (plain && e->tag == NULL && (s->numbers & CF_NUMBERS_NONFINITE) != 0u &&
               yaml_nonfinite(e->text, e->n) != 0) {
        cf_value_real(&v, cfi_f64_nonfinite(yaml_nonfinite(e->text, e->n) == 2,
                                            e->text[0] == '-'));
        number = CF_TRUE;
#endif
    } else if (plain && (e->tag == NULL) && ((s->numbers & CF_NUMBERS_TEXT) != 0u) &&
               yaml_past_range(e->text, e->n)) {
        cf_value_text(&v, e->text, e->n);
        number = CF_TRUE;
    } else {
        /* "!" is the non-specific tag of a quoted scalar: text, typed. */
        cf_value_text(&v, e->text, e->n);
        if (e->tag != NULL) {
            plain = CF_FALSE;
        }
    }
    at.file = s->file;
    at.line = e->line;
    at.col  = e->col;
    if (number != CF_FALSE) {
        /* A tagged number, or a plain one the program asked for (D-241):
           its literal goes with the value. */
        if (!cf_sink_number(s->out, name, nlen, &v, e->text, e->n, &at)) {
            return yaml_fail_off(s, e->line, e->col, e->off, CF_REASON_KEY,
                                 "not a valid key");
        }
        return CF_TRUE;
    }
    if (!s->out->scalar(s->out->ctx, name, nlen, &v, plain, &at)) {
        return yaml_fail_off(s, e->line, e->col, e->off, CF_REASON_KEY,
                             "not a valid key");
    }
    return CF_TRUE;
}

/* One node event, read or replayed: recorded for any open anchor, then
   handed to the document. */
static cf_bool yaml_handle(yaml_scan* s, const yaml_ev* e) {
    cf_bool ok;
    if (!yaml_record(s, e)) {
        return CF_FALSE;
    }
    switch (e->kind) {
    case YAML_EV_MAP:
    case YAML_EV_SEQ:
        ok = yaml_open(s, e);
        break;
    case YAML_EV_SCALAR:
        ok = yaml_scalar(s, e);
        break;
    default:
        --s->depth;
        ok = s->out->end(s->out->ctx)
                 ? CF_TRUE
                 : yaml_fail_off(s, e->line, e->col, e->off, CF_REASON_STORAGE,
                                 "the document could not be recorded");
        break;
    }
    if (ok != CF_FALSE) {
        yaml_anchor_close(s);
    }
    return ok;
}

/* The bound of the text aliases may expand to. Saturated rather than wrapped, for a
   document near SIZE_MAX. */
static void yaml_budget(yaml_scan* s) {
    s->max_bytes =
        (s->size > (((size_t)-1 - YAML_ALIAS_BYTES_FLOOR) / YAML_ALIAS_BYTES_FACTOR))
            ? (size_t)-1
            : ((s->size * YAML_ALIAS_BYTES_FACTOR) + YAML_ALIAS_BYTES_FLOOR);
}

/* An alias: its anchor's events again, where the alias stands. Each value
   keeps the place it was written at, which is the anchor's: explain()
   names the one line the value came from. */
static cf_bool yaml_alias(yaml_scan* s, const char* name, size_t n, unsigned line,
                          unsigned col) {
    cf_u32      i = yaml_find(s, name, n);
    cf_u32      k;
    yaml_anchor a;
    size_t      bytes = 0;
    size_t      left  = s->max_bytes - s->bytes;
    cf_bool     fits  = CF_TRUE;

    ++s->read;
    if (i == 0u) {
        return yaml_fail_at(s, line, col, CF_REASON_SYNTAX,
                            "an alias of an anchor not defined before it");
    }
    a = s->anchors[i - 1u];
    if (a.state == YAML_ANCHOR_OPEN) {
        return yaml_fail_at(s, line, col, CF_REASON_STRUCTURE,
                            "an alias inside the node its anchor names");
    }
    if ((s->replayed + a.count) > ((s->read * YAML_ALIAS_FACTOR) + YAML_ALIAS_FLOOR)) {
        return yaml_fail_at(s, line, col, CF_REASON_BUDGET,
                            "aliases expand to far more than the document holds");
    }
    /* The text the replay hands over, keys included, counted before any of
       it is. Recordings share their text, so its sum has no bound but the
       budget: each part is held to what is left, and nothing wraps. */
    if (a.state == YAML_ANCHOR_COUNTED) {
        bytes = a.phase;
        fits  = (bytes <= left) ? CF_TRUE : CF_FALSE;
    } else {
        for (k = 0; (k < a.count) && (fits == CF_TRUE); ++k) {
            const size_t part = s->recs[a.first + k].n;

            if (part > (left - bytes)) {
                fits = CF_FALSE;
            } else {
                bytes += part;
            }
        }
        /* A closed recording cannot change. Cache its total, not the
           remaining budget, which must still be checked on every alias. */
        if ((fits == CF_TRUE) && ((size_t)(cf_u32)bytes == bytes)) {
            s->anchors[i - 1u].phase = (cf_u32)bytes;
            s->anchors[i - 1u].state = YAML_ANCHOR_COUNTED;
        }
    }
    if (fits == CF_FALSE) {
        return yaml_fail_at(s, line, col, CF_REASON_BUDGET,
                            "aliases expand to far more than the document holds");
    }
    s->bytes += bytes;
    s->replayed += a.count;
    for (k = 0; k < a.count; ++k) {
        /* Copied out: replaying records into the same array, which may
           move it. The pool stays where it is: a replay adds nothing. */
        const yaml_rec r = s->recs[a.first + k];
        yaml_ev        e;

        e.kind  = r.kind;
        e.text  = s->pool + r.text;
        e.n     = r.n;
        e.tag   = (r.ntag > 0u) ? (s->pool + r.tag) : NULL;
        e.plain = r.plain ? CF_TRUE : CF_FALSE;
        e.line  = r.line;
        e.col   = r.col;
        e.off   = (size_t)-1;
        e.from  = &r;
        if (!yaml_handle(s, &e)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* A node event from the parser, with the anchor on it if any. */
static cf_bool yaml_node(yaml_scan* s, const yaml_ev* e, const char* anchor, size_t n) {
    ++s->read;
    if ((anchor != NULL) && !yaml_anchor_open(s, e->line, e->col, anchor, n)) {
        return CF_FALSE;
    }
    return yaml_handle(s, e);
}

static cf_bool yaml_document(yaml_scan* s, unsigned line, unsigned col) {
    if (++s->documents > 1) {
        return yaml_fail_at(s, line, col, CF_REASON_TRAILING,
                            "a second document: one file is one configuration");
    }
    return CF_TRUE;
}

/* The end of the stream. Nothing in the file is an empty configuration,
   not an error, which is what an empty INI or TOML file is too. */
static cf_bool yaml_stream_end(yaml_scan* s, unsigned line, unsigned col) {
    if ((s->depth < 0) && !s->rooted) {
        return (s->out->begin_table(s->out->ctx, NULL, 0) && s->out->end(s->out->ctx))
                   ? CF_TRUE
                   : yaml_fail_at(s, line, col, CF_REASON_STORAGE,
                                  "the document could not be recorded");
    }
    return CF_TRUE;
}

static void yaml_scan_init(yaml_scan* s, const cf_blob* in, const cf_doc_sink* out,
                           cf_error* err) {
    (void)memset(s, 0, sizeof *s);
    s->seed    = (cf_u32)cf_text_seed(s);
    s->file    = (in->name != NULL) ? in->name : "<yaml>";
    s->out     = out;
    s->err     = err;
    s->depth   = -1;
    s->level   = s->own_level;
    s->open    = s->own_open;
    s->most    = CF_MAX_DEPTH;
    s->key     = s->key_inl;
    s->kcap    = sizeof s->key_inl;
    s->klimit  = cf_sink_key_limit(out);
    s->numbers = cfi_sink_numbers(out);
    s->size    = in->n;
    yaml_budget(s);
    s->work = ((out->size >=
                offsetof(cf_doc_sink, reserve_work) + sizeof out->reserve_work) &&
               (out->reserve_work != NULL))
                  ? CF_TRUE
                  : CF_FALSE;
}

/* A node event's common fields: the tag as written, or none. */
static void yaml_ev_init(yaml_ev* e, int kind, const char* tag, unsigned line,
                         unsigned col) {
    e->kind  = kind;
    e->text  = NULL;
    e->n     = 0;
    e->plain = CF_FALSE;
    e->tag   = tag;
    e->line  = line;
    e->col   = col;
    e->off   = (size_t)-1;
}

#if CF_YAML_LIBFYAML || CF_YAML_LIBYAML
/* External scanners may accept a header comment without the separating
   whitespace YAML 1.2 requires. A cheap candidate search avoids a second scanner in
   the ordinary case; the scanner confirms actual block scalar tokens so
   the same bytes inside quoted strings or comments are not rejected. */
static size_t yaml_header_hash(const char* p, size_t n) {
    size_t i = 1;

    if (n == 0 || (*p != '|' && *p != '>')) {
        return 0;
    }
    while (i < n && i <= 2u &&
           (p[i] == '+' || p[i] == '-' || (p[i] >= '1' && p[i] <= '9'))) {
        ++i;
    }
    return (i < n && p[i] == '#') ? i : 0;
}

static cf_bool yaml_header_candidate(const cf_blob* in) {
    const char* p    = in->p;
    size_t      left = in->n;

    while (left > 0) {
        const char* hash = (const char*)memchr(p, '#', left);
        size_t      back;

        if (hash == NULL) {
            break;
        }
        for (back = 1; back <= 3u && back <= (size_t)(hash - in->p); ++back) {
            if (yaml_header_hash(hash - back, back + 1u) != 0) {
                return CF_TRUE;
            }
        }
        left -= (size_t)(hash - p) + 1u;
        p = hash + 1;
    }
    return CF_FALSE;
}

/* Use the same byte columns and CR/LF tracking as the built-in reader. */
static cf_bool yaml_header_error(yaml_scan* s, const cf_blob* in, size_t hash) {
    const char*   p  = in->p + cf_blob_skip_bom(in);
    const char*   at = in->p + hash;
    cf_text_track pos;

    cf_text_track_init(&pos, p);
    while ((p = cf_text_eol(CF_NL_ANY, p, at)) < at) {
        p += cf_text_break(CF_NL_ANY, p, at);
        cf_text_track_line(&pos, p);
    }
    return yaml_fail_off(s, pos.line, cf_text_track_col(&pos, at), hash,
                         CF_REASON_SYNTAX,
                         "a block scalar's header needs whitespace before a comment");
}

#endif

#if CF_YAML_LIBFYAML

/* ------------------------------------------------------------------ *
 * Through libfyaml (YAML 1.2, complete on yaml-test-suite)
 * ------------------------------------------------------------------ */

/* A token's text, or "" for none (libfyaml gives an empty plain scalar
   no token). */
static const char* yaml_fy_text(struct fy_token* t, size_t* n) {
    const char* p = (t != NULL) ? fy_token_get_text(t, n) : NULL;
    if (p == NULL) {
        *n = 0;
        return "";
    }
    return p;
}

/* A tag token's tag, NUL-terminated into buf, or NULL for none. libfyaml
   resolves the handle, so !!str arrives as tag:yaml.org,2002:str. */
static const char* yaml_fy_tag(struct fy_token* t, char* buf, size_t cap) {
    size_t      n;
    const char* p = (t != NULL) ? fy_token_get_text(t, &n) : NULL;
    if (p == NULL) {
        return NULL;
    }
    if (n >= cap) {
        n = cap - 1u;
    }
    memcpy(buf, p, n);
    buf[n] = '\0';
    return buf;
}

static cf_bool yaml_fy_event(yaml_scan* s, struct fy_event* ev, cf_bool* done) {
    const struct fy_mark* m    = fy_event_start_mark(ev);
    unsigned              line = (m != NULL) ? (unsigned)m->line + 1u : 1u;
    unsigned              col  = (m != NULL) ? (unsigned)m->column + 1u : 1u;
    yaml_ev               e;
    char                  tag[256];
    struct fy_token*      anchor = NULL;
    const char*           a      = NULL;
    size_t                an     = 0;

    e.from = NULL;
    switch (ev->type) {
    case FYET_NONE:
    case FYET_STREAM_START:
    case FYET_DOCUMENT_END:
        return CF_TRUE;
    case FYET_DOCUMENT_START:
        return yaml_document(s, line, col);
    case FYET_STREAM_END:
        *done = CF_TRUE;
        return yaml_stream_end(s, line, col);
    case FYET_ALIAS: {
        size_t      n;
        const char* p = yaml_fy_text(ev->alias.anchor, &n);
        return yaml_alias(s, p, n, line, col);
    }
    case FYET_SCALAR:
        yaml_ev_init(&e, YAML_EV_SCALAR, yaml_fy_tag(ev->scalar.tag, tag, sizeof tag),
                     line, col);
        e.text  = yaml_fy_text(ev->scalar.value, &e.n);
        e.plain = (ev->scalar.value == NULL ||
                   fy_token_scalar_style(ev->scalar.value) == FYSS_PLAIN)
                      ? CF_TRUE
                      : CF_FALSE;
        if (e.tag == NULL && !e.plain) {
            e.tag = "!"; /* a quoted scalar's non-specific tag: text */
        }
        anchor = ev->scalar.anchor;
        break;
    case FYET_SEQUENCE_START:
        yaml_ev_init(&e, YAML_EV_SEQ,
                     yaml_fy_tag(ev->sequence_start.tag, tag, sizeof tag), line, col);
        anchor = ev->sequence_start.anchor;
        break;
    case FYET_MAPPING_START:
        yaml_ev_init(&e, YAML_EV_MAP,
                     yaml_fy_tag(ev->mapping_start.tag, tag, sizeof tag), line, col);
        anchor = ev->mapping_start.anchor;
        break;
    case FYET_SEQUENCE_END:
    case FYET_MAPPING_END:
        yaml_ev_init(&e, YAML_EV_END, NULL, line, col);
        break;
    default:
        return CF_TRUE;
    }
    if (anchor != NULL) {
        a = yaml_fy_text(anchor, &an);
    }
    return yaml_node(s, &e, a, an);
}

/* libfyaml's first collected error, as this library words a place. */
static cf_bool yaml_fy_fail(yaml_scan* s, struct fy_diag* diag) {
    void*                 iter = NULL;
    struct fy_diag_error* d =
        (diag != NULL) ? fy_diag_errors_iterate(diag, &iter) : NULL;
    if (d == NULL) {
        return yaml_fail_at(s, 1u, 1u, CF_REASON_SYNTAX, "not YAML");
    }
    if (d->msg != NULL &&
        strstr(d->msg,
               "invalid comment without whitespace after block scalar indicator") !=
            NULL) {
        return yaml_fail_at(
            s, (unsigned)d->line + 1u, (unsigned)d->column + 1u, CF_REASON_SYNTAX,
            "a block scalar's header needs whitespace before a comment");
    }
    return yaml_fail_at(s, (unsigned)d->line + 1u, (unsigned)d->column + 1u,
                        CF_REASON_SYNTAX, (d->msg != NULL) ? d->msg : "not YAML");
}

/* The build's least libfyaml (src/serialize/CMakeLists.txt, D-62). */
#ifndef CF_FYAML_MIN_MAJOR
#define CF_FYAML_MIN_MAJOR 0
#define CF_FYAML_MIN_MINOR 9
#define CF_FYAML_MIN_PATCH 1
#endif

/* Whether the libfyaml this program runs against is at least the build's
   least one. Asked of the library at run time, not of the header: 0.8 and
   0.9 share the soname libfyaml.so.0, so a program built against 0.9.6
   loads Ubuntu 24.04's 0.8 just as well - which hangs on malformed input
   (libfyaml issue 101). A version that cannot be read is not taken. */
static cf_bool yaml_fy_version_ok(const char** have) {
    const char* p    = fy_library_version();
    cf_u64      v[3] = {0u, 0u, 0u};
    size_t      n;
    int         i;

    *have = (p != NULL) ? p : "unknown";
    if (p == NULL) {
        return CF_FALSE;
    }
    for (i = 0; i < 3; ++i) {
        if (!cf_text_to_u64(p, strlen(p), &v[i], &n)) {
            return CF_FALSE;
        }
        p += n;
        if (i < 2 && *p++ != '.') {
            return CF_FALSE;
        }
    }
    if (v[0] != (cf_u64)CF_FYAML_MIN_MAJOR) {
        return (v[0] > (cf_u64)CF_FYAML_MIN_MAJOR) ? CF_TRUE : CF_FALSE;
    }
    if (v[1] != (cf_u64)CF_FYAML_MIN_MINOR) {
        return (v[1] > (cf_u64)CF_FYAML_MIN_MINOR) ? CF_TRUE : CF_FALSE;
    }
    return (v[2] >= (cf_u64)CF_FYAML_MIN_PATCH) ? CF_TRUE : CF_FALSE;
}

/* The token start mark for a block scalar is just after its header.
   The preceding token's end mark skips any key, anchor or tag. Between
   them there can be separation and whole comment lines before the header. */
static cf_bool yaml_fy_headers(yaml_scan* s, const cf_blob* in,
                               const struct fy_parse_cfg* cfg) {
    struct fy_parser* fyp = fy_parser_create(cfg);
    struct fy_token*  token;
    size_t            previous = cf_blob_skip_bom(in);
    cf_bool           ok       = CF_TRUE;

    if (fyp == NULL || fy_parser_set_string(fyp, in->p, in->n) != 0) {
        if (fyp != NULL) {
            fy_parser_destroy(fyp);
        }
        return cf_error_set(s->err, CF_E_MEMORY, NULL, s->file,
                            "no room for a YAML parser");
    }
    while (ok && (token = fy_scan(fyp)) != NULL) {
        const struct fy_mark* start = fy_token_start_mark(token);
        const struct fy_mark* end   = fy_token_end_mark(token);
        enum fy_scalar_style  style = fy_token_scalar_style(token);

        if ((style == FYSS_LITERAL || style == FYSS_FOLDED) && start != NULL &&
            start->input_pos <= in->n && previous < start->input_pos) {
            size_t p = previous;

            while (p < start->input_pos) {
                char c = in->p[p];

                if (c == '#') {
                    while (p < start->input_pos && in->p[p] != '\r' &&
                           in->p[p] != '\n') {
                        ++p;
                    }
                } else if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                    ++p;
                } else {
                    size_t hash = yaml_header_hash(in->p + p, start->input_pos - p);

                    if (hash != 0) {
                        ok = yaml_header_error(s, in, p + hash);
                    }
                    break;
                }
            }
        }
        if (end != NULL && end->input_pos > previous) {
            previous = end->input_pos;
        }
        fy_scan_token_free(fyp, token);
    }
    fy_parser_destroy(fyp);
    return ok;
}

static cf_bool yaml_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    struct fy_parse_cfg cfg;
    struct fy_diag_cfg  dcfg;
    struct fy_diag*     diag;
    struct fy_parser*   fyp;
    struct fy_event*    ev;
    yaml_scan           s;
    cf_bool             ok   = CF_TRUE;
    cf_bool             done = CF_FALSE;
    const char*         have;

    yaml_scan_init(&s, in, out, err);
    if (!yaml_fy_version_ok(&have)) {
        return cf_error_set(
            err, CF_E_CAPABILITY, NULL, s.file,
            "YAML is read through libfyaml %d.%d.%d or later, and the "
            "one loaded is %s, which hangs on malformed input (libfyaml "
            "issue 101): install a newer libfyaml",
            CF_FYAML_MIN_MAJOR, CF_FYAML_MIN_MINOR, CF_FYAML_MIN_PATCH, have);
    }
    fy_diag_cfg_default(&dcfg);
    dcfg.fp = NULL; /* nothing on stderr: the error is reported here */
    diag    = fy_diag_create(&dcfg);
    if (diag == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, s.file,
                            "no room for a YAML parser");
    }
    fy_diag_set_collect_errors(diag, true);
    memset(&cfg, 0, sizeof cfg);
    cfg.flags = (enum fy_parse_cfg_flags)(FYPCF_QUIET | FYPCF_COLLECT_DIAG);
    cfg.diag  = diag;
    if (yaml_header_candidate(in)) {
        ok = yaml_fy_headers(&s, in, &cfg);
        if (!ok) {
            fy_diag_destroy(diag);
            return CF_FALSE;
        }
        fy_diag_reset_error(diag);
    }
    fyp = fy_parser_create(&cfg);
    if (fyp == NULL || fy_parser_set_string(fyp, in->p, in->n) != 0) {
        if (fyp != NULL) {
            fy_parser_destroy(fyp);
        }
        fy_diag_destroy(diag);
        return cf_error_set(err, CF_E_MEMORY, NULL, s.file,
                            "no room for a YAML parser");
    }
    while (ok && !done) {
        ev = fy_parser_parse(fyp);
        if (ev == NULL) {
            /* The end without a stream end is an error, collected. */
            ok = fy_parser_get_stream_error(fyp) ? yaml_fy_fail(&s, diag)
                                                 : yaml_stream_end(&s, 1u, 1u);
            break;
        }
        ok = yaml_fy_event(&s, ev, &done);
        fy_parser_event_free(fyp, ev);
    }
    if (ok && fy_parser_get_stream_error(fyp)) {
        ok = yaml_fy_fail(&s, diag);
    }
    fy_parser_destroy(fyp);
    fy_diag_destroy(diag);
    return ok;
}

#elif CF_YAML_LIBYAML

/* ------------------------------------------------------------------ *
 * Through libyaml (YAML 1.1; builds everywhere, MSVC included)
 * ------------------------------------------------------------------ */

static unsigned yaml_line(const yaml_mark_t* m) {
    return (unsigned)m->line + 1u;
}
static unsigned yaml_col(const yaml_mark_t* m) {
    return (unsigned)m->column + 1u;
}

static cf_bool yaml_header_check(yaml_scan* s, const cf_blob* in,
                                 yaml_parser_t* parser) {
    yaml_token_t token;
    size_t       byte  = cf_blob_skip_bom(in);
    size_t       index = 0;
    cf_bool      ok    = CF_TRUE;

    while (ok && yaml_parser_scan(parser, &token)) {
        cf_bool done = (token.type == YAML_STREAM_END_TOKEN) ? CF_TRUE : CF_FALSE;

        if (token.type == YAML_SCALAR_TOKEN &&
            (token.data.scalar.style == YAML_LITERAL_SCALAR_STYLE ||
             token.data.scalar.style == YAML_FOLDED_SCALAR_STYLE)) {
            size_t hash;

            /* Libyaml counts decoded characters, not UTF-8 bytes. */
            while (index < token.start_mark.index && byte < in->n) {
                ++byte;
                while (byte < in->n && ((unsigned char)in->p[byte] & 0xc0u) == 0x80u) {
                    ++byte;
                }
                ++index;
            }
            hash = yaml_header_hash(in->p + byte, in->n - byte);
            if (hash != 0) {
                ok = yaml_header_error(s, in, byte + hash);
            }
        }
        yaml_token_delete(&token);
        if (done) {
            break;
        }
    }
    if (ok && parser->error == YAML_MEMORY_ERROR) {
        return cf_error_set(s->err, CF_E_MEMORY, NULL, s->file,
                            "no room for a YAML parser");
    }
    /* Other scanner failures will be reported by the normal parse. */
    return ok;
}

/* One event. Sets *done at the end of the stream. The tag is the one
   written, or none: libyaml gives no tag to a node without one, and
   marks a "!" as implicit, so its implicit flags are no guide. */
static cf_bool yaml_event(yaml_scan* s, const yaml_event_t* ev, cf_bool* done) {
    unsigned           line = yaml_line(&ev->start_mark);
    unsigned           col  = yaml_col(&ev->start_mark);
    yaml_ev            e;
    const yaml_char_t* anchor = NULL;

    e.from = NULL;
    switch (ev->type) {
    case YAML_NO_EVENT:
    case YAML_STREAM_START_EVENT:
    case YAML_DOCUMENT_END_EVENT:
        return CF_TRUE;
    case YAML_DOCUMENT_START_EVENT:
        return yaml_document(s, line, col);
    case YAML_STREAM_END_EVENT:
        *done = CF_TRUE;
        return yaml_stream_end(s, line, col);
    case YAML_ALIAS_EVENT: {
        const char* name = (const char*)ev->data.alias.anchor;
        return yaml_alias(s, name, strlen(name), line, col);
    }
    case YAML_SCALAR_EVENT:
        yaml_ev_init(&e, YAML_EV_SCALAR, (const char*)ev->data.scalar.tag, line, col);
        e.text = (const char*)ev->data.scalar.value;
        e.n    = ev->data.scalar.length;
        e.plain =
            (ev->data.scalar.style == YAML_PLAIN_SCALAR_STYLE) ? CF_TRUE : CF_FALSE;
        if (e.tag == NULL && !e.plain) {
            e.tag = "!"; /* a quoted scalar's non-specific tag: text */
        }
        anchor = ev->data.scalar.anchor;
        break;
    case YAML_SEQUENCE_START_EVENT:
        yaml_ev_init(&e, YAML_EV_SEQ, (const char*)ev->data.sequence_start.tag, line,
                     col);
        anchor = ev->data.sequence_start.anchor;
        break;
    case YAML_MAPPING_START_EVENT:
        yaml_ev_init(&e, YAML_EV_MAP, (const char*)ev->data.mapping_start.tag, line,
                     col);
        anchor = ev->data.mapping_start.anchor;
        break;
    case YAML_SEQUENCE_END_EVENT:
    case YAML_MAPPING_END_EVENT:
        yaml_ev_init(&e, YAML_EV_END, NULL, line, col);
        break;
    default:
        return CF_TRUE;
    }
    return yaml_node(s, &e, (const char*)anchor,
                     (anchor != NULL) ? strlen((const char*)anchor) : 0u);
}

static cf_bool yaml_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    yaml_parser_t parser;
    yaml_event_t  ev;
    yaml_scan     s;
    cf_bool       ok   = CF_TRUE;
    cf_bool       done = CF_FALSE;
    /* libyaml is told the encoding, so it does not skip a leading byte order
       mark as it would when it detects one: it reads it as a character of
       the first line, and the first key then stands a column right of the
       next (`<BOM>a: ~` `b: 1` was refused). The mark is left out here,
       as the built-in parser leaves it out (D-248). */
    size_t bom = cf_blob_skip_bom(in);

    yaml_scan_init(&s, in, out, err);
    if (yaml_header_candidate(in)) {
        if (!yaml_parser_initialize(&parser)) {
            return cf_error_set(err, CF_E_MEMORY, NULL, s.file,
                                "no room for a YAML parser");
        }
        yaml_parser_set_input_string(&parser, (const unsigned char*)in->p + bom,
                                     in->n - bom);
        yaml_parser_set_encoding(&parser, YAML_UTF8_ENCODING);
        ok = yaml_header_check(&s, in, &parser);
        yaml_parser_delete(&parser);
        if (!ok) {
            return CF_FALSE;
        }
    }
    if (!yaml_parser_initialize(&parser)) {
        return cf_error_set(err, CF_E_MEMORY, NULL, s.file,
                            "no room for a YAML parser");
    }
    yaml_parser_set_input_string(&parser, (const unsigned char*)in->p + bom,
                                 in->n - bom);
    yaml_parser_set_encoding(&parser, YAML_UTF8_ENCODING);
    while (ok && !done) {
        if (!yaml_parser_parse(&parser, &ev)) {
            ok = yaml_fail_at(&s, yaml_line(&parser.problem_mark),
                              yaml_col(&parser.problem_mark), CF_REASON_SYNTAX,
                              (parser.problem != NULL) ? parser.problem : "not YAML");
            break;
        }
        ok = yaml_event(&s, &ev, &done);
        yaml_event_delete(&ev);
    }
    yaml_parser_delete(&parser);
    return ok;
}

#else /* the built-in parser */

/* ------------------------------------------------------------------ *
 * Through the built-in parser (yamlparse.c, D-69): YAML 1.2, all of
 * yaml-test-suite, no dependency
 * ------------------------------------------------------------------ */

static cf_bool yaml_b_document(void* ctx, unsigned line, unsigned col) {
    return yaml_document((yaml_scan*)ctx, line, col);
}

static cf_bool yaml_b_stream_end(void* ctx, unsigned line, unsigned col) {
    return yaml_stream_end((yaml_scan*)ctx, line, col);
}

static cf_bool yaml_b_alias(void* ctx, const char* name, size_t n, unsigned line,
                            unsigned col) {
    yaml_budget((yaml_scan*)ctx); /* a stream's grows as it is read */
    return yaml_alias((yaml_scan*)ctx, name, n, line, col);
}

static cf_bool yaml_b_node(void* ctx, const cf_yp_node* nd) {
    yaml_ev e;
    int     kind = (nd->kind == CF_YP_MAP)      ? YAML_EV_MAP
                   : (nd->kind == CF_YP_SEQ)    ? YAML_EV_SEQ
                   : (nd->kind == CF_YP_SCALAR) ? YAML_EV_SCALAR
                                                : YAML_EV_END;

    yaml_ev_init(&e, kind, nd->tag, nd->line, nd->col);
    e.off   = nd->off;
    e.from  = NULL;
    e.text  = nd->text;
    e.n     = nd->n;
    e.plain = nd->plain;
    if ((kind == YAML_EV_SCALAR) && (e.tag == NULL) && !e.plain) {
        e.tag = "!"; /* a quoted or block scalar's non-specific tag: text */
    }
    return yaml_node((yaml_scan*)ctx, &e, nd->anchor, nd->alen);
}

/* An entry of two plain words, as the two nodes that it is. */
static cf_bool yaml_pair_nodes(yaml_scan* s, const cf_yp_pair* p) {
    yaml_ev e;

    yaml_ev_init(&e, YAML_EV_SCALAR, NULL, p->line, p->ckey);
    e.off   = p->okey;
    e.from  = NULL;
    e.text  = p->key;
    e.n     = p->nkey;
    e.plain = CF_TRUE;
    if (!yaml_node(s, &e, NULL, 0u)) {
        return CF_FALSE;
    }
    e.col  = p->cval;
    e.off  = p->oval;
    e.text = p->val;
    e.n    = p->nval;
    return yaml_node(s, &e, NULL, 0u);
}

/* The same in one step, where no anchor is open to record it, the key fits, and the
   value is not null nor a number that the program asked for by CF_NUMBERS_*. */
static cf_bool yaml_b_pair(void* ctx, const cf_yp_pair* p) {
    yaml_scan* const s = (yaml_scan*)ctx;
    cf_value         v;
    cf_loc           at;

    if ((s->nopen != 0) || (s->depth < 0) || !s->level[s->depth].is_map ||
        !s->level[s->depth].want_key || (p->nkey >= s->kcap) ||
        ((s->numbers & (CF_NUMBERS_NONFINITE | CF_NUMBERS_TEXT)) != 0u) ||
        yaml_is_null(p->val, p->nval)) {
        return yaml_pair_nodes(s, p);
    }
    s->read += 2u;
    (void)memcpy(s->key, p->key, p->nkey);
    s->key[p->nkey] = '\0';
    s->klen         = p->nkey;
    cf_value_text(&v, p->val, p->nval);
    at.file = s->file;
    at.line = p->line;
    at.col  = p->cval;
    return s->out->scalar(s->out->ctx, s->key, p->nkey, &v, CF_TRUE, &at)
               ? CF_TRUE
               : yaml_fail_off(s, p->line, p->cval, p->oval, CF_REASON_KEY,
                               "not a valid key");
}

/* The parser decodes each scalar into room the sink lends, as the
   anchors' recordings do. */
static void* yaml_b_work(void* ctx, size_t n) {
    yaml_scan* s = (yaml_scan*)ctx;
    return s->work ? s->out->reserve_work(s->out->ctx, n) : NULL;
}

static void yaml_b_events(cf_yp_events* ev, yaml_scan* s) {
    ev->ctx        = s;
    ev->document   = yaml_b_document;
    ev->node       = yaml_b_node;
    ev->alias      = yaml_b_alias;
    ev->stream_end = yaml_b_stream_end;
    ev->work       = yaml_b_work;
    ev->pair       = yaml_b_pair;
}

/* The room for the levels past the build's that the sink asks for (D-331): the
   built-in parser's alone. */
static cf_bool yaml_raise(yaml_scan* s) {
    const size_t most = cfi_doc_sink_depth(s->out);

    if (most > (size_t)CF_MAX_DEPTH) {
        s->level =
            (yaml_level*)cfi_doc_sink_room(s->out, NULL, 0u, most, sizeof *s->level);
        s->open = (int*)cfi_doc_sink_room(s->out, NULL, 0u, most + 1u, sizeof *s->open);
        if ((s->level == NULL) || (s->open == NULL)) {
            return yaml_fail_at(s, 0u, 0u, CF_REASON_STORAGE,
                                "no work storage for the levels asked for");
        }
        s->most = (int)most;
    }
    return CF_TRUE;
}

static cf_bool yaml_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    yaml_scan    s;
    cf_yp_events ev;

    yaml_scan_init(&s, in, out, err);
    yaml_b_events(&ev, &s);
    return (yaml_raise(&s) &&
            cfi_yaml_parse_within(in, s.file, &ev, (size_t)s.most, err))
               ? CF_TRUE
               : CF_FALSE;
}

#if CF_WITH_STREAM
/* The same document from a feed. */
static cf_bool yaml_decode_stream(const cf_codec* self, cf_feed* in,
                                  const cf_doc_sink* out, cf_error* err) {
    cfi_window   w;
    yaml_scan    s;
    cf_yp_events ev;
    cf_blob      none;

    (void)self;
    if (!cfi_window_sink(&w, in, out, err)) {
        return CF_FALSE;
    }
    cfi_window_utf8(&w);
    cf_blob_mem(&none, "", 0u, (in->name != NULL) ? in->name : "<feed>");
    yaml_scan_init(&s, &none, out, err);
    yaml_b_events(&ev, &s);
    return (yaml_raise(&s) &&
            cfi_yaml_parse_window(&w, s.file, &ev, (size_t)s.most, &s.size, err))
               ? CF_TRUE
               : CF_FALSE;
}
#define YAML_STREAM yaml_decode_stream
#endif

#endif /* the YAML parser */

#ifndef YAML_STREAM
#define YAML_STREAM NULL /* a library is given the whole input */
#endif

/* ================================================================== *
 * Encoding
 *
 * Block style, two spaces a level, every string double-quoted - which
 * is also how JSON writes one, and JSON's escapes are a subset of
 * YAML's - so that nothing written here reads back as anything else
 * under 1.1 or 1.2. A key is written bare when it is a word no YAML
 * reader could take for a value, and quoted otherwise.
 *
 * A string is written as it is, but for what a reader would not take
 * as it stands (see yaml_quote), and a string that is not UTF-8 is not
 * written, because a YAML reader refuses the bytes and the file would
 * be one this library could not read back.
 * ================================================================== */

#if CF_WITH_EMIT

const cf_codec cf_codec_yaml = {sizeof(cf_codec),
                                "yaml",
                                ".yaml;.yml",
                                CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_ARRAYS |
                                    CF_CODEC_COMPACT,
                                yaml_decode,
                                cfi_yaml_encoder,
                                sizeof(yaml_enc),
                                NULL,
                                NULL,
                                YAML_STREAM,
                                NULL};

#else /* !CF_WITH_EMIT: read only */

const cf_codec cf_codec_yaml = {sizeof(cf_codec),
                                "yaml",
                                ".yaml;.yml",
                                CF_CODEC_READ | CF_CODEC_ARRAYS,
                                yaml_decode,
                                NULL,
                                0,
                                NULL,
                                NULL,
                                YAML_STREAM,
                                NULL};

#endif /* CF_WITH_EMIT */

#endif /* CF_WITH_YAML */
