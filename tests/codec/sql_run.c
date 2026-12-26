/*
 * sql_run.c - scripts of SQL run in SQLite, their rows held to the document (Q-2):
 * more rows than an INSERT carries, every depth, the numbers that an older SQLite reads
 * wrong, and the texts that would end a text.
 */

#include "sql_back.h"

#include <stdlib.h>

static int g_failed;

static void run(const char* codec, const char* text, size_t n, const char* table,
                int related) {
    cf_arena*   ar  = cf_arena_new(NULL, 0);
    cf_error    err = CF_ERROR_INIT;
    const char* why = NULL;
    cf_blob     in;
    cv_tree     t;

    cf_blob_mem(&in, text, n, codec);
    if (ar == NULL || cv_read(ar, &in, cf_codec_by_name(codec), &t, &err) != 0 ||
        (sq_kept(&t), sb_check(&t, table, &why, &err)) != 0 ||
        sb_related(&t, &why, &err) != related) {
        fprintf(stderr, "%s '%s': %s\n", codec, table,
                (why != NULL) ? why : err.message);
        ++g_failed;
    }
    cf_arena_free(ar);
}

int main(void) {
    static const char* const tables[] = {"t", "a\"b", "it's", "x;y--", "\n(", "\\"};
    static const char* const texts[]  = {
        "{}",
        "{\"\":{\"\":[[],{}]}}",
        "{\"a'b\\\"c\":\"'); DROP TABLE t; --\",\"\\n;\":\"\\r\\n{r}\\r{rr}'\\\\\"}",
        "{\"a\":[true,false,null,0,-9223372036854775808,9223372036854775807,"
        "18446744073709551615,0.12345678901234567890]}",
#if CF_WITH_REAL
        "{\"a\":[79.0116619,-622.741684744314,0.1,1.0,-0.0,5e-324,1."
        "7976931348623157e308,"
        "2.2250738585072014e-308,5.561248034546964e+85,1e22,1e23]}",
#endif
    };
    static const char* const lists[] = {
        "{\"a\":[{\"b\":1}]}",
        "{\"a'\\\"b\":[{\"c;\\n\":{\"d\":[\"'\\r\\n\",null]},\"\":[{\"\":[true]},{\"\":"
        "[]}]}]}",
        "{\"order\":[{\"select\":\"x\",\"table\":[{\"from\":1},{\"from\":2}]}],"
        "\"group\":"
        "[{\"value\":[]}]}",
    };
    char*  big;
    size_t i, n = 0;

    for (i = 0; i < sizeof texts / sizeof texts[0]; ++i) {
        run("json", texts[i], strlen(texts[i]), tables[i], 1);
    }
    run("json", "{\"a\":1}", 7u, tables[5], 1);
    for (i = 0; i < sizeof lists / sizeof lists[0]; ++i) {
        run("json", lists[i], strlen(lists[i]), "t", 0);
    }
    big = (char*)malloc(40000u);
    if (big == NULL) {
        return 1;
    }
    /* 0 rows left over, and one. */
    for (i = 0; i < 2u; ++i) {
        size_t k;

        n = (size_t)sprintf(big, "{\"a\":[0");
        for (k = 0; k < 1497u + i; ++k) {
            n += (size_t)sprintf(big + n, ",\"%lu\"", (unsigned long)k);
        }
        n += (size_t)sprintf(big + n, "]}");
        run("json", big, n, "rows", 1);
    }
    free(big);
    if (g_failed == 0) {
        puts("the rows are the documents");
    }
    return (g_failed == 0) ? 0 : 1;
}
