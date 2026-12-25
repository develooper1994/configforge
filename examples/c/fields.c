/*
 * fields.c - the program's own struct, filled in one call (D-256).
 *
 *   APP_TOKEN=x ./fields                          the defaults and a token
 *   APP_TOKEN=x ./fields --server.port=9000       the command line over them
 *   ./fields                                      refused: no token
 *   APP_TOKEN=x ./fields --server.port=70000      refused: outside its range
 *   APP_TOKEN=x APP_SERVER_ALLOW=10.0.0.1,::1 ./fields
 *                                                 a list, and a rule for each
 */

#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

/* fields:1 */
typedef enum log_level { LOG_DEBUG, LOG_INFO, LOG_WARN } log_level;

typedef struct settings {
    char           host[64];
    unsigned short port;
    cf_i64         timeout_ms;
    log_level      level;
    cf_bool        tls;
    char           allow[8][46]; /* addresses that may connect */
    unsigned       allow_count;
    char           token[80];
} settings;

static const char* const levels[] = {"debug", "info", "warn", NULL};

/* The program's own rule: an address is of digits, dots and colons. */
static cf_bool is_address(const cf_value* v, void* user, char* why, size_t cap) {
    (void)user;
    if (v->u.t.n == 0 || strspn(v->u.t.p, "0123456789abcdef.:") != v->u.t.n) {
        cf_fmt(why, cap, "is no address");
        return CF_FALSE;
    }
    return CF_TRUE;
}
static const cf_field_rule address = {is_address, NULL};

static const cf_field fields[] = {
    CF_FIELD_TEXT(settings, host, "server.host", "0.0.0.0"),
    CF_FIELD_UINT(settings, port, "server.port", 8080, 1, 65535),
    CF_FIELD_DURATION(settings, timeout_ms, "server.timeout", 30000, 1, 3600000),
    CF_FIELD_CHOICE(settings, level, "log.level", LOG_INFO, levels),
    CF_FIELD_BOOL(settings, tls, "server.tls", 0),
    CF_FIELD_TEXT(settings, allow[0], "server.allow", NULL),
    CF_FIELD_LIST(settings, allow, allow_count),
    CF_FIELD_RULE(settings, address),
    CF_FIELD_TEXT_WITH(settings, token, "token", NULL, CF_REQUIRED | CF_SENSITIVE,
                       "The access token")};
/* end:1 */

int main(int argc, char** argv) {
    /* fields:2 */
    settings s;
    cf_error err = CF_ERROR_INIT;

    if (!cf_load("app", argc, argv, CF_FIELDS_OF(fields), &s, &err)) {
        fprintf(stderr, "%s\n", err.message);
        return 1;
    }
    printf("%s:%u, %s, timeout %ld ms, tls %s, %u allowed\n", s.host, (unsigned)s.port,
           levels[s.level], (long)s.timeout_ms, s.tls ? "on" : "off", s.allow_count);
    /* end:2 */
    return 0;
}
