/*
 * detect.c - the format of a document from its name, then its content
 * (D-73). C89.
 *
 * The name's format is taken as it stands: it is not read to be proved,
 * so no file that was read before is read differently. Only when the
 * name gives none does the content decide, and then by reading: every
 * candidate codec reads the bytes into a sink that keeps a hash of the
 * events, and one that accepts them and yields a keyed value is a
 * candidate. A look at the first bytes only orders the candidates, so a
 * wrong first guess costs one more reading and is never trusted.
 */

#include "configforge/cf_serialize.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include "detect_orders.h"

#include <string.h>

/* The builder's own codecs counted, at most. */
#define DETECT_OWN_MAX 16
#define DETECT_ORDER_MAX (DETECT_OWN_MAX + 8)

/* ------------------------------------------------------------------ *
 * The sink that keeps a hash and nothing else
 * ------------------------------------------------------------------ */

typedef struct trial {
    unsigned long h1;
    unsigned long h2;
    size_t        keyed; /* scalars and arrays with a name of their own */
    cf_arena*     ar;
    char*         text;
    size_t        text_cap;
} trial;

static void trial_mix(trial* t, const char* p, size_t n) {
    size_t i;

    for (i = 0; i < n; ++i) {
        unsigned long c = (unsigned long)(unsigned char)p[i];
        t->h1           = ((t->h1 ^ c) * 16777619UL) & 0xFFFFFFFFUL;
        t->h2           = ((t->h2 + c + 1UL) * 2654435761UL) & 0xFFFFFFFFUL;
    }
}

static void trial_event(trial* t, char kind, const char* name, size_t n) {
    trial_mix(t, &kind, 1);
    if (name != NULL) {
        trial_mix(t, name, n);
    }
    trial_mix(t, "", 1); /* a NUL ends the name */
}

static cf_bool trial_table(void* ctx, const char* name, size_t n) {
    trial_event((trial*)ctx, 'T', name, n);
    return CF_TRUE;
}

static cf_bool trial_array(void* ctx, const char* name, size_t n) {
    trial* t = (trial*)ctx;

    trial_event(t, 'A', name, n);
    if (name != NULL) {
        /* `ports = [80, 443]` is a keyed value, though its elements are
           not named. */
        ++t->keyed;
    }
    return CF_TRUE;
}

/* The value as the text it would be keyed by: a format that types it and
   one that does not read the same document the same way. */
static cf_bool trial_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                            cf_bool textual, const cf_loc* at) {
    trial* t = (trial*)ctx;

    (void)textual;
    (void)at;
    trial_event(t, 'S', name, n);
    if (v->type == CF_TYPE_TEXT) {
        trial_mix(t, v->u.t.p, v->u.t.n);
    } else {
        char   tmp[CF_VALUE_TEXT_MAX];
        size_t len = cf_value_to_text(v, tmp, sizeof tmp);
        trial_mix(t, tmp, len);
    }
    if (name != NULL) {
        ++t->keyed;
    }
    return CF_TRUE;
}

static cf_bool trial_end(void* ctx) {
    trial_event((trial*)ctx, 'E', NULL, 0);
    return CF_TRUE;
}

static char* trial_reserve_text(void* ctx, size_t n) {
    trial* t = (trial*)ctx;

    if (n > t->text_cap) {
        size_t cap = (t->text_cap == 0u) ? 256 : t->text_cap;
        char*  text;

        while (cap < n) {
            if (cap > ((size_t)-1 / 2u)) {
                cap = n;
                break;
            }
            cap *= 2u;
        }
        text = (t->ar != NULL) ? (char*)cf_arena_alloc(t->ar, cap) : NULL;
        if (text == NULL) {
            return NULL;
        }
        t->text     = text;
        t->text_cap = cap;
    }
    return t->text;
}

static void* trial_reserve_work(void* ctx, size_t n) {
    trial* t = (trial*)ctx;
    return (t->ar != NULL) ? cf_arena_alloc(t->ar, n) : NULL;
}

/* Whether `c` reads the bytes into at least one keyed value; the events'
   hash in h1 and h2 when it does. */
static cf_bool trial_read(const cf_codec* c, const cf_blob* in, cf_arena* ar,
                          unsigned long* h1, unsigned long* h2) {
    trial       t;
    cf_doc_sink sink;
    cf_error    err = CF_ERROR_INIT;

    (void)memset(&t, 0, sizeof t);
    t.h1 = 2166136261UL;
    t.h2 = 40503UL;
    t.ar = ar;
    (void)memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = trial_table;
    sink.begin_array  = trial_array;
    sink.scalar       = trial_scalar;
    sink.end          = trial_end;
    sink.ctx          = &t;
    sink.reserve_text = trial_reserve_text;
    sink.reserve_work = trial_reserve_work;
    if (!cfi_codec_decode_raw(c, in, &sink, &err) || (t.keyed == 0u)) {
        return CF_FALSE;
    }
    *h1 = t.h1;
    *h2 = t.h2;
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * The look at the first bytes
 * ------------------------------------------------------------------ */

static const char* const look_orders[][CF_DETECT_LOOK_FORMATS] = CF_DETECT_LOOK_ORDERS;

static cf_bool is_space(char c) {
    return ((c == ' ') || (c == '\t') || (c == '\r') || (c == '\n')) ? CF_TRUE
                                                                     : CF_FALSE;
}

/* Whether a second line has something in it: a JSON document on one line is no list
   of lines. */
static cf_bool has_two_lines(const char* p, size_t n) {
    size_t  i     = 0u;
    cf_bool found = CF_FALSE;

    while ((i < n) && is_space(p[i])) {
        ++i;
    }
    while ((i < n) && (p[i] != '\n')) {
        ++i;
    }
    for (; (i < n) && !found; ++i) {
        found = is_space(p[i]) ? CF_FALSE : CF_TRUE;
    }
    return found;
}

/* A letter of a column's name: one of ASCII, the underscore, a byte of a longer
   character; and, not first, a digit, a hyphen and a full stop. */
static cf_bool is_column(char c, cf_bool first) {
    const unsigned char u     = (unsigned char)c;
    const unsigned char lower = (unsigned char)(u | 0x20u);

    if (((lower >= (unsigned char)'a') && (lower <= (unsigned char)'z')) ||
        (c == '_') || (u >= 0x80u)) {
        return CF_TRUE;
    }
    return (!first && (((c >= '0') && (c <= '9')) || (c == '-') || (c == '.')))
               ? CF_TRUE
               : CF_FALSE;
}

/* The table that the first line can be the names of: "csv", "tsv", or NULL. Nearly any
   text has a comma, so the names have to be names, two at least and with no blank
   beside them, and a record has to follow. */
static const char* look_table(const char* p, size_t n) {
    size_t  i     = 0u;
    size_t  names = 0u;
    char    sep   = '\0';
    cf_bool named = CF_TRUE;
    cf_bool more  = CF_TRUE;

    if ((n >= 3u) && ((unsigned char)p[0] == 0xEFu) && ((unsigned char)p[1] == 0xBBu) &&
        ((unsigned char)p[2] == 0xBFu)) {
        i = 3u;
    }
    if (!has_two_lines(&p[i], n - i)) {
        return NULL;
    }
    while (named && more) {
        const cf_bool quoted = ((i < n) && (p[i] == '"')) ? CF_TRUE : CF_FALSE;
        size_t        from;

        i += quoted ? 1u : 0u;
        from = i;
        while ((i < n) && is_column(p[i], (i == from) ? CF_TRUE : CF_FALSE)) {
            ++i;
        }
        named = (i > from) ? CF_TRUE : CF_FALSE;
        if (quoted != CF_FALSE) {
            named = (named && (i < n) && (p[i] == '"')) ? CF_TRUE : CF_FALSE;
            ++i;
        }
        ++names;
        if ((i < n) && ((p[i] == ',') || (p[i] == '\t')) &&
            ((sep == '\0') || (sep == p[i]))) {
            sep = p[i];
            ++i;
        } else {
            more = CF_FALSE;
        }
    }
    if ((i < n) && (p[i] == '\r')) {
        ++i;
    }
    if (!named || (names < 2u) || (i >= n) || (p[i] != '\n')) {
        return NULL;
    }
    return (sep == '\t') ? "tsv" : "csv";
}

/* Which of look_orders the first bytes suggest. */
static int look_at(const char* p, size_t n) {
    size_t i = 0;

    /* A BSON document says its own length first and ends in a zero. Text whose first
       four bytes do is 150 MB long. Asked before CBOR, for any byte may be first. */
    if ((n > 5u) && (p[n - 1u] == '\0') && (n <= 0x7FFFFFFFu) &&
        (((cf_u32)(unsigned char)p[0] | ((cf_u32)(unsigned char)p[1] << 8) |
          ((cf_u32)(unsigned char)p[2] << 16) | ((cf_u32)(unsigned char)p[3] << 24)) ==
         (cf_u32)n)) {
        return 9;
    }
    /* A MessagePack map: 80 to 8F are UTF-8 continuation bytes, and DE and DF lead two
       bytes of it where the next is one too, which is 32,768 members and more here. */
    if ((n >= 2u) &&
        ((((unsigned char)p[0] & 0xF0u) == 0x80u) ||
         ((((unsigned char)p[0] & 0xFEu) == 0xDEu) && ((unsigned char)p[1] < 0x80u)))) {
        return 10;
    }
    /* A CBOR map's first byte, A0 to BB or BF, is a UTF-8 continuation
       byte, and D9 is never followed by D9, so no text begins so (D-91);
       asked before the byte order mark and the blanks, which are text's. */
    if (n >= 1u) {
        unsigned char b = (unsigned char)p[0];
        if (((b >= 0xA0u) && (b <= 0xBBu)) || (b == 0xBFu)) {
            return 4;
        }
    }
    if ((n >= 3u) && ((unsigned char)p[0] == 0xD9u) && ((unsigned char)p[1] == 0xD9u) &&
        ((unsigned char)p[2] == 0xF7u)) {
        return 4;
    }
    /* Smile's header, whose flags are a control byte: YAML's ":)" has text there. */
    if ((n >= 4u) && (p[0] == ':') && (p[1] == ')') && (p[2] == '\n') &&
        (((unsigned char)p[3] & 0xF8u) == 0u)) {
        return 5;
    }
    /* Ion's version marker: E0 leads three bytes of UTF-8, and 01 follows none. */
    if ((n >= 4u) && ((unsigned char)p[0] == 0xE0u) && (p[1] == '\1') &&
        (p[2] == '\0') && ((unsigned char)p[3] == 0xEAu)) {
        return 6;
    }
    /* A binary property list, with a trailer after its name: a text that begins with
       the name is refused by the trailer, and the next is asked. */
    if ((n >= 40u) && (memcmp(p, "bplist00", 8u) == 0)) {
        return 7;
    }
    /* An Avro container: 01 is in no text. */
    if ((n >= 4u) && (memcmp(p, "Obj\1", 4u) == 0)) {
        return 8;
    }
    if ((n >= 3u) && ((unsigned char)p[0] == 0xEFu) && ((unsigned char)p[1] == 0xBBu) &&
        ((unsigned char)p[2] == 0xBFu)) {
        i = 3;
    }
    for (;;) {
        while ((i < n) && is_space(p[i])) {
            ++i;
        }
        if ((i < n) && ((p[i] == '#') || (p[i] == ';'))) { /* a comment line */
            while ((i < n) && (p[i] != '\n')) {
                ++i;
            }
            continue;
        }
        break;
    }
    if (i >= n) {
        return 3;
    }
    if (p[i] == '{') {
        /* The type of a name's length, or a count, where JSON has a name. */
        return (((i + 1u) < n) && (p[i + 1u] != '\0') &&
                (strchr("iUIlL#$", (int)p[i + 1u]) != NULL))
                   ? 11
                   : 0;
    }
    if ((p[i] == 'd') && ((i + 1u) < n) && (p[i + 1u] >= '0') && (p[i + 1u] <= '9')) {
        return 12; /* a dictionary whose first name has a length */
    }
    if (p[i] == '<') {
        return 1;
    }
    if (p[i] == '[') {
        ++i;
        while ((i < n) && ((p[i] == ' ') || (p[i] == '\t'))) {
            ++i;
        }
        if ((i < n) &&
            ((p[i] == '"') || (p[i] == '[') || (p[i] == '{') || (p[i] == '-') ||
             (p[i] == ']') || ((p[i] >= '0') && (p[i] <= '9')))) {
            return 0;
        }
        return 2;
    }
    for (; (i < n) && (p[i] != '\n'); ++i) {
        if (p[i] == '=') {
            return 2;
        }
        if (p[i] == ':') {
            return 3;
        }
    }
    return 3;
}

/* YAML and INI accept the most, so they are only taken when nothing
   stricter reads the bytes and they agree with each other. */
static cf_bool is_loose(const cf_codec* c) {
    return ((c == cf_codec_by_name("yaml")) || (c == cf_codec_by_name("ini")))
               ? CF_TRUE
               : CF_FALSE;
}

const cf_codec* cf_codec_detect(const cf_codec* const* own, size_t nown,
                                const cf_blob* in, const char* name, cf_arena* ar,
                                cf_detect* out) {
    cf_detect       local;
    cf_detect*      d = (out != NULL) ? out : &local;
    const cf_codec* order[DETECT_ORDER_MAX];
    const cf_codec* loose = NULL;
    unsigned long   l1    = 0;
    unsigned long   l2    = 0;
    size_t          n     = 0;
    size_t          i;
    int             look;

    (void)memset(d, 0, sizeof *d);
    if (in == NULL) {
        return NULL;
    }
    if (nown > DETECT_OWN_MAX) {
        nown = DETECT_OWN_MAX;
    }

    /* The name: its extension's format, the builder's own first. */
    if (name != NULL) {
        const cf_codec* c = cf_codec_among(own, nown, NULL, name);
        if (c == NULL) {
            c = cf_codec_by_path(name);
        }
        if (cf_codec_can_read(c) != CF_FALSE) {
            d->how = CF_DETECT_EXTENSION;
            return c;
        }
    }

    /* The content: the builder's own, then the built-in ones as the first
       bytes order them. Properties never, and so not listed. */
    if ((in->p == NULL) || (in->n == 0u)) {
        return NULL;
    }
    if (ar == NULL) {
        /* No work space lent: the trial readers get one of their own. A
           reader cannot tell a sink that lends nothing from one out of
           memory, so without it TOML, which borrows for every document,
           and JSON, for a string of 256 bytes or more, were never
           detected. Only a build with no allocator goes on without. */
        cf_arena* mine = cf_arena_new(NULL, 0);

        if (mine != NULL) {
            const cf_codec* c = cf_codec_detect(own, nown, in, NULL, mine, d);
            cf_arena_free(mine);
            return c;
        }
    }
    /* A codec of the builder's own that is named only (D-92) is not
       guessed at: a layout reads bytes nothing else would refuse. */
    for (i = 0; (own != NULL) && (i < nown); ++i) {
        if (cf_codec_can_read(own[i]) && ((own[i]->caps & CF_CODEC_NAMED_ONLY) == 0u)) {
            order[n++] = own[i];
        }
    }
    nown = n;
    look = look_at(in->p, in->n);
    for (i = 0; i < CF_DETECT_LOOK_FORMATS; ++i) {
        const cf_codec* c = cf_codec_by_name(look_orders[look][i]);
        if (cf_codec_can_read(c) != CF_FALSE) {
            order[n++] = c;
        }
    }

    for (i = 0; i < n; ++i) {
        unsigned long h1;
        unsigned long h2;

        if ((i >= nown) && (strcmp(order[i]->name, "jsonl") == 0) &&
            !has_two_lines(in->p, in->n)) {
            continue;
        }
        if (!trial_read(order[i], in, ar, &h1, &h2)) {
            continue;
        }
        if ((i < nown) || !is_loose(order[i])) {
            d->how = CF_DETECT_CONTENT;
            return order[i];
        }
        if (loose == NULL) {
            loose = order[i];
            l1    = h1;
            l2    = h2;
        } else if ((h1 != l1) || (h2 != l2)) {
            d->first  = loose;
            d->second = order[i];
            return NULL;
        } else {
            /* every other case needs nothing */
        }
    }
    if (loose == NULL) {
        /* A table, which is the last to be asked: what anything else reads is that. */
        const char*     table = look_table(in->p, in->n);
        const cf_codec* c     = (table != NULL) ? cf_codec_by_name(table) : NULL;
        unsigned long   h1;
        unsigned long   h2;

        if (cf_codec_can_read(c) && trial_read(c, in, ar, &h1, &h2)) {
            loose = c;
        }
    }
    if (loose != NULL) {
        d->how = CF_DETECT_CONTENT;
    }
    return loose;
}

/* A sink that keeps nothing: every event is welcome, and the room a
   reader asks for is lent from the file's arena, so that none refuses a
   long string for want of it. */
static cf_bool doc_check_keep_table(void* ctx, const char* name, size_t n) {
    (void)ctx;
    (void)name;
    (void)n;
    return CF_TRUE;
}

static cf_bool doc_check_keep_scalar(void* ctx, const char* name, size_t n,
                                     const cf_value* v, cf_bool textual,
                                     const cf_loc* at) {
    (void)ctx;
    (void)name;
    (void)n;
    (void)v;
    (void)textual;
    (void)at;
    return CF_TRUE;
}

static cf_bool doc_check_keep_end(void* ctx) {
    (void)ctx;
    return CF_TRUE;
}

static char* doc_check_lend_text(void* ctx, size_t n) {
    return (char*)cf_arena_alloc((cf_arena*)ctx, n);
}

static void* doc_check_lend_work(void* ctx, size_t n) {
    return cf_arena_alloc((cf_arena*)ctx, n);
}

cf_bool cf_codec_check(const cf_codec* codec, const cf_blob* in, cf_arena* scratch,
                       cf_error* err) {
    cf_doc_sink sink;

    if (scratch == NULL) {
        cf_error_clear(err);
        return cf_error_set(err, CF_E_MEMORY, NULL, NULL,
                            "check needs scratch storage");
    }
    (void)memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = doc_check_keep_table;
    sink.begin_array  = doc_check_keep_table;
    sink.scalar       = doc_check_keep_scalar;
    sink.end          = doc_check_keep_end;
    sink.ctx          = scratch;
    sink.reserve_text = doc_check_lend_text;
    sink.reserve_work = doc_check_lend_work;
    return cf_codec_decode(codec, in, &sink, err);
}

static const cf_codec* inspect_blob(const cf_blob* blob, const char* path,
                                    const char* format, cf_arena* scratch,
                                    cf_detect* how, cf_error* err) {
    const cf_codec* codec;
    if (format != NULL) {
        codec = cf_codec_by_name(format);
        if (codec != NULL) {
            how->how = CF_DETECT_NAMED;
        } else {
            (void)cf_error_set(err, CF_E_CAPABILITY, NULL, path,
                               "cannot read format '%s' in this build", format);
        }
    } else {
        const char* hinted = cf_format_of_path(path);
        if ((hinted != NULL) && (cf_codec_by_path(path) == NULL)) {
            (void)cf_error_set(err, CF_E_CAPABILITY, NULL, path,
                               "format '%s' is not compiled into this build", hinted);
            return NULL;
        }
        codec = cf_codec_detect(NULL, 0, blob, path, scratch, how);
        if (codec == NULL) {
            if ((how->first != NULL) && (how->second != NULL)) {
                (void)cf_error_set(err, CF_E_CAPABILITY, NULL, path,
                                   "ambiguous format: %s and %s; specify a format",
                                   how->first->name, how->second->name);
            } else {
                (void)cf_error_set(err, CF_E_CAPABILITY, NULL, path,
                                   "cannot tell the format; specify a format");
            }
        }
    }
    if ((codec != NULL) && !cf_codec_can_read(codec)) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, path,
                           "format '%s' cannot be read", codec->name);
        return NULL;
    }
    return codec;
}

static const cf_codec* run_file_inspection(const char* path, const char* format,
                                           cf_detect* out, cf_error* err,
                                           cf_bool validate) {
    cf_detect       local;
    cf_blob         blob;
    cf_arena*       scratch;
    const cf_codec* codec = NULL;
    cf_detect*      how   = (out != NULL) ? out : &local;

    (void)memset(how, 0, sizeof *how);
    cf_error_clear(err);
    if ((path == NULL) || (*path == '\0')) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, path, "no file to read");
        return NULL;
    }
    scratch = cf_arena_new(NULL, 0);
    if (scratch == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, path, "no room to inspect the file");
        return NULL;
    }
    if (cf_blob_file(&blob, scratch, path, err) != CF_FALSE) {
        codec = inspect_blob(&blob, path, format, scratch, how, err);
        if ((codec != NULL) && validate &&
            !cf_codec_check(codec, &blob, scratch, err)) {
            codec = NULL;
        }
    }
    cf_arena_free(scratch);
    return codec;
}

const cf_codec* cf_inspect_file(const char* path, const char* format, cf_detect* how,
                                cf_error* err) {
    return run_file_inspection(path, format, how, err, CF_FALSE);
}

cf_bool cf_check_file(const char* path, const char* format, cf_detect* how,
                      cf_error* err) {
    return (run_file_inspection(path, format, how, err, CF_TRUE) != NULL) ? CF_TRUE
                                                                          : CF_FALSE;
}
