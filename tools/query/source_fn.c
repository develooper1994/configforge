/*
 * source_fn.c - source('locator') (Y-44, D-246): an eponymous virtual table
 * over the node view of a document, read with the entry parser and the
 * codecs --source uses.
 *
 * The statement may come from anyone, so what source() reads is held to the
 * directory the tool runs in. The binder holds the locator's text to that
 * before anything is opened; q_source_open holds it again, resolves the
 * file's own path, links followed, and opens only a regular file inside the
 * directory. No other way leads to a file.
 */

/* Before any header: realpath is what a strict C89 build hides. */
#define _XOPEN_SOURCE 700 /* NOLINT(bugprone-reserved-identifier) */

#include "source.h"

#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

#define QS_PATH 4096

/* ------------------------------------------------------------------ *
 * Paths
 * ------------------------------------------------------------------ */

#if defined(_WIN32)

static int sep(char c) {
    return c == '/' || c == '\\';
}

static char fold(char c) {
    if (c == '/') {
        return '\\';
    }
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

static int utf8_of(const wchar_t* w, char* out, size_t cap) {
    return WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL) > 0;
}

/* The directory the tool runs in, as the system names it. */
static int here(char* out, size_t cap) {
    static wchar_t w[QS_PATH];
    DWORD          n = GetCurrentDirectoryW(QS_PATH, w);

    return n != 0 && n < QS_PATH && utf8_of(w, out, cap);
}

/* The file's own path, every link followed; and whether it is a regular
   file or a directory. Nothing is opened for reading. 0 when there is
   none. */
static int resolve(const char* path, char* out, size_t cap, int* regular) {
    static wchar_t             w[QS_PATH], full[QS_PATH];
    BY_HANDLE_FILE_INFORMATION info;
    HANDLE                     h;
    DWORD                      n;

    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, w, QS_PATH) == 0) {
        return 0;
    }
    h = CreateFileW(w, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                    OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return 0;
    }
    n        = GetFinalPathNameByHandleW(h, full, QS_PATH, FILE_NAME_NORMALIZED);
    *regular = GetFileType(h) == FILE_TYPE_DISK &&
               GetFileInformationByHandle(h, &info) &&
               (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
    (void)CloseHandle(h);
    return n != 0 && n < QS_PATH && utf8_of(full, out, cap);
}

/* Rooted, or on a drive ("C:x" too, which no directory begins). */
static int absolute(const char* p) {
    return sep(p[0]) || (p[0] != '\0' && p[1] == ':');
}

#else

static int sep(char c) {
    return c == '/';
}

static char fold(char c) {
    return c;
}

static int here(char* out, size_t cap) {
    return getcwd(out, cap) != NULL;
}

static int resolve(const char* path, char* out, size_t cap, int* regular) {
    char*       full = realpath(path, NULL);
    struct stat st;
    int         ok;

    if (full == NULL) {
        return 0;
    }
    ok = strlen(full) < cap && stat(full, &st) == 0;
    if (ok) {
        memcpy(out, full, strlen(full) + 1u);
        *regular = S_ISREG(st.st_mode) ? 1 : 0;
    }
    free(full);
    return ok;
}

static int absolute(const char* p) {
    return p[0] == '/';
}

#endif

/* Whether `path` begins with the directory `dir`: as it is spelled, when
   both are the system's own names, or `folded` as a caller may spell it. */
static int under(const char* path, const char* dir, int folded) {
    size_t i;

    for (i = 0; dir[i] != '\0'; ++i) {
        if (folded ? fold(path[i]) != fold(dir[i]) : path[i] != dir[i]) {
            return 0;
        }
    }
    return i > 0 && (sep(dir[i - 1u]) || sep(path[i]));
}

/* "name:" of two letters or more before anything else; one letter is a
   drive. */
static int has_scheme(const char* p) {
    size_t i;

    for (i = 0; (p[i] >= 'A' && p[i] <= 'Z') || (p[i] >= 'a' && p[i] <= 'z') ||
                (i > 0 && ((p[i] >= '0' && p[i] <= '9') || p[i] == '+' || p[i] == '-' ||
                           p[i] == '.'));
         ++i) {
    }
    return i >= 2u && p[i] == ':';
}

/* Whether a component of the path is "..". */
static int climbs(const char* p) {
    size_t i = 0;

    while (p[i] != '\0') {
        size_t start = i;
        while (p[i] != '\0' && !sep(p[i])) {
            ++i;
        }
        if (i - start == 2u && p[start] == '.' && p[start + 1u] == '.') {
            return 1;
        }
        if (p[i] != '\0') {
            ++i;
        }
    }
    return 0;
}

static int outside(const char* locator, char* err, size_t cap) {
    (void)cf_fmt(err, cap,
                 "source(): the file '%s' names is outside the directory the tool "
                 "runs in",
                 locator);
    return 2;
}

int q_source_locator(const char* locator, q_entry* e, char* err, size_t cap) {
    static char dir[QS_PATH];
    const char* path;

    memset(e, 0, sizeof *e);
    if (locator[0] == '\0' || locator[0] == '#') {
        (void)cf_fmt(err, cap, "source(): the locator is empty");
        return 2;
    }
    if (q_entry_parse(locator, strlen(locator), e, err, cap) != 0) {
        return 2;
    }
    if (e->aliased) {
        (void)cf_fmt(err, cap,
                     "source(): '%s' takes a locator, not an alias: write AS after "
                     "it",
                     locator);
        return 2;
    }
    if (e->kind != Q_E_DOCUMENT) {
        (void)cf_fmt(err, cap,
                     "source() reads documents; bind a database's table with "
                     "--source");
        return 2;
    }
    path = e->locator;
    if (path == NULL || !here(dir, sizeof dir)) {
        (void)cf_fmt(err, cap, "source(): cannot name the directory the tool runs in");
        return 2;
    }
    if (has_scheme(path)) {
        (void)cf_fmt(err, cap, "source(): '%s' has a scheme the tool does not know",
                     locator);
        return 2;
    }
    if (climbs(path)) {
        (void)cf_fmt(err, cap, "source(): a locator has no '..': '%s'", locator);
        return 2;
    }
    if (absolute(path) && !under(path, dir, 1)) {
        return outside(locator, err, cap);
    }
    /* A '#' with nothing after it is the whole document. */
    if (e->selector != NULL && e->selector[0] == '\0') {
        free(e->selector);
        e->selector = NULL;
    }
    return 0;
}

/* ------------------------------------------------------------------ *
 * The provider
 * ------------------------------------------------------------------ */

typedef struct qs_loaded {
    char*  locator; /* as the statement gives it */
    q_view view;
    long   first, last; /* the rows of the view that are read */
} qs_loaded;

struct q_sources {
    q_budget* b;
    qs_loaded l[Q_PLAN_RELATIONS];
    size_t    count;
};

static const qs_loaded* loaded(const q_sources* s, const char* locator) {
    size_t i;

    for (i = 0; i < s->count; ++i) {
        if (strcmp(s->l[i].locator, locator) == 0) {
            return &s->l[i];
        }
    }
    return NULL;
}

/* The rows of `l`'s view: all, or the node at the selector and all below
   it, which follow it in document order. */
static int select_rows(qs_loaded* l, const q_entry* e, char* err, size_t cap) {
    long at;

    l->first = 0;
    l->last  = (long)l->view.count;
    if (e->selector == NULL) {
        return 0;
    }
    at = q_view_find(&l->view, e->selector);
    if (at < 0) {
        (void)cf_fmt(err, cap, "%s: '#%s' names no node", e->locator, e->selector);
        return 2;
    }
    l->first = at;
    for (++at; at < l->last && l->view.rows[at].parent >= l->first; ++at) {
    }
    l->last = at;
    return 0;
}

int q_source_open(q_sources* s, const char* locator, char* err, size_t cap) {
    static char dir[QS_PATH], real_dir[QS_PATH], real[QS_PATH];
    qs_loaded*  l;
    q_entry     e;
    int         regular = 0, rc;

    if (loaded(s, locator) != NULL) {
        return 0;
    }
    if (s->count == Q_PLAN_RELATIONS) {
        (void)cf_fmt(err, cap, "source(): more documents than the limit");
        return 2;
    }
    rc = q_source_locator(locator, &e, err, cap);
    if (rc == 0 && (!here(dir, sizeof dir) ||
                    !resolve(dir, real_dir, sizeof real_dir, &regular))) {
        (void)cf_fmt(err, cap, "source(): cannot name the directory the tool runs in");
        rc = 2;
    }
    if (rc == 0 && !resolve(e.locator, real, sizeof real, &regular)) {
        (void)cf_fmt(err, cap, "source(): cannot open '%s'", e.locator);
        rc = 2;
    }
    if (rc == 0 && !under(real, real_dir, 0)) {
        rc = outside(locator, err, cap);
    }
    if (rc == 0 && !regular) {
        (void)cf_fmt(err, cap, "source(): '%s' is not a file", e.locator);
        rc = 2;
    }
    if (rc == 0) {
        l  = &s->l[s->count];
        rc = q_view_read(&l->view, e.locator, real, Q_STAGING_BYTES - s->b->staged,
                         s->b->lim, err, cap);
        if (rc == 0) {
            rc = select_rows(l, &e, err, cap);
        }
        if (rc == 0) {
            l->locator = (char*)malloc(strlen(locator) + 1u);
            if (l->locator == NULL) {
                (void)cf_fmt(err, cap, "no room for the sources");
                rc = 2;
            }
        }
        if (rc == 0) {
            memcpy(l->locator, locator, strlen(locator) + 1u);
            /* The view stays to the end of the run: it is staging. */
            s->b->staged += l->view.held;
            ++s->count;
        } else {
            q_view_free(&l->view);
        }
    }
    q_entry_free(&e);
    return rc;
}

/* ------------------------------------------------------------------ *
 * The virtual table: (path, type, value, present), and the locator as its
 * hidden argument
 * ------------------------------------------------------------------ */

#define QS_LOCATOR 4 /* the hidden column */

typedef struct qs_table {
    sqlite3_vtab base;
    q_sources*   s;
} qs_table;

typedef struct qs_cursor {
    sqlite3_vtab_cursor base;
    const qs_loaded*    l;
    long                at;
} qs_cursor;

static int qs_connect(sqlite3* db, void* aux, int argc, const char* const* argv,
                      sqlite3_vtab** out, char** msg) {
    qs_table* t;
    int       rc;

    (void)argc;
    (void)argv;
    (void)msg;
    rc = sqlite3_declare_vtab(db, "CREATE TABLE x(path TEXT, type TEXT, value, "
                                  "present INTEGER, locator HIDDEN)");
    if (rc != SQLITE_OK) {
        return rc;
    }
    t = (qs_table*)sqlite3_malloc((int)sizeof *t);
    if (t == NULL) {
        return SQLITE_NOMEM;
    }
    memset(t, 0, sizeof *t);
    t->s = (q_sources*)aux;
    *out = &t->base;
    return SQLITE_OK;
}

static int qs_disconnect(sqlite3_vtab* t) {
    sqlite3_free(t);
    return SQLITE_OK;
}

static int qs_best_index(sqlite3_vtab* t, sqlite3_index_info* info) {
    int i;

    (void)t;
    for (i = 0; i < info->nConstraint; ++i) {
        if (info->aConstraint[i].iColumn == QS_LOCATOR &&
            info->aConstraint[i].op == SQLITE_INDEX_CONSTRAINT_EQ &&
            info->aConstraint[i].usable) {
            info->aConstraintUsage[i].argvIndex = 1;
            info->aConstraintUsage[i].omit      = 1;
            info->estimatedCost                 = 1000.0;
            return SQLITE_OK;
        }
    }
    return SQLITE_CONSTRAINT;
}

static int qs_open(sqlite3_vtab* t, sqlite3_vtab_cursor** out) {
    qs_cursor* c = (qs_cursor*)sqlite3_malloc((int)sizeof *c);

    (void)t;
    if (c == NULL) {
        return SQLITE_NOMEM;
    }
    memset(c, 0, sizeof *c);
    *out = &c->base;
    return SQLITE_OK;
}

static int qs_close(sqlite3_vtab_cursor* c) {
    sqlite3_free(c);
    return SQLITE_OK;
}

static int qs_filter(sqlite3_vtab_cursor* cur, int num, const char* str, int argc,
                     sqlite3_value** argv) {
    qs_cursor*  c       = (qs_cursor*)cur;
    q_sources*  s       = ((qs_table*)cur->pVtab)->s;
    const char* locator = NULL;
    char        err[512];

    (void)num;
    (void)str;
    if (argc == 1) {
        locator = (const char*)sqlite3_value_text(argv[0]);
    }
    if (locator == NULL) {
        (void)cf_fmt(err, sizeof err, "source(): no locator");
    } else if (q_source_open(s, locator, err, sizeof err) == 0) {
        c->l = loaded(s, locator);
        if (c->l != NULL) {
            c->at = c->l->first;
            return SQLITE_OK;
        }
        /* Never an empty relation in a document's place. */
        (void)cf_fmt(err, sizeof err, "source(): '%s' was not kept", locator);
    }
    sqlite3_free(cur->pVtab->zErrMsg);
    cur->pVtab->zErrMsg = sqlite3_mprintf("%s", err);
    return SQLITE_ERROR;
}

static int qs_next(sqlite3_vtab_cursor* c) {
    ++((qs_cursor*)c)->at;
    return SQLITE_OK;
}

static int qs_eof(sqlite3_vtab_cursor* cur) {
    const qs_cursor* c = (const qs_cursor*)cur;

    return c->l == NULL || c->at >= c->l->last;
}

/* A node's value in its own SQL type, as bind_node_value stages it. */
static void result_value(sqlite3_context* ctx, const q_node* r) {
    switch (r->type) {
    case Q_INT:
        sqlite3_result_int64(ctx, (sqlite3_int64)r->value.u.i);
        return;
    case Q_BOOL:
        sqlite3_result_int(ctx, r->value.u.b ? 1 : 0);
        return;
#if CF_WITH_REAL
    case Q_REAL:
        sqlite3_result_double(ctx, r->value.u.r);
        return;
#endif
    case Q_STRING:
        sqlite3_result_text(ctx, r->value.u.t.p, (int)r->value.u.t.n, SQLITE_TRANSIENT);
        return;
#if !CF_WITH_REAL
    case Q_REAL:
#endif
    case Q_TABLE:
    case Q_ARRAY:
    case Q_NULL:
    case Q_BINARY:
        break;
    }
    sqlite3_result_null(ctx);
}

static int qs_column(sqlite3_vtab_cursor* cur, sqlite3_context* ctx, int col) {
    const qs_cursor* c = (const qs_cursor*)cur;
    const q_node*    r = &c->l->view.rows[c->at];

    switch (col) {
    case 0:
        sqlite3_result_text(ctx, r->path, -1, SQLITE_TRANSIENT);
        break;
    case 1:
        sqlite3_result_text(ctx, q_type_name(r->type), -1, SQLITE_STATIC);
        break;
    case 2:
        result_value(ctx, r);
        break;
    case 3:
        sqlite3_result_int(ctx, 1);
        break;
    default:
        sqlite3_result_text(ctx, c->l->locator, -1, SQLITE_TRANSIENT);
        break;
    }
    return SQLITE_OK;
}

static int qs_rowid(sqlite3_vtab_cursor* c, sqlite3_int64* id) {
    *id = ((const qs_cursor*)c)->at;
    return SQLITE_OK;
}

q_sources* q_sources_new(sqlite3* db, q_budget* b, char* err, size_t cap) {
    static sqlite3_module module; /* eponymous: no xCreate */
    q_sources*            s = (q_sources*)calloc(1, sizeof *s);

    if (s == NULL) {
        (void)cf_fmt(err, cap, "no room for the sources");
        return NULL;
    }
    s->b               = b;
    module.xConnect    = qs_connect;
    module.xBestIndex  = qs_best_index;
    module.xDisconnect = qs_disconnect;
    module.xOpen       = qs_open;
    module.xClose      = qs_close;
    module.xFilter     = qs_filter;
    module.xNext       = qs_next;
    module.xEof        = qs_eof;
    module.xColumn     = qs_column;
    module.xRowid      = qs_rowid;
    if (sqlite3_create_module(db, Q_SOURCE_FUNCTION, &module, s) != SQLITE_OK) {
        (void)cf_fmt(err, cap, "%s", sqlite3_errmsg(db));
        free(s);
        return NULL;
    }
    return s;
}

void q_sources_free(q_sources* s) {
    size_t i;

    if (s == NULL) {
        return;
    }
    for (i = 0; i < s->count; ++i) {
        free(s->l[i].locator);
        q_view_free(&s->l[i].view);
    }
    free(s);
}
