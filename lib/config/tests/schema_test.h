/*
 * schema_test.h - for the tests of the kinds of schema: a codec that is refused, a
 * document that is read to its lines, and one that is refused. Define SCHEMA_READS
 * before it in a build that has the kind.
 */
#ifndef SCHEMA_TEST_H
#define SCHEMA_TEST_H

#include <configforge/cf_serialize.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

/* The name says what the codec is for. */
static cf_codec_schema named(int kind, const void* bytes, size_t n, const char* top) {
    cf_codec_schema s = CF_CODEC_SCHEMA_INIT;

    s.kind    = kind;
    s.name    = "settings";
    s.bytes   = bytes;
    s.n       = n;
    s.message = top;
    return s;
}

static void no_codec(const cf_codec_schema* s, int code, const char* words) {
    cf_codec c;
    cf_error err = CF_ERROR_INIT;

    check(!cf_schema_codec(&c, s, &err), words);
    has(err.message, words, words);
    check(err.code == code, words);
    check(c.decode_self == NULL && c.caps == 0u, "and `out` reads nothing");
    cf_error_clear(&err);
}

#ifdef SCHEMA_READS

#include "schema_sink.h"

#define READS(c, bytes, lines) reads(c, bytes, sizeof(bytes) - 1u, lines)
#define REFUSED(c, bytes, words) refused(c, bytes, sizeof(bytes) - 1u, words)

static void reads(const cf_codec* c, const void* p, size_t n, const char* lines) {
    cf_error err = CF_ERROR_INIT;

    check(read_by(c, p, n, &err), err.message);
    check_text(g_h.lines, lines, lines);
    cf_error_clear(&err);
}

static void refused(const cf_codec* c, const void* p, size_t n, const char* words) {
    cf_error err = CF_ERROR_INIT;

    check(!read_by(c, p, n, &err), words);
    has(err.message, words, words);
    cf_error_clear(&err);
}

/* What a table's writer wrote, and nothing else. */
static void says(const cf_codec* c, const void* p, size_t n, const char* const* is) {
    cf_error err   = CF_ERROR_INIT;
    long     lines = 0;
    size_t   k;

    check(read_by(c, p, n, &err), err.message);
    for (k = 0; is[k] != NULL; ++k) {
        char want[512];

        sprintf(want, "%s\n", is[k]);
        has(g_h.lines, want, want);
        ++lines;
    }
    check(g_h.values + g_h.empties == lines, "no value that was not written");
    cf_error_clear(&err);
}

/* Each block of work storage that a reader asks for may be the one too many. */
static void starved(const cf_codec* c, const void* p, size_t n, int least) {
    cf_error err = CF_ERROR_INIT;
    int      left;

    for (left = 0; left < 64; ++left) {
        g_lends = left;
        if (read_by(c, p, n, &err)) {
            break;
        }
        check(err.reason == CF_REASON_STORAGE || err.code == CF_E_MEMORY ||
                  err.code == CF_E_DEFINITION,
              err.message);
    }
    check(left > least && left < 64, "each block that it asks for");
    g_lends = -1;
    cf_error_clear(&err);
}

#endif /* SCHEMA_READS */

#endif
