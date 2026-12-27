/*
 * test_csv.c - CSV and TSV (D-312): what the reader takes and refuses with its place,
 * what the writer makes of a tree, and that each comes back as it was.
 */

#include <configforge/cf_build_options.h>
#include <configforge/cf_dom.h>
#include <configforge/cf_error.h>
#include <configforge/cf_serialize.h>

#include "cf_test.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if CF_WITH_CSV && CF_WITH_DOM && CF_WITH_JSON && CF_WITH_EMIT

static cf_dom* read_as(const char* format, const char* text, size_t n, cf_error* err) {
    cf_blob in;

    cf_blob_mem(&in, text, n, "t");
    return cf_dom_read(cf_codec_by_name(format), &in, NULL, err);
}

/* `d` through `format` into buf; its length, 0 when it was refused. */
static size_t write_as(const cf_dom* d, const char* format, char* buf, size_t cap,
                       cf_error* err) {
    cf_sink out;

    cf_sink_init(&out, buf, cap);
    if (!cf_dom_write(d, cf_codec_by_name(format), &out, err)) {
        return 0;
    }
    cf_sink_terminate(&out);
    return out.len;
}

/* What `format` text is as compact JSON would be: the values in order, by the JSON
   writer with its blanks taken out. */
static void as_json(const cf_dom* d, char* out, size_t cap) {
    static char text[4096];
    cf_error    err = CF_ERROR_INIT;
    size_t      n   = write_as(d, "json", text, sizeof text, &err);
    size_t      i;
    size_t      k     = 0;
    int         quote = 0;

    for (i = 0; i < n && k + 1u < cap; ++i) {
        if (text[i] == '"' && (i == 0 || text[i - 1u] != '\\')) {
            quote = !quote;
        }
        if (quote || (text[i] != ' ' && text[i] != '\n')) {
            out[k++] = text[i];
        }
    }
    out[k] = '\0';
}

/* `text` is the JSON `want`; written again it is `back`, or as it was for NULL. */
static void takes(const char* format, const char* text, const char* want,
                  const char* back, const char* what) {
    static char got[4096];
    cf_error    err = CF_ERROR_INIT;
    cf_dom*     d   = read_as(format, text, strlen(text), &err);

    check(d != NULL, what);
    if (d == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    as_json(d, got, sizeof got);
    check(strcmp(got, want) == 0, what);
    if (strcmp(got, want) != 0) {
        printf("  %s\n", got);
    }
    if (strstr(want, ":[]") == NULL) {
        size_t n = write_as(d, format, got, sizeof got, &err);

        check(n != 0u && strcmp(got, (back != NULL) ? back : text) == 0, what);
        if (n == 0u || strcmp(got, (back != NULL) ? back : text) != 0) {
            printf("  written: %s (%s)\n", got, err.message);
        }
    }
    cf_dom_free(d);
}

static void refuses(const char* format, const char* text, size_t n, unsigned line,
                    unsigned col, const char* says, const char* what) {
    cf_error err = CF_ERROR_INIT;
    cf_dom*  d   = read_as(format, text, n, &err);

    check(d == NULL && err.where.line == line && err.where.col == col &&
              strstr(err.message, says) != NULL,
          what);
    if (d != NULL || strstr(err.message, says) == NULL || err.where.line != line ||
        err.where.col != col) {
        printf("  %u:%u %s\n", err.where.line, err.where.col, err.message);
    }
    cf_dom_free(d);
}

#define REFUSES(text, line, col, says, what)                                           \
    refuses("csv", text, sizeof(text) - 1u, line, col, says, what)

static void test_read(void) {
    takes("csv", "a,b\r\n1,x\r\n", "{\"rows\":[{\"a\":\"1\",\"b\":\"x\"}]}", NULL,
          "a record");
    takes("csv",
          "\xEF\xBB\xBF"
          "a,b\n1,x",
          "{\"rows\":[{\"a\":\"1\",\"b\":\"x\"}]}", "a,b\r\n1,x\r\n",
          "a byte order mark, LF, and no end of the last line");
    takes("csv", "a,b,c\r\n,\"\",x\r\n,,\r\n",
          "{\"rows\":[{\"b\":\"\",\"c\":\"x\"},{}]}", "b,c\r\n\"\",x\r\n,\r\n",
          "nothing is absent, a column of nothing too, and \"\" is the empty text");
    takes("csv", "a\r\n\"1,\"\"2\"\"\r\n3\"\r\n",
          "{\"rows\":[{\"a\":\"1,\\\"2\\\"\\r\\n3\"}]}", NULL,
          "quotes hold a comma, a quote and a line's end");
    takes("csv", "a.b,c d\r\n00123, x \r\n",
          "{\"rows\":[{\"a.b\":\"00123\",\"c d\":\" x \"}]}", NULL,
          "a name is one key, and a text keeps its zeros and blanks");
    takes("csv", "\n\r\na,b\n\n1,2\n\r\n", "{\"rows\":[{\"a\":\"1\",\"b\":\"2\"}]}",
          "a,b\r\n1,2\r\n", "lines of nothing are passed over");
    takes("csv", "a\r\n1\r\n\r\n2\r\n", "{\"rows\":[{\"a\":\"1\"},{},{\"a\":\"2\"}]}",
          NULL, "but with one column each is a record");
    takes("csv", "a,b\n", "{\"rows\":[]}", NULL, "no record");
    takes("csv", "a\r\nx\ty\x01\r\n", "{\"rows\":[{\"a\":\"x\\ty\\u0001\"}]}", NULL,
          "another control byte is text");
    takes("tsv", "a\tb\r\nC:\\temp\t1,2\r\n\"x\ty\"\t\r\n",
          "{\"rows\":[{\"a\":\"C:\\\\temp\",\"b\":\"1,2\"},{\"a\":\"x\\ty\"}]}", NULL,
          "a tab between, a backslash as it is, a comma as text");
    takes("csv",
          "\"\xEF\xBB\xBF"
          "a\"\r\n1\r\n",
          "{\"rows\":[{\"\xEF\xBB\xBF"
          "a\":\"1\"}]}",
          NULL, "a name that begins with a byte order mark is quoted");
}

static void test_refused(void) {
    REFUSES("", 1u, 1u, "no first record", "nothing at all");
    REFUSES("a,,b\n", 1u, 3u, "without a name", "a column without a name");
    REFUSES("a,b,\"a\"\n", 1u, 5u, "the same name", "a name twice");
    REFUSES("a,b\n1\n", 2u, 1u, "1 fields where there are 2", "a short record");
    REFUSES("a,b\n1,2,3\n", 2u, 5u, "more fields", "a long record");
    REFUSES("a,b\n1,x\"y\n", 2u, 4u, "a quote inside", "a quote inside a field");
    REFUSES("a,b\n1,\"x\"y\n", 2u, 6u, "after the closing", "text behind a quote");
    REFUSES("a,b\n1,\"x\ny\n", 2u, 3u, "not closed", "a quote that stays open");
    REFUSES("a,b\n1,x\ry\n", 2u, 4u, "carriage return", "a lone CR");
    REFUSES("a\nx\0y\n", 2u, 2u, "NUL", "a NUL");
    REFUSES("a\n\"x\0y\"\n", 2u, 3u, "NUL", "a NUL in quotes");
}

/* A record of more marks than a block has, each kind of byte at every place of it. */
static void test_blocks(void) {
    static const char tail[] = "\r\n\"a\"\"b\r\n\"\"\"\r\n\r\n\"\"\r\nz\r\n";
    static char       text[4096];
    static char       got[4096];
    size_t            at;
    int               bad = 0;

    /* From one: a line of nothing is another document. */
    for (at = 1; at < 300u; ++at) {
        const size_t len = 3u + at + sizeof tail - 1u;
        cf_error     err = CF_ERROR_INIT;
        cf_dom*      d;
        size_t       n;

        memcpy(text, "h\r\n", 3);
        memset(text + 3, '\t', at);
        memcpy(text + 3 + at, tail, sizeof tail);
        d = read_as("csv", text, len, &err);
        n = (d != NULL) ? write_as(d, "csv", got, sizeof got, &err) : 0u;
        bad += (n != len || memcmp(got, text, n) != 0);
        cf_dom_free(d);
    }
    check(bad == 0, "a block of places that ends at each byte of a record");
}

/* JSON into `format`: `want`, or a refusal that says `says`. */
static void from_json(const char* format, const char* json, const char* want,
                      const char* says, const char* what) {
    static char got[4096];
    cf_error    err = CF_ERROR_INIT;
    cf_dom*     d   = read_as("json", json, strlen(json), &err);
    size_t      n   = (d != NULL) ? write_as(d, format, got, sizeof got, &err) : 0u;

    if (want != NULL) {
        check(n != 0u && strcmp(got, want) == 0, what);
    } else {
        check(d != NULL && n == 0u && says != NULL && strstr(err.message, says) != NULL,
              what);
    }
    if ((want != NULL) ? (n == 0u || strcmp(got, want) != 0)
                       : (says == NULL || strstr(err.message, says) == NULL)) {
        printf("  %s (%s)\n", got, err.message);
    }
    cf_dom_free(d);
}

static void test_write(void) {
    static char many[8192];
    static char want[8192];
    size_t      i;

    from_json("csv", "{\"rows\":[{\"b\":1,\"a\":true},{\"a\":\"x\",\"c\":1.5},{}]}",
              "b,a,c\r\n1,true,\r\n,x,1.5\r\n,,\r\n", NULL,
              "the columns in the order they are met, each value under its own");
    from_json("tsv", "{\"rows\":[{\"a\":\"x,\\ty\"}]}", "a\r\n\"x,\ty\"\r\n", NULL,
              "a tab is quoted in TSV");
    from_json("csv", "{\"rows\":[{\"a\":\"=1+1\"}]}", "a\r\n=1+1\r\n", NULL,
              "a formula is a text like another");
    from_json("csv", "{\"r\":[{\"a\":1}]}", NULL, "one list of tables", "another key");
    from_json("csv", "{\"rows\":[{\"a\":1}],\"z\":1}", NULL, "one list of tables",
              "a second key");
    from_json("csv", "{\"rows\":[{\"a\":[1]}]}", NULL, "'a': a table or a list",
              "a list in a record");
    from_json("csv", "{\"rows\":[1]}", NULL, "not a table", "a value for a record");
    from_json("csv", "{\"rows\":[{\"a\":null}]}", NULL, "'a': a null", "a null");
    from_json("csv", "{\"rows\":[{}]}", NULL, "no columns", "no column");
    from_json("csv", "{\"rows\":[{\"a\":\"x\\u0000\"}]}", NULL, "refused", "a NUL");

    /* More columns than the first table of them holds, in two orders. */
    strcpy(many, "{\"rows\":[{");
    want[0] = '\0';
    for (i = 0; i < 40u; ++i) {
        sprintf(many + strlen(many), "%s\"c%lu\":%lu", (i == 0u) ? "" : ",",
                (unsigned long)i, (unsigned long)i);
        sprintf(want + strlen(want), "%sc%lu", (i == 0u) ? "" : ",", (unsigned long)i);
    }
    strcat(many, "},{");
    strcat(want, "\r\n");
    for (i = 40u; i > 0u; --i) {
        sprintf(many + strlen(many), "%s\"c%lu\":%lu", (i == 40u) ? "" : ",",
                (unsigned long)(i - 1u), (unsigned long)(i - 1u));
    }
    strcat(many, "}]}");
    for (i = 0; i < 80u; ++i) {
        sprintf(want + strlen(want), "%lu%s", (unsigned long)(i % 40u),
                (i % 40u == 39u) ? "\r\n" : ",");
    }
    from_json("csv", many, want, NULL, "forty columns, and the same from the last");
}

static size_t held; /* of the blocks that are out */

static void* held_alloc(void* ctx, size_t size) {
    size_t* p = (size_t*)malloc(size + 2u * sizeof(double));

    (void)ctx;
    if (p == NULL) {
        return NULL;
    }
    *p = size;
    held += size;
    return (char*)p + 2u * sizeof(double);
}

static void held_free(void* ctx, void* q) {
    (void)ctx;
    if (q != NULL) {
        size_t* p = (size_t*)(void*)((char*)q - 2u * sizeof(double));

        held -= *p;
        free(p);
    }
}

/* What a tree takes does not grow with the times it is written. */
static void test_again(void) {
    static const char text[] = "{\"rows\":[{\"a\":\"1\",\"b\":\"2\"}]}";
    char              got[64];
    cf_allocator      a;
    cf_error          err = CF_ERROR_INIT;
    cf_blob           in;
    cf_dom*           d;
    size_t            was, i;

    (void)memset(&a, 0, sizeof a);
    a.alloc   = held_alloc;
    a.release = held_free;
    cf_blob_mem(&in, text, sizeof text - 1u, "t");
    d = cf_dom_read(cf_codec_by_name("json"), &in, &a, &err);
    check(d != NULL, "a tree of an allocator's");
    was = held;
    for (i = 0; d != NULL && i < 1000u; ++i) {
        cf_sink out;

        cf_sink_init(&out, got, sizeof got);
        check(cf_dom_write(d, cf_codec_by_name("csv"), &out, &err), "written again");
    }
    check(held == was, "a thousand times, and the tree is as large as it was");
    cf_dom_free(d);
    check(held == 0u, "and nothing is left");
}

int main(void) {
    test_again();
    test_read();
    test_refused();
    test_blocks();
    test_write();
    return cf_test_done();
}

#else

int main(void) {
    check(cf_codec_by_name("csv") == NULL || !CF_WITH_DOM || !CF_WITH_JSON ||
              !CF_WITH_EMIT,
          "a build without CSV has no such codec");
    return cf_test_done();
}

#endif
