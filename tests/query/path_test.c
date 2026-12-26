/*
 * path_test.c - the node view's paths are reversible (Y-43, D-246): every
 * path of paths.yaml, whose keys look like the structure beside them, is
 * parsed and written again to the same text; no two nodes share a path;
 * each container appears once; and keys that are no document's (empty, a
 * control byte, a quote) survive the round trip.
 */

#include "query.h"

#include <stdio.h>
#include <string.h>

static int g_fail = 0, g_run = 0;

static void check(int ok, const char* what) {
    ++g_run;
    if (!ok) {
        ++g_fail;
        printf("FAIL: %s\n", what);
    }
}

/* `path` parsed and written again. */
static int round_trip(const char* path) {
    static q_seg segs[64];
    static char  keys[1024];
    static char  again[1024];
    size_t       n;
    cf_sink      s;

    if (q_path_parse(path, segs, 64, &n, keys, sizeof keys) != 0) {
        return 0;
    }
    cf_sink_init(&s, again, sizeof again);
    q_path_write(&s, segs, n);
    cf_sink_terminate(&s);
    return strcmp(again, path) == 0;
}

static int has_path(const q_view* v, const char* path, const char* type) {
    long i = q_view_find(v, path);
    return i >= 0 && strcmp(q_type_name(v->rows[i].type), type) == 0;
}

static void test_fixture(const char* file) {
    q_view   v;
    q_limits lim;
    char     err[512];
    size_t   i, j;
    int      unique = 1, all = 1;

    q_limits_init(&lim);
    if (q_view_read(&v, file, NULL, Q_STAGING_BYTES, &lim, err, sizeof err) != 0) {
        printf("  %s\n", err);
        check(0, "the fixture is read");
        q_view_free(&v);
        return;
    }
    for (i = 0; i < v.count; ++i) {
        if (!round_trip(v.rows[i].path)) {
            printf("  not reversible: %s\n", v.rows[i].path);
            all = 0;
        }
        for (j = 0; j < i; ++j) {
            if (strcmp(v.rows[i].path, v.rows[j].path) == 0) {
                printf("  twice: %s\n", v.rows[i].path);
                unique = 0;
            }
        }
    }
    check(all, "every path is parsed and written again to itself");
    check(unique, "no two nodes share a path");
    check(has_path(&v, "", "table"), "the root is the empty path");
    check(has_path(&v, "\"a.b\"", "int"), "a key holding a dot is quoted");
    check(has_path(&v, "a.b", "int"), "and the nested key is not");
    check(has_path(&v, "\"items[0]\"", "int"),
          "a key that looks like an index is quoted");
    check(has_path(&v, "items[0]", "int"), "and the array's position is not");
    check(has_path(&v, "items[1].x", "int"), "a member of an array's table");
    check(has_path(&v, "\"say \\\"hi\\\"\"", "int"), "a key with quotes and a space");
    check(has_path(&v, "empty", "table") && has_path(&v, "none", "array"),
          "an empty table and an empty array are each one row");
    q_view_free(&v);
}

/* Keys no fixture can hold, written and parsed. */
static void test_keys(void) {
    static const char odd[] = {'a', '\x01', '"', '\\', 'b'};
    q_seg             segs[3];
    q_seg             back[8];
    char              text[128];
    char              keys[128];
    size_t            n;
    cf_sink           s;

    memset(segs, 0, sizeof segs);
    segs[0].key      = "";
    segs[0].keylen   = 0;
    segs[1].key      = odd;
    segs[1].keylen   = sizeof odd;
    segs[2].is_index = 1;
    segs[2].index    = 10;
    cf_sink_init(&s, text, sizeof text);
    q_path_write(&s, segs, 3);
    cf_sink_terminate(&s);
    check(strcmp(text, "\"\".\"a\\u0001\\\"\\\\b\"[10]") == 0,
          "an empty key and a control byte are quoted");
    check(q_path_parse(text, back, 8, &n, keys, sizeof keys) == 0 && n == 3 &&
              back[0].keylen == 0 && back[1].keylen == sizeof odd &&
              memcmp(back[1].key, odd, sizeof odd) == 0 && back[2].is_index &&
              back[2].index == 10,
          "and parsed back to the same keys");
    check(q_path_parse("a..b", back, 8, &n, keys, sizeof keys) != 0,
          "an empty bare segment is not a path");
    check(q_path_parse("a[01]", back, 8, &n, keys, sizeof keys) != 0,
          "an index with a leading zero is not a path");
    check(q_path_parse("a[18446744073709551616]", back, 8, &n, keys, sizeof keys) != 0,
          "an index past 64 bits is refused, and is not the first");
    check(q_path_parse("a.b c", back, 8, &n, keys, sizeof keys) != 0,
          "a space in a bare key is not a path");
}

int main(int argc, char** argv) {
    if (argc != 2) {
        fprintf(stderr, "path_test <paths.yaml>\n");
        return 2;
    }
    test_fixture(argv[1]);
    test_keys();
    printf("%d checks, %d failures\n", g_run, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
