/*
 * busy.h - made by `configforge query --emit-c busy` (ConfigForge). Not to be edited.
 *
 *   SELECT name, port FROM s
 *   WHERE (port BETWEEN 80 AND 9007199254740993 AND NOT (name IN ('db', 'nobody') OR load >= 9))
 *      OR port IS NULL
 *      OR 8080.5 < port AND tls <> 0 AND name > 'a'
 *
 * Records under "site."the services"" of a document of yaml. One file of the program defines
 * BUSY_IMPLEMENTATION before it includes this. C89, and no SQL in it.
 */

#ifndef BUSY_H
#define BUSY_H

#include <configforge/cf_serialize.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The columns of a row. */
enum {
    BUSY_0_NAME = 0, /* CF_TYPE_TEXT: u.t, or CF_TYPE_NULL */
    BUSY_1_PORT = 1, /* CF_TYPE_INT: u.i, or CF_TYPE_NULL */
    BUSY_COLUMNS = 2
};

/* One row, in the document's order. A text is there until this returns.
   CF_FALSE stops the reading, which is no error. */
typedef cf_bool (*busy_row)(void* ctx, const cf_value* row);

/* The rows of `doc`. CF_FALSE with `err` set for a document that does not
   read, that has not the records, or where a column is of another type; the
   rows given before that are then not to be used. */
cf_bool busy(const cf_blob* doc, busy_row row, void* ctx, cf_error* err);

#ifdef __cplusplus
}
#endif

#endif /* BUSY_H */

#ifdef BUSY_IMPLEMENTATION

#include <string.h>

static int busy_not(int a) {
    return (a < 0) ? a : !a;
}

static int busy_and(int a, int b) {
    return (a == 0 || b == 0) ? 0 : (a < 0 || b < 0) ? -1 : 1;
}

static int busy_or(int a, int b) {
    return (a > 0 || b > 0) ? 1 : (a < 0 || b < 0) ? -1 : 0;
}

/* By the bytes, the shorter first. */
static int busy_text(const cf_text* a, const char* p, size_t n) {
    const size_t less = (a->n < n) ? a->n : n;
    const int    c    = (less != 0) ? memcmp(a->p, p, less) : 0;

    return (c != 0) ? c : (a->n > n) - (a->n < n);
}

/* An integer beside a real, exactly: a double does not hold every one. */
static int busy_real(cf_i64 i, double r) {
    cf_i64 whole;

    if (r < -9223372036854775808.0) {
        return 1;
    }
    if (r >= 9223372036854775808.0) {
        return -1;
    }
    whole = (cf_i64)r;
    if (i != whole) {
        return (i > whole) - (i < whole);
    }
    return ((double)i > r) - ((double)i < r);
}

/* 1, 0, or -1 where a NULL leaves it open. */
static int busy_where(const cf_value* c) {
    return busy_or(busy_and(busy_and((c[1].type == CF_TYPE_NULL ? -1 : c[1].u.i >= (cf_i64)80), (c[1].type == CF_TYPE_NULL ? -1 : c[1].u.i <= (((cf_i64)0 + 0) * 1000000000 + 9007199) * 1000000000 + 254740993)),
        busy_not(busy_or(busy_or((c[0].type == CF_TYPE_NULL ? -1 : busy_text(&c[0].u.t, "db", 2) == 0),
        (c[0].type == CF_TYPE_NULL ? -1 : busy_text(&c[0].u.t, "nobody", 6) == 0)),
        (c[2].type == CF_TYPE_NULL ? -1 : busy_real((cf_i64)9, c[2].u.r) <= 0)))),
        busy_or((c[1].type == CF_TYPE_NULL),
        busy_and((c[1].type == CF_TYPE_NULL ? -1 : busy_real(c[1].u.i, 8080.5) > 0),
        busy_and((c[3].type == CF_TYPE_NULL ? -1 : c[3].u.i != (cf_i64)0),
        (c[0].type == CF_TYPE_NULL ? -1 : busy_text(&c[0].u.t, "a", 1) > 0)))));
}

#define BUSY_KEPT 4 /* columns: the row's, then the condition's */
#define BUSY_STEPS 2 /* names to the records */

typedef struct busy_state {
    cf_value    c[BUSY_KEPT];
    char*       text[BUSY_KEPT];
    size_t      room[BUSY_KEPT];
    size_t      depth; /* containers that are open */
    size_t      on;    /* and how many of them lead to the records */
    cf_bool     found;
    cf_bool     stopped;
    const char* fault;
    busy_row row;
    void*       ctx;
    cf_arena*   ar;
} busy_state;

/* Whether `name` is the next one on the way. */
static cf_bool busy_step(size_t at, const char* name, size_t n) {
    switch (at) {
    case 0:
        return n == 4 && memcmp(name, "site", 4) == 0;
    case 1:
        return n == 12 && memcmp(name, "the services", 12) == 0;
    default:
        return CF_FALSE;
    }
}

/* The column called `name`, or BUSY_KEPT. */
static size_t busy_column(const char* name, size_t n) {
    if (n == 4 && memcmp(name, "name", 4) == 0) {
        return 0;
    }
    if (n == 4 && memcmp(name, "port", 4) == 0) {
        return 1;
    }
    if (n == 4 && memcmp(name, "load", 4) == 0) {
        return 2;
    }
    if (n == 3 && memcmp(name, "tls", 3) == 0) {
        return 3;
    }
    return BUSY_KEPT;
}

/* What each column has to be. */
static const cf_type busy_types[] = {CF_TYPE_TEXT, CF_TYPE_INT, CF_TYPE_REAL, CF_TYPE_INT};

static cf_bool busy_fault(busy_state* s, const char* what) {
    s->fault = what;
    return CF_FALSE;
}

static cf_bool busy_keep(busy_state* s, size_t i, const cf_value* v,
                      cf_bool textual) {
    cf_value now = *v;

    if (textual && v->type == CF_TYPE_TEXT &&
        !cf_value_infer(v->u.t.p, v->u.t.n, &now)) {
        now = *v;
    }
    if (now.type == CF_TYPE_BOOL) {
        cf_value_int(&now, now.u.b ? 1 : 0);
    }
    if (now.type == CF_TYPE_REAL && now.u.r != now.u.r) {
        cf_value_null(&now);
    }
    if (now.type != CF_TYPE_NULL && now.type != busy_types[i]) {
        return busy_fault(s, "a column is of another type");
    }
    if (now.type == CF_TYPE_TEXT) {
        if (now.u.t.n >= s->room[i]) {
            const size_t room = 2 * now.u.t.n + 32;

            s->text[i] = (char*)cf_arena_alloc(s->ar, room);
            s->room[i] = (s->text[i] != NULL) ? room : 0;
            if (s->text[i] == NULL) {
                return busy_fault(s, "out of memory");
            }
        }
        if (now.u.t.n != 0) {
            memcpy(s->text[i], now.u.t.p, now.u.t.n);
        }
        s->text[i][now.u.t.n] = '\0';
        now.u.t.p             = s->text[i];
    }
    s->c[i] = now;
    return CF_TRUE;
}

/* The document is the first container that opens; `on` counts it too. */
static cf_bool busy_open(busy_state* s, const char* name, size_t n,
                      cf_bool table) {
    const cf_bool in = s->on == BUSY_STEPS + 1 && !s->found;
    size_t        i;

    if (s->depth == 0) {
        s->on = 1;
    } else if (in && s->depth == BUSY_STEPS + 1) {
        if (!table) {
            return busy_fault(s, "a record is no table");
        }
        for (i = 0; i < BUSY_KEPT; ++i) {
            cf_value_null(&s->c[i]);
        }
    } else if (in && s->depth == BUSY_STEPS + 2) {
        if (name != NULL && busy_column(name, n) != BUSY_KEPT) {
            return busy_fault(s, "a column is a table or an array");
        }
    } else if (!in && !s->found && s->on == s->depth && name != NULL &&
               busy_step(s->on - 1, name, n)) {
        ++s->on;
    }
    ++s->depth;
    return CF_TRUE;
}

static cf_bool busy_table(void* ctx, const char* name, size_t n) {
    return busy_open((busy_state*)ctx, name, n, CF_TRUE);
}

static cf_bool busy_array(void* ctx, const char* name, size_t n) {
    return busy_open((busy_state*)ctx, name, n, CF_FALSE);
}

static cf_bool busy_scalar(void* ctx, const char* name, size_t n,
                        const cf_value* v, cf_bool textual, const cf_loc* at) {
    busy_state* s = (busy_state*)ctx;
    size_t i;

    (void)at;
    if (s->found || s->on != BUSY_STEPS + 1) {
        return CF_TRUE;
    }
    if (s->depth == BUSY_STEPS + 1) {
        return busy_fault(s, "a record is no table");
    }
    if (s->depth != BUSY_STEPS + 2 || name == NULL) {
        return CF_TRUE;
    }
    i = busy_column(name, n);
    return i == BUSY_KEPT || busy_keep(s, i, v, textual);
}

static cf_bool busy_end(void* ctx) {
    busy_state* s = (busy_state*)ctx;

    --s->depth;
    if (s->found) {
        return CF_TRUE;
    }
    if (s->on == BUSY_STEPS + 1 && s->depth == BUSY_STEPS + 1) {
        if (busy_where(s->c) == 1 && !s->row(s->ctx, s->c)) {
            s->stopped = CF_TRUE;
            return CF_FALSE;
        }
    } else if (s->depth < s->on) {
        s->found = s->on == BUSY_STEPS + 1;
        s->on    = s->depth;
    } else {
        /* beside the way */
    }
    return CF_TRUE;
}

static char* busy_room(void* ctx, size_t n) {
    return (char*)cf_arena_alloc(((busy_state*)ctx)->ar, n);
}

static void* busy_work(void* ctx, size_t n) {
    return cf_arena_alloc(((busy_state*)ctx)->ar, n);
}

cf_bool busy(const cf_blob* doc, busy_row row, void* ctx, cf_error* err) {
    const cf_codec* codec = cf_codec_by_name("yaml");
    busy_state s;
    cf_doc_sink sink;
    cf_bool ok;

    if (codec == NULL || doc == NULL || row == NULL) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                            "busy: no reader in this build, or no document");
    }
    memset(&s, 0, sizeof s);
    memset(&sink, 0, sizeof sink);
    s.row = row;
    s.ctx = ctx;
    s.ar  = cf_arena_new(NULL, 0);
    if (s.ar == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, NULL, "out of memory");
    }
    sink.size         = sizeof sink;
    sink.begin_table  = busy_table;
    sink.begin_array  = busy_array;
    sink.scalar       = busy_scalar;
    sink.end          = busy_end;
    sink.ctx          = &s;
    sink.reserve_text = busy_room;
    sink.reserve_work = busy_work;
    ok = cf_codec_decode(codec, doc, &sink, err);
    if (s.stopped) {
        cf_error_clear(err);
        ok = CF_TRUE;
    } else if (s.fault != NULL) {
        ok = cf_error_set(err, CF_E_SOURCE, NULL, doc->name, "busy: %s", s.fault);
    } else if (ok && !s.found) {
        ok = cf_error_set(err, CF_E_SOURCE, NULL, doc->name,
                          "busy: the records are not there");
    } else {
        /* the reader's own */
    }
    cf_arena_free(s.ar);
    return ok;
}

#endif /* BUSY_IMPLEMENTATION */
