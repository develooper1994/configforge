/*
 * node_view.c - a document as the relation of its nodes (Y-43, D-246),
 * filled from its codec's cf_doc_sink events, and the paths that name
 * them.
 */

#include "query.h"
#include "configforge/cf_numeric.h"

#include <configforge/cf_platform_file.h>
#include <configforge/cf_text.h>
#include <stdlib.h>
#include <string.h>

const char* q_type_name(q_type t) {
    switch (t) {
    case Q_TABLE:
        return "table";
    case Q_ARRAY:
        return "array";
    case Q_STRING:
        return "string";
    case Q_INT:
        return "int";
    case Q_REAL:
        return "real";
    case Q_BOOL:
        return "bool";
    case Q_NULL:
        return "null";
    case Q_BINARY:
        return "binary";
    }
    return "?";
}

void q_limits_init(q_limits* lim) {
    lim->rows        = Q_RESULT_ROWS;
    lim->source_rows = Q_MAX_ROWS;
    lim->heap        = Q_HEAP_LIMIT;
    lim->staging     = Q_STAGING_BYTES;
    lim->doc_bytes   = Q_MAX_SOURCE_BYTES;
    lim->table_bytes = (size_t)-1;
    lim->timeout_ms  = Q_DEADLINE_MS;
    lim->start_ms    = cf_platform_now_ms();
}

cf_bool q_expired(const q_limits* lim) {
    return (cf_platform_now_ms() - lim->start_ms >= lim->timeout_ms) ? CF_TRUE
                                                                     : CF_FALSE;
}

/* ------------------------------------------------------------------ *
 * The view
 * ------------------------------------------------------------------ */

#define QV_DEPTH (CF_MAX_DEPTH + 2)

typedef struct qv_ctx {
    q_view*         v;
    cf_arena*       work; /* the document and the reader's; gone once it is read */
    const char*     file;
    long            stack[QV_DEPTH]; /* the open containers' rows */
    size_t          next[QV_DEPTH];  /* the next position of an open array */
    size_t          depth;
    char*           text; /* reserve_text's buffer, grown */
    size_t          text_cap;
    size_t          scratch; /* bytes lent to the reader, charged to its budget */
    size_t          held;    /* the view's bytes: rows, paths, keys and texts */
    size_t          budget;  /* what the view may hold, the run's staging budget left */
    const q_limits* lim;     /* the run's, for its deadline */
    cf_bool         failed;
    char            why[512];
} qv_ctx;

static cf_bool qv_fail(qv_ctx* c, const char* what, const char* path) {
    if (!c->failed) {
        (void)cf_fmt(c->why, sizeof c->why, "%s: %s%s%s%s", c->file, what,
                     (path != NULL) ? " at '" : "", (path != NULL) ? path : "",
                     (path != NULL) ? "'" : "");
    }
    c->failed = CF_TRUE;
    return CF_FALSE;
}

/* `n` bytes of the view charged to its budget. */
static cf_bool qv_charge(qv_ctx* c, size_t n) {
    if (n > c->budget - c->held) {
        char what[96];
        (void)cf_fmt(what, sizeof what, "the view over %zu bytes, the limit of the run",
                     c->budget);
        return qv_fail(c, what, NULL);
    }
    c->held += n;
    return CF_TRUE;
}

/* A row appended under the open container, its path written from the
   parent's; the row's index in *at. */
static cf_bool qv_add(qv_ctx* c, const char* name, size_t n, q_type type,
                      const cf_value* value, long* at) {
    q_view* v      = c->v;
    long    parent = (c->depth > 0) ? c->stack[c->depth - 1] : -1;
    q_node* row;
    q_seg   seg;
    cf_sink s;
    char*   path;
    size_t  plen = 0;

    *at = -1;
    if ((long)v->count >= Q_MAX_ROWS) {
        return qv_fail(c, "more than 100000 rows, the limit of a source", NULL);
    }
    if ((v->count % 1024u) == 0u && q_expired(c->lim)) {
        char what[64];
        (void)cf_fmt(what, sizeof what, "staging ran past %zu ms, the limit",
                     (size_t)c->lim->timeout_ms);
        return qv_fail(c, what, NULL);
    }
    if (v->count == v->cap) {
        size_t  cap  = (v->cap == 0) ? 64u : v->cap * 2u;
        q_node* grow = (q_node*)realloc(v->rows, cap * sizeof *grow);
        if (grow == NULL) {
            return qv_fail(c, "no room for the rows", NULL);
        }
        v->rows = grow;
        v->cap  = cap;
    }
    memset(&seg, 0, sizeof seg);
    if (parent >= 0) {
        const q_node* p = &v->rows[parent];
        plen            = strlen(p->path);
        if (p->type == Q_ARRAY) {
            seg.is_index = 1;
            seg.index    = c->next[c->depth - 1]++;
        } else {
            seg.key    = (name != NULL) ? name : "";
            seg.keylen = (name != NULL) ? n : 0;
        }
    }
    cf_sink_init(&s, NULL, 0);
    if (parent >= 0) {
        cf_sink_write(&s, v->rows[parent].path, plen);
        q_path_put(&s, plen, &seg);
    }
    if (!qv_charge(c, sizeof(q_node) + s.len + 1u + seg.keylen + 1u)) {
        return CF_FALSE;
    }
    path = (char*)cf_arena_alloc(v->ar, s.len + 1u);
    if (path == NULL) {
        return qv_fail(c, "no room for a path", NULL);
    }
    cf_sink_init(&s, path, s.len + 1u);
    if (parent >= 0) {
        cf_sink_write(&s, v->rows[parent].path, plen);
        q_path_put(&s, plen, &seg);
    }
    cf_sink_terminate(&s);

    row         = &v->rows[v->count];
    row->path   = path;
    row->key    = NULL;
    row->keylen = 0;
    if (parent >= 0 && !seg.is_index) {
        char* k = (char*)cf_arena_alloc(v->ar, seg.keylen + 1u);
        if (k == NULL) {
            return qv_fail(c, "no room for a key", NULL);
        }
        memcpy(k, seg.key, seg.keylen);
        k[seg.keylen] = '\0';
        row->key      = k;
        row->keylen   = seg.keylen;
    }
    row->parent = parent;
    row->type   = type;
    row->bare   = CF_FALSE;
    if (value != NULL) {
        row->value = *value;
    } else {
        cf_value_null(&row->value);
    }
    *at = (long)v->count;
    ++v->count;
    return CF_TRUE;
}

static cf_bool qv_open(void* ctx, const char* name, size_t n, q_type type) {
    qv_ctx* c = (qv_ctx*)ctx;
    long    at;

    if (c->depth >= QV_DEPTH) {
        return qv_fail(c, "nested deeper than the view holds", NULL);
    }
    if (!qv_add(c, name, n, type, NULL, &at)) {
        return CF_FALSE;
    }
    c->stack[c->depth] = at;
    c->next[c->depth]  = 0;
    ++c->depth;
    return CF_TRUE;
}

static cf_bool qv_table(void* ctx, const char* name, size_t n) {
    return qv_open(ctx, name, n, Q_TABLE);
}

static cf_bool qv_array(void* ctx, const char* name, size_t n) {
    return qv_open(ctx, name, n, Q_ARRAY);
}

static cf_bool qv_end(void* ctx) {
    qv_ctx* c = (qv_ctx*)ctx;

    if (c->depth > 0) {
        --c->depth;
    }
    return CF_TRUE;
}

/* Digits with an optional sign: an integer, whatever its size. */
static cf_bool integer_text(const char* p, size_t n) {
    size_t i = 0;

    if (n > 0 && (p[0] == '-' || p[0] == '+')) {
        i = 1;
    }
    if (i == n) {
        return CF_FALSE;
    }
    /* 007 and 0755 stay text, as the library leaves them (D-24): only a
       number without a leading zero is one that does not fit. */
    if (p[i] == '0' && (n - i) > 1u) {
        return CF_FALSE;
    }
    for (; i < n; ++i) {
        if (p[i] < '0' || p[i] > '9') {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

static cf_bool qv_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* at) {
    qv_ctx*  c = (qv_ctx*)ctx;
    cf_value val;
    q_type   type;
    long     row;

    (void)at;
    val = *v;
    /* A format with no types gives text; it is typed as the library types
       such text (D-24), and an integer it cannot hold is refused. */
    if (textual && v->type == CF_TYPE_TEXT) {
        if (!cf_value_infer(v->u.t.p, v->u.t.n, &val)) {
            val = *v;
        }
        if (val.type == CF_TYPE_TEXT && integer_text(v->u.t.p, v->u.t.n)) {
            if (!qv_add(c, name, n, Q_NULL, NULL, &row)) {
                return CF_FALSE;
            }
            --c->v->count;
            return qv_fail(c, "an integer past 64 bits", c->v->rows[row].path);
        }
    }
    switch (val.type) {
    case CF_TYPE_NULL:
        type = Q_NULL;
        break;
    case CF_TYPE_BOOL:
        type = Q_BOOL;
        break;
    case CF_TYPE_INT:
        type = Q_INT;
        break;
    case CF_TYPE_REAL:
        type = Q_REAL;
        break;
    case CF_TYPE_TEXT:
    default:
        type = Q_STRING;
        break;
    }
    if (type == Q_STRING) {
        char* copy;

        if (!qv_charge(c, val.u.t.n + 1u)) {
            return CF_FALSE;
        }
        copy = (char*)cf_arena_alloc(c->v->ar, val.u.t.n + 1u);
        if (copy == NULL) {
            return qv_fail(c, "no room for a value", NULL);
        }
        memcpy(copy, val.u.t.p, val.u.t.n);
        copy[val.u.t.n] = '\0';
        val.u.t.p       = copy;
    }
    if (!qv_add(c, name, n, type, &val, &row)) {
        return CF_FALSE;
    }
    c->v->rows[row].bare = (type == Q_STRING) ? textual : CF_FALSE;
    if (type == Q_STRING && memchr(val.u.t.p, '\0', val.u.t.n) != NULL) {
        return qv_fail(c, "a text with a NUL byte", c->v->rows[row].path);
    }
    return CF_TRUE;
}

/* The reader's workspace, charged to its budget. */
static char* qv_text(void* ctx, size_t n) {
    qv_ctx* c = (qv_ctx*)ctx;

    if (n > Q_DECODE_BYTES) {
        return NULL;
    }
    if (n > c->text_cap) {
        char* grow = (char*)realloc(c->text, n);
        if (grow == NULL) {
            return NULL;
        }
        c->text     = grow;
        c->text_cap = n;
    }
    return c->text;
}

static void* qv_work(void* ctx, size_t n) {
    qv_ctx* c = (qv_ctx*)ctx;

    if (n > Q_DECODE_BYTES - c->scratch) {
        return NULL;
    }
    c->scratch += n;
    return cf_arena_alloc(c->work, n);
}

/* The file's bytes, read from `from`, refused past the source limit before
   they are read. */
static int read_bytes(const char* file, const char* from, size_t most, cf_arena* ar,
                      cf_blob* blob, char* err, size_t cap) {
    FILE*    f = (FILE*)cf_platform_fopen(from, "rb");
    long     size;
    cf_error e = CF_ERROR_INIT;

    if (f == NULL) {
        (void)cf_fmt(err, cap, "cannot open '%s'", file);
        return 2;
    }
    size = (fseek(f, 0, SEEK_END) == 0) ? ftell(f) : -1L;
    if (size < 0) {
        (void)fclose(f);
        (void)cf_fmt(err, cap, "cannot read '%s'", file);
        return 2;
    }
    (void)fclose(f);
    if ((unsigned long)size > (unsigned long)most) {
        (void)cf_fmt(err, cap, "%s: %zu bytes, over the limit of a source (%zu)", file,
                     (size_t)size, most);
        return 2;
    }
    if (!cf_blob_file(blob, ar, from, &e)) {
        (void)cf_fmt(err, cap, "%s", e.message);
        return 2;
    }
    return 0;
}

/* The document `in`, or the one at `from` where that is NULL, through its reader into
   the view. Every text a row has is the view's own, so nothing of the document is kept.
 */
static int qv_read(qv_ctx* c, const cf_codec* codec, const cf_blob* in,
                   const char* from, char* err, size_t cap) {
    cf_doc_sink sink;
    cf_blob     blob;
    cf_error    e = CF_ERROR_INIT;

    if (in != NULL) {
        blob = *in;
    } else if (read_bytes(c->file, from, c->lim->doc_bytes, c->work, &blob, err, cap) !=
               0) {
        return 2;
    } else {
        /* read */
    }
    c->v->read = blob.n;
    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = qv_table;
    sink.begin_array  = qv_array;
    sink.scalar       = qv_scalar;
    sink.end          = qv_end;
    sink.ctx          = c;
    sink.reserve_text = qv_text;
    sink.reserve_work = qv_work;
    if (cf_codec_decode(codec, &blob, &sink, &e)) {
        return 0;
    }
    if (c->failed) {
        (void)cf_fmt(err, cap, "%s", c->why);
        return 2;
    }
    (void)cf_fmt(err, cap, "%s", e.message);
    if (e.where.line != 0) {
        size_t len = strlen(err);
        (void)cf_fmt(err + len, cap - len, " (%s:%u:%u)", c->file, e.where.line,
                     e.where.col);
    }
    return 2;
}

/* ------------------------------------------------------------------ *
 * A table in several places
 * ------------------------------------------------------------------ */

typedef struct qv_links {
    long*   first; /* a table's or an array's first member, */
    long*   last;  /* its last, */
    long*   next;  /* and the member after one; -1 for none */
    long*   head;  /* the first row of a table's name */
    size_t* slot;  /* tables by their paths: a row and one, or 0 */
    size_t  cap;
} qv_links;

/* The first table with the path of row `i`: itself, when there is none before. */
static long qv_head(qv_links* k, const q_view* v, size_t seed, size_t i) {
    const char* path = v->rows[i].path;
    size_t      at   = cf_text_hash(seed, path, strlen(path)) & (k->cap - 1u);

    while (k->slot[at] != 0u) {
        if (strcmp(v->rows[k->slot[at] - 1u].path, path) == 0) {
            return (long)(k->slot[at] - 1u);
        }
        at = (at + 1u) & (k->cap - 1u);
    }
    k->slot[at] = i + 1u;
    return (long)i;
}

/* The rows in `to`, each table's members together, in the order of their first
   places: how many there are. */
static size_t qv_order(const qv_links* k, const q_view* v, q_node* to) {
    long*  moved = k->last; /* no more read: a row's new place */
    long   at    = 0;
    size_t n     = 0u;

    while (at >= 0) {
        to[n]     = v->rows[at];
        moved[at] = (long)n;
        if (to[n].parent >= 0) {
            to[n].parent = moved[k->head[to[n].parent]];
        }
        ++n;
        if (k->first[at] >= 0) {
            at = k->first[at];
            continue;
        }
        while (at >= 0 && k->next[at] < 0) {
            at = (v->rows[at].parent >= 0) ? k->head[v->rows[at].parent] : -1;
        }
        at = (at >= 0) ? k->next[at] : -1;
    }
    return n;
}

/* INI and TOML may open a table again further on: [s.a], [t], [s.b]. Its rows are one
   table's, as the library reads them. CF_FALSE without room. */
static cf_bool qv_join(q_view* v) {
    const size_t seed = cf_text_seed(v);
    qv_links     k;
    q_node*      to    = NULL;
    cf_bool      twice = CF_FALSE, ok;
    size_t       i;

    memset(&k, 0, sizeof k);
    k.cap = 16u;
    while (k.cap / 2u < v->count) {
        k.cap *= 2u;
    }
    k.head = (long*)malloc((v->count + 1u) * sizeof *k.head);
    k.slot = (size_t*)calloc(k.cap, sizeof *k.slot);
    ok     = (k.head != NULL && k.slot != NULL) ? CF_TRUE : CF_FALSE;
    for (i = 0; ok && i < v->count; ++i) {
        k.head[i] = (v->rows[i].type == Q_TABLE) ? qv_head(&k, v, seed, i) : (long)i;
        twice     = (k.head[i] != (long)i) ? CF_TRUE : twice;
    }
    if (ok && twice) {
        k.first = (long*)malloc((v->count + 1u) * sizeof *k.first);
        k.last  = (long*)malloc((v->count + 1u) * sizeof *k.last);
        k.next  = (long*)malloc((v->count + 1u) * sizeof *k.next);
        to      = (q_node*)malloc((v->count + 1u) * sizeof *to);
        ok      = (k.first != NULL && k.last != NULL && k.next != NULL && to != NULL)
                      ? CF_TRUE
                      : CF_FALSE;
    }
    if (ok && twice) {
        for (i = 0; i < v->count; ++i) {
            const long parent = v->rows[i].parent;

            k.first[i] = -1;
            k.last[i]  = -1;
            k.next[i]  = -1;
            if (parent >= 0 && k.head[i] == (long)i) {
                const long h = k.head[parent];

                if (k.last[h] >= 0) {
                    k.next[k.last[h]] = (long)i;
                } else {
                    k.first[h] = (long)i;
                }
                k.last[h] = (long)i;
            }
        }
        v->count = qv_order(&k, v, to);
        memcpy(v->rows, to, v->count * sizeof *to);
    }
    free(k.first);
    free(k.last);
    free(k.next);
    free(k.head);
    free(k.slot);
    free(to);
    return ok;
}

static int view_from(q_view* v, const char* file, const cf_blob* in,
                     const char* open_as, size_t budget, const q_limits* lim, char* err,
                     size_t cap) {
    const cf_codec* codec = cf_codec_by_path(file);
    qv_ctx*         c;
    int             rc;

    memset(v, 0, sizeof *v);
    if (codec == NULL) {
        (void)cf_fmt(err, cap, "no reader in this build reads '%s'", file);
        return 2;
    }
    v->ar = cf_arena_new(NULL, 0);
    c     = (qv_ctx*)calloc(1, sizeof *c);
    if (c != NULL) {
        c->work = cf_arena_new(NULL, 0);
    }
    if (v->ar == NULL || c == NULL || c->work == NULL) {
        (void)cf_fmt(err, cap, "no room to read '%s'", file);
        rc = 2;
    } else {
        c->v      = v;
        c->file   = file;
        c->budget = budget;
        c->lim    = lim;
        rc        = qv_read(c, codec, in, (open_as != NULL) ? open_as : file, err, cap);
        v->held   = c->held;
        if (rc == 0 && !qv_join(v)) {
            (void)cf_fmt(err, cap, "no room to read '%s'", file);
            rc = 2;
        }
    }
    if (c != NULL) {
        cf_arena_free(c->work);
        free(c->text);
        free(c);
    }
    return rc;
}

int q_view_read(q_view* v, const char* file, const char* open_as, size_t budget,
                const q_limits* lim, char* err, size_t cap) {
    return view_from(v, file, NULL, open_as, budget, lim, err, cap);
}

int q_view_of(q_view* v, const char* file, const cf_blob* in, size_t budget,
              const q_limits* lim, char* err, size_t cap) {
    return view_from(v, file, in, NULL, budget, lim, err, cap);
}

void q_view_free(q_view* v) {
    free(v->rows);
    v->rows  = NULL;
    v->count = 0;
    v->cap   = 0;
    cf_arena_free(v->ar);
    v->ar = NULL;
}

long q_view_find(const q_view* v, const char* path) {
    size_t i;

    for (i = 0; i < v->count; ++i) {
        if (strcmp(v->rows[i].path, path) == 0) {
            return (long)i;
        }
    }
    return -1;
}
