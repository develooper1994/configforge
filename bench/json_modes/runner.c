#include "route.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "configforge/cf_numeric.h"
#include "lib/serialize/src/projection-pilot.h"

enum { SAX, DOM, SELECTIVE, INDEXED, CAP = CF_MAX_DEPTH };
typedef struct node {
    struct node *next, *child;
    const char*  name;
    size_t       len;
    int          kind; /* 0 object, 1 array, 2 scalar */
    cf_value     v;
} node;
typedef struct state {
    int       mode, selected, in_server;
    size_t    depth, offset, width;
    cf_i64    number;
    cf_arena* ar;
    node *    frames[CAP], *root;
    char*     text;
    size_t    capacity;
} state;

static int key(const char* name, size_t n, const char* s) {
    return name != NULL && n == strlen(s) && memcmp(name, s, n) == 0;
}
static int is_target(const state* x, const char* name, size_t n) {
    return x->depth == 2 && x->in_server && key(name, n, "port");
}
static node* make_node(state* x, const char* name, size_t n, int kind) {
    node* q = (node*)cf_arena_alloc(x->ar, sizeof *q);
    char* k;
    if (!q)
        return NULL;
    memset(q, 0, sizeof *q);
    q->kind = kind;
    if (name) {
        k = (char*)cf_arena_alloc(x->ar, n + 1);
        if (!k)
            return NULL;
        memcpy(k, name, n);
        k[n]    = '\0';
        q->name = k;
        q->len  = n;
    }
    if (x->depth) {
        node* parent  = x->frames[x->depth - 1];
        q->next       = parent->child;
        parent->child = q;
    } else {
        x->root = q;
    }
    return q;
}
static cf_bool begin(void* p, const char* name, size_t n, int kind) {
    state* x = (state*)p;
    if (x->depth >= CAP)
        return CF_FALSE;
    if (x->depth == 1 && key(name, n, "server")) {
        x->selected  = 0;
        x->in_server = kind == 0;
    } else if (is_target(x, name, n)) {
        x->selected = 1;
    }
    if (x->mode == DOM) {
        x->frames[x->depth] = make_node(x, name, n, kind);
        if (!x->frames[x->depth])
            return CF_FALSE;
    }
    ++x->depth;
    return CF_TRUE;
}
static cf_bool obj(void* p, const char* name, size_t n) {
    return begin(p, name, n, 0);
}
static cf_bool arr(void* p, const char* name, size_t n) {
    return begin(p, name, n, 1);
}
static cf_bool end(void* p) {
    state* x = (state*)p;
    --x->depth;
    if (x->depth <= 1)
        x->in_server = 0;
    return CF_TRUE;
}
static cf_bool scalar(void* p, const char* name, size_t n, const cf_value* v,
                      cf_bool textual, const cf_loc* loc) {
    state* x = (state*)p;
    (void)textual;
    (void)loc;
    if (x->depth == 1 && key(name, n, "server")) {
        x->selected  = 0;
        x->in_server = 0;
    }
    if (is_target(x, name, n)) {
        x->selected = v->type == CF_TYPE_INT ? 2 : 1;
        if (x->selected == 2)
            x->number = v->u.i;
    }
    if (x->mode == DOM) {
        node* q = make_node(x, name, n, 2);
        if (!q)
            return CF_FALSE;
        q->v = *v;
        if (v->type == CF_TYPE_TEXT) {
            char* dst = (char*)cf_arena_alloc(x->ar, v->u.t.n + 1);
            if (!dst)
                return CF_FALSE;
            memcpy(dst, v->u.t.p, v->u.t.n);
            dst[v->u.t.n] = '\0';
            q->v.u.t.p    = dst;
        }
    }
    return CF_TRUE;
}
static char* space(void* p, size_t n) {
    state* x = (state*)p;
    if (x->capacity < n) {
        char* t = (char*)realloc(x->text, n);
        if (!t)
            return NULL;
        x->text     = t;
        x->capacity = n;
    }
    return x->text;
}
/* Selective mode still needs these callbacks for keys at TOP LEVEL and port.
   If a string replaces server at top level, the previous object is shadowed. */
static cf_bool ignore_text(void* p, const char* name, size_t n) {
    state* x = (state*)p;
    return (is_target(x, name, n) || (x->depth == 1 && key(name, n, "server")))
               ? CF_FALSE
               : CF_TRUE;
}
static void note_int(void* p, const char* name, size_t n, size_t off, size_t width) {
    state* x = (state*)p;
    if (is_target(x, name, n)) {
        x->offset = off;
        x->width  = width;
    }
}
static node* member(node* q, const char* name) {
    if (!q || q->kind != 0)
        return NULL;
    for (q = q->child; q; q = q->next)
        if (key(q->name, q->len, name))
            return q;
    return NULL;
}
static int decode(const cf_blob* b, state* x, cf_error* e) {
    cf_doc_sink               out;
    const cf_projection_probe cb = {ignore_text, note_int};
    memset(&out, 0, sizeof out);
    out.size         = sizeof out;
    out.ctx          = x;
    out.begin_table  = obj;
    out.begin_array  = arr;
    out.scalar       = scalar;
    out.end          = end;
    out.reserve_text = space;
    if (x->mode >= SELECTIVE)
        return cfi_json_projection_probe(b, &out, e, &cb);
    return cf_codec_decode(cf_codec_by_name("json"), b, &out, e);
}
static int result(state* x) {
    if (x->mode == DOM) {
        node* q     = member(member(x->root, "server"), "port");
        x->selected = q ? 1 : 0;
        if (q && q->kind == 2 && q->v.type == CF_TYPE_INT) {
            x->selected = 2;
            x->number   = q->v.u.i;
        }
    }
    if (x->selected == 2) {
        char number[32];
        cf_fmt(number, sizeof number, "%I", x->number);
        printf("int:%s\n", number);
    } else
        puts(x->selected == 1 ? "not-int" : "missing");
    return 0;
}
int main(int argc, char** argv) {
    FILE*         f        = NULL;
    FILE*         snapshot = NULL;
    cf_blob       b;
    cf_error      error = CF_ERROR_INIT;
    state         x;
    unsigned long size;
    long          endpos;
    char*         bytes = NULL;
    clock_t       t0, t1, t2, t3;
    int           i, rc = 2;
    int           auto_mode = 0;
    enum want     request   = AUTO_EVENTS;

    memset(&x, 0, sizeof x);
    if (argc != 3)
        return 2;
    if (strcmp(argv[1], "dom") == 0)
        x.mode = DOM;
    else if (strcmp(argv[1], "sax") == 0)
        x.mode = SAX;
    else if (strcmp(argv[1], "select") == 0)
        x.mode = SELECTIVE;
    else if (strcmp(argv[1], "index") == 0)
        x.mode = INDEXED;
    else {
        auto_mode = 1;
        if (strcmp(argv[1], "auto-events") == 0)
            request = AUTO_EVENTS;
        else if (strcmp(argv[1], "auto-tree") == 0)
            request = AUTO_TREE;
        else if (strcmp(argv[1], "auto-fields") == 0)
            request = AUTO_FIELDS;
        else if (strcmp(argv[1], "auto-ranges") == 0)
            request = AUTO_RANGES;
        else
            return 2;
    }
    f = fopen(argv[2], "rb");
    if (!f)
        goto done;
    if (fseek(f, 0, SEEK_END) != 0 || (endpos = ftell(f)) < 0 ||
        fseek(f, 0, SEEK_SET) != 0)
        goto done;
    size = (unsigned long)endpos;
    if (size > 32UL * 1024 * 1024)
        goto done;
    bytes = (char*)malloc(size + 1);
    if (!bytes)
        goto done;
    t0 = clock();
    if (fread(bytes, 1, size, f) != size)
        goto done;
    t1          = clock();
    bytes[size] = '\0';
    if (auto_mode) {
        const unsigned caps = HAVE_EVENTS | HAVE_TREE | HAVE_SELECT | HAVE_INDEX;
        /* bytes is our private capture. This retained-byte cap is for the
           experiment, not a ConfigForge product default. */
        const route_choice c =
            choose_route(request, caps, 1, (size_t)size, 256u * 1024u);
        switch (c.mode) {
        case ROUTE_DOM:
            x.mode = DOM;
            fputs("auto dom\n", stderr);
            break;
        case ROUTE_SAX:
            x.mode = SAX;
            fputs("auto sax\n", stderr);
            break;
        case ROUTE_SELECT:
            x.mode = SELECTIVE;
            fputs("auto select\n", stderr);
            break;
        case ROUTE_INDEX:
            x.mode = INDEXED;
            fputs("auto index\n", stderr);
            break;
        case ROUTE_NO:
            fprintf(stderr, "auto unavailable %d\n", (int)c.reason);
            rc = 3;
            goto done;
        }
    }

    cf_blob_mem(&b, bytes, size, "fixture");
    x.ar = cf_arena_new(NULL, 0);
    if (!x.ar)
        goto done;
    if (!decode(&b, &x, &error)) {
        printf("error:%d:%d:%u:%u:%lu:%s\n", error.code, error.reason, error.where.line,
               error.where.col, (unsigned long)error.offset, error.message);
        rc = 1;
    } else {
        rc = result(&x);
    }
    t2 = clock();
    if (!rc && x.mode == INDEXED && x.selected == 2) {
        /* Only an owned, immutable fixture, same open descriptor. A byte-range
           probe; the real query uses the token captured by the validator. */
        char   raw[64];
        cf_i64 observed;
        snapshot = tmpfile();
        rc       = 2;
        if (!snapshot || setvbuf(snapshot, NULL, _IONBF, 0) != 0 || x.width == 0 ||
            x.width >= sizeof raw || x.offset > size || x.width > size - x.offset ||
            fwrite(bytes, 1, size, snapshot) != size || fflush(snapshot) != 0)
            goto done;
        free(bytes);
        bytes = NULL;
        t3    = clock();
        for (i = 0; i < 1000; ++i) {
            if (fseek(snapshot, (long)x.offset, SEEK_SET) != 0 ||
                fread(raw, 1, x.width, snapshot) != x.width)
                goto done;
            if (!cf_text_to_i64(raw, x.width, &observed, NULL) || observed != x.number)
                goto done;
        }
        fprintf(stderr, "index %lu %.9f %.9f\n", (unsigned long)x.width,
                (double)(t3 - t2) / CLOCKS_PER_SEC,
                (double)(clock() - t3) / CLOCKS_PER_SEC / 1000.0);
        rc = 0;
    }
    fprintf(stderr, "read %lu %.9f %.9f\n", size, (double)(t1 - t0) / CLOCKS_PER_SEC,
            (double)(t2 - t1) / CLOCKS_PER_SEC);
done:
    if (snapshot && fclose(snapshot) != 0)
        rc = 2;
    cf_error_clear(&error);
    cf_arena_free(x.ar);
    free(x.text);
    free(bytes);
    if (f && fclose(f) != 0)
        rc = 2;
    return rc;
}
