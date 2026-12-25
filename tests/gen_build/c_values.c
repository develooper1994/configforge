/*
 * c_values.c - the values of c.toml, a line each, read in one of three ways
 * (Y-27, D-208): by the library from the file, from the plain C and from the
 * baked tables `gen build` made of it. The three outputs are the same.
 */

#include <stdio.h>
#include <string.h>

#if defined(FROM_PLAIN)

#include "app_config.h"

#define INT(k, m) printf("%s=%ld\n", k, (long)APP_CONFIG.m)
#define REAL(k, m) printf("%s=%.17g\n", k, APP_CONFIG.m)
#define TEXT(k, m) printf("%s=%s\n", k, APP_CONFIG.m)

int main(void) {
    unsigned i, k;

    TEXT("class", class_);
    TEXT("log-level", log_level);
    TEXT("long", long_);
    REAL("ratio", ratio);
    for (i = 0; i < APP_CONFIG.route_count; ++i) {
        for (k = 0; k < APP_CONFIG.route[i].hosts_count; ++k) {
            printf("route.%u.hosts.%u=%s\n", i, k, APP_CONFIG.route[i].hosts[k]);
        }
        printf("route.%u.path=%s\n", i, APP_CONFIG.route[i].path);
        for (k = 0; k < APP_CONFIG.route[i].rule_count; ++k) {
            printf("route.%u.rule.%u.allow=%s\n", i, k,
                   APP_CONFIG.route[i].rule[k].allow);
        }
        printf("route.%u.tls.on=%d\n", i, APP_CONFIG.route[i].tls.on);
        printf("route.%u.weight=%ld\n", i, (long)APP_CONFIG.route[i].weight);
    }
    INT("route.count", route_count);
    TEXT("secret", secret);
    INT("server.low", server.low);
    INT("server.none.count", server.none_count);
    for (i = 0; i < APP_CONFIG.server.ports_count; ++i) {
        printf("server.ports.%u=%ld\n", i, (long)APP_CONFIG.server.ports[i]);
    }
    INT("server.ports.count", server.ports_count);
    INT("server.port", server.port);
    INT("server.tls.on", server.tls.on);
    for (i = 0; i < APP_CONFIG.server.weights_count; ++i) {
        printf("server.weights.%u=%.17g\n", i, APP_CONFIG.server.weights[i]);
    }
    INT("server.weights.count", server.weights_count);
    TEXT("text", text);
#ifdef MISSPELT
    INT("server.prot", server.prot);
#endif
    return 0;
}

#else

static const char* const keys[] = {"class",
                                   "log-level",
                                   "long",
                                   "ratio",
                                   "route.0.hosts.0",
                                   "route.0.hosts.1",
                                   "route.0.path",
                                   "route.0.rule.0.allow",
                                   "route.0.rule.1.allow",
                                   "route.0.tls.on",
                                   "route.0.weight",
                                   "route.1.hosts.0",
                                   "route.1.hosts.1",
                                   "route.1.path",
                                   "route.1.rule.0.allow",
                                   "route.1.rule.1.allow",
                                   "route.1.tls.on",
                                   "route.1.weight",
                                   "route.2.hosts.0",
                                   "route.2.hosts.1",
                                   "route.2.path",
                                   "route.2.rule.0.allow",
                                   "route.2.rule.1.allow",
                                   "route.2.tls.on",
                                   "route.2.weight",
                                   "route.count",
                                   "secret",
                                   "server.low",
                                   "server.none.count",
                                   "server.ports.0",
                                   "server.ports.1",
                                   "server.ports.2",
                                   "server.ports.count",
                                   "server.port",
                                   "server.tls.on",
                                   "server.weights.0",
                                   "server.weights.1",
                                   "server.weights.count",
                                   "text"};

#if defined(FROM_BAKED)

#include <configforge/cf_baked.h>

extern const cf_baked baked_config;

/* With an argument, what explain says of each key. */
int main(int argc, char** argv) {
    size_t i;

    (void)argv;
    for (i = 0; i < sizeof keys / sizeof keys[0]; ++i) {
        const cf_baked_entry* e = cf_baked_find(&baked_config, keys[i]);
        const char*           s;
        cf_i64                n;
        cf_bool               b;
        double                d;

        if (argc > 1) {
            static char buf[4096];

            (void)cf_baked_explain(&baked_config, keys[i], buf, sizeof buf);
            fputs(buf, stdout);
        } else if (cf_baked_get_text(&baked_config, keys[i], &s)) {
            printf("%s=%s\n", keys[i], s);
        } else if (cf_baked_get_int(&baked_config, keys[i], &n)) {
            printf("%s=%ld\n", keys[i], (long)n);
        } else if (cf_baked_get_bool(&baked_config, keys[i], &b)) {
            printf("%s=%d\n", keys[i], (int)b);
        } else if (cf_baked_get_real(&baked_config, keys[i], &d)) {
            printf("%s=%.17g\n", keys[i], d);
        } else {
            printf("%s: %s\n", keys[i], (e == NULL) ? "missing" : "of no type");
        }
    }
    return 0;
}

#else /* the library, from the file */

#include <configforge/configforge.h>

/* The winner's lines of explain, as the baked reader ends them. */
static void explain(const cf_config* c, const char* key) {
    static char buf[4096];
    char*       line;

    (void)cf_explain(c, key, buf, sizeof buf);
    line = strchr(buf, '\n');
    line = (line != NULL) ? strchr(line + 1, '\n') : NULL;
    if (line != NULL) {
        *line = '\0';
    }
    printf("%s (baked at build time)\n", buf);
}

int main(int argc, char** argv) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;
    size_t      i;

    cf_builder_text(b, "secret", NULL, CF_SENSITIVE);
    cf_builder_file(b, "user-file", CF_RANK_USER_FILE, argv[1], NULL, 0);
    c = cf_builder_create(b, &err);
    if (c == NULL) {
        fprintf(stderr, "%s\n", err.message);
        return 1;
    }
    for (i = 0; i < sizeof keys / sizeof keys[0]; ++i) {
        if (argc > 2) {
            explain(c, keys[i]);
            continue;
        }
        switch (cf_type_of(c, keys[i])) {
        case CF_TYPE_TEXT:
            printf("%s=%s\n", keys[i], cf_get_text(c, keys[i], ""));
            break;
        case CF_TYPE_INT:
            printf("%s=%ld\n", keys[i], (long)cf_get_int(c, keys[i], 0));
            break;
        case CF_TYPE_BOOL:
            printf("%s=%d\n", keys[i], (int)cf_get_bool(c, keys[i], CF_FALSE));
            break;
        case CF_TYPE_REAL:
            printf("%s=%.17g\n", keys[i], cf_get_real(c, keys[i], 0.0));
            break;
        case CF_TYPE_NULL:
        default:
            printf("%s: missing\n", keys[i]);
            break;
        }
    }
    cf_config_free(c);
    return 0;
}

#endif
#endif
