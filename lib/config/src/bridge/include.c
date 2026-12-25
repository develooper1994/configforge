/*
 * include.c - "$include" and "$import" in a file's own syntax (Y-42, D-228). C89.
 *
 * A scalar member named `$include` or `$import` with a text value, in any
 * table, names another document. The flattener calls the hook (flatten.c)
 * before it builds the member's key; the hook reads the document it names
 * and feeds its events to the same flattener, at the member's place, so a
 * key arrives exactly as if the document had been written there: at the
 * source's rank, in document order, the later occurrence winning, counted
 * by the including document's decode budget (D-82).
 *
 * The syntax is a plain key of each format, so every other tool still reads
 * the file; reading other files is a choice (off by default), because a
 * configuration that makes the library open files is a security decision
 * (docs/Safety.md). What the file loader may reach is bounded by a root
 * (a lexical check: symbolic links are not resolved) and by a depth; a
 * cycle is always refused.
 */

#include "format_choice.h"
#include "unpack.h"

#include "configforge/configforge.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_platform.h"
#include "configforge/cf_platform_file.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include <stdarg.h>
#include <stddef.h>
#include <string.h>

static cf_bool inc_sep(char c) {
#if CF_PLATFORM_WIN32
    return (c == '/' || c == '\\') ? CF_TRUE : CF_FALSE;
#else
    return (c == '/') ? CF_TRUE : CF_FALSE;
#endif
}

cf_bool cfi_path_is_cfx(const char* path) {
    const char* base;
    const char* p;
    const char* last = NULL;
    const char* prev = NULL;

    if (path == NULL) {
        return CF_FALSE;
    }
    base = path;
    for (p = path; *p != '\0'; ++p) {
        if (inc_sep(*p) != CF_FALSE) {
            base = p + 1;
            last = NULL;
            prev = NULL;
        } else if (*p == '.') {
            prev = last;
            last = p;
        } else {
            /* every other case needs nothing */
        }
    }
    return ((last != NULL) && (prev != NULL) && (prev > base) &&
            ((size_t)(last - prev) == 4u) && (memcmp(prev, ".cfx", 4) == 0) &&
            (last[1] != '\0'))
               ? CF_TRUE
               : CF_FALSE;
}

#if CF_WITH_INCLUDE

/* The deepest a chain of documents goes whatever the option says (0 is
   "unlimited", and a chain is C recursion: this keeps it off the end of the
   stack). */
#define INC_HARD_DEPTH 256u

/* A document being read: the chain of them is the stack of resolved names
   a cycle is found in, and lives on the C stack of the reads. */
typedef struct inc_frame {
    const struct inc_frame* up;
    const char*             name;
} inc_frame;

typedef struct inc_seg {
    const char* p;
    size_t      n;
} inc_seg;

struct cfi_include {
    cfi_include_opts*        io;
    cf_flatten*              f;
    cf_arena*                ar;
    cf_flatten_hook          hook;
    cf_include_loader        file_loader; /* the default loader; its ctx is this */
    const cf_include_loader* loader;
    const char*      root; /* normalised; NULL: a document in memory with no root */
    const inc_frame* cur;
    size_t           depth;
    const char**     files;
    size_t           nfiles;
    size_t           cap;
    cf_bool          failed; /* `err` holds the refusal */
    cf_error         err;    /* the refusal, naming the member */
    cf_error         derr;   /* what a loader or a reader said */
};

/* ------------------------------------------------------------------ *
 * Names
 * ------------------------------------------------------------------ */

static cf_bool inc_alpha(char c) {
    return (((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z'))) ? CF_TRUE
                                                                      : CF_FALSE;
}

/* `scheme://...`: a reference this build does not read. A drive (C:\x) is
   no scheme. */
static cf_bool inc_scheme(const char* ref) {
    size_t i = 0;

    if (!inc_alpha(ref[0])) {
        return CF_FALSE;
    }
    while (inc_alpha(ref[i]) || ((ref[i] >= '0') && (ref[i] <= '9')) ||
           (ref[i] == '+') || (ref[i] == '-') || (ref[i] == '.')) {
        ++i;
    }
    return ((i >= 2u) && (ref[i] == ':') && (ref[i + 1u] == '/') &&
            (ref[i + 2u] == '/'))
               ? CF_TRUE
               : CF_FALSE;
}

/* A leading separator, a drive or a UNC prefix: the file loader never
   follows one. */
static cf_bool inc_absolute(const char* ref) {
    if (inc_sep(ref[0]) != CF_FALSE) {
        return CF_TRUE;
    }
#if CF_PLATFORM_WIN32
    if (inc_alpha(ref[0]) && ref[1] == ':') {
        return CF_TRUE;
    }
#endif
    return CF_FALSE;
}

/* The length of the prefix that is no component: a drive on Windows. */
static size_t inc_prefix(const char* s) {
#if CF_PLATFORM_WIN32
    if (inc_alpha(s[0]) && s[1] == ':') {
        return 2;
    }
#else
    (void)s;
#endif
    return 0;
}

/* `s` made lexical: the separators '/', `.` and `..` collapsed, a `..` that
   leaves a relative path kept, one that leaves the root dropped. The empty
   text is the current directory. From the arena; NULL when it is full. */
static char* inc_norm(cf_arena* ar, const char* s) {
    size_t  n   = strlen(s);
    size_t  pre = inc_prefix(s);
    size_t  i;
    size_t  len    = 0;
    cf_bool abs    = CF_FALSE;
    char*   out    = (char*)cf_arena_alloc(ar, n + 4u);
    size_t* starts = (size_t*)cf_arena_alloc(ar, ((n / 2u) + 2u) * sizeof(size_t));

    if ((out == NULL) || (starts == NULL)) {
        return NULL;
    }
    (void)memcpy(out, s, pre);
    len = pre;
    i   = pre;
    if ((i < n) && inc_sep(s[i])) {
        abs        = CF_TRUE;
        out[len++] = '/';
        while ((i < n) && inc_sep(s[i])) {
            ++i;
        }
    }
    {
        size_t base = len; /* what the components follow */
        size_t top  = 0;

        while (i < n) {
            size_t b = i;
            size_t clen;

            while ((i < n) && !inc_sep(s[i])) {
                ++i;
            }
            clen = i - b;
            while ((i < n) && inc_sep(s[i])) {
                ++i;
            }
            if ((clen == 1u) && (s[b] == '.')) {
                continue;
            }
            if ((clen == 2u) && (s[b] == '.') && (s[b + 1u] == '.')) {
                if ((top > 0u) && !(((len - starts[top - 1u]) == 2u) &&
                                    (out[starts[top - 1u]] == '.') &&
                                    (out[starts[top - 1u] + 1u] == '.'))) {
                    len = starts[--top];
                    if (top > 0u) {
                        --len; /* the separator before it */
                    }
                    continue;
                }
                if (abs != CF_FALSE) {
                    continue;
                }
            }
            if (len > base) {
                out[len++] = '/';
            }
            starts[top++] = len;
            (void)memcpy(out + len, s + b, clen);
            len += clen;
        }
    }
    out[len] = '\0';
    return out;
}

/* The directory of a normalised name, normalised: "" for none. */
static char* inc_dir(cf_arena* ar, const char* norm) {
    size_t n   = strlen(norm);
    size_t k   = n;
    size_t pre = inc_prefix(norm);

    while ((k > pre) && (norm[k - 1u] != '/')) {
        --k;
    }
    if ((k <= (pre + 1u)) && (k > pre) && (norm[pre] == '/')) {
        return cf_arena_dup(ar, norm, pre + 1u); /* the root itself */
    }
    if (k > pre) {
        --k; /* the separator */
    }
    return cf_arena_dup(ar, norm, k);
}

static cf_bool inc_same(const char* a, const char* b, size_t n) {
    size_t i;

    for (i = 0; i < n; ++i) {
#if CF_PLATFORM_WIN32
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') {
            x = (char)(x + ('a' - 'A'));
        }
        if (y >= 'A' && y <= 'Z') {
            y = (char)(y + ('a' - 'A'));
        }
        if (x != y) {
            return CF_FALSE;
        }
#else
        if (a[i] != b[i]) {
            return CF_FALSE;
        }
#endif
    }
    return CF_TRUE;
}

/* Whether `p` starts with a step up. */
static cf_bool inc_up(const char* p) {
    return ((p[0] == '.') && (p[1] == '.') && ((p[2] == '\0') || (p[2] == '/')))
               ? CF_TRUE
               : CF_FALSE;
}

/* Whether the normalised `p` lies below the normalised `root`. Of the
   path as written: a link that points out of the directory is the
   operator's choice (docs/Safety.md). */
static cf_bool inc_under(const char* root, const char* p) {
    size_t rl = strlen(root);
    size_t pl = strlen(p);

    if (rl == 0u) { /* the current directory: anything relative that stays */
        if (inc_absolute(p) != CF_FALSE) { /* a drive is absolute there too */
            return CF_FALSE;
        }
        return inc_up(p) ? CF_FALSE : CF_TRUE;
    }
    if ((pl <= rl) || !inc_same(root, p, rl)) {
        return CF_FALSE;
    }
    if (root[rl - 1u] != '/') {
        if (p[rl] != '/') {
            return CF_FALSE;
        }
        ++rl;
    }
    /* A root of ".." is where "../../x" starts, too, and that is above it. */
    return inc_up(p + rl) ? CF_FALSE : CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * Refusals (D-223): the including file, the line of the member, the
 * reference as written. A document's text is never quoted.
 * ------------------------------------------------------------------ */

static cf_bool inc_fail(cfi_include* inc, cf_code code, int reason, const char* from,
                        unsigned line, const char* fmt, ...) {
    char    tmp[CF_MESSAGE_MAX];
    va_list ap;

    if (inc->failed != CF_FALSE) {
        return CF_FALSE;
    }
    va_start(ap, fmt);
    (void)cf_vfmt(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    (void)cf_error_set(&inc->err, code, NULL, from, "%s:%u: %s", from, line, tmp);
    cf_error_place(&inc->err, reason, line, 0);
    inc->failed = CF_TRUE;
    return CF_FALSE;
}

/* What a loader said (in derr), as this member's refusal. */
static cf_bool inc_adopt(cfi_include* inc, const char* from, unsigned line) {
    char tmp[CF_MESSAGE_MAX];

    if (inc->failed != CF_FALSE) {
        return CF_FALSE;
    }
    (void)cf_fmt(tmp, sizeof tmp, "%s", inc->derr.message);
    (void)cf_error_set(&inc->err, (cf_code)inc->derr.code, NULL, from, "%s:%u: %s",
                       from, line, tmp);
    cf_error_place(&inc->err, inc->derr.reason, line, 0);
    inc->failed = CF_TRUE;
    return CF_FALSE;
}

/* The names from `fr` down to the document being read, outermost first,
   stopping above `stop`. */
static void inc_chain(const inc_frame* fr, const inc_frame* stop, char* buf,
                      size_t cap) {
    if ((fr == NULL) || (fr == stop)) {
        return;
    }
    inc_chain(fr->up, stop, buf, cap);
    (void)cf_fmt_append(buf, cap, strlen(buf), "%s%s", (buf[0] != '\0') ? " -> " : "",
                        fr->name);
}

/* ------------------------------------------------------------------ *
 * The file loader
 * ------------------------------------------------------------------ */

static cf_bool inc_outside(cfi_include* inc, cf_error* err, const char* ref) {
    return cf_error_set(
        err, CF_E_SOURCE, NULL, ref,
        "'%s' is outside the directory this file may include from (%s)", ref,
        ((inc->root != NULL) && (inc->root[0] != '\0')) ? inc->root : ".");
}

static cf_bool inc_file_load(void* ctx, const char* from, const char* ref, cf_arena* ar,
                             cf_blob* out, const char** name, cf_error* err) {
    cfi_include* inc = (cfi_include*)ctx;
    const char*  base;
    char*        joined;
    const char*  norm;
    size_t       bl;
    cf_arena*    ks = inc->ar;

    if (ref[0] == '\0') {
        return cf_error_set(err, CF_E_SOURCE, NULL, ref,
                            "an empty name includes nothing");
    }
    if (inc_scheme(ref) != CF_FALSE) {
        return cf_error_set(
            err, CF_E_SOURCE, NULL, ref,
            "'%s': this build reads only files; a cf_include_loader can "
            "add others",
            ref);
    }
    if (inc_absolute(ref) != CF_FALSE) {
        return inc_outside(inc, err, ref);
    }
    if ((inc->depth == 0u) && inc->io->in_memory) {
        if (inc->root == NULL) {
            return cf_error_set(err, CF_E_CAPABILITY, NULL, ref,
                                "a document held in memory has no directory to include "
                                "from; set root");
        }
        base = cf_arena_dup(ks, inc->root, strlen(inc->root));
    } else {
        const char* nf = inc_norm(ks, from);
        base           = (nf != NULL) ? inc_dir(ks, nf) : NULL;
    }
    if (base == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, ref, "no room to read '%s'", ref);
    }
    bl     = strlen(base);
    joined = (char*)cf_arena_alloc(ks, bl + strlen(ref) + 2u);
    if (joined == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, ref, "no room to read '%s'", ref);
    }
    (void)memcpy(joined, base, bl);
    joined[bl] = '\0';
    if ((bl > 0u) && (joined[bl - 1u] != '/')) {
        joined[bl++] = '/';
    }
    (void)memcpy(joined + bl, ref, strlen(ref) + 1u);
    norm = inc_norm(ks, joined);
    if (norm == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, ref, "no room to read '%s'", ref);
    }
    if ((norm[0] == '\0') || !inc_under((inc->root != NULL) ? inc->root : "", norm)) {
        return inc_outside(inc, err, ref);
    }
    if (((inc->io->flags & CF_TRUSTED_DIR) != 0u) &&
        !cf_platform_file_trusted(inc->root, norm, err)) {
        return CF_FALSE;
    }
    if (!cf_file_read_stable(out, ar, norm, 0, NULL, NULL, err)) {
        return CF_FALSE;
    }
    out->name = norm;
    *name     = norm;
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * The part of a document: a JSON Pointer (RFC 6901)
 * ------------------------------------------------------------------ */

typedef struct inc_level {
    cf_bool is_array;
    cf_u32  next; /* the index of the next element of an array */
} inc_level;

/* The adapter between a reader and the flattener: the reader's events
   below the part the pointer addresses, minus the pointer's own path, are
   passed on; everything else is dropped. With no pointer, the document
   itself, less its root table. */
typedef struct inc_adapter {
    cf_doc_sink        sink;
    cfi_include*       inc;
    const cf_doc_sink* up;
    const inc_seg*     segs;
    size_t             nseg;
    inc_level*         lv;
    size_t             depth;   /* containers open in the document */
    size_t             matched; /* segments matched on the way down */
    size_t             fwd;     /* the depth of the part, while its events pass on */
    size_t             skip;    /* containers open in a branch that does not match */
    cf_bool            done;
    cf_bool            found;
    cf_bool     tarray; /* the part is an array: its elements are named by index */
    cf_u32      tidx;
    char*       text;
    size_t      text_cap;
    const char* ptr; /* as written, for messages */
    const char* from;
    unsigned    line;
} inc_adapter;

static cf_bool inc_pointer(cfi_include* inc, const char* from, unsigned line,
                           const char* ptr, inc_seg** out, size_t* nseg) {
    size_t   n = strlen(ptr);
    size_t   i;
    size_t   count = 0;
    size_t   k     = 0;
    inc_seg* segs;
    char*    buf;
    size_t   limit = cfi_ks_key_limit(inc->f->ks);

    *out  = NULL;
    *nseg = 0;
    if (n == 0u) {
        return CF_TRUE;
    }
    if (ptr[0] != '/') {
        return inc_fail(inc, CF_E_SOURCE, CF_REASON_SYNTAX, from, line,
                        "'%s' is not a JSON Pointer: it is empty or starts with '/'",
                        ptr);
    }
    for (i = 0; i < n; ++i) {
        if (ptr[i] == '/') {
            ++count;
        }
    }
    segs = (inc_seg*)cf_arena_alloc(inc->ar, count * sizeof(inc_seg));
    buf  = (char*)cf_arena_alloc(inc->ar, n + 1u);
    if ((segs == NULL) || (buf == NULL)) {
        return inc_fail(inc, CF_E_MEMORY, CF_REASON_STORAGE, from, line,
                        "no room to read '%s'", ptr);
    }
    i = 1;
    while (i <= n) {
        size_t start = k;

        while ((i < n) && (ptr[i] != '/')) {
            if (ptr[i] == '~') {
                if (((i + 1u) < n) && (ptr[i + 1u] == '1')) {
                    buf[k++] = '/';
                } else if (((i + 1u) < n) && (ptr[i + 1u] == '0')) {
                    buf[k++] = '~';
                } else {
                    return inc_fail(inc, CF_E_SOURCE, CF_REASON_SYNTAX, from, line,
                                    "'%s' is not a JSON Pointer: '~' is followed by 0 "
                                    "or 1",
                                    ptr);
                }
                i += 2u;
            } else {
                buf[k++] = ptr[i++];
            }
        }
        buf[k]        = '\0';
        segs[*nseg].p = buf + start;
        segs[*nseg].n = k - start;
        if ((memchr(buf + start, '.', k - start) != NULL) ||
            !cfi_key_valid_n(buf + start, k - start, limit)) {
            return inc_fail(inc, CF_E_KEY, CF_REASON_KEY, from, line,
                            "'%s' in '%s' is not a valid key", buf + start, ptr);
        }
        ++*nseg;
        ++k;
        ++i; /* the '/' */
    }
    *out = segs;
    return CF_TRUE;
}

/* Whether the member `name` (n bytes) of the container at this level is
   the segment the pointer asks for there. */
static cf_bool ad_step(inc_adapter* a, const char* name, size_t n) {
    inc_level*     lv  = &a->lv[a->matched];
    const inc_seg* seg = &a->segs[a->matched];
    if (lv->is_array != CF_FALSE) {
        char   idx[CF_I64_DIGITS];
        size_t k = cf_u64_to_text((cf_u64)lv->next, idx, sizeof idx);
        ++lv->next;
        return ((k == seg->n) && (memcmp(idx, seg->p, k) == 0)) ? CF_TRUE : CF_FALSE;
    }
    return ((name != NULL) && (n == seg->n) && (memcmp(name, seg->p, n) == 0))
               ? CF_TRUE
               : CF_FALSE;
}

/* The name of the next child of a part that is an array. */
static const char* ad_index(inc_adapter* a, char* idx, size_t cap, size_t* n) {
    *n = cf_u64_to_text((cf_u64)a->tidx, idx, cap);
    ++a->tidx;
    return idx;
}

static cf_bool ad_open(inc_adapter* a, const char* name, size_t n, cf_bool is_array) {
    char idx[CF_I64_DIGITS];

    if (a->fwd != 0u) {
        cf_bool ok;
        if ((a->depth == a->fwd) && a->tarray) {
            name = ad_index(a, idx, sizeof idx, &n);
        }
        ok = is_array ? a->up->begin_array(a->up->ctx, name, n)
                      : a->up->begin_table(a->up->ctx, name, n);
        if (ok != CF_FALSE) {
            ++a->depth;
        }
        return ok;
    }
    if (a->done || (a->skip != 0u)) {
        ++a->skip;
        return CF_TRUE;
    }
    if (a->depth == 0u) { /* the document's own table */
        if (is_array != CF_FALSE) {
            return inc_fail(a->inc, CF_E_SOURCE, CF_REASON_TOP_LEVEL, a->from, a->line,
                            "a document that is not a table has no keys to include");
        }
        a->depth          = 1;
        a->lv[0].is_array = CF_FALSE;
        a->lv[0].next     = 0;
        if (a->nseg == 0u) {
            a->fwd    = 1;
            a->tarray = CF_FALSE;
        }
        return CF_TRUE;
    }
    if (!ad_step(a, name, n)) {
        a->skip = 1;
        return CF_TRUE;
    }
    ++a->matched;
    ++a->depth;
    a->lv[a->matched].is_array = is_array;
    a->lv[a->matched].next     = 0;
    if (a->matched == a->nseg) {
        a->fwd    = a->depth;
        a->tarray = is_array;
        a->tidx   = 0;
    }
    return CF_TRUE;
}

static cf_bool ad_table(void* ctx, const char* name, size_t n) {
    return ad_open((inc_adapter*)ctx, name, n, CF_FALSE);
}

static cf_bool ad_array(void* ctx, const char* name, size_t n) {
    return ad_open((inc_adapter*)ctx, name, n, CF_TRUE);
}

static cf_bool ad_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* at) {
    inc_adapter* a = (inc_adapter*)ctx;
    char         idx[CF_I64_DIGITS];

    if (a->fwd != 0u) {
        if ((a->depth == a->fwd) && a->tarray) {
            name = ad_index(a, idx, sizeof idx, &n);
        }
        return a->up->scalar(a->up->ctx, name, n, v, textual, at);
    }
    if (a->done || (a->skip != 0u)) {
        return CF_TRUE;
    }
    if (a->depth == 0u) {
        return inc_fail(a->inc, CF_E_SOURCE, CF_REASON_TOP_LEVEL, a->from, a->line,
                        "a document that is not a table has no keys to include");
    }
    if (ad_step(a, name, n) && ((a->matched + 1u) == a->nseg)) {
        return inc_fail(a->inc, CF_E_SOURCE, CF_REASON_STRUCTURE, a->from, a->line,
                        "'%s' in '%s' is a value; $import takes a part that has keys",
                        a->ptr, a->inc->cur->name);
    }
    return CF_TRUE;
}

/* A number with its literal (D-241): passed on with it where ad_scalar
   passes a value on; anywhere else it is ad_scalar's, which needs no
   literal to step or to refuse. */
static cf_bool ad_number(void* ctx, const char* name, size_t n, const cf_value* v,
                         const char* text, size_t len, const cf_loc* at) {
    inc_adapter* a = (inc_adapter*)ctx;
    char         idx[CF_I64_DIGITS];

    if (a->fwd == 0u) {
        return ad_scalar(ctx, name, n, v, CF_FALSE, at);
    }
    if ((a->depth == a->fwd) && a->tarray) {
        name = ad_index(a, idx, sizeof idx, &n);
    }
    return cf_sink_number(a->up, name, n, v, text, len, at);
}

static cf_bool ad_end(void* ctx) {
    inc_adapter* a = (inc_adapter*)ctx;

    if (a->fwd != 0u) {
        if (a->depth == a->fwd) { /* the part ends */
            if (a->tarray != CF_FALSE) {
                cf_value total;
                cf_value_int(&total, (cf_i64)a->tidx);
                if (!a->up->scalar(a->up->ctx, "count", 5, &total, CF_FALSE, NULL)) {
                    return CF_FALSE;
                }
            }
            a->fwd   = 0;
            a->done  = CF_TRUE;
            a->found = CF_TRUE;
        } else if (!a->up->end(a->up->ctx)) {
            return CF_FALSE;
        } else {
            /* every other case needs nothing */
        }
        --a->depth;
        a->matched = (a->depth > 0u) ? (a->depth - 1u) : 0u;
        return CF_TRUE;
    }
    if (a->skip != 0u) {
        --a->skip;
        return CF_TRUE;
    }
    if (a->depth > 0u) {
        --a->depth;
    }
    a->matched = (a->depth > 0u) ? (a->depth - 1u) : 0u;
    return CF_TRUE;
}

static char* ad_text(void* ctx, size_t n) {
    inc_adapter* a = (inc_adapter*)ctx;
    cf_flatten*  f = a->inc->f;

    if ((f->ks->text_limit != 0u) && (n > (f->ks->text_limit + 1u))) {
        f->over_text = CF_TRUE;
        return NULL;
    }
    if (n > a->text_cap) {
        size_t cap = (a->text_cap == 0u) ? 256u : a->text_cap;
        char*  text;

        while (cap < n) {
            if (cap > ((size_t)-1 / 2u)) {
                cap = n;
                break;
            }
            cap *= 2u;
        }
        text = (char*)cf_arena_alloc(a->inc->ar, cap);
        if (text == NULL) {
            return NULL;
        }
        a->text     = text;
        a->text_cap = cap;
    }
    return a->text;
}

static void* ad_work(void* ctx, size_t n) {
    inc_adapter* a = (inc_adapter*)ctx;

    return (a->up->reserve_work != NULL) ? a->up->reserve_work(a->up->ctx, n) : NULL;
}

/* ------------------------------------------------------------------ *
 * One document
 * ------------------------------------------------------------------ */

/* The codec the name gives, else the content's, over the recoded bytes. */
static cf_bool inc_codec(const cfi_include* inc, const cf_blob* raw,
                         const cf_codec** codec, cf_blob* text, cf_arena* bytes,
                         cf_error* err) {
    const cfi_include_opts* io = inc->io;
    unsigned                enc;
    unsigned                packing = io->flags & CF_COMPRESSED_MASK;
    cf_bool                 by_content;
    cf_bool                 packed;
    const char*             fmt;
    const char*             path;
    const char*             method;
    cfi_unpackers           own;
    cf_blob                 blob;

    /* A method named for the source is its file's own: an included one says
       for itself, unless the source takes none (D-200). */
    if (packing != CF_COMPRESSED_NONE) {
        packing = cfi_unpack_flags(CF_COMPRESSED_AUTO, NULL, io->own, io->nown, NULL,
                                   raw->name);
    }
    own.list = io->unpackers;
    own.n    = io->nunpackers;
    path     = cfi_unpack_inner(packing, &own, raw->name, &packed, bytes);
    if (path == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, raw->name, "no room to read '%s'",
                            raw->name);
    }
    *codec = cfi_bridge_codec(io->own, io->nown, NULL, path);
    fmt    = (*codec == NULL) ? cfi_bridge_format(NULL, path) : NULL;
    if (fmt != NULL) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, raw->name,
                            "source '%s' requires %s support; this build was compiled "
                            "without %s",
                            raw->name, fmt, cf_format_option(fmt));
    }
    if ((*codec != NULL) && (((*codec)->caps & CF_CODEC_READ) == 0u)) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, raw->name,
                            "format '%s' can be written but not read", (*codec)->name);
    }
    return (cfi_unpack(packing, &own, raw, &blob, &method, bytes, err) &&
            cfi_source_text(io->flags, io->own, io->nown, codec, &blob, text, &enc,
                            &by_content, bytes, err))
               ? CF_TRUE
               : CF_FALSE;
}

/* The reader's events through the adapter into the flattener. */
static cf_bool inc_decode(cfi_include* inc, const char* from, unsigned line,
                          const cf_codec* codec, const cf_blob* text, const char* ptr,
                          cf_arena* bytes) {
    inc_adapter ad;
    inc_seg*    segs;
    size_t      nseg;
    cf_bool     ok;
    cf_flatten* f = inc->f;

    if (!inc_pointer(inc, from, line, ptr, &segs, &nseg)) {
        return CF_FALSE;
    }
    (void)memset(&ad, 0, sizeof ad);
    ad.lv = (inc_level*)cf_arena_calloc(inc->ar, (nseg + 1u) * sizeof(inc_level));
    if (ad.lv == NULL) {
        return inc_fail(inc, CF_E_MEMORY, CF_REASON_STORAGE, from, line,
                        "no room to read a document");
    }
    ad.inc  = inc;
    ad.up   = cf_flatten_sink(f);
    ad.segs = segs;
    ad.nseg = nseg;
    ad.ptr  = ptr;
    ad.from = from;
    ad.line = line;

    ad.sink.size         = sizeof(cf_doc_sink);
    ad.sink.begin_table  = ad_table;
    ad.sink.begin_array  = ad_array;
    ad.sink.scalar       = ad_scalar;
    ad.sink.end          = ad_end;
    ad.sink.ctx          = &ad;
    ad.sink.reserve_text = ad_text;
    ad.sink.reserve_work = ad_work;
    ad.sink.key_limit    = ad.up->key_limit;
    ad.sink.number       = ad_number;
    ad.sink.numbers      = cfi_sink_numbers(ad.up) | CF_SINK_TEXT_LENT;

    cf_error_clear(&inc->derr);
    ok = cfi_flatten_read(f->ks, codec, text, &ad.sink, &inc->derr, bytes);
    if (!ok) {
        if (!inc->failed && !f->failed && !f->overflow && !f->over_key &&
            !f->over_text && !f->over_budget && !cfi_arena_refused(f->ks->arena)) {
            /* The reader's own refusal of the document: it names the
               included file and the line already. */
            cf_error_copy(&inc->err, &inc->derr);
            inc->failed = CF_TRUE;
        }
        return CF_FALSE;
    }
    if (inc->failed != CF_FALSE) {
        return CF_FALSE;
    }
    if ((nseg > 0u) && !ad.found) {
        return inc_fail(inc, CF_E_SOURCE, CF_REASON_STRUCTURE, from, line,
                        "'%s' matches nothing in '%s'", ptr, inc->cur->name);
    }
    return CF_TRUE;
}

static cf_bool inc_note(cfi_include* inc, const char* name) {
    size_t i;

    for (i = 0; i < inc->nfiles; ++i) {
        if (strcmp(inc->files[i], name) == 0) {
            return CF_TRUE;
        }
    }
    if (inc->nfiles == inc->cap) {
        size_t       cap = (inc->cap == 0u) ? 8u : (inc->cap * 2u);
        const char** grown =
            (const char**)cf_arena_alloc(inc->ar, cap * sizeof(const char*));

        if (grown == NULL) {
            return CF_FALSE;
        }
        if (inc->nfiles > 0u) {
            (void)memcpy((void*)grown, (const void*)inc->files,
                         inc->nfiles * sizeof(char*));
        }
        inc->files = grown;
        inc->cap   = cap;
    }
    inc->files[inc->nfiles++] = name;
    return CF_TRUE;
}

/* Raw bytes and what they name, then the cycle and the depth. */
static cf_bool inc_check(cfi_include* inc, const char* from, unsigned line,
                         const char* name) {
    const inc_frame* fr;
    char             chain[CF_MESSAGE_MAX];

    for (fr = inc->cur; fr != NULL; fr = fr->up) {
        if (strcmp(fr->name, name) == 0) {
            chain[0] = '\0';
            inc_chain(inc->cur, fr->up, chain, sizeof chain);
            (void)cf_fmt_append(chain, sizeof chain, strlen(chain), " -> %s", name);
            return inc_fail(inc, CF_E_SOURCE, CF_REASON_DEPTH, from, line,
                            "'%s' includes itself: %s", name, chain);
        }
    }
    return CF_TRUE;
}

static cf_bool inc_one(cfi_include* inc, const char* from, unsigned line,
                       const char* ref, const char* ptr) {
    cf_arena*       bytes;
    cf_blob         raw;
    cf_blob         text;
    const char*     real = NULL;
    const char*     name;
    const cf_codec* codec = NULL;
    inc_frame       fr;
    cf_bool         ok;

    bytes = cf_blob_arena(inc->ar);
    if (bytes == NULL) {
        return inc_fail(inc, CF_E_MEMORY, CF_REASON_STORAGE, from, line,
                        "no room to read '%s'", ref);
    }
    cf_error_clear(&inc->derr);
    raw.p    = NULL;
    raw.n    = 0;
    raw.name = NULL;
    if (!inc->loader->load(inc->loader->ctx, from, ref, bytes, &raw, &real,
                           &inc->derr)) {
        cf_blob_arena_done(bytes, inc->ar);
        return inc_adopt(inc, from, line);
    }
    name = (real != NULL) ? cf_arena_dup(inc->ar, real, strlen(real)) : NULL;
    if (name == NULL) {
        cf_blob_arena_done(bytes, inc->ar);
        return inc_fail(inc, CF_E_MEMORY, CF_REASON_STORAGE, from, line,
                        "no room to read '%s'", ref);
    }
    raw.name = name;
    if (!inc_check(inc, from, line, name)) {
        cf_blob_arena_done(bytes, inc->ar);
        return CF_FALSE;
    }
    if (!inc_note(inc, name)) {
        cf_blob_arena_done(bytes, inc->ar);
        return inc_fail(inc, CF_E_MEMORY, CF_REASON_STORAGE, from, line,
                        "no room to read '%s'", ref);
    }
    cf_error_clear(&inc->derr);
    if (!inc_codec(inc, &raw, &codec, &text, bytes, &inc->derr)) {
        cf_blob_arena_done(bytes, inc->ar);
        return inc_adopt(inc, from, line);
    }
    fr.up    = inc->cur;
    fr.name  = name;
    inc->cur = &fr;
    ++inc->depth;
    ok = inc_decode(inc, from, line, codec, &text, ptr, bytes);
    --inc->depth;
    inc->cur = fr.up;
    cf_blob_arena_done(bytes, inc->ar);
    return ok;
}

static cf_bool inc_depth_ok(cfi_include* inc, const char* from, unsigned line) {
    size_t max = inc->io->max_depth;

    if (((inc->depth + 1u) > INC_HARD_DEPTH) ||
        ((max != 0u) && ((inc->depth + 1u) > max))) {
        char chain[CF_MESSAGE_MAX];

        chain[0] = '\0';
        inc_chain(inc->cur, NULL, chain, sizeof chain);
        return inc_fail(
            inc, CF_E_SOURCE, CF_REASON_DEPTH, from, line,
            "includes nest deeper than %u: %s",
            (unsigned)(((max != 0u) && (max < INC_HARD_DEPTH)) ? max : INC_HARD_DEPTH),
            chain);
    }
    return CF_TRUE;
}

/* The hook: a member `$include` or `$import` with a text value. */
static cf_bool inc_member(void* ctx, cf_flatten* f, const char* name, size_t n,
                          const cf_value* v, const cf_loc* at) {
    cfi_include* inc    = (cfi_include*)ctx;
    cf_bool      import = (n == 7u) ? CF_TRUE : CF_FALSE;
    unsigned     line   = (at != NULL) ? at->line : 0u;
    const char*  from   = inc->cur->name;
    char*        ref;
    char*        hash;

    (void)f;
    (void)name;
    if (inc->failed != CF_FALSE) {
        return CF_FALSE;
    }
    ref = cf_arena_dup(inc->ar, v->u.t.p, v->u.t.n);
    if (ref == NULL) {
        return inc_fail(inc, CF_E_MEMORY, CF_REASON_STORAGE, from, line,
                        "no room to read an include");
    }
    hash = strchr(ref, '#');
    if (hash != NULL) {
        if (!import) {
            return inc_fail(inc, CF_E_SOURCE, CF_REASON_STRUCTURE, from, line,
                            "'$include' takes a document; use '$import' for a part");
        }
        *hash++ = '\0';
    } else {
        hash = ref + strlen(ref); /* the whole document */
    }
    if (!inc_depth_ok(inc, from, line)) {
        return CF_FALSE;
    }
    return inc_one(inc, from, line, ref, hash);
}

/* ------------------------------------------------------------------ *
 * What a source calls
 * ------------------------------------------------------------------ */

cfi_include* cfi_include_open(cf_arena* ar, cf_flatten* f, const char* path,
                              cfi_include_opts* io) {
    cfi_include* inc = (cfi_include*)cf_arena_calloc(ar, sizeof(cfi_include));
    inc_frame*   top;
    const char*  norm;

    if (inc == NULL) {
        return NULL;
    }
    top  = (inc_frame*)cf_arena_calloc(ar, sizeof(inc_frame));
    norm = (path != NULL) ? inc_norm(ar, path) : NULL;
    if ((top == NULL) || (norm == NULL)) {
        return NULL;
    }
    inc->io               = io;
    inc->f                = f;
    inc->ar               = ar;
    inc->err.size         = sizeof(cf_error);
    inc->derr.size        = sizeof(cf_error);
    top->up               = NULL;
    top->name             = norm;
    inc->cur              = top;
    inc->file_loader.size = sizeof(cf_include_loader);
    inc->file_loader.load = inc_file_load;
    inc->file_loader.ctx  = inc;
    inc->loader           = (io->loader != NULL) ? io->loader : &inc->file_loader;
    if (io->root != NULL) {
        inc->root = inc_norm(ar, io->root);
    } else if (!io->in_memory) {
        inc->root = inc_dir(ar, norm);
    } else {
        /* every other case needs nothing */
    }
    if (((io->root != NULL) || !io->in_memory) && (inc->root == NULL)) {
        return NULL;
    }
    inc->hook.kinds =
        (((io->extensions & CF_EXT_INCLUDE) != 0u) ? CF_HOOK_INCLUDE : 0u) |
        (((io->extensions & CF_EXT_IMPORT) != 0u) ? CF_HOOK_IMPORT : 0u);
    inc->hook.member = inc_member;
    inc->hook.ctx    = inc;
    f->hook          = &inc->hook;
    return inc;
}

void cfi_include_done(cfi_include* inc, cf_bool ok, cf_error* err) {
    if (ok != CF_FALSE) {
        inc->io->files  = inc->files;
        inc->io->nfiles = inc->nfiles;
    } else if (inc->failed != CF_FALSE) {
        cf_error_copy(err, &inc->err);
    } else {
        /* every other case needs nothing */
    }
}

#endif /* CF_WITH_INCLUDE */

/* ------------------------------------------------------------------ *
 * The options
 * ------------------------------------------------------------------ */

/* Parenthesize the legacy ABI symbol so its function-like macro does not expand. */
void(cf_file_source_options_init)(cf_file_source_options* o) {
    cf_file_source_options_init_sized(o, offsetof(cf_file_source_options, writable));
}

void cf_file_source_options_init_sized(cf_file_source_options* o, size_t size) {
    const size_t actual = (size > sizeof *o) ? sizeof *o : size;

    if ((o != NULL) && (actual >= offsetof(cf_file_source_options, writable))) {
        (void)memset(o, 0, actual);
        o->size         = actual;
        o->extensions   = CF_EXT_REF;
        o->max_depth    = 16;
        o->expr_max_ops = 256;
    }
}

cf_bool cf_extensions_parse(const char* text, unsigned* bits, cf_error* err) {
    unsigned    got = CF_EXT_REF;
    const char* p   = text;

    if ((text == NULL) || (bits == NULL)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, NULL,
                            "no extensions text to read");
    }
    while (*p != '\0') {
        const char* b;
        size_t      n;

        while ((*p == ' ') || (*p == ',')) {
            ++p;
        }
        b = p;
        while ((*p != '\0') && (*p != ',') && (*p != ' ')) {
            ++p;
        }
        n = (size_t)(p - b);
        if (n == 0u) {
            continue;
        }
        if ((n == 3u) && (memcmp(b, "ref", 3) == 0)) {
            continue;
        }
        if ((n == 7u) && (memcmp(b, "include", 7) == 0)) {
            got |= CF_EXT_INCLUDE;
        } else if ((n == 6u) && (memcmp(b, "import", 6) == 0)) {
            got |= CF_EXT_IMPORT;
        } else if ((n == 3u) && (memcmp(b, "all", 3) == 0)) {
            got |= CF_EXT_INCLUDE | CF_EXT_IMPORT;
        } else if ((n == 4u) && (memcmp(b, "expr", 4) == 0)) {
            got |= CF_EXT_EXPR;
        } else {
            return cf_error_set(err, CF_E_DEFINITION, NULL, NULL,
                                "unknown extension '%S': ref, include, import, expr", b,
                                n);
        }
    }
    *bits = got;
    return CF_TRUE;
}
