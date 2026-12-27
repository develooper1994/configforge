/*
 * sql_both.c - the documents and SQL held together both ways (Q-5, D-318).
 * The first byte says which.
 *
 * A document: its script, run and read by `query --document`'s own code, is the
 * document again; by its nodes always, as related tables where those take it.
 * Records made out of the bytes: the same, for documents of that kind.
 * A script: what its tables are as a document is, written in a format, read again, made
 * a script of and run once more, the same document.
 */

#include "sql_out.h"
#include "whole.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size);

static cf_bool same_value(const cv_node* a, const cv_node* b) {
    const cf_value* x = &a->value;
    const cf_value* y = &b->value;

    if ((a->digits != NULL) != (b->digits != NULL) ||
        (a->digits != NULL &&
         (a->ndigits != b->ndigits || memcmp(a->digits, b->digits, a->ndigits) != 0))) {
        return CF_FALSE;
    }
    if (x->type != y->type) {
        return CF_FALSE;
    }
    switch (x->type) {
    case CF_TYPE_BOOL:
        return (x->u.b != CF_FALSE) == (y->u.b != CF_FALSE);
    case CF_TYPE_INT:
        return x->u.i == y->u.i;
#if CF_WITH_REAL
    case CF_TYPE_REAL:
        return memcmp(&x->u.r, &y->u.r, sizeof x->u.r) == 0;
#endif
    case CF_TYPE_TEXT:
        return x->u.t.n == y->u.t.n &&
               (x->u.t.n == 0u || memcmp(x->u.t.p, y->u.t.p, x->u.t.n) == 0);
    case CF_TYPE_NULL:
        break;
    }
    return CF_TRUE;
}

/* The two are one document; the order of a table's members is nothing. */
static cf_bool same(const cv_node* a, const cv_tree* t, const cv_node* b) {
    const cv_node* k;
    const cv_node* m = b->first;

    if (a->kind != b->kind || a->count != b->count) {
        return CF_FALSE;
    }
    if (a->kind == CVN_VALUE) {
        return same_value(a, b);
    }
    for (k = a->first; k != NULL; k = k->next) {
        if (a->kind == CVN_TABLE) {
            m = cv_look(t, b, k->name, k->nlen);
        }
        if (m == NULL || !same(k, t, m)) {
            return CF_FALSE;
        }
        m = m->next;
    }
    return CF_TRUE;
}

static void wrong(const char* what, const char* why, const sq_out* o) {
    fprintf(stderr, "sql_both: %s: %s\n%.*s\n", what, why, (int)o->n, o->p);
    abort();
}

/* The refusals of the related tables by their reasons, so that a run that tests nothing
   is seen. */
static struct {
    char          what[25];
    unsigned long n;
} refused[32];
static unsigned long taken;

static void counted(void) {
    size_t i;

    fprintf(stderr, "sql_both: %lu documents as related tables\n", taken);
    for (i = 0; i < 32u && refused[i].n != 0u; ++i) {
        fprintf(stderr, "sql_both: %8lu refused: %s\n", refused[i].n, refused[i].what);
    }
}

static void count(const char* message) {
    static const char* const from[] = {"is ", "there is ", "another "};
    char                     what[25];
    const char*              at = NULL;
    size_t                   i;

    /* What stands before is a path. */
    for (i = 0; i < 3u && at == NULL; ++i) {
        at = strstr(message, from[i]);
    }
    (void)cf_fmt(what, sizeof what, "%s", (at != NULL) ? at : "something else");
    for (i = 0; i < 32u; ++i) {
        if (refused[i].n == 0u || strcmp(refused[i].what, what) == 0) {
            memcpy(refused[i].what, what, sizeof what);
            ++refused[i].n;
            return;
        }
    }
}

static void limits(w_db* w, q_limits* lim, cf_arena* ar) {
    q_limits_init(lim);
    lim->table_bytes = (size_t)4 * 1024 * 1024;
    lim->timeout_ms  = 5000UL;
    memset(w, 0, sizeof *w);
    w->name = "script";
    w->lim  = lim;
    w->ar   = ar;
}

/* `t`, whose script is made as `how` says, comes back. */
static void both(cv_tree* t, cf_arena* ar, const sq_records* how, const char* what) {
    char     message[768];
    cf_error err = CF_ERROR_INIT;
    q_limits lim;
    cv_tree  back;
    sq_out   o;
    w_db     w;
    int      rc;

    if (!sq_open(&o, NULL, SQ_SQLITE)) {
        return;
    }
    rc = (how != NULL) ? sq_tables(&o, t, how, &err) : sq_nodes(&o, t, "t", &err);
    if (how != NULL && rc == 1) {
        count(err.message);
    }
    if (rc == 0 && !o.failed) {
        sq_put(&o, "", 1);
        limits(&w, &lim, ar);
        taken += (how != NULL) ? 1u : 0u;
        if (w_run(&w, o.p, message, sizeof message) != 0 ||
            w_tree(&w, NULL, 0u, &back, message, sizeof message) != 0) {
            wrong(what, message, &o);
        }
        if (!same(t->root, &back, back.root)) {
            wrong(what, "another document", &o);
        }
        w_close(&w);
    }
    sq_close(&o);
}

static void document(const char* p, size_t n, const char* codec, cf_arena* ar) {
    const cf_codec* c   = cf_codec_by_name(codec);
    cf_error        err = CF_ERROR_INIT;
    sq_records      how;
    cf_blob         in;
    cv_tree         t;

    memset(&how, 0, sizeof how);
    cf_blob_mem(&in, p, n, "document");
    if (c != NULL && cv_read(ar, &in, c, &t, &err) == 0) {
        sq_kept(&t);
        both(&t, ar, NULL, "nodes");
        both(&t, ar, &how, "records");
    }
}

/* Lists of records out of any bytes, for few texts that a fuzzer makes are such. */
typedef struct maker {
    const unsigned char* p;
    size_t               n;
    char                 out[16384];
    size_t               len;
} maker;

static unsigned next(maker* m, unsigned below) {
    if (m->n == 0u) {
        return 0u;
    }
    --m->n;
    return *m->p++ % below;
}

static void say(maker* m, const char* z) {
    const size_t n = strlen(z);

    if (n < sizeof m->out - m->len) {
        memcpy(m->out + m->len, z, n);
        m->len += n;
    }
}

/* A value of the kind that the column `c` has, and now and then of another. */
static void scalar(maker* m, unsigned kind) {
    static const char* const values[5][6] = {
        {"0", "1", "-7", "9223372036854775807", "-9223372036854775808", "42"},
        {"\"\"", "\"it's\"", "\"a\\r\\nb\\t\\\\\"", "\"\\u011f\"", "\"NULL\"",
         "\"\\\\N\""},
        {"0.5", "-2.0", "1e300", "5e-324", "0.1", "3.0"},
        {"true", "false", "true", "false", "true", "false"},
        {"null", "null", "\"x\"", "1", "[]", "{}"}};

    say(m, values[(next(m, 128u) == 1u) ? 4u : kind][next(m, 6u)]);
}

static void records(maker* m, unsigned depth) {
    static const char* const names[] = {
        "\"id\":", "\"name\":", "\"a.b\":", "\"Port\":", "\"pos\":"};
    const unsigned kinds = next(m, 255u);
    const unsigned rows  = next(m, 5u);
    unsigned       i, c;

    say(m, "[");
    for (i = 0; i < rows; ++i) {
        cf_bool first = CF_TRUE;

        say(m, (i != 0u) ? ",{" : "{");
        for (c = 0; c < 5u; ++c) {
            if (next(m, 4u) != 1u) {
                say(m, first ? "" : ",");
                say(m, names[c]);
                scalar(m, (kinds >> c) & 3u);
                first = CF_FALSE;
            }
        }
        if (depth != 0u && (kinds & 128u) != 0u) {
            say(m, first ? "\"in\":{\"list\":" : ",\"in\":{\"list\":");
            records(m, depth - 1u);
            say(m, "}");
        }
        say(m, "}");
    }
    say(m, "]");
}

static void made(const unsigned char* data, size_t size, cf_arena* ar) {
    static maker m;

    memset(&m, 0, sizeof m);
    m.p = data;
    m.n = size;
    say(&m, "{\"one\":");
    records(&m, 2u);
    say(&m, ",\"two\":");
    records(&m, 1u);
    say(&m, "}");
    document(m.out, m.len, "json", ar);
}

/* The tables that a script makes. */
static void script(const char* p, size_t n, const char* codec, cf_arena* ar) {
    const cf_codec* c = cf_codec_by_name(codec);
    char            message[768];
    char*           text = (char*)cf_arena_alloc(ar, n + 1u);
    cf_error        err  = CF_ERROR_INIT;
    cv_result       res;
    q_limits        lim;
    cv_tree         t;
    w_db            w;

    if (text == NULL) {
        return;
    }
    if (n != 0u) {
        memcpy(text, p, n);
    }
    text[n] = '\0';
    limits(&w, &lim, ar);
    if (w_run(&w, text, message, sizeof message) == 0 &&
        w_tree(&w, NULL, 0u, &t, message, sizeof message) == 0 && c != NULL &&
        cv_write(&t, c, &res, 0u, &err) == 0 && res.nfindings == 0u &&
        res.as_text == 0u && res.rounded == 0u) {
        document(res.out.p, res.out.n, codec, ar);
    }
    w_close(&w);
}

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size) {
    static const char* const codecs[] = {"json", "yaml", "cbor", "json"};
    static cf_bool           said     = CF_FALSE;
    cf_arena*                ar;

    if (!said) {
        said = CF_TRUE;
        (void)atexit(counted);
    }
    if (size == 0u) {
        return 0;
    }
    ar = cf_arena_new(NULL, 0);
    if (ar != NULL) {
        const char* p = (const char*)data + 1;

        if ((data[0] & 8u) != 0u) {
            made(data + 1, size - 1u, ar);
        } else if ((data[0] & 4u) == 0u) {
            document(p, size - 1u, codecs[data[0] & 3u], ar);
        } else {
            script(p, size - 1u, codecs[data[0] & 3u], ar);
        }
    }
    cf_arena_free(ar);
    return 0;
}
