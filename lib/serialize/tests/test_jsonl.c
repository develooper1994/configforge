/*
 * test_jsonl.c - JSON Lines (D-322): what the reader takes and refuses with its place,
 * whole and in windows, and what the writer makes of a tree.
 */

#include <configforge/cf_build_options.h>
#include <configforge/cf_dom.h>
#include <configforge/cf_error.h>
#include <configforge/cf_serialize.h>

#include "cf_test.h"

#include <stdio.h>
#include <string.h>

#if CF_WITH_JSONL && CF_WITH_DOM && CF_WITH_EMIT

static cf_dom* read_as(const char* format, const char* text, size_t n, cf_error* err) {
    cf_blob in;

    cf_blob_mem(&in, text, n, "t");
    return cf_dom_read(cf_codec_by_name(format), &in, NULL, err);
}

/* `d` through `format` into buf; its length, or -1 when it was refused. */
static long write_as(const cf_dom* d, const char* format, char* buf, size_t cap,
                     cf_error* err) {
    cf_sink out;

    cf_sink_init(&out, buf, cap);
    if (!cf_dom_write(d, cf_codec_by_name(format), &out, err)) {
        return -1;
    }
    cf_sink_terminate(&out);
    return (long)out.len;
}

/* `text` is the document that the JSON `same` is, and is written as `back`. */
static void takes(const char* text, const char* same, const char* back,
                  const char* what) {
    static char got[4096];
    static char want[4096];
    cf_error    err = CF_ERROR_INIT;
    cf_dom*     d   = read_as("jsonl", text, strlen(text), &err);
    cf_dom*     j   = read_as("json", same, strlen(same), &err);
    cf_bool     ok  = (d != NULL && j != NULL) ? CF_TRUE : CF_FALSE;

    ok = ok && write_as(d, "json", got, sizeof got, &err) > 0 &&
         write_as(j, "json", want, sizeof want, &err) > 0 && strcmp(got, want) == 0;
    check(ok, what);
    if (!ok) {
        printf("  %s\n%s\n", err.message, got);
    }
    ok = ok && write_as(d, "jsonl", got, sizeof got, &err) >= 0 &&
         strcmp(got, back) == 0;
    check(ok, what);
    if (!ok) {
        printf("  written: %s (%s)\n", got, err.message);
    }
    cf_dom_free(d);
    cf_dom_free(j);
}

static void refuses(const char* text, size_t n, unsigned line, unsigned col,
                    const char* says, const char* what) {
    cf_error err = CF_ERROR_INIT;
    cf_dom*  d   = read_as("jsonl", text, n, &err);
    int      ok  = d == NULL && err.where.line == line && err.where.col == col &&
                   strstr(err.message, says) != NULL;

    check(ok, what);
    if (!ok) {
        printf("  %u:%u %s\n", err.where.line, err.where.col, err.message);
    }
    cf_dom_free(d);
}

#define REFUSES(text, line, col, says, what)                                           \
    refuses(text, sizeof(text) - 1u, line, col, says, what)

static void test_read(void) {
    takes("{\"a\":1}\n{\"a\":\"x\",\"b\":[1,{\"c\":null}]}\n",
          "{\"rows\":[{\"a\":1},{\"a\":\"x\",\"b\":[1,{\"c\":null}]}]}",
          "{\"a\":1}\n{\"a\":\"x\",\"b\":[1,{\"c\":null}]}\n", "a table a line");
    takes("\xEF\xBB\xBF { \"a\" : 1.5 } \r\n\t{}", "{\"rows\":[{\"a\":1.5},{}]}",
          "{\"a\":1.5}\n{}\n", "a mark, blanks, CRLF, and no end of the last line");
    takes("", "{\"rows\":[]}", "", "an empty file is an empty list");
    takes("\n \r\n\t", "{\"rows\":[]}", "", "and so is one of white space");
    takes("{\"a\":1}\n\n  \n", "{\"rows\":[{\"a\":1}]}", "{\"a\":1}\n",
          "white space at the end of the file");
    takes("{\"a\":\"x\\ny\"}\n", "{\"rows\":[{\"a\":\"x\\ny\"}]}",
          "{\"a\":\"x\\ny\"}\n", "a line's end in a text is written as an escape");
}

static void test_refused(void) {
    REFUSES("{\"a\":1}\n\n{\"a\":2}\n", 3u, 1u, "an empty line",
            "an empty line between");
    REFUSES("\n{\"a\":2}\n", 2u, 1u, "an empty line", "and before the first");
    REFUSES("{\"a\":1}\n[1]\n", 2u, 1u, "must be an object", "a list");
    REFUSES("{\"a\":1}\n 7\n", 2u, 2u, "must be an object", "a number");
    REFUSES("{\"a\":1}\n{\"a\":}\n", 2u, 6u, "", "a fault in a line");
    REFUSES("{\"a\":1} {\"a\":2}\n", 1u, 9u, "after the object", "two on one line");
    REFUSES("{\"a\":1},\n{\"a\":2}\n", 1u, 8u, "after the object", "a comma between");
    REFUSES("{\"a\":1}\n {\"a\":\n2}\n", 2u, 2u, "end on its line", "one on two lines");
    REFUSES("{\"a\":1}\n{\"a\":[1,\n2]}\n", 2u, 1u, "end on its line",
            "a list in one on two");
    REFUSES("{\"a\":1\n{\"a\":2}\n", 1u, 1u, "end on its line", "one cut at its end");
    REFUSES("{\"a\":1}\n{\"a\":2", 2u, 7u, "not closed", "the last one cut");
    REFUSES("{\"a\":1} // c\n", 1u, 9u, "after the object", "a comment");
    REFUSES("{'a':1}\n", 1u, 2u, "", "JSON5");
}

/* A record as deep as a document may be, and one level more. */
static void test_depth(void) {
    static char text[CF_MAX_DEPTH * 8 + 16];
    int         extra;

    for (extra = 0; extra < 2; ++extra) {
        const int levels = CF_MAX_DEPTH - 2 + extra; /* below the list */
        cf_error  err    = CF_ERROR_INIT;
        cf_dom*   d;
        int       i;

        text[0] = '\0';
        for (i = 0; i < levels - 1; ++i) {
            strcat(text, "{\"a\":");
        }
        strcat(text, "{}");
        for (i = 0; i < levels - 1; ++i) {
            strcat(text, "}");
        }
        strcat(text, "\n");
        d = read_as("jsonl", text, strlen(text), &err);
        check((d != NULL) == (extra == 0), "the depth is the document's");
        if (d != NULL) {
            static char got[sizeof text];

            check(write_as(d, "jsonl", got, sizeof got, &err) > 0 &&
                      strcmp(got, text) == 0,
                  "and the writer's");
        }
        cf_dom_free(d);
    }
}

static void not_written(const char* json, const char* what) {
    static char got[256];
    cf_error    err = CF_ERROR_INIT;
    cf_dom*     d   = read_as("json", json, strlen(json), &err);

    check(d != NULL && write_as(d, "jsonl", got, sizeof got, &err) < 0 &&
              err.message[0] != '\0',
          what);
    cf_dom_free(d);
}

static void test_write(void) {
    not_written("{}", "no list");
    not_written("{\"r\":[{\"a\":1}]}", "a list of another name");
    not_written("{\"rows\":{\"a\":1}}", "a table for the list");
    not_written("{\"rows\":1}", "a value for the list");
    not_written("{\"rows\":[{\"a\":1},2]}", "a value in the list");
    not_written("{\"rows\":[[1]]}", "a list in the list");
    not_written("{\"rows\":[],\"z\":1}", "a value beside the list");
    not_written("{\"rows\":[],\"z\":[]}", "a list beside the list");
}

static void test_name(void) {
    check(cf_codec_by_path("a.jsonl") == cf_codec_by_name("jsonl") &&
              cf_codec_by_path("a.ndjson") == cf_codec_by_name("jsonl"),
          "by its two extensions");
}

int main(void) {
    test_read();
    test_refused();
    test_depth();
    test_write();
    test_name();
    return cf_test_done();
}

#else

int main(void) {
    check(cf_codec_by_name("jsonl") == NULL || !CF_WITH_DOM || !CF_WITH_EMIT,
          "a build without JSON Lines has no such codec");
    return cf_test_done();
}

#endif
