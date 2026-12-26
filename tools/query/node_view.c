/*
 * node_view.c - a document as the relation of its nodes (Y-43, D-246),
 * filled from its codec's cf_doc_sink events, and the paths that name
 * them.
 */

#include "query.h"
#include "configforge/cf_numeric.h"

#include <configforge/cf_platform_file.h>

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
 * Paths
 * ------------------------------------------------------------------ */

static cf_bool bare_key(const char* k, size_t n) {
    size_t i;

    if (n == 0 || !((k[0] >= 'A' && k[0] <= 'Z') || (k[0] >= 'a' && k[0] <= 'z') ||
                    k[0] == '_')) {
        return CF_FALSE;
    }
    for (i = 1; i < n; ++i) {
        char c = k[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-')) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

void q_path_put(cf_sink* out, size_t parent_len, const q_seg* seg) {
    static const char hex[] = "0123456789abcdef";
    size_t            i;

    if (seg->is_index) {
        cf_sink_fmt(out, "[%zu]", seg->index);
        return;
    }
    if (parent_len != 0) {
        cf_sink_putc(out, '.');
    }
    if (bare_key(seg->key, seg->keylen)) {
        cf_sink_write(out, seg->key, seg->keylen);
        return;
    }
    cf_sink_putc(out, '"');
    for (i = 0; i < seg->keylen; ++i) {
        unsigned char c = (unsigned char)seg->key[i];
        if (c == '\\') {
            cf_sink_puts(out, "\\\\");
        } else if (c == '"') {
            cf_sink_puts(out, "\\\"");
        } else if (c < 0x20u) {
            cf_sink_puts(out, "\\u00");
            cf_sink_putc(out, hex[c >> 4]);
            cf_sink_putc(out, hex[c & 15u]);
        } else {
            cf_sink_putc(out, seg->key[i]);
        }
    }
    cf_sink_putc(out, '"');
}

void q_path_write(cf_sink* out, const q_seg* segs, size_t n) {
    size_t i;

    for (i = 0; i < n; ++i) {
        q_path_put(out, out->len, &segs[i]);
    }
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

/* A quoted key from just after its opening quote; *pos is left after its
   closing quote. 0, or -1. */
static int parse_quoted(const char* p, size_t* pos, char* buf, size_t cap, size_t* used,
                        q_seg* seg) {
    size_t i     = *pos;
    size_t start = *used;

    for (;;) {
        char c = p[i];
        if (c == '\0') {
            return -1;
        }
        if (c == '"') {
            ++i;
            break;
        }
        if (c == '\\') {
            char e = p[i + 1];
            if (e == '\\' || e == '"') {
                c = e;
                i += 2;
            } else if (e == 'u' && p[i + 2] == '0' && p[i + 3] == '0' &&
                       hex_digit(p[i + 4]) >= 0 && hex_digit(p[i + 5]) >= 0 &&
                       hex_digit(p[i + 4]) < 2) {
                c = (char)(hex_digit(p[i + 4]) * 16 + hex_digit(p[i + 5]));
                i += 6;
            } else {
                return -1;
            }
        } else {
            ++i;
        }
        if (*used >= cap) {
            return -1;
        }
        buf[(*used)++] = c;
    }
    seg->is_index = 0;
    seg->index    = 0;
    seg->key      = buf + start;
    seg->keylen   = *used - start;
    *pos          = i;
    return 0;
}

int q_path_parse(const char* path, q_seg* segs, size_t max, size_t* n, char* buf,
                 size_t cap) {
    size_t i = 0, used = 0, count = 0;

    *n = 0;
    while (path[i] != '\0') {
        q_seg seg;

        if (count >= max) {
            return -1;
        }
        if (path[i] == '[') {
            cf_u64 v      = 0u;
            size_t digits = 0;
            ++i;
            /* Decimal, no leading zero, and one that a size holds. */
            if (!cf_text_to_u64(&path[i], strlen(&path[i]), &v, &digits) ||
                v > (cf_u64)(size_t)-1 || path[i + digits] != ']' ||
                (digits > 1 && path[i] == '0')) {
                return -1;
            }
            i += digits + 1u;
            seg.is_index = 1;
            seg.index    = (size_t)v;
            seg.key      = NULL;
            seg.keylen   = 0;
        } else {
            if (count != 0) {
                if (path[i] != '.') {
                    return -1;
                }
                ++i;
            }
            if (path[i] == '"') {
                ++i;
                if (parse_quoted(path, &i, buf, cap, &used, &seg) != 0) {
                    return -1;
                }
            } else {
                size_t start = i;
                while (path[i] != '\0' && path[i] != '.' && path[i] != '[') {
                    ++i;
                }
                if (!bare_key(path + start, i - start)) {
                    return -1;
                }
                seg.is_index = 0;
                seg.index    = 0;
                seg.key      = path + start;
                seg.keylen   = i - start;
            }
        }
        segs[count++] = seg;
    }
    *n = count;
    return 0;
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

/* The document at `from` through its reader into the view. Every text a row
   has is the view's own, so nothing of the document is kept. */
static int qv_read(qv_ctx* c, const cf_codec* codec, const char* from, char* err,
                   size_t cap) {
    cf_doc_sink sink;
    cf_blob     blob;
    cf_error    e = CF_ERROR_INIT;
    int rc = read_bytes(c->file, from, c->lim->doc_bytes, c->work, &blob, err, cap);

    if (rc != 0) {
        return rc;
    }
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

int q_view_read(q_view* v, const char* file, const char* open_as, size_t budget,
                const q_limits* lim, char* err, size_t cap) {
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
        rc        = qv_read(c, codec, (open_as != NULL) ? open_as : file, err, cap);
        v->held   = c->held;
    }
    if (c != NULL) {
        cf_arena_free(c->work);
        free(c->text);
        free(c);
    }
    return rc;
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
