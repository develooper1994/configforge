/*
 * tables.c - a list of structs in the program's own struct (D-277). C89.
 *
 *   ./tables                                      none
 *   ./tables --upstream.count=2 --upstream.0.host=a --upstream.1.host=b
 *                                                 two, each with its defaults
 *   ./tables --upstream.count=1                   refused: it has no host
 *
 * A file gives the same as [[upstream]], and needs no length: see "A list of
 * tables" in docs/Guide.md.
 */

#include <configforge/configforge.h>

#include <stdio.h>

typedef struct upstream {
    char           host[64];
    unsigned short port;
} upstream;

typedef struct settings {
    upstream up[8];
    unsigned up_count;
} settings;

/* An element's keys, from the element on. */
static const cf_field upstream_fields[] = {
    CF_FIELD_TEXT_WITH(upstream, host, "host", NULL, CF_REQUIRED, "Where it is"),
    CF_FIELD_UINT(upstream, port, "port", 80, 1, 65535)};
static const cf_field_table upstream_table = {CF_FIELDS_OF(upstream_fields)};

static const cf_field fields[] = {
    CF_FIELD_TABLES(settings, up, up_count, "upstream", upstream_table)};

int main(int argc, char** argv) {
    settings s;
    cf_error err = CF_ERROR_INIT;
    unsigned i;

    if (!cf_load("app", argc, argv, CF_FIELDS_OF(fields), &s, &err)) {
        fprintf(stderr, "%s\n", err.message);
        return 1;
    }
    printf("%u upstream", s.up_count);
    for (i = 0; i < s.up_count; ++i) {
        printf(", %s:%u", s.up[i].host, (unsigned)s.up[i].port);
    }
    printf("\n");
    return 0;
}
