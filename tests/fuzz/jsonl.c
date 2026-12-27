/*
 * jsonl.c - any bytes as JSON Lines (Q-10, D-322), held to the reader of JSON: they are
 * taken where each line alone is an object and the list of the lines is a document, and
 * are that document then; written, they are read as the same again.
 */

#include <configforge/cf_dom.h>
#include <configforge/cf_error.h>
#include <configforge/cf_serialize.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size);

static const char g_mark[] = "\xEF\xBB\xBF";

static cf_dom* read_as(const char* format, const char* p, size_t n, cf_error* err) {
    cf_blob in;

    cf_blob_mem(&in, p, n, "fuzz");
    return cf_dom_read(cf_codec_by_name(format), &in, NULL, err);
}

/* `d` in `format`, to free. */
static char* text_of(const cf_dom* d, const char* format, size_t* n) {
    const cf_codec* c   = cf_codec_by_name(format);
    cf_error        err = CF_ERROR_INIT;
    cf_sink         out;
    char*           buf;

    cf_sink_init(&out, NULL, 0);
    if (!cf_dom_write(d, c, &out, &err)) {
        fprintf(stderr, "jsonl: not written as %s: %s\n", format, err.message);
        abort();
    }
    *n  = out.len;
    buf = (char*)malloc(*n + 1u);
    if (buf == NULL) {
        abort();
    }
    cf_sink_init(&out, buf, *n + 1u);
    if (!cf_dom_write(d, c, &out, &err) || out.len != *n) {
        abort();
    }
    return buf;
}

static void same(const cf_dom* a, const cf_dom* b, const char* what) {
    size_t      n, m;
    char* const x = text_of(a, "json", &n);
    char* const y = text_of(b, "json", &m);

    if (n != m || memcmp(x, y, n) != 0) {
        fprintf(stderr, "jsonl: %s\n%.*s\n%.*s\n", what, (int)n, x, (int)m, y);
        abort();
    }
    free(x);
    free(y);
}

static int blank(const char* p, size_t n) {
    size_t i;

    for (i = 0; i < n; ++i) {
        if (p[i] != ' ' && p[i] != '\t' && p[i] != '\r') {
            return 0;
        }
    }
    return 1;
}

/* The document that the lines are, or NULL where one of them is no object. */
static cf_dom* by_lines(const char* p, size_t n) {
    char* const all   = (char*)malloc(n * 2u + 16u);
    size_t      len   = 9u;
    int         first = 1;
    int         ok    = 1;
    int         ended = 0; /* a line of white space was met */
    cf_dom*     d     = NULL;
    cf_error    err   = CF_ERROR_INIT;

    if (all == NULL) {
        abort();
    }
    memcpy(all, "{\"rows\":[", 9u);
    if (n >= 3u && memcmp(p, g_mark, 3u) == 0) {
        p += 3;
        n -= 3u;
    }
    while (n != 0u && ok) {
        const char*  lf   = (const char*)memchr(p, '\n', n);
        const size_t len1 = (lf != NULL) ? (size_t)(lf - p) : n;

        if (blank(p, len1)) {
            ended = 1;
        } else if (ended || (len1 >= 3u && memcmp(p, g_mark, 3u) == 0)) {
            ok = 0;
        } else {
            d  = read_as("json", p, len1, &err);
            ok = (d != NULL);
            cf_dom_free(d);
            d = NULL;
            if (!first) {
                all[len++] = ',';
            }
            memcpy(all + len, p, len1);
            len += len1;
            first = 0;
        }
        p += len1 + (lf != NULL);
        n -= len1 + (lf != NULL);
    }
    if (ok) {
        memcpy(all + len, "]}", 2u);
        d = read_as("json", all, len + 2u, &err);
    }
    free(all);
    return d;
}

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size) {
    char* const text = (char*)malloc(size + 1u);
    cf_error    err  = CF_ERROR_INIT;
    cf_dom*     got;
    cf_dom*     want;

    if (text == NULL) {
        return 0;
    }
    if (size != 0u) {
        memcpy(text, data, size);
    }
    text[size] = '\0';
    got        = read_as("jsonl", text, size, &err);
    want       = by_lines(text, size);
    if ((got == NULL) != (want == NULL)) {
        fprintf(stderr, "jsonl: %s by the lines, %s by the reader: %s\n",
                (want != NULL) ? "taken" : "refused",
                (got != NULL) ? "taken" : "refused", err.message);
        abort();
    }
    if (got != NULL && want != NULL) {
        size_t  n;
        char*   again;
        cf_dom* back;

        same(got, want, "another document than its lines");
        again = text_of(got, "jsonl", &n);
        back  = read_as("jsonl", again, n, &err);
        if (back == NULL) {
            fprintf(stderr, "jsonl: what was written is refused: %s\n", err.message);
            abort();
        }
        same(got, back, "another document when it is written and read");
        cf_dom_free(back);
        free(again);
    }
    cf_dom_free(got);
    cf_dom_free(want);
    free(text);
    return 0;
}
