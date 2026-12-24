/*
 * schema_sink.h - for the tests of the formats that a schema reads: a sink that says
 * each value as "path=value", and a document read into it with work storage lent.
 */
#ifndef SCHEMA_SINK_H
#define SCHEMA_SINK_H

#include <configforge/cf_serialize.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BLOCKS 64
#define DEEP 64

typedef struct heard {
    char   path[2048];
    size_t was[DEEP]; /* the path's length around the container */
    long   items[DEEP];
    int    array[DEEP];
    int    depth;
    char   lines[8192];
    size_t used;
    long   values;
    long   empties; /* containers of nothing */
    void*  blocks[BLOCKS];
    int    nblocks;
    size_t lent;
    int    lends;
} heard;

/* How many blocks a document may ask for; as many as it likes. */
static int g_lends = -1;

static void say_name(heard* h, const char* name, size_t n) {
    char num[32];

    if (h->depth == 0) {
        return;
    }
    if (h->array[h->depth]) {
        sprintf(num, "%ld", h->items[h->depth]);
        name = num;
        n    = strlen(num);
    }
    ++h->items[h->depth];
    if (strlen(h->path) + n + 2u < sizeof h->path) {
        strncat(h->path, name, n);
    }
}

static void say_line(heard* h, const char* p, size_t n) {
    const size_t len = strlen(h->path);

    ++h->values;
    if (h->used + len + n + 2u < sizeof h->lines) {
        memcpy(h->lines + h->used, h->path, len);
        memcpy(h->lines + h->used + len, p, n);
        h->used += len + n;
        h->lines[h->used++] = '\n';
        h->lines[h->used]   = '\0';
    }
}

static cf_bool open_one(void* ctx, const char* name, size_t n, int array) {
    heard* h = (heard*)ctx;

    if (h->depth + 1 >= DEEP) {
        return CF_FALSE;
    }
    h->was[h->depth + 1] = strlen(h->path);
    say_name(h, name, n);
    ++h->depth;
    h->items[h->depth] = 0;
    h->array[h->depth] = array;
    if (h->depth > 1 && strlen(h->path) + 2u < sizeof h->path) {
        strcat(h->path, "/");
    }
    return CF_TRUE;
}

static cf_bool on_table(void* ctx, const char* name, size_t n) {
    return open_one(ctx, name, n, 0);
}

static cf_bool on_array(void* ctx, const char* name, size_t n) {
    return open_one(ctx, name, n, 1);
}

static cf_bool on_end(void* ctx) {
    heard* h = (heard*)ctx;

    if (h->items[h->depth] == 0) {
        say_line(h, "{}", 2u);
        --h->values;
        ++h->empties;
    }
    h->path[h->was[h->depth]] = '\0';
    --h->depth;
    return CF_TRUE;
}

static cf_bool on_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* where) {
    heard*       h   = (heard*)ctx;
    const size_t was = strlen(h->path);
    char         num[64];
    size_t       len;

    (void)textual;
    (void)where;
    say_name(h, name, n);
    strcat(h->path, "=");
    if (v->type == CF_TYPE_TEXT) {
        say_line(h, v->u.t.p, v->u.t.n);
    } else {
        len = cf_value_to_text(v, num, sizeof num);
        say_line(h, num, len);
    }
    h->path[was] = '\0';
    return CF_TRUE;
}

static void* on_work(void* ctx, size_t n) {
    heard* h = (heard*)ctx;
    void*  p = NULL;

    if (h->lends && h->nblocks < BLOCKS && (g_lends < 0 || h->nblocks < g_lends)) {
        p = malloc(n);
        h->lent += n;
        h->blocks[h->nblocks++] = p;
    }
    return p;
}

static heard g_h;

static cf_bool read_by(const cf_codec* c, const void* p, size_t n, cf_error* err) {
    cf_doc_sink sink;
    cf_blob     in;
    cf_bool     ok;

    memset(&g_h, 0, sizeof g_h);
    g_h.lends = 1;
    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.ctx          = &g_h;
    sink.begin_table  = on_table;
    sink.begin_array  = on_array;
    sink.scalar       = on_scalar;
    sink.end          = on_end;
    sink.reserve_work = on_work;
    cf_blob_mem(&in, p, n, "doc");
    ok = cf_codec_decode(c, &in, &sink, err);
    while (g_h.nblocks > 0) {
        free(g_h.blocks[--g_h.nblocks]);
    }
    return ok;
}

#endif
