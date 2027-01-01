/*
 * pg.c - a PostgreSQL table as a relation of configforge-query, through
 * libpq (Y-45, D-246).
 *
 * The connection is a profile's: a file of the tool's configuration
 * directory that names the server, the user and the environment variable
 * that holds the password. Neither the command line, nor the SQL, nor an
 * export, nor a message holds a secret. Every statement but those of an UPDATE
 * with --write, which the profile must allow (Q-13, D-325), is read-only by the
 * server's own setting, which is asked back before anything is read. Each runs
 * under the run's deadline on both sides, and gives its values in binary, so
 * that no setting of the server changes how one is written.
 */

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200112L /* NOLINT(bugprone-reserved-identifier) */
#endif

#include "provider.h"
#include "whole.h"
#include "resolve.h"

#include <libpq-fe.h>

#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <winsock2.h>
#else
#include <poll.h>
#endif

#define PG_PATH 1024
#define PG_OPTIONS 128
#define PG_HOST 253u /* the longest a host's name may be */

typedef struct pg_state {
    const q_entry* e;
    q_budget*      b;
    PGconn*        conn;
    const char*    password; /* the environment's, only to keep it out of messages */
    PGresult*      desc;     /* the columns' names, as long as the relation is */
    PGresult*      rows;     /* the row given last */
    q_column*      column;
    q_datum*       row;
    int*           from; /* a column's place in the scan, or -1 */
    char*          sql;
    size_t         count;
    int            only; /* the rows of its own, and not of what inherits */
    long           given;
    size_t         input;
    size_t*        key; /* of an UPDATE: the primary key's columns */
    size_t         nkey;
    char           hosts[Q_ADDRESSES * (PG_HOST + 1u)]; /* what is connected to */
    char           addrs[Q_ADDRESSES_MAX];
#if defined(_WIN32)
    char secret[3u * PG_PATH]; /* `password`, as UTF-8 */
#endif
} pg_state;

/* What a type is read as, and how it is asked for. A type that is not here
   has no value that keeps all of it. */
typedef struct pg_type {
    const char* name;
    Oid         oid; /* what the server says a result is; it never changes */
    const char* staged;
    q_dkind     kind;
    q_push      push;
    q_takes     takes;
} pg_type;

static const pg_type pg_types[] = {
    {"int2", 21u, "INTEGER", Q_D_INT, Q_PUSH_INT, Q_T_INT},
    {"int4", 23u, "INTEGER", Q_D_INT, Q_PUSH_INT, Q_T_INT},
    {"int8", 20u, "INTEGER", Q_D_INT, Q_PUSH_INT, Q_T_INT},
    {"bool", 16u, "INTEGER", Q_D_INT, Q_PUSH_BOOL, Q_T_BOOL},
#if CF_WITH_REAL
    {"float4", 700u, "REAL", Q_D_REAL, Q_PUSH_NULL, Q_T_REAL},
    {"float8", 701u, "REAL", Q_D_REAL, Q_PUSH_NULL, Q_T_REAL},
#endif
    {"text", 25u, "TEXT", Q_D_TEXT, Q_PUSH_TEXT, Q_T_TEXT},
    {"varchar", 1043u, "TEXT", Q_D_TEXT, Q_PUSH_TEXT, Q_T_TEXT},
    {"bpchar", 1042u, "TEXT", Q_D_TEXT, Q_PUSH_NULL, Q_T_TEXT},
    {"bytea", 17u, "BLOB", Q_D_BLOB, Q_PUSH_NULL, Q_T_BLOB}};

/* A whole number that the server wrote; `out` stays as it is for any other text. */
static cf_bool pg_int(const char* text, cf_i64* out) {
    cf_value v;

    if (!cf_value_from_text(CF_TYPE_INT, text, strlen(text), &v)) {
        return CF_FALSE;
    }
    *out = v.u.i;
    return CF_TRUE;
}

static const pg_type* type_of(const char* name) {
    size_t i;

    for (i = 0; i < sizeof pg_types / sizeof pg_types[0]; ++i) {
        if (strcmp(name, pg_types[i].name) == 0) {
            return &pg_types[i];
        }
    }
    return NULL;
}

/* ------------------------------------------------------------------ *
 * The profile
 * ------------------------------------------------------------------ */

/* What the environment gives `name`, as UTF-8, into `out`; 0 when it gives
   nothing, and `cap` when it does not fit. Windows' getenv gives the process's
   code page, which neither the library's paths nor the server take. */
static size_t env_text(const char* name, char* out, size_t cap) {
#if defined(_WIN32)
    wchar_t wname[256];
    wchar_t wide[PG_PATH];
    DWORD   n;
    int     len;

    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, name, -1, wname, 256) == 0) {
        return 0u;
    }
    n = GetEnvironmentVariableW(wname, wide, PG_PATH);
    if (n == 0u) {
        return 0u;
    }
    if (n >= PG_PATH) {
        return cap;
    }
    len = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, (int)n, out,
                              (int)cap - 1, NULL, NULL);
    if (len <= 0) {
        SecureZeroMemory(wide, sizeof wide);
        return cap;
    }
    SecureZeroMemory(wide, sizeof wide);
    out[len] = '\0';
    return (size_t)len;
#else
    const char* dir = getenv(name);

    return (dir != NULL) ? cf_fmt(out, cap, "%s", dir) : 0u;
#endif
}

/* The profile's file: <dir>/profiles/<profile>.conf, <dir> being
   CONFIGFORGE_CONFIG_DIR, or configforge in the user's configuration
   directory. */
static int profile_path(const char* profile, char* out, size_t cap) {
    const char* tail = "";
    size_t      n    = env_text("CONFIGFORGE_CONFIG_DIR", out, cap);

    if (n == 0u) {
#if defined(_WIN32)
        n    = env_text("APPDATA", out, cap);
        tail = "/configforge";
#else
        n    = env_text("XDG_CONFIG_HOME", out, cap);
        tail = "/configforge";
        if (n == 0u || out[0] != '/') {
            n    = env_text("HOME", out, cap);
            tail = "/.config/configforge";
        }
#endif
    }
    if (n == 0u || n >= cap) {
        return 2;
    }
    return (cf_fmt(out + n, cap - n, "%s/profiles/%s.conf", tail, profile) < (cap - n))
               ? 0
               : 2;
}

static cf_config* profile_read(const q_entry* e, char* err, size_t cap) {
    cf_error    why = CF_ERROR_INIT;
    char        path[PG_PATH];
    cf_builder* b;
    cf_config*  c;

    if (profile_path(e->profile, path, sizeof path) != 0) {
        (void)cf_fmt(err, cap,
                     "postgres:%s: no directory for the profile: set "
                     "CONFIGFORGE_CONFIG_DIR",
                     e->profile);
        return NULL;
    }
    b = cf_build(NULL);
    (void)cf_builder_text(b, "host", "localhost", 0u);
    (void)cf_builder_int(b, "port", 5432, 1, 65535, 0u);
    (void)cf_builder_text(b, "database", NULL, CF_REQUIRED);
    (void)cf_builder_text(b, "user", NULL, CF_REQUIRED);
    (void)cf_builder_text(b, "password_env", NULL, 0u);
    (void)cf_builder_text(b, "sslmode", NULL, 0u);
    (void)cf_builder_text(b, "sslrootcert", NULL, 0u);
    (void)cf_builder_bool(b, "write", CF_FALSE, 0u);
    (void)cf_builder_file(b, path, CF_RANK_USER_FILE, path, "ini", 0u);
    c = cf_builder_create(b, &why);
    if (c == NULL) {
        (void)cf_fmt(err, cap, "postgres:%s: the profile '%s': %s", e->profile, path,
                     why.message);
    }
    return c;
}

/* A server on this machine, reached by a loopback address or a socket. */
static cf_bool local_host(const char* host) {
    return (host[0] == '/' || strcmp(host, "localhost") == 0 ||
            strcmp(host, "127.0.0.1") == 0 || strcmp(host, "::1") == 0)
               ? CF_TRUE
               : CF_FALSE;
}

/* ------------------------------------------------------------------ *
 * The connection, within the deadline
 * ------------------------------------------------------------------ */

static unsigned long left_ms(const q_limits* lim) {
    const unsigned long used = cf_platform_now_ms() - lim->start_ms;

    return (used < lim->timeout_ms) ? lim->timeout_ms - used : 0ul;
}

/* Until the socket can be read, or written: 1, or 0 at the deadline or on
   an error of the wait itself. */
static int wait_for(PGconn* conn, int write, const q_limits* lim) {
    const unsigned long left = left_ms(lim);
    const int           fd   = PQsocket(conn);
    int                 rc;
#if defined(_WIN32)
    fd_set         on;
    fd_set         bad;
    struct timeval t;
#else
    struct pollfd p;
#endif

    if (fd < 0 || left == 0ul) {
        return 0;
    }
#if defined(_WIN32)
    FD_ZERO(&on);
    FD_ZERO(&bad);
    FD_SET((SOCKET)(unsigned)fd, &on);
    FD_SET((SOCKET)(unsigned)fd, &bad);
    t.tv_sec  = (long)(left / 1000ul);
    t.tv_usec = (long)((left % 1000ul) * 1000ul);
    rc        = select(0, write ? NULL : &on, write ? &on : NULL, &bad, &t);
#else
    p.fd      = fd;
    p.events  = write ? POLLOUT : POLLIN;
    p.revents = 0;
    rc        = poll(&p, 1u, (int)left);
#endif
    return (rc > 0) ? 1 : 0;
}

static int late(const pg_state* s, const char* what, char* err, size_t cap) {
    (void)cf_fmt(err, cap, "%s: %s ran past %zu ms, the limit", s->e->locator, what,
                 (size_t)s->b->lim->timeout_ms);
    return 2;
}

/* What the server or libpq said, its first line, unless it holds the
   password. */
static int said(const pg_state* s, const char* what, const char* message, char* err,
                size_t cap) {
    const size_t n = (message != NULL) ? strcspn(message, "\r\n") : 0u;

    if (n == 0u || (s->password != NULL && s->password[0] != '\0' &&
                    strstr(message, s->password) != NULL)) {
        (void)cf_fmt(err, cap, "%s: %s", s->e->locator, what);
    } else {
        (void)cf_fmt(err, cap, "%s: %s: %S", s->e->locator, what, message, n);
    }
    return 2;
}

/* A notice is for whoever looks after the server. */
static void no_notice(void* ctx, const PGresult* r) {
    (void)ctx;
    (void)r;
}

/* The addresses that the host's name has, and the name beside each: libpq then has
   nothing to look up, which it would do past any deadline, and the certificate is
   still held to the name. A socket's directory has none. */
static int addresses(pg_state* s, const char* host, char* err, size_t cap) {
    const size_t n    = strlen(host);
    size_t       used = 0u;
    const char*  p;
    int          rc;

    s->addrs[0] = '\0';
    if (n == 0u || n > PG_HOST || strchr(host, ',') != NULL) {
        (void)cf_fmt(err, cap, "%s: the profile's host is one name or address",
                     s->e->locator);
        return 2;
    }
    if (host[0] != '/' && host[0] != '@') {
        rc = q_resolve(host, left_ms(s->b->lim), s->addrs);
        if (rc == Q_LATE) {
            return late(s, "the look-up of the server's name", err, cap);
        }
        if (rc != Q_FOUND) {
            (void)cf_fmt(err, cap, "%s: the server's name '%s' has no address",
                         s->e->locator, host);
            return 2;
        }
    }
    memcpy(s->hosts, host, n);
    used = n;
    for (p = strchr(s->addrs, ','); p != NULL; p = strchr(p + 1, ',')) {
        s->hosts[used] = ',';
        memcpy(s->hosts + used + 1u, host, n);
        used += n + 1u;
    }
    s->hosts[used] = '\0';
    return 0;
}

static int pg_connect(pg_state* s, const cf_config* c, char* err, size_t cap) {
    static const char* const  key[] = {"host",
                                       "port",
                                       "dbname",
                                       "user",
                                       "password",
                                       "sslmode",
                                       "sslrootcert",
                                       "options",
                                       "client_encoding",
                                       "fallback_application_name",
                                       "hostaddr",
                                       NULL};
    const char*               value[sizeof key / sizeof key[0]];
    const char*               host = cf_get_text(c, "host", "localhost");
    const char*               var  = cf_get_text(c, "password_env", NULL);
    char                      port[16];
    char                      options[PG_OPTIONS];
    PostgresPollingStatusType on = PGRES_POLLING_WRITING;

    if (var != NULL) {
#if defined(_WIN32)
        const size_t n = env_text(var, s->secret, sizeof s->secret);

        if (n >= sizeof s->secret) {
            (void)cf_fmt(err, cap,
                         "%s: what '%s' holds is too long for a password, or not text",
                         s->e->locator, var);
            return 2;
        }
        s->password = (n != 0u) ? s->secret : NULL;
#else
        s->password = getenv(var);
#endif
        if (s->password == NULL) {
            (void)cf_fmt(err, cap,
                         "%s: the profile's password_env names '%s', which is not set",
                         s->e->locator, var);
            return 2;
        }
    }
    if (addresses(s, host, err, cap) != 0) {
        return 2;
    }
    (void)cf_fmt(port, sizeof port, "%I", cf_get_int(c, "port", 5432));
    /* The names of the scan are the catalogue's and the table's own. */
    (void)cf_fmt(options, sizeof options,
                 "-c default_transaction_read_only=%s -c search_path=pg_catalog "
                 "-c statement_timeout=%zu",
                 (s->b->use == Q_CHANGES) ? "off" : "on",
                 (size_t)left_ms(s->b->lim) + 1u);
    value[0] = s->hosts;
    value[1] = port;
    value[2] = cf_get_text(c, "database", "");
    value[3] = cf_get_text(c, "user", "");
    value[4] = s->password;
    /* A server elsewhere is proved to be itself unless the profile says that
       it need not be. */
    value[5]  = cf_get_text(c, "sslmode", local_host(host) ? "prefer" : "verify-full");
    value[6]  = cf_get_text(c, "sslrootcert", NULL);
    value[7]  = options;
    value[8]  = "UTF8";
    value[9]  = "configforge-query";
    value[10] = (s->addrs[0] != '\0') ? s->addrs : NULL;
    value[11] = NULL;
    s->conn   = PQconnectStartParams(key, value, 0);
    if (s->conn == NULL) {
        return said(s, "cannot connect", NULL, err, cap);
    }
    (void)PQsetNoticeReceiver(s->conn, no_notice, NULL);
    while (PQstatus(s->conn) != CONNECTION_BAD && on != PGRES_POLLING_OK &&
           on != PGRES_POLLING_FAILED) {
        if (!wait_for(s->conn, on == PGRES_POLLING_WRITING, s->b->lim)) {
            return late(s, "the connection", err, cap);
        }
        on = PQconnectPoll(s->conn);
    }
    if (PQstatus(s->conn) != CONNECTION_OK || PQsetnonblocking(s->conn, 1) != 0) {
        return said(s, "cannot connect", PQerrorMessage(s->conn), err, cap);
    }
    return 0;
}

/* The next result of what was sent, or NULL in *out at its end. */
static int pg_result(pg_state* s, PGresult** out, char* err, size_t cap) {
    ExecStatusType st;
    int            unsent = PQflush(s->conn);

    *out = NULL;
    while (unsent > 0 || PQisBusy(s->conn)) {
        if (!wait_for(s->conn, unsent > 0, s->b->lim)) {
            return late(s, "the scan", err, cap);
        }
        if (!PQconsumeInput(s->conn)) {
            return said(s, "the connection was lost", PQerrorMessage(s->conn), err,
                        cap);
        }
        unsent = PQflush(s->conn);
    }
    *out = PQgetResult(s->conn);
    if (*out == NULL) {
        return 0;
    }
    st = PQresultStatus(*out);
    if (st != PGRES_TUPLES_OK && st != PGRES_SINGLE_TUPLE && st != PGRES_COMMAND_OK) {
        const char* code = PQresultErrorField(*out, PG_DIAG_SQLSTATE);
        int         rc;

        if (code != NULL && strcmp(code, "57014") == 0) { /* query_canceled */
            rc = late(s, "the scan", err, cap);
        } else {
            rc = said(s, "refused by the server",
                      PQresultErrorField(*out, PG_DIAG_MESSAGE_PRIMARY), err, cap);
        }
        PQclear(*out);
        *out = NULL;
        return rc;
    }
    return 0;
}

/* ------------------------------------------------------------------ *
 * The relation
 * ------------------------------------------------------------------ */

/* The table's columns: the name, the name as SQL writes it, the type, and
   whether its text is ordered by its bytes; the table's own name as SQL; and
   whether the server holds to reading. A database made before PostgreSQL 15
   has no datlocprovider, which the row as JSON says without an error. */
static const char pg_select[] =
    "SELECT a.attname, quote_ident(a.attname), t.typname, "
    "current_setting('server_encoding') = 'UTF8' AND "
    "(co.collname IN ('C', 'POSIX') AND co.collnamespace = 11 OR "
    "co.collname = 'default' AND co.collnamespace = 11 AND "
    "d.datcollate IN ('C', 'POSIX') AND "
    "coalesce(to_jsonb(d) ->> 'datlocprovider', 'c') = 'c'), "
    "quote_ident(n.nspname) || '.' || quote_ident(c.relname), "
    "current_setting('transaction_read_only'), tn.nspname = 'pg_catalog', "
    "a.atttypmod, c.relkind";
/* Whether the server alone computes the column; both are of later servers than the
   oldest that is read. */
static const char pg_made[] = ", coalesce(to_jsonb(a) ->> 'attgenerated', '') <> '' "
                              "OR coalesce(to_jsonb(a) ->> 'attidentity', '') = 'a' ";
static const char pg_from[] =
    "FROM pg_class c "
    "JOIN pg_namespace n ON n.oid = c.relnamespace "
    "JOIN pg_attribute a ON a.attrelid = c.oid "
    "JOIN pg_type t ON t.oid = a.atttypid "
    "JOIN pg_namespace tn ON tn.oid = t.typnamespace "
    "JOIN pg_database d ON d.datname = current_database() "
    "LEFT JOIN pg_collation co ON co.oid = a.attcollation "
    "WHERE n.nspname::text = $1 AND c.relname::text = $2 AND a.attnum > 0 "
    "AND NOT a.attisdropped AND c.relkind IN ('r', 'v', 'm', 'p', 'f') "
    "ORDER BY a.attnum";

static const pg_type* column_type(const pg_state* s, size_t i) {
    const int row = (int)i;

    return (PQgetvalue(s->desc, row, 6)[0] == 't')
               ? type_of(PQgetvalue(s->desc, row, 2))
               : NULL;
}

/* The bytes of a number of the type. */
static size_t width_of(const pg_type* t) {
    switch (t->oid) {
    case 16u: /* bool */
        return 1u;
    case 21u: /* int2 */
        return 2u;
    case 23u:  /* int4 */
    case 700u: /* float4 */
        return 4u;
    default:
        break;
    }
    return 8u;
}

/* What an UPDATE may give the column. */
static void pg_takes(const pg_state* s, size_t i, const pg_type* t, q_column* c) {
    cf_i64 mod = 0;

    c->takes = (t != NULL) ? t->takes : Q_T_NONE;
    if (PQgetvalue(s->desc, (int)i, 9)[0] == 't') {
        c->takes = Q_T_MADE;
    }
    if (c->takes == Q_T_INT || c->takes == Q_T_REAL) {
        c->width = (unsigned)width_of(t);
    } else if (c->takes == Q_T_TEXT) {
        const char* text = PQgetvalue(s->desc, (int)i, 7);

        /* The length of varchar(n) and char(n), and four for its own header. */
        if (pg_int(text, &mod) && mod > 4) {
            c->width = (unsigned)(mod - 4);
        }
        c->padded = (t->oid == 1042u) ? CF_TRUE : CF_FALSE;
    } else {
        /* nothing more to know */
    }
}

static int describe(pg_state* s, char* err, size_t cap) {
    const char* value[2];
    char        sql[sizeof pg_select + sizeof pg_made + sizeof pg_from];
    PGresult*   more = NULL;
    size_t      i;
    int         rc;

    (void)cf_fmt(sql, sizeof sql, "%s%s%s", pg_select, pg_made, pg_from);
    value[0] = s->e->space;
    value[1] = s->e->table;
    if (!PQsendQueryParams(s->conn, sql, 2, NULL, value, NULL, NULL, 0)) {
        return said(s, "cannot ask for the table", PQerrorMessage(s->conn), err, cap);
    }
    rc = pg_result(s, &s->desc, err, cap);
    if (rc == 0) {
        rc = pg_result(s, &more, err, cap);
        PQclear(more);
    }
    if (rc != 0) {
        return rc;
    }
    s->count = (size_t)PQntuples(s->desc);
    if (s->count == 0u) {
        (void)cf_fmt(err, cap, "%s: no such table", s->e->locator);
        return 2;
    }
    if (s->b->use != Q_CHANGES && strcmp(PQgetvalue(s->desc, 0, 5), "on") != 0) {
        (void)cf_fmt(err, cap, "%s: the server does not hold the connection to reading",
                     s->e->locator);
        return 2;
    }
    s->column = (q_column*)calloc(s->count, sizeof *s->column);
    s->row    = (q_datum*)calloc(s->count, sizeof *s->row);
    s->from   = (int*)calloc(s->count, sizeof *s->from);
    if (s->column == NULL || s->row == NULL || s->from == NULL) {
        (void)cf_fmt(err, cap, "no room for '%s'", s->e->locator);
        return 2;
    }
    for (i = 0; i < s->count; ++i) {
        const pg_type* t = column_type(s, i);
        q_column*      c = &s->column[i];

        c->name = PQgetvalue(s->desc, (int)i, 0);
        c->type = (t != NULL) ? t->staged : "";
        c->push = (t != NULL) ? t->push : Q_PUSH_NONE;
        pg_takes(s, i, t, c);
        if (c->push == Q_PUSH_TEXT && PQgetvalue(s->desc, (int)i, 3)[0] != 't') {
            c->push   = Q_PUSH_NULL;
            c->reason = "the column's collation is not C";
        } else if (c->push == Q_PUSH_NULL) {
            c->reason = "the server compares the column's type in its own way";
        }
    }
    return 0;
}

/* `sql` run with `n` texts for its parameters: its rows in *out. */
static int pg_ask(pg_state* s, const char* sql, const char* const* value, int n,
                  PGresult** out, char* err, size_t cap) {
    PGresult* more = NULL;
    int       rc;

    if (!PQsendQueryParams(s->conn, sql, n, NULL, value, NULL, NULL, 0)) {
        return said(s, "cannot ask the server", PQerrorMessage(s->conn), err, cap);
    }
    rc = pg_result(s, out, err, cap);
    if (rc == 0) {
        rc = pg_result(s, &more, err, cap);
        PQclear(more);
    }
    return rc;
}

/* What an UPDATE has to know of its table: that it is one, the columns that name a row
   of it, and what runs with a change. */
static int pg_changed(pg_state* s, q_relation_desc* d, char* err, size_t cap) {
    static const char sql[] =
        "SELECT a.attname, (SELECT count(*) FROM pg_trigger t WHERE t.tgrelid = c.oid "
        "AND NOT t.tgisinternal) FROM pg_class c "
        "JOIN pg_namespace n ON n.oid = c.relnamespace "
        "JOIN pg_constraint k ON k.conrelid = c.oid AND k.contype = 'p' "
        "CROSS JOIN LATERAL unnest(k.conkey) WITH ORDINALITY o(att, ord) "
        "JOIN pg_attribute a ON a.attrelid = c.oid AND a.attnum = o.att "
        "WHERE n.nspname::text = $1 AND c.relname::text = $2 ORDER BY o.ord";
    const char  kind = PQgetvalue(s->desc, 0, 8)[0];
    const char* value[2];
    PGresult*   keys = NULL;
    size_t      i, n;
    int         k;
    int         rc;

    if (kind != 'r' && kind != 'p') {
        (void)cf_fmt(err, cap, "%s: UPDATE changes a table, and no view",
                     s->e->locator);
        return 2;
    }
    value[0] = s->e->space;
    value[1] = s->e->table;
    rc       = pg_ask(s, sql, value, 2, &keys, err, cap);
    if (rc != 0) {
        return rc;
    }
    n = (size_t)PQntuples(keys);
    if (n == 0u) {
        (void)cf_fmt(err, cap,
                     "%s: a table without a primary key: nothing names one row of it",
                     s->e->locator);
        rc = 2;
    } else {
        cf_i64      triggers = 0;
        const char* text     = PQgetvalue(keys, 0, 1);

        (void)pg_int(text, &triggers);
        d->triggers = (unsigned long)triggers;
        s->key      = (size_t*)calloc(n, sizeof *s->key);
        if (s->key == NULL) {
            (void)cf_fmt(err, cap, "no room for '%s'", s->e->locator);
            rc = 2;
        }
    }
    for (k = 0; rc == 0 && k < (int)n; ++k) {
        for (i = 0; i < s->count; ++i) {
            if (strcmp(PQgetvalue(keys, k, 0), s->column[i].name) == 0) {
                s->key[s->nkey++] = i;
                break;
            }
        }
    }
    PQclear(keys);
    d->key  = s->key;
    d->nkey = s->nkey;
    return rc;
}

/* The transaction of an UPDATE that is written: what it reads stays as it was read, or
   its change is refused by the server. */
static int pg_begin(pg_state* s, char* err, size_t cap) {
    PGresult* done = NULL;
    const int rc   = pg_ask(s, "BEGIN ISOLATION LEVEL REPEATABLE READ READ WRITE", NULL,
                            0, &done, err, cap);

    PQclear(done);
    return rc;
}

static int pg_open(void** state, const q_entry* e, q_budget* b, q_relation_desc* d,
                   char* err, size_t cap) {
    pg_state*  s = (pg_state*)calloc(1u, sizeof *s);
    cf_config* c;
    int        rc;

    *state = s;
    if (s == NULL) {
        (void)cf_fmt(err, cap, "no room for '%s'", e->locator);
        return 2;
    }
    s->e = e;
    s->b = b;
    c    = profile_read(e, err, cap);
    if (c == NULL) {
        return 2;
    }
    if (b->use == Q_CHANGES && !cf_get_bool(c, "write", CF_FALSE)) {
        (void)cf_fmt(err, cap,
                     "%s: the profile does not say `write = true`, so nothing is "
                     "written through it",
                     e->locator);
        cf_config_free(c);
        return 2;
    }
    rc = pg_connect(s, c, err, cap);
    cf_config_free(c);
    if (rc == 0 && b->use == Q_CHANGES) {
        rc = pg_begin(s, err, cap);
    }
    if (rc == 0) {
        rc = describe(s, err, cap);
    }
    d->identity = e->locator;
    d->column   = s->column;
    d->count    = s->count;
    if (rc == 0 && b->use != Q_READS) {
        rc = pg_changed(s, d, err, cap);
    }
    return rc;
}

/* ------------------------------------------------------------------ *
 * The scan
 * ------------------------------------------------------------------ */

static void scan_sql(cf_sink* out, pg_state* s, const q_scan* want) {
    size_t i, k;
    int    n = 0;

    cf_sink_puts(out, "SELECT ");
    for (i = 0; i < s->count; ++i) {
        const pg_type* t    = column_type(s, i);
        const int      read = want->want == NULL || want->want[i];

        s->from[i] = -1;
        if (t == NULL || (want->project && !read)) {
            continue;
        }
        cf_sink_puts(out, (n == 0) ? "" : ", ");
        cf_sink_puts(out, PQgetvalue(s->desc, (int)i, 1));
        /* Sent and not read: its values are nobody's to refuse. */
        if (read) {
            s->from[i] = n;
        }
        ++n;
    }
    /* count(*) reads no column. */
    cf_sink_puts(out, (n == 0) ? "NULL FROM " : " FROM ");
    cf_sink_puts(out, s->only ? "ONLY " : "");
    cf_sink_puts(out, PQgetvalue(s->desc, 0, 4));
    n = 0;
    for (k = 0; k < want->filters; ++k) {
        const q_filter* f = &want->filter[k];

        cf_sink_puts(out, (k == 0) ? " WHERE " : " AND ");
        cf_sink_puts(out, PQgetvalue(s->desc, (int)f->column, 1));
        cf_sink_putc(out, ' ');
        cf_sink_puts(out, f->op);
        if (f->value != NULL) {
            cf_sink_fmt(out, " $%d", ++n);
        }
    }
}

static void explain(const pg_state* s, const char* const* value, int n) {
    int i;

    fprintf(stderr, "query: %s: %s", s->e->locator, s->sql);
    for (i = 0; i < n; ++i) {
        fprintf(stderr, "%s$%d = %s", (i == 0) ? " [" : ", ", i + 1, value[i]);
    }
    fputs((n == 0) ? "\n" : "]\n", stderr);
}

/* The types of the literals sent, by the oids that never change. */
static Oid oid_of(q_push push) {
    Oid oid = 25u; /* text */

    if (push == Q_PUSH_INT) {
        oid = 20u; /* int8 */
    } else if (push == Q_PUSH_BOOL) {
        oid = 16u;
    }
    return oid;
}

static int pg_scan(void* state, const q_scan* want, char* err, size_t cap) {
    pg_state*    s = (pg_state*)state;
    const char** value;
    Oid*         type;
    cf_sink      sql;
    size_t       i;
    int          n    = 0;
    int          sent = 0;

    for (i = 0; i < s->count; ++i) {
        if ((want->want == NULL || want->want[i]) && column_type(s, i) == NULL) {
            (void)cf_fmt(err, cap,
                         "%s: the column '%s' is of the type %s, which has no value "
                         "here that keeps all of it",
                         s->e->locator, s->column[i].name,
                         PQgetvalue(s->desc, (int)i, 2));
            return 2;
        }
    }
    value = (const char**)calloc(want->filters + 1u, sizeof *value);
    type  = (Oid*)calloc(want->filters + 1u, sizeof *type);
    cf_sink_init(&sql, NULL, 0);
    scan_sql(&sql, s, want);
    s->sql = (char*)malloc(sql.len + 1u);
    if (value == NULL || type == NULL || s->sql == NULL) {
        (void)cf_fmt(err, cap, "no room for the scan of '%s'", s->e->locator);
        free((void*)value);
        free(type);
        return 2;
    }
    cf_sink_init(&sql, s->sql, sql.len + 1u);
    scan_sql(&sql, s, want);
    cf_sink_terminate(&sql);
    for (i = 0; i < want->filters; ++i) {
        if (want->filter[i].value != NULL) {
            value[n] = want->filter[i].value;
            type[n]  = oid_of(s->column[want->filter[i].column].push);
            ++n;
        }
    }
    if (want->explain) {
        explain(s, value, n);
    }
    /* A row at a time, so that a limit ends the scan and not the memory. */
    sent = PQsendQueryParams(s->conn, s->sql, n, type, value, NULL, NULL, 1) &&
           PQsetSingleRowMode(s->conn);
    free((void*)value);
    free(type);
    return sent ? 0
                : said(s, "cannot start the scan", PQerrorMessage(s->conn), err, cap);
}

/* `n` bytes, 1 to 8, the first the most significant, as an integer in two's
   complement. */
static cf_i64 big_endian(const char* p, size_t n) {
    cf_u64 v = (((unsigned char)p[0] & 0x80u) != 0u) ? ~(cf_u64)0 : 0u;
    cf_i64 out;
    size_t i;

    for (i = 0; i < n; ++i) {
        v = (v << 8) | (cf_u64)(unsigned char)p[i];
    }
    memcpy(&out, &v, sizeof out);
    return out;
}

#if CF_WITH_REAL
/* Whether the bits of a double are a NaN's: more than infinity's. */
static int is_nan(cf_i64 bits) {
    cf_u64 v;

    memcpy(&v, &bits, sizeof v);
    return (v << 1) > ((cf_u64)0x7ffu << 53);
}
#endif

/* One value of the row in the binary form of its type: 0, or 2 when it is
   not in that form or is no value here. */
static int pg_datum(const pg_state* s, int at, const pg_type* t, q_datum* d) {
    if (t == NULL) {
        return 2;
    }
    d->p    = PQgetvalue(s->rows, 0, at);
    d->n    = (size_t)PQgetlength(s->rows, 0, at);
    d->kind = t->kind;
    switch (t->kind) {
    case Q_D_INT:
        if (d->n != width_of(t)) {
            return 2;
        }
        d->i = big_endian(d->p, d->n);
        break;
    case Q_D_REAL:
#if CF_WITH_REAL
    {
        cf_i64 bits;

        if (d->n != width_of(t)) {
            return 2;
        }
        bits = big_endian(d->p, d->n);
        if (d->n == 4u) {
            const cf_u32 half = (cf_u32)((cf_u64)bits & 0xffffffffu);
            float        f;

            memcpy(&f, &half, sizeof f);
            d->r = (double)f;
            memcpy(&bits, &d->r, sizeof bits);
        } else {
            memcpy(&d->r, &bits, sizeof d->r);
        }
        if (is_nan(bits)) {
            return 2; /* SQLite has none: it would be NULL */
        }
    }
#endif
    break;
    case Q_D_TEXT:
    case Q_D_BLOB:
    case Q_D_NULL:
    default:
        break;
    }
    return 0;
}

/* Whether the columns read still have the types that the table was described
   with: nothing held it between the two questions. */
static int same_types(const pg_state* s, char* err, size_t cap) {
    size_t i;

    for (i = 0; i < s->count; ++i) {
        const pg_type* t = column_type(s, i);

        if (s->from[i] >= 0 && t != NULL && PQftype(s->rows, s->from[i]) != t->oid) {
            (void)cf_fmt(err, cap,
                         "%s: the type of the column '%s' changed while it was read",
                         s->e->locator, s->column[i].name);
            return 2;
        }
    }
    return 0;
}

/* The bytes of the row's values, the unread ones too, into the source's. */
static int count_input(pg_state* s, char* err, size_t cap) {
    const int fields = PQnfields(s->rows);
    int       at;

    for (at = 0; at < fields; ++at) {
        const size_t n = (size_t)PQgetlength(s->rows, 0, at);

        if (n > s->b->lim->table_bytes - s->input) {
            (void)cf_fmt(err, cap, "%s: more than %zu bytes, the limit of a source",
                         s->e->locator, s->b->lim->table_bytes);
            return 2;
        }
        s->input += n;
    }
    return 0;
}

static int pg_next(void* state, q_batch* out, char* err, size_t cap) {
    pg_state* s = (pg_state*)state;
    size_t    i;
    int       rc;

    PQclear(s->rows);
    out->at   = s->row;
    out->rows = 0u;
    rc        = pg_result(s, &s->rows, err, cap);
    if (rc == 0 && s->rows != NULL && s->given == 0u) {
        rc = same_types(s, err, cap);
    }
    /* The last result of a scan has no row, only its end. */
    if (rc != 0 || s->rows == NULL || PQntuples(s->rows) == 0) {
        return rc;
    }
    if (++s->given > s->b->lim->source_rows) {
        (void)cf_fmt(err, cap, "%s: more than %d rows, the limit of a source",
                     s->e->locator, (int)s->b->lim->source_rows);
        return 2;
    }
    if (count_input(s, err, cap) != 0) {
        return 2;
    }
    memset(s->row, 0, s->count * sizeof *s->row);
    for (i = 0; i < s->count; ++i) {
        const int at = s->from[i];
        q_datum*  d  = &s->row[i];

        if (at >= 0 && !PQgetisnull(s->rows, 0, at) &&
            pg_datum(s, at, column_type(s, i), d) != 0) {
            (void)cf_fmt(err, cap,
                         "%s: the column '%s' has a value the tool cannot hold",
                         s->e->locator, s->column[i].name);
            return 2;
        }
        d->cost = d->n + 8u;
    }
    out->rows = 1u;
    return 0;
}

static void pg_close(void* state) {
    pg_state* s = (pg_state*)state;

    if (s != NULL) {
        PQclear(s->rows);
        PQclear(s->desc);
        PQfinish(s->conn);
        free(s->key);
        free(s->column);
        free(s->row);
        free(s->from);
        free(s->sql);
#if defined(_WIN32)
        SecureZeroMemory(s->secret, sizeof s->secret);
#endif
        free(s);
    }
}

/* ------------------------------------------------------------------ *
 * The changes of an UPDATE
 * ------------------------------------------------------------------ */

static void pg_change_sql(cf_sink* out, const pg_state* s, const q_changes* c) {
    size_t i;

    cf_sink_puts(out, "UPDATE ");
    cf_sink_puts(out, PQgetvalue(s->desc, 0, 4));
    for (i = 0; i < c->cols; ++i) {
        cf_sink_puts(out, (i == 0u) ? " SET " : ", ");
        cf_sink_puts(out, PQgetvalue(s->desc, (int)c->col[i], 1));
        cf_sink_fmt(out, " = $%zu", i + 1u);
    }
    for (i = 0; i < s->nkey; ++i) {
        cf_sink_puts(out, (i == 0u) ? " WHERE " : " AND ");
        cf_sink_puts(out, PQgetvalue(s->desc, (int)s->key[i], 1));
        cf_sink_fmt(out, " = $%zu", c->cols + i + 1u);
    }
}

/* The values of a statement in the binary forms of their types. */
typedef struct pg_values {
    const char** at;
    int*         length;
    int*         binary;
    Oid*         type;
    char (*number)[8];
} pg_values;

static void pg_value(pg_values* v, size_t i, const pg_type* t, const q_datum* d) {
    cf_u64 bits = 0u;
    size_t n, k;

    v->type[i]   = t->oid;
    v->binary[i] = 1;
    v->at[i]     = NULL;
    v->length[i] = 0;
    if (d->kind == Q_D_NULL) {
        return;
    }
    if (d->kind == Q_D_TEXT || d->kind == Q_D_BLOB) {
        v->at[i]     = (d->p != NULL) ? d->p : "";
        v->length[i] = (int)d->n;
        return;
    }
    n = width_of(t);
    if (d->kind == Q_D_INT) {
        memcpy(&bits, &d->i, sizeof bits);
    } else if (n == 4u) {
        const float f = (float)d->r;
        cf_u32      half;

        memcpy(&half, &f, sizeof half);
        bits = half;
    } else {
        memcpy(&bits, &d->r, sizeof bits);
    }
    for (k = 0; k < n; ++k) {
        v->number[i][n - 1u - k] = (char)(unsigned char)((bits >> (8u * k)) & 0xffu);
    }
    v->at[i]     = v->number[i];
    v->length[i] = (int)n;
}

/* The one result of what was sent, and how many rows it is of. */
static int pg_done(pg_state* s, long* rows, char* err, size_t cap) {
    PGresult* r    = NULL;
    PGresult* more = NULL;
    int       rc   = pg_result(s, &r, err, cap);

    if (rc == 0) {
        cf_i64      n    = 0;
        const char* text = (r != NULL) ? PQcmdTuples(r) : "";

        (void)pg_int(text, &n);
        *rows = (long)n;
        rc    = pg_result(s, &more, err, cap);
        PQclear(more);
    }
    PQclear(r);
    return rc;
}

/* The type of a column that was read, which has one: the scan refuses any other. */
static const pg_type* sent_type(const pg_state* s, size_t i) {
    const pg_type* t = column_type(s, i);

    return (t != NULL) ? t : &pg_types[0];
}

/* Each row by its key; the server undoes them all when the connection ends without a
   COMMIT. */
static int pg_change_rows(pg_state* s, q_changes* c, pg_values* v, const char* sql,
                          char* err, size_t cap) {
    const size_t all = c->cols + s->nkey;
    long         n   = 0;
    size_t       i, k;
    int          rc = 0;

    for (i = 0; i < c->cols; ++i) {
        v->type[i] = sent_type(s, c->col[i])->oid;
    }
    for (i = 0; i < s->nkey; ++i) {
        v->type[c->cols + i] = sent_type(s, s->key[i])->oid;
    }
    if (!PQsendPrepare(s->conn, "", sql, (int)all, v->type)) {
        return said(s, "cannot send the change", PQerrorMessage(s->conn), err, cap);
    }
    rc = pg_done(s, &n, err, cap);
    for (k = 0; k < c->rows && rc == 0; ++k) {
        c->at = k;
        for (i = 0; i < c->cols; ++i) {
            pg_value(v, i, sent_type(s, c->col[i]), &c->to[k * c->cols + i]);
        }
        for (i = 0; i < s->nkey; ++i) {
            pg_value(v, c->cols + i, sent_type(s, s->key[i]), &c->key[k * s->nkey + i]);
        }
        if (!PQsendQueryPrepared(s->conn, "", (int)all, v->at, v->length, v->binary,
                                 0)) {
            return said(s, "cannot send the change", PQerrorMessage(s->conn), err, cap);
        }
        rc = pg_done(s, &n, err, cap);
        if (rc == 0 && n != 1) {
            (void)cf_fmt(err, cap, "%s: the server changed %I rows by its key, not one",
                         s->e->locator, (cf_i64)n);
            rc = 2;
        }
    }
    return rc;
}

static int pg_change(void* state, q_changes* c, char* err, size_t cap) {
    pg_state* const s   = (pg_state*)state;
    const size_t    all = c->cols + s->nkey;
    PGresult*       end = NULL;
    pg_values       v;
    cf_sink         sql;
    char*           text;
    int             rc;

    /* What is left of the scan. */
    do {
        PQclear(end);
        rc = pg_result(s, &end, err, cap);
    } while (rc == 0 && end != NULL);
    cf_sink_init(&sql, NULL, 0);
    pg_change_sql(&sql, s, c);
    text     = (char*)malloc(sql.len + 1u);
    v.at     = (const char**)calloc(all, sizeof *v.at);
    v.length = (int*)calloc(all, sizeof *v.length);
    v.binary = (int*)calloc(all, sizeof *v.binary);
    v.type   = (Oid*)calloc(all, sizeof *v.type);
    v.number = (char (*)[8])calloc(all, sizeof *v.number);
    if (text == NULL || v.at == NULL || v.length == NULL || v.binary == NULL ||
        v.type == NULL || v.number == NULL) {
        (void)cf_fmt(err, cap, "no room for the changes");
        rc = 2;
    } else if (rc == 0) {
        cf_sink_init(&sql, text, sql.len + 1u);
        pg_change_sql(&sql, s, c);
        cf_sink_terminate(&sql);
        rc = pg_change_rows(s, c, &v, text, err, cap);
    } else {
        /* the scan did not end */
    }
    free(text);
    free((void*)v.at);
    free(v.length);
    free(v.binary);
    free(v.type);
    free(v.number);
    if (rc == 0) {
        c->at = c->rows;
        rc    = pg_ask(s, "COMMIT", NULL, 0, &end, err, cap);
        PQclear(end);
        if (rc != 0 && PQtransactionStatus(s->conn) != PQTRANS_IDLE) {
            char why[256];

            /* The answer to a COMMIT is what was lost. */
            (void)cf_fmt(why, sizeof why, "%s", err);
            (void)cf_fmt(err, cap, "%s; whether the changes were kept is not known",
                         why);
        }
    }
    return rc;
}

const q_provider q_provider_postgres = {CF_TRUE,  pg_open, pg_scan,  pg_next,
                                        pg_close, NULL,    pg_change};

/* ------------------------------------------------------------------ *
 * A schema whole, for --document (Q-4, D-317)
 * ------------------------------------------------------------------ */

/* A partitioned table has no rows of its own, and its parts are left to it; any other
   is asked for its own alone, since what inherits from it is there itself. */
static const char pg_tables[] =
    "SELECT c.relname, (c.relkind <> 'p')::int FROM pg_class c JOIN pg_namespace n ON "
    "n.oid = c.relnamespace "
    "WHERE n.nspname::text = $1 AND c.relkind IN ('r', 'p', 'f') AND NOT "
    "c.relispartition ORDER BY c.oid";
/* A primary or a foreign key's columns: its table, the column, how many there are, and
   what they name, which is empty for a primary key and in another schema. */
static const char pg_keys[] =
    "SELECT con.contype, c.relname, a.attname, cardinality(con.conkey), "
    "coalesce(fc.relname::text, ''), coalesce(fa.attname::text, '') ";
static const char pg_keys_from[] =
    "FROM pg_constraint con JOIN pg_class c ON c.oid = con.conrelid "
    "JOIN pg_namespace n ON n.oid = c.relnamespace "
    "CROSS JOIN LATERAL unnest(con.conkey) WITH ORDINALITY k(att, ord) "
    "JOIN pg_attribute a ON a.attrelid = con.conrelid AND a.attnum = k.att "
    "LEFT JOIN pg_class fc ON fc.oid = con.confrelid AND "
    "fc.relnamespace = c.relnamespace "
    "LEFT JOIN pg_attribute fa ON fa.attrelid = fc.oid AND "
    "fa.attnum = con.confkey[k.ord] ";
static const char pg_keys_of[] =
    "WHERE n.nspname::text = $1 AND con.contype IN ('p', 'f') ORDER BY con.oid, k.ord";

static const char pg_left_out[] =
    "SELECT (SELECT count(*) FROM pg_class c JOIN pg_namespace n "
    "ON n.oid = c.relnamespace WHERE n.nspname::text = $1 AND "
    "c.relkind IN ('v', 'm')), (SELECT count(*) FROM pg_trigger t JOIN pg_class c "
    "ON c.oid = t.tgrelid JOIN pg_namespace n ON n.oid = c.relnamespace "
    "WHERE n.nspname::text = $1 AND NOT t.tgisinternal)";

/* What a table had of the state, before the next. */
static void pg_forget(pg_state* s) {
    PQclear(s->rows);
    PQclear(s->desc);
    free(s->column);
    free(s->row);
    free(s->from);
    free(s->sql);
    s->rows   = NULL;
    s->desc   = NULL;
    s->column = NULL;
    s->row    = NULL;
    s->from   = NULL;
    s->sql    = NULL;
    s->given  = 0;
}

/* The table `r` in the coordinator under a name of its own, and its columns too: two
   names that differ in case alone are two here and one there. */
static int pg_table(w_db* w, pg_state* s, q_entry* e, size_t at, w_rel* r, q_budget* b,
                    char* err, size_t cap) {
    q_staged  staged;
    q_scan    all;
    q_column* own;
    char      name[32];
    size_t    i;
    int       rc;

    (void)cf_fmt(name, sizeof name, "t%zu", at);
    e->name  = name;
    e->table = w_kept(w->ar, r->name, strlen(r->name));
    r->sql   = w_quoted(w->ar, name);
    r->order = "rowid";
    r->key   = W_NONE;
    rc       = (e->table != NULL && r->sql != NULL) ? describe(s, err, cap)
                                                    : w_no_room(err, cap);
    if (rc != 0) {
        return rc;
    }
    r->ncols = s->count;
    r->col   = (w_col*)cf_arena_calloc(w->ar, (s->count + 1u) * sizeof *r->col);
    own      = (q_column*)cf_arena_calloc(w->ar, (s->count + 1u) * sizeof *own);
    if (r->col == NULL || own == NULL) {
        return w_no_room(err, cap);
    }
    for (i = 0; i < s->count; ++i) {
        (void)cf_fmt(name, sizeof name, "c%zu", i);
        own[i]      = s->column[i];
        own[i].name = w_kept(w->ar, name, strlen(name));
        if (strcmp(own[i].type, "REAL") == 0) {
            own[i].type = ""; /* one of REAL keeps -0.0 as 0 */
        }
        r->col[i].name    = w_kept(w->ar, s->column[i].name, strlen(s->column[i].name));
        r->col[i].sql     = w_quoted(w->ar, name);
        r->col[i].boolean = (s->column[i].push == Q_PUSH_BOOL) ? CF_TRUE : CF_FALSE;
        if (own[i].name == NULL || r->col[i].name == NULL || r->col[i].sql == NULL) {
            return w_no_room(err, cap);
        }
    }
    (void)cf_fmt(name, sizeof name, "t%zu", at);
    memset(&staged, 0, sizeof staged);
    memset(&all, 0, sizeof all);
    staged.p          = &q_provider_postgres;
    staged.state      = s;
    staged.e          = e;
    staged.d.identity = e->locator;
    staged.d.column   = own;
    staged.d.count    = s->count;
    rc                = q_make(w->db, e, &staged.d, err, cap);
    if (rc == 0) {
        rc = q_fill(w->db, &staged, &all, b, err, cap);
    }
    if (rc == 0) { /* the scan's end */
        PGresult* more = NULL;

        rc = pg_result(s, &more, err, cap);
        PQclear(more);
    }
    return rc;
}

static size_t pg_col(const w_rel* r, const char* name) {
    size_t i;

    for (i = 0; i < r->ncols; ++i) {
        if (strcmp(r->col[i].name, name) == 0) {
            return i;
        }
    }
    return W_NONE;
}

/* The keys, a row for each of their columns, of the tables that were read. */
static int pg_keyed(w_db* w, const PGresult* keys, char* err, size_t cap) {
    const int n = PQntuples(keys);
    size_t    i;
    int       k;

    for (i = 0; i < w->n; ++i) {
        w_rel* r = &w->rel[i];
        char*  order;
        size_t len = 1u, used = 0;

        for (k = 0; k < (int)r->ncols; ++k) {
            len += strlen(r->col[k].sql) + 1u;
        }
        order   = (char*)cf_arena_calloc(w->ar, len);
        r->link = (w_link*)cf_arena_calloc(w->ar, ((size_t)n + 1u) * sizeof *r->link);
        if (order == NULL || r->link == NULL) {
            return w_no_room(err, cap);
        }
        for (k = 0; k < n; ++k) {
            const size_t col   = pg_col(r, PQgetvalue(keys, k, 2));
            const int    alone = strcmp(PQgetvalue(keys, k, 3), "1") == 0;

            if (strcmp(PQgetvalue(keys, k, 1), r->name) != 0 || col == W_NONE) {
                continue;
            }
            if (PQgetvalue(keys, k, 0)[0] == 'p') {
                r->key = alone ? col : W_NONE;
                used += cf_fmt(order + used, len - used, "%s%s",
                               (used != 0u) ? "," : "", r->col[col].sql);
                r->order = order;
            } else if (alone && PQgetvalue(keys, k, 4)[0] != '\0') {
                w_link* l = &r->link[r->nlinks++];

                l->col   = col;
                l->table = w_kept(w->ar, PQgetvalue(keys, k, 4),
                                  strlen(PQgetvalue(keys, k, 4)));
                l->to    = w_kept(w->ar, PQgetvalue(keys, k, 5),
                                  strlen(PQgetvalue(keys, k, 5)));
                if (l->table == NULL || l->to == NULL) {
                    return w_no_room(err, cap);
                }
            } else {
                /* a key of several columns, or into another schema */
            }
        }
    }
    return 0;
}

/* All in one transaction, so that the tables agree. */
static int pg_schema(w_db* w, pg_state* s, q_entry* e, q_budget* b, char* err,
                     size_t cap) {
    PGresult*   begun = NULL;
    PGresult*   names = NULL;
    PGresult*   keys  = NULL;
    PGresult*   left  = NULL;
    char        sql[sizeof pg_keys + sizeof pg_keys_from + sizeof pg_keys_of];
    const char* space[1];
    size_t      i, n = 0;
    int rc = pg_ask(s, "BEGIN ISOLATION LEVEL REPEATABLE READ READ ONLY", NULL, 0,
                    &begun, err, cap);

    space[0] = e->space;
    PQclear(begun);
    (void)cf_fmt(sql, sizeof sql, "%s%s%s", pg_keys, pg_keys_from, pg_keys_of);
    if (rc == 0) {
        rc = pg_ask(s, pg_tables, space, 1, &names, err, cap);
    }
    if (rc == 0) {
        rc = pg_ask(s, sql, space, 1, &keys, err, cap);
    }
    if (rc == 0) {
        n      = (size_t)PQntuples(names);
        w->rel = (w_rel*)cf_arena_calloc(w->ar, (n + 1u) * sizeof *w->rel);
        rc     = (w->rel != NULL) ? 0 : w_no_room(err, cap);
    }
    if (rc == 0 && n == 0u) {
        (void)cf_fmt(err, cap, "%s: there is no table in it", e->locator);
        rc = 2;
    }
    for (i = 0; i < n && rc == 0; ++i) {
        const char* name = PQgetvalue(names, (int)i, 0);
        w_rel*      r    = &w->rel[w->n++];

        s->only = (PQgetvalue(names, (int)i, 1)[0] == '1') ? 1 : 0;
        r->name = w_kept(w->ar, name, strlen(name));
        rc      = (r->name != NULL) ? pg_table(w, s, e, i, r, b, err, cap)
                                    : w_no_room(err, cap);
        pg_forget(s);
    }
    if (rc == 0) {
        rc = pg_keyed(w, keys, err, cap);
    }
    if (rc == 0) {
        rc = pg_ask(s, pg_left_out, space, 1, &left, err, cap);
    }
    if (rc == 0 && PQntuples(left) == 1) {
        w->views    = (size_t)strtoul(PQgetvalue(left, 0, 0), NULL, 10);
        w->triggers = (size_t)strtoul(PQgetvalue(left, 0, 1), NULL, 10);
    }
    PQclear(left);
    PQclear(names);
    PQclear(keys);
    return rc;
}

int q_pg_whole(w_db* w, const char* where, q_budget* b, char* err, size_t cap) {
    const char* slash = strchr(where, '/');
    pg_state*   s     = (pg_state*)calloc(1u, sizeof *s);
    cf_config*  c     = NULL;
    q_entry     e;
    char*       locator = (char*)cf_arena_alloc(w->ar, strlen(where) + 10u);
    int         rc      = 2;

    memset(&e, 0, sizeof e);
    if (s == NULL || locator == NULL || slash == NULL) {
        free(s);
        return w_no_room(err, cap);
    }
    (void)cf_fmt(locator, strlen(where) + 10u, "postgres:%s", where);
    w->name   = locator;
    e.kind    = Q_E_POSTGRES;
    e.locator = locator;
    e.profile = w_kept(w->ar, where, (size_t)(slash - where));
    e.space   = w_kept(w->ar, slash + 1, strlen(slash + 1));
    s->e      = &e;
    s->b      = b;
    if (e.profile == NULL || e.space == NULL) {
        (void)w_no_room(err, cap);
    } else {
        c = profile_read(&e, err, cap);
    }
    if (c != NULL) {
        rc = pg_connect(s, c, err, cap);
        cf_config_free(c);
        if (rc == 0) {
            rc = pg_schema(w, s, &e, b, err, cap);
        }
    }
    pg_close(s);
    return rc;
}
