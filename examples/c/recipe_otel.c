/*
 * recipe_otel.c - each reload as an OpenTelemetry log record.
 *
 * The library knows no tracing SDK: it hands an event to a function of the
 * program's (cf_log.h), and that function makes the record. Here the exporter
 * is a stand-in that prints the record as one JSON line; a program calls its
 * SDK's logger there instead.
 *
 *     ./recipe_otel
 */

#include <configforge/configforge.h>

#include <stdio.h>

#define FILE_NAME "recipe_otel.ini"

typedef struct attribute {
    const char* key;
    const char* value;
} attribute;

/* The stand-in. No string of this example needs more than these two
   characters escaped; an SDK's exporter escapes all that JSON asks for. */
static void put(const char* s) {
    putchar('"');
    for (; *s != '\0'; ++s) {
        if (*s == '"' || *s == '\\') {
            putchar('\\');
        }
        putchar(*s);
    }
    putchar('"');
}

static void otel_log_emit(int severity, const char* body, const attribute* attrs,
                          unsigned n) {
    unsigned i;

    printf("{\"severityNumber\":%d,\"body\":", severity);
    put(body);
    printf(",\"attributes\":{");
    for (i = 0; i < n; ++i) {
        if (i > 0) {
            putchar(',');
        }
        put(attrs[i].key);
        putchar(':');
        put(attrs[i].value);
    }
    puts("}}");
}

/* start:1 */
/* DEBUG, INFO, WARN and ERROR of OpenTelemetry's severity numbers. */
static int severity_of(cf_log_level level) {
    switch (level) {
    case CF_LOG_DEBUG:
        return 5;
    case CF_LOG_INFO:
        return 9;
    case CF_LOG_WARN:
        return 13;
    case CF_LOG_ERROR:
    default:
        return 17;
    }
}

static void to_otel(void* user, const cf_log_event* e) {
    attribute a[5];
    char      fingerprint[32];
    unsigned  n = 0;

    (void)user;
    a[n].key     = "configforge.event";
    a[n++].value = e->event;
    if (e->key != NULL) {
        a[n].key     = "configforge.key";
        a[n++].value = e->key;
    }
    if (e->source != NULL) {
        a[n].key     = "configforge.source";
        a[n++].value = e->source;
    }
    if (e->code != CF_OK) {
        a[n].key     = "configforge.code";
        a[n++].value = cf_code_name(e->code);
    }
    if (e->fingerprint != 0) { /* the snapshot readers have now */
        cf_fingerprint_format(e->fingerprint, fingerprint, sizeof fingerprint);
        a[n].key     = "configforge.fingerprint";
        a[n++].value = fingerprint;
    }
    otel_log_emit(severity_of(e->level), e->message, a, n);
}

static cf_live* open_live(cf_live_build_fn build, cf_error* err) {
    cf_live_options o = CF_LIVE_OPTIONS_INIT;

    o.mode    = CF_LIVE_AUTO;
    o.build   = build;
    o.log     = to_otel;
    o.log_min = CF_LOG_DEBUG; /* a record for each key that changed too */
    return cf_live_open_with(&o, err);
}
/* end:1 */

static cf_builder* build(void* user) {
    cf_builder* b = cf_build(NULL);

    (void)user;
    cf_builder_file(b, "file", CF_RANK_USER_FILE, FILE_NAME, NULL, 0);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cf_builder_text(b, "db.password", NULL, CF_SENSITIVE);
    return b;
}

static int write_file(const char* text) {
    FILE* f = fopen(FILE_NAME, "wb");

    if (f == NULL) {
        return 0;
    }
    fputs(text, f);
    return fclose(f) == 0;
}

int main(void) {
    cf_error err = CF_ERROR_INIT;
    cf_live* live;

    if (!write_file("[server]\nport = 8080\n[db]\npassword = first\n")) {
        return 1;
    }
    live = open_live(build, &err);
    if (live == NULL) {
        fprintf(stderr, "recipe_otel: %s\n", err.message);
        return 1;
    }
    /* Two edits, as a deployment would make them: a good one, a broken one. */
    write_file("[server]\nport = 9443\n[db]\npassword = second\n");
    cf_live_reload(live, &err);
    write_file("[server]\nport = lots\n");
    cf_live_reload(live, &err);

    cf_live_close(live);
    remove(FILE_NAME);
    return 0;
}
