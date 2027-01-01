/*
 * emit_c_test.c - what `configforge query --emit-c busy` wrote (data/busy.inc), over a
 * document: the rows, as `--format csv` prints them (Q-14-m, D-334).
 */

#include <configforge/cf_text.h>

#include <stdio.h>
#include <string.h>

#define BUSY_IMPLEMENTATION
#include "data/busy.inc"

typedef struct reader {
    int rows;
    int most; /* where to stop, or 0 */
} reader;

static cf_bool print(void* ctx, const cf_value* row) {
    reader* r = (reader*)ctx;
    char    number[32];

    (void)cf_fmt(number, sizeof number, "%I", row[BUSY_1_PORT].u.i);
    printf("%s,%s\n", row[BUSY_0_NAME].u.t.p,
           (row[BUSY_1_PORT].type == CF_TYPE_NULL) ? "" : number);
    ++r->rows;
    return (r->rows != r->most) ? CF_TRUE : CF_FALSE;
}

/* A document that is refused, and what is said of it. */
static int refused(const char* text, const char* why) {
    cf_error err = CF_ERROR_INIT;
    cf_blob  doc;
    reader   r = {0, 0};
    int      bad;

    cf_blob_mem(&doc, text, strlen(text), "it");
    bad = busy(&doc, print, &r, &err) || strstr(err.message, why) == NULL;
    if (bad) {
        printf("not refused for '%s': %s\n", why, err.message);
    }
    cf_error_clear(&err);
    return bad;
}

int main(int argc, char** argv) {
    static char text[4096];
    cf_error    err  = CF_ERROR_INIT;
    reader      all  = {0, 0};
    reader      one  = {0, 1};
    FILE*       file = (argc == 2) ? fopen(argv[1], "rb") : NULL;
    cf_blob     doc;
    int         bad;

    if (file == NULL) {
        return 2;
    }
    cf_blob_mem(&doc, text, fread(text, 1, sizeof text, file), argv[1]);
    (void)fclose(file);
    if (!busy(&doc, print, &all, &err)) {
        printf("%s\n", err.message);
        cf_error_clear(&err);
        return 1;
    }
    puts("--");
    bad = !busy(&doc, print, &one, &err) || one.rows != 1;
    bad |= refused("a: 1\n", "the records are not there");
    bad |= refused("site: {the services: [1]}\n", "a record is no table");
    bad |=
        refused("site: {the services: [{port: x}]}\n", "a column is of another type");
    bad |= refused("site: {the services: [{port: [1]}]}\n", "a column is a table");
    bad |= refused("site: [}\n", "it");
    return bad;
}
