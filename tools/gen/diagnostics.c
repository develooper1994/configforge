/*
 * diagnostics.c - every error and warning of a build of files, as
 * cf_builder_errors hands them over (D-209), written as lines or as JSON.
 */

#include "diagnostics.h"
#include "configforge/cf_numeric.h"
#include "gen.h"

#include <configforge/cf_log.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct gen_diagnostic {
    struct gen_diagnostic* next;
    cf_bool                warning;
    const char*            key;
    const char*            source; /* its file, without the place */
    const char*            message;
    cf_u64                 line, col;
};

/* The number that ends the `*n` bytes at `s` after a ':', cut off them; 0,
   and nothing cut, when there is none. */
static cf_u64 diagnostics_tail(const char* s, size_t* n) {
    size_t at    = *n;
    cf_u64 value = 0;

    while (at > 0 && s[at - 1] >= '0' && s[at - 1] <= '9') {
        --at;
    }
    if (at == *n || at < 2 || s[at - 1] != ':' || *n - at > 10u) {
        return 0;
    }
    if (!cf_text_to_u64(&s[at], *n - at, &value, NULL)) {
        return 0; /* ten digits are a number */
    }
    while (s[*n - 1] != ':') {
        --*n;
    }
    --*n;
    return value;
}

void gen_diagnostics_take(const cf_error* e, int severity, void* user) {
    gen_diagnostics*       d = (gen_diagnostics*)user;
    struct gen_diagnostic* g =
        (struct gen_diagnostic*)cf_arena_calloc(d->arena, sizeof *g);
    size_t n = strlen(e->source);
    cf_u64 last;

    if (g == NULL) {
        d->lost = CF_TRUE;
        return;
    }
    g->warning = (severity < (int)CF_LOG_ERROR) ? CF_TRUE : CF_FALSE;
    /* "file:line:col", as explain writes a place; a file's own refusal has
       the numbers beside its name. */
    last = diagnostics_tail(e->source, &n);
    if (last != 0) {
        g->line = diagnostics_tail(e->source, &n);
        g->col  = (g->line != 0) ? last : 0;
        g->line = (g->line != 0) ? g->line : last;
    } else {
        g->line = e->where.line;
        g->col  = e->where.col;
    }
    g->key     = cf_arena_dup(d->arena, e->key, strlen(e->key));
    g->source  = cf_arena_dup(d->arena, e->source, n);
    g->message = cf_arena_dup(d->arena, e->message, strlen(e->message));
    if (g->key == NULL || g->source == NULL || g->message == NULL) {
        d->lost = CF_TRUE;
        return;
    }
    if (g->warning) {
        ++d->warnings;
    } else {
        ++d->errors;
        /* A file that cannot be opened is unusable input, not a finding
           about it. */
        if ((e->code == CF_E_SOURCE && g->line == 0) || e->code == CF_E_MEMORY ||
            e->code == CF_E_CAPABILITY) {
            d->unusable = CF_TRUE;
        }
    }
    if (d->last != NULL) {
        d->last->next = g;
    } else {
        d->first = g;
    }
    d->last = g;
}

cf_bool gen_diagnostics_ask(gen_diagnostics* d, cf_builder* b) {
    cf_error_options o;

    cf_error_options_init(&o);
    o.collect = CF_TRUE;
    o.handler = gen_diagnostics_take;
    o.user    = d;
    return cf_builder_errors(b, &o);
}

void gen_diagnostics_say(gen_diagnostics* d, cf_code code, const char* key,
                         const char* message) {
    cf_error e = CF_ERROR_INIT;

    (void)cf_error_set(&e, code, key, NULL, "%s", message);
    gen_diagnostics_take(&e, (int)CF_LOG_ERROR, d);
    cf_error_clear(&e);
}

static void diagnostics_lines(const gen_diagnostics* d) {
    const struct gen_diagnostic* g;

    for (g = d->first; g != NULL; g = g->next) {
        if (*g->source != '\0') {
            fputs(g->source, stdout);
            if (g->line != 0) {
                printf(":%lu", (unsigned long)g->line);
            }
            if (g->col != 0) {
                printf(":%lu", (unsigned long)g->col);
            }
            fputs(": ", stdout);
        }
        printf("%s: %s\n", g->warning ? "warning" : "error", g->message);
    }
}

static void diagnostics_text(cf_sink* out, const char* s) {
    if (*s == '\0') {
        cf_sink_puts(out, "null");
    } else {
        cf_sink_json_string(out, s, strlen(s));
    }
}

static size_t diagnostics_json(const gen_diagnostics* d, char* buf, size_t cap) {
    const struct gen_diagnostic* g;
    cf_sink                      out;

    cf_sink_init(&out, buf, cap);
    cf_sink_puts(&out, (d->errors == 0) ? "{\n  \"valid\": true,\n"
                                        : "{\n  \"valid\": false,\n");
    cf_sink_fmt(&out, "  \"error_count\": %U", (cf_u64)d->errors);
    cf_sink_fmt(&out, ",\n  \"warning_count\": %U", (cf_u64)d->warnings);
    cf_sink_puts(&out, ",\n  \"diagnostics\": [");
    for (g = d->first; g != NULL; g = g->next) {
        cf_sink_puts(&out, (g == d->first) ? "\n    {" : ",\n    {");
        cf_sink_puts(&out, g->warning ? "\"severity\": \"warning\", \"summary\": "
                                      : "\"severity\": \"error\", \"summary\": ");
        diagnostics_text(&out, g->message);
        cf_sink_puts(&out, ", \"detail\": null, \"key\": ");
        diagnostics_text(&out, g->key);
        cf_sink_puts(&out, ", \"source\": ");
        diagnostics_text(&out, g->source);
        cf_sink_puts(&out, ", \"range\": ");
        if (g->line == 0) {
            cf_sink_puts(&out, "null}");
            continue;
        }
        cf_sink_puts(&out, "{\"filename\": ");
        diagnostics_text(&out, g->source);
        cf_sink_fmt(&out, ", \"start\": {\"line\": %U", g->line);
        cf_sink_fmt(&out, ", \"column\": %U", (g->col != 0) ? g->col : 1u);
        cf_sink_puts(&out, "}}}");
    }
    cf_sink_puts(&out, (d->first != NULL) ? "\n  ]\n}\n" : "]\n}\n");
    cf_sink_terminate(&out);
    return out.len;
}

int gen_diagnostics_print(const gen_diagnostics* d, cf_bool json) {
    if (d->lost) {
        fputs("gen: no room for the list of errors\n", stderr);
        return 2;
    }
    if (!json) {
        diagnostics_lines(d);
    } else {
        const size_t n   = diagnostics_json(d, NULL, 0);
        char*        buf = (char*)malloc(n + 1u);

        if (buf == NULL) {
            fputs("gen: no room for the list of errors\n", stderr);
            return 2;
        }
        (void)diagnostics_json(d, buf, n + 1u);
        (void)fwrite(buf, 1, n, stdout);
        free(buf);
    }
    if (d->errors == 0) {
        return 0;
    }
    return d->unusable ? 2 : 1;
}
