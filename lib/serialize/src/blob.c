/*
 * blob.c - whole-document input and measure-or-write output. C89.
 */

#include "configforge/cf_numeric.h"
#include "configforge/cf_platform_file.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"
#include "number_internal.h"
#include "sink_internal.h"

#include <stdarg.h>
#include <string.h>

#ifndef CF_NO_STDIO
#include <stdio.h>
#endif

void cf_blob_mem(cf_blob* b, const char* p, size_t n, const char* name) {
    if (b == NULL) {
        return;
    }
    b->p    = p;
    b->n    = n;
    b->name = (name != NULL) ? name : "<memory>";
}

/* ------------------------------------------------------------------ *
 * Feeds (D-173)
 * ------------------------------------------------------------------ */

static size_t feed_mem_read(void* ctx, char* buf, size_t cap, cf_error* err) {
    cf_feed_memory* m = (cf_feed_memory*)ctx;
    size_t          k = (m->n < cap) ? m->n : cap;

    (void)err;
    if (k > 0u) {
        (void)memcpy(buf, m->p, k);
        m->p += k;
        m->n -= k;
    }
    return k;
}

cf_feed* cf_feed_mem(cf_feed_memory* m, const char* p, size_t n, const char* name) {
    if (m == NULL) {
        return NULL;
    }
    m->feed.size = sizeof m->feed;
    m->feed.read = feed_mem_read;
    m->feed.ctx  = m;
    m->feed.name = (name != NULL) ? name : "<memory>";
    m->p         = (p != NULL) ? p : "";
    m->n         = (p != NULL) ? n : 0;
    return &m->feed;
}

#ifndef CF_NO_STDIO
static size_t feed_file_read(void* ctx, char* buf, size_t cap, cf_error* err) {
    FILE*  f = (FILE*)ctx;
    size_t got;

    if (f == NULL) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL, "the feed has no file");
        return (size_t)-1;
    }
    got = fread(buf, 1, cap, f);
    if ((got == 0u) && ferror(f)) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                           "error while reading the feed");
        return (size_t)-1;
    }
    return got;
}
#else
static size_t feed_file_read(void* ctx, char* buf, size_t cap, cf_error* err) {
    (void)ctx;
    (void)buf;
    (void)cap;
    (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                       "this build has no files to read");
    return (size_t)-1;
}
#endif

void cf_feed_file(cf_feed* f, void* file, const char* name) {
    if (f == NULL) {
        return;
    }
    f->size = sizeof *f;
    f->read = feed_file_read;
    f->ctx  = file;
    f->name = (name != NULL) ? name : "<file>";
}

#ifndef CF_NO_STDIO
cf_bool cfi_feed_open(cf_feed* f, const char* path, cf_error* err) {
    /* Through the platform, so a path is UTF-8 on every system. */
    void* file = cf_platform_fopen(path, "rb");

    if (file == NULL) {
        return cf_error_set(err, CF_E_SOURCE, NULL, path, "cannot open '%s'", path);
    }
    cf_feed_file(f, file, path);
    return CF_TRUE;
}

void cfi_feed_close(cf_feed* f) {
    (void)fclose((FILE*)f->ctx); /* only read: nothing is lost */
    f->ctx = NULL;
}
#else
cf_bool cfi_feed_open(cf_feed* f, const char* path, cf_error* err) {
    (void)f;
    return cf_error_set(err, CF_E_CAPABILITY, NULL, path,
                        "this build has no files to read");
}

/* cppcheck-suppress constParameterPointer */
void cfi_feed_close(cf_feed* f) {
    (void)f;
}
#endif

size_t cf_blob_skip_bom(const cf_blob* b) {
    if ((b != NULL) && (b->n >= 3u) && ((unsigned char)b->p[0] == 0xEFu) &&
        ((unsigned char)b->p[1] == 0xBBu) && ((unsigned char)b->p[2] == 0xBFu)) {
        return 3;
    }
    return 0;
}

cf_bool cf_text_is_utf8(const char* p, size_t n) {
    return (cf_text_utf8_valid(p, n) == n) ? CF_TRUE : CF_FALSE;
}

cf_arena* cf_blob_arena(cf_arena* ar) {
    if ((ar == NULL) || cf_arena_is_fixed(ar)) {
        return ar;
    }
    return cf_arena_new(cf_arena_allocator(ar), 0);
}

/* public signature */
/* cppcheck-suppress constParameterPointer */
void cf_blob_arena_done(cf_arena* bytes, cf_arena* ar) {
    if ((bytes != NULL) && (bytes != ar)) {
        cf_arena_free(bytes); /* which zeroes first: a file may hold a secret */
    }
}

#ifndef CF_NO_STDIO

/* The first buffer when the system reports no usable size, and the
   fallback when the predicted one does not fit. A build sets another
   only to make the reader small enough to prove: the CBMC proof
   (tests/proofs/proof_blob_file.c) is built with 16, so that a file of
   up to 8 bytes takes every path of the reader, growth included, which
   it cannot with 4096 bytes in CBMC's memory (K-3a). At least 2: the
   loop reads cap - len - 1 bytes and keeps one for the NUL. */
#ifndef CF_BLOB_FIRST_CAP
#define CF_BLOB_FIRST_CAP 4096
#endif
#if CF_BLOB_FIRST_CAP < 2
#error "CF_BLOB_FIRST_CAP must be at least 2"
#endif

cf_bool cfi_blob_rest(cf_blob* b, cf_arena* ar, const char* path, void* stream,
                      cf_error* err) {
    FILE*  f = (FILE*)stream;
    char*  buf;
    size_t cap = 0;
    size_t len = 0;

    /* The size the system reports is a prediction (D-76), not a fact:
       a pipe or a device cannot seek, a /proc file says 0, a file can
       grow as it is read. So it only chooses the first buffer - two
       bytes over it, so that reading to the end needs no copy - and the
       loop below reads in chunks and grows whatever it said. Wrong, it
       costs what reading without it costs; right, one allocation and no
       copy instead of one a doubling. */
    cap = CF_BLOB_FIRST_CAP;
    if (fseek(f, 0, SEEK_END) == 0) {
        long n = ftell(f);
        if (fseek(f, 0, SEEK_SET) != 0) {
            (void)fclose(f);
            return cf_error_set(err, CF_E_SOURCE, NULL, path, "cannot read '%s'", path);
        }
        if (n > 0) {
            unsigned long reported = (unsigned long)n;
            size_t        guess    = (size_t)reported;
            if (((unsigned long)guess == reported) && (guess < ((size_t)-1 / 2u))) {
                cap = guess + 2u;
            }
        }
    }
    clearerr(f);
    buf = (char*)cf_arena_alloc(ar, cap);
    if ((buf == NULL) && (cap != CF_BLOB_FIRST_CAP)) {
        cap = CF_BLOB_FIRST_CAP; /* the prediction did not fit; the loop still can */
        buf = (char*)cf_arena_alloc(ar, cap);
    }
    if (buf == NULL) {
        (void)fclose(f);
        return cf_error_set(err, CF_E_MEMORY, NULL, path, "no room to read '%s'", path);
    }
    for (;;) {
        size_t got = fread(buf + len, 1, cap - len - 1u, f);
        len += got;
        if (got == 0u) {
            break;
        }
        if ((len + 1u) >= cap) {
            char*  nb;
            size_t ncap = cap * 2u;
            nb          = (char*)cf_arena_alloc(ar, ncap);
            if (nb == NULL) {
                (void)fclose(f);
                return cf_error_set(err, CF_E_MEMORY, NULL, path,
                                    "'%s' is larger than the arena", path);
            }
            (void)memcpy(nb, buf, len);
            buf = nb;
            cap = ncap;
        }
    }
    if (ferror(f)) {
        (void)fclose(f);
        return cf_error_set(err, CF_E_SOURCE, NULL, path, "error while reading '%s'",
                            path);
    }
    /* Read-only, and everything wanted was read: a failure to close
       cannot lose data, so there is nothing to report. */
    (void)fclose(f);

    buf[len] = '\0';
    b->p     = buf;
    b->n     = len;
    b->name  = path;
    return CF_TRUE;
}

cf_bool cf_blob_file(cf_blob* b, cf_arena* ar, const char* path, cf_error* err) {
    cfi_slurp whole;
    void*     f;

    if ((b == NULL) || (ar == NULL) || (path == NULL)) {
        return cf_error_set(err, CF_E_SOURCE, NULL, path, "no path given");
    }
    /* A build with no files says so, as a capability it lacks (D-220). */
    if (!cf_platform_has_files()) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, path,
                            "this build has no files to read");
    }
    if (cfi_platform_slurp(path, ar, NULL, NULL, &whole) &&
        cfi_stamp_same(&whole.before, &whole.after)) {
        cf_blob_mem(b, whole.p, whole.n, path);
        return CF_TRUE;
    }
    /* Through the platform, so a path is UTF-8 on every system. */
    f = (whole.rest != NULL) ? whole.rest : cf_platform_fopen(path, "rb");
    if (f == NULL) {
        return cf_error_set(err, CF_E_SOURCE, NULL, path, "cannot open '%s'", path);
    }
    return cfi_blob_rest(b, ar, path, f, err);
}

#else

cf_bool cfi_blob_rest(cf_blob* b, cf_arena* ar, const char* path, void* stream,
                      cf_error* err) {
    (void)stream;
    return cf_blob_file(b, ar, path, err);
}

cf_bool cf_blob_file(cf_blob* b, cf_arena* ar, const char* path, cf_error* err) {
    (void)b;
    (void)ar;
    return cf_error_set(err, CF_E_CAPABILITY, NULL, path,
                        "this build has no files to read");
}

#endif /* CF_NO_STDIO */

/* ------------------------------------------------------------------ *
 * Sink
 * ------------------------------------------------------------------ */

void cf_sink_init(cf_sink* s, char* buf, size_t cap) {
    s->buf = buf;
    s->cap = (buf != NULL) ? cap : 0;
    s->len = 0;
}

void cf_sink_write(cf_sink* s, const char* p, size_t n) {
    cfi_sink_put(s, p, n);
}

void cf_sink_putc(cf_sink* s, char c) {
    if ((s->buf != NULL) && ((s->len + 1u) < s->cap)) {
        s->buf[s->len] = c;
    }
    s->len += 1u;
}

/* Above CF_VALUE_TEXT_MAX: with that much, a number is written by whole words in place.
 */
#define SINK_VALUE_ROOM 64u

void cfi_sink_value(cf_sink* out, const cf_value* v) {
    if ((out->buf != NULL) && (out->len < out->cap) &&
        ((out->cap - out->len) > (size_t)SINK_VALUE_ROOM)) {
        char* to = &out->buf[out->len];

        size_t n = 0u;

        if (v->type == CF_TYPE_INT) {
            n = cf_i64_to_text(v->u.i, to, SINK_VALUE_ROOM);
#if CF_WITH_REAL
        } else if (v->type == CF_TYPE_REAL) {
            n = cf_f64_to_text(v->u.r, to, SINK_VALUE_ROOM);
#endif
        } else {
            /* as text, below */
        }
        /* and what is no number, or not a finite one */
        out->len += (n != 0u) ? n : cf_value_to_text(v, to, SINK_VALUE_ROOM);
    } else {
        char         tmp[CF_VALUE_TEXT_MAX];
        const size_t len = cf_value_to_text(v, tmp, sizeof tmp);

        cf_sink_write(out, tmp, len);
    }
}

void cfi_sink_indent(cf_sink* out, size_t levels) {
    static const char blanks[] = "                ";
    size_t            left     = levels * 2u;

    if ((out->buf != NULL) && (out->len < out->cap) &&
        ((out->cap - out->len) > (left + 16u))) {
        size_t at = out->len;

        /* Sixteen at a time, the last of them past what is asked for. */
        out->len += left;
        while (at < out->len) {
            (void)memcpy(&out->buf[at], blanks, 16u);
            at += 16u;
        }
        return;
    }
    while (left != 0u) {
        const size_t some = (left < 16u) ? left : 16u;

        cf_sink_write(out, blanks, some);
        left -= some;
    }
}

void cf_sink_puts(cf_sink* s, const char* z) {
    if (z != NULL) {
        cf_sink_write(s, z, strlen(z));
    }
}

void cf_sink_fmt(cf_sink* s, const char* fmt, ...) {
    char    tmp[CF_MESSAGE_MAX];
    va_list ap;
    size_t  n;

    va_start(ap, fmt);
    n = cf_vfmt(tmp, sizeof tmp, fmt, ap);
    va_end(ap);

    if (n < sizeof tmp) {
        cf_sink_write(s, tmp, n);
    } else {
        /* Longer than the scratch buffer. Writing the truncation
           silently would corrupt a document; the length still
           accumulates so the overflow is visible. */
        cf_sink_write(s, tmp, sizeof tmp - 1u);
        s->len += n - (sizeof tmp - 1u);
    }
}

void cf_sink_terminate(cf_sink* s) {
    if ((s->buf != NULL) && (s->cap > 0u)) {
        s->buf[(s->len < s->cap) ? s->len : (s->cap - 1u)] = '\0';
    }
}

cf_bool cf_sink_overflowed(const cf_sink* s) {
    return ((s->buf != NULL) && ((s->len + 1u) > s->cap)) ? CF_TRUE : CF_FALSE;
}

/* What JSON escapes, as data (D-102): the letter behind the backslash for each byte
   below 0x60, or a dash for one that goes as it is, as DEL and everything from 0x60 up
   does. A `u` has four digits behind it. */
CF_INLINE char json_letter(char c) {
    static const char   letters[] = "uuuuuuuubtnufruu"
                                    "uuuuuuuuuuuuuuuu"
                                    "--\"-------------"
                                    "----------------"
                                    "----------------"
                                    "------------\\---";
    const unsigned char at        = (unsigned char)c;

    if (at < 0x60u) {
        return letters[at];
    }
    return '-';
}

/* The bytes of one character, six at most, and no byte after them: it may be the next
   that is read, where the text lies in the sink's own buffer. */
CF_INLINE size_t json_byte(char* to, char c) {
    static const char hex[]  = "0123456789abcdef";
    const char        letter = json_letter(c);

    to[0] = c;
    if (letter == '-') {
        return 1u;
    }
    to[0] = '\\';
    to[1] = letter;
    if (letter == 'u') {
        to[2] = '0';
        to[3] = '0';
        to[4] = hex[(unsigned char)c >> 4];
        to[5] = hex[(unsigned char)c & 0x0fu];
        return 6u;
    }
    return 2u;
}

/* Behind an escape so many bytes are written one by one before the next scan: where
   escapes stand close, the scan's start would cost more. */
#define JSON_CLOSE 3u

size_t cfi_json_string_at(char* to, const char* p, size_t n) {
    size_t i    = 0u;
    size_t o    = 1u;
    size_t left = 0u;

    to[0] = '"';
    while (i < n) {
        if (left == 0u) {
            const size_t k = cf_text_plain(&p[i], n - i, '"');

            cfi_sink_copy(&to[o], &p[i], k);
            i += k;
            o += k;
            left = JSON_CLOSE;
        } else {
            const size_t len = json_byte(&to[o], p[i]);

            o += len;
            ++i;
            left = (len == 1u) ? (left - 1u) : JSON_CLOSE;
        }
    }
    to[o] = '"';
    return o + 1u;
}

void cf_sink_json_string(cf_sink* out, const char* p, size_t n) {
    size_t i     = 0u;
    size_t first = 0u;

    if ((out->buf != NULL) && (out->len < out->cap) &&
        (((out->cap - out->len) / 6u) > (n + 1u))) {
        out->len += cfi_json_string_at(&out->buf[out->len], p, n);
        return;
    }
    cf_sink_putc(out, '"');
    while (i < n) {
        i += cf_text_plain(&p[i], n - i, '"');
        if ((i < n) && ((unsigned char)p[i] != 0x7Fu)) {
            char         esc[6];
            const size_t len = json_byte(esc, p[i]);

            cf_sink_write(out, &p[first], i - first);
            cf_sink_write(out, esc, len);
            first = i + 1u;
        }
        ++i;
    }
    if (n > first) {
        cf_sink_write(out, &p[first], n - first);
    }
    cf_sink_putc(out, '"');
}

void cf_sink_json_value(cf_sink* out, const cf_value* v) {
    switch (v->type) {
    case CF_TYPE_TEXT:
        cf_sink_json_string(out, v->u.t.p, v->u.t.n);
        break;
    case CF_TYPE_NULL:
        cf_sink_puts(out, "null");
        break;
    case CF_TYPE_BOOL:
        cf_sink_puts(out, v->u.b ? "true" : "false");
        break;
    case CF_TYPE_INT:
    case CF_TYPE_REAL:
        if (cfi_value_nonfinite(v)) {
            char         tmp[CF_VALUE_TEXT_MAX];
            const size_t len = cf_value_to_text(v, tmp, sizeof tmp);

            cf_sink_json_string(out, tmp, len); /* JSON has no number for it */
        } else {
            cfi_sink_value(out, v);
        }
        break;
    }
}

/* The digits of [p, end) without their underscores, a zero when there are
   none; p is left at the first byte that is neither. `strip` leaves out the
   zeros in front. */
static const char* literal_digits(cf_sink* out, const char* p, const char* end,
                                  cf_bool strip, cf_bool* any) {
    cf_bool wrote = CF_FALSE;

    *any = CF_FALSE;
    while ((p < end) && (cf_is_digit((unsigned char)*p) || (*any && (*p == '_')))) {
        if (*p != '_') {
            *any = CF_TRUE;
            if (!strip || wrote || (*p != '0')) {
                if (out != NULL) {
                    cf_sink_putc(out, *p);
                }
                wrote = CF_TRUE;
            }
        }
        ++p;
    }
    if (!wrote && (out != NULL)) {
        cf_sink_putc(out, '0');
    }
    return p;
}

/* One pass over a literal: checked with no sink, then written. */
static cf_bool literal_pass(cf_sink* out, const char* p, const char* end) {
    cf_bool whole = CF_FALSE;
    cf_bool part  = CF_FALSE;

    if ((p < end) && ((*p == '+') || (*p == '-'))) {
        if ((*p == '-') && (out != NULL)) {
            cf_sink_putc(out, '-');
        }
        ++p;
    }
    p = literal_digits(out, p, end, CF_TRUE, &whole);
    if ((p < end) && (*p == '.')) {
        if (out != NULL) {
            cf_sink_putc(out, '.');
        }
        p = literal_digits(out, p + 1, end, CF_FALSE, &part);
    }
    if (!whole && !part) {
        return CF_FALSE;
    }
    if ((p < end) && ((*p == 'e') || (*p == 'E'))) {
        if (out != NULL) {
            cf_sink_putc(out, 'e');
        }
        ++p;
        if ((p < end) && ((*p == '+') || (*p == '-'))) {
            if (out != NULL) {
                cf_sink_putc(out, *p);
            }
            ++p;
        }
        p = literal_digits(out, p, end, CF_FALSE, &part);
        if (!part) {
            return CF_FALSE;
        }
    }
    return (p == end) ? CF_TRUE : CF_FALSE;
}

cf_bool cfi_sink_literal(cf_sink* out, const char* p, size_t n) {
    return (literal_pass(NULL, p, p + n) && literal_pass(out, p, p + n)) ? CF_TRUE
                                                                         : CF_FALSE;
}

#if CF_WITH_EMIT
void cfi_sink_low_last(cf_sink* s, cf_u64 v, size_t n) {
    cf_u64 left = v;
    char   b[8];
    size_t i;

    if (s->buf == NULL) {
        s->len += n; /* a measuring sink */
        return;
    }
    b[0] = '\0'; /* what no byte at all is written from */
    for (i = 0; i < n; ++i) {
        b[i] = (char)(unsigned char)(left & 0xFFu);
        left = left >> 8;
    }
    cf_sink_write(s, b, n);
}

void cfi_sink_head_last(cf_sink* s, unsigned first, cf_u64 arg, size_t n) {
    cf_u64 left = arg;
    char   b[9];
    size_t i;

    if (s->buf == NULL) {
        s->len += n + 1u;
        return;
    }
    b[0] = (char)(unsigned char)first;
    for (i = 0; i < n; ++i) {
        b[n - i] = (char)(unsigned char)(left & 0xFFu);
        left     = left >> 8;
    }
    cf_sink_write(s, b, n + 1u);
}

void cfi_sink_text_refs(cf_sink* out, const char* p, size_t n, size_t extra) {
    size_t from = 0;

    if (extra != 0u) {
        size_t i;

        for (i = cf_text_ref_next(p, n, 0); i < n; i = cf_text_ref_next(p, n, i + 1u)) {
            cf_sink_write(out, &p[from], (i + 1u) - from);
            cf_sink_putc(out, '$');
            from = i + 1u;
        }
    }
    cf_sink_write(out, &p[from], n - from);
}
#endif

/* ------------------------------------------------------------------ *
 * Locations
 * ------------------------------------------------------------------ */

/* Two colons, two unsigned numbers and the NUL, at their longest. */
#define PLACE_MAX (2u + (2u * CF_I64_DIGITS) + 1u)

size_t cf_loc_text(const cf_loc* at, char* buf, size_t cap) {
    size_t n;

    if ((at == NULL) || (at->file == NULL)) {
        if ((buf != NULL) && (cap > 0u)) {
            buf[0] = '\0';
        }
        return 0;
    }
    if (at->line == 0u) {
        return cf_fmt(buf, cap, "%s", at->file);
    }
    if (at->col == 0u) { /* a reader that does not count columns */
        return cf_fmt(buf, cap, "%s:%u", at->file, at->line);
    }
    /* Every value of a file gets its place, so where there is room it is
       put together here; cut short, it is as cf_fmt cuts it. */
    n = strlen(at->file);
    if ((buf != NULL) && (cap >= PLACE_MAX) && (n <= (cap - PLACE_MAX))) {
        (void)memcpy(buf, at->file, n);
        buf[n] = ':';
        ++n;
        n += cf_u64_to_text((cf_u64)at->line, &buf[n], cap - n);
        buf[n] = ':';
        ++n;
        n += cf_u64_to_text((cf_u64)at->col, &buf[n], cap - n);
        return n;
    }
    return cf_fmt(buf, cap, "%s:%u:%u", at->file, at->line, at->col);
}
