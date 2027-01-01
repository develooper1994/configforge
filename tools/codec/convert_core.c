/*
 * convert_core.c - the document into the target's codec, with what the
 * target cannot hold named: the tree, the passes and the replay of
 * `configforge codec convert` and `configforge codec format` (D-94),
 * behind one function, cv_convert, so a test runs the converter without
 * a process (D-109).
 *
 * The decoder's events are recorded in a tree, and the tree is walked
 * into the target's encoder in the order the target needs: a table's
 * values, then its arrays, then its tables. Events straight from the
 * decoder to the encoder would put a JSON document's later root key
 * inside an INI section, and a TOML array after a sub-table inside that
 * sub-table (the two faults lib/config/src/bridge/flatten.c's comment above
 * all_digits records), and the key space that orders them is not in the
 * serialization library, which this program links alone.
 *
 * What the target cannot hold is found before anything is written, in
 * passes over the tree, and returned as findings; nothing is dropped
 * quietly. C89.
 */

#ifndef CF_INTERNAL_API
#define CF_INTERNAL_API 1 /* CFI_ENCODE_TEXT_WRITEBACK, which is a number */
#endif

#include "../control.h"
#include "convert_tree.h"

#include "configforge/cf_text.h"

#include <stdio.h>
#include <string.h>

/* D-82's rule made the tool's (the library's CF_DECODE_* are in
   cf_flatten.h, which this program does not see): each node costs its
   name's length, its text's length and CV_NODE_COST bytes, and a
   document may cost CV_FACTOR times its size and CV_FLOOR bytes more. */
#define CV_FACTOR 64u
#define CV_FLOOR 1048576u
#define CV_NODE_COST 64u

/* The member table starts with this many slots, a power of two. */
#define CV_SLOTS 64u

/* What the passes found, in the arena. */
typedef struct cv_check {
    cf_arena*       ar;
    const cf_codec* target;
    cv_finding*     list;
    size_t          n;
    size_t          cap;
    unsigned        holds;    /* of the target, when `known` */
    size_t          max_path; /* and its reader's limits */
    size_t          max_depth;
    size_t          max_name;
    cf_bool         known; /* the table of what a format holds has the target */
    cf_bool         nomem;
} cv_check;

/* One walk into an encoder. With `check` set it is the last pass: a
   node the encoder refuses is a finding and is left out; without, a
   refusal is a bug. */
typedef struct cv_out {
    cf_doc_sink*     sink;
    cv_check*        check;
    size_t           non_text;
    size_t           rounded;
    const cf_codec*  target;
    cf_encoder_head* head; /* of an encoder that can write a word bare, or NULL */
    cf_bool          failed;
    cf_loc           none;
} cv_out;

/* ------------------------------------------------------------------ *
 * The tree
 * ------------------------------------------------------------------ */

/* The longest name a mapping key or member may have in the format
   called `format`: its reader decodes each one into a buffer of
   CF_KEY_MAX bytes (the scratch buffer of json.c for JSON and JSON5,
   the key buffer of yamlparse for YAML), apart from the path. Other
   formats have no such limit. */
static size_t cv_max_name(const char* format) {
    return (strcmp(format, "yaml") == 0 || strcmp(format, "json") == 0 ||
            strcmp(format, "json5") == 0)
               ? CF_KEY_MAX - 1u
               : (size_t)-1;
}

/* Of the parent and the name, from the tree's seed. The factor keeps two parents'
   seeds apart by more than a byte of a name does; their product is within 64 bits. */
static size_t cv_hash(const cv_tree* t, unsigned long parent, const char* name,
                      size_t n) {
    const cf_u64 apart = (cf_u64)(parent & 0xFFFFFFFFul) * 0x9E3779B1u;

    return cf_text_hash(t->seed ^ (size_t)(apart & (size_t)-1), name, n);
}

/* The slot a member of `parent` called `name` is in, or the empty one it
   goes into. The table has room: it is grown before it is asked. */
static cv_node** cv_slot(const cv_tree* t, const cv_node* parent, const char* name,
                         size_t n, size_t hash) {
    size_t i = hash & (t->cap - 1u);

    while (t->slots[i] != NULL) {
        const cv_node* m = t->slots[i];

        if (m->parent == parent && m->nlen == n && memcmp(m->name, name, n) == 0) {
            break;
        }
        i = (i + 1u) & (t->cap - 1u);
    }
    return &t->slots[i];
}

cv_node* cv_look(const cv_tree* t, const cv_node* parent, const char* name, size_t n) {
    return (t->cap != 0) ? *cv_slot(t, parent, name, n, cv_hash(t, parent->id, name, n))
                         : NULL;
}

/* Whether slot `i` is the one its member is looked up in. A member moved to another
   table (cv_adopt) is still in the slot it had, and one that was replaced can be too:
   put into a larger table, that one could be met before the member of its name. */
static cf_bool cv_current(cv_node* const* slots, size_t cap, size_t i) {
    const cv_node* n  = slots[i];
    size_t         at = n->hash & (cap - 1u);

    while (at != i && slots[at] != NULL &&
           !(slots[at]->parent == n->parent && slots[at]->nlen == n->nlen &&
             memcmp(slots[at]->name, n->name, n->nlen) == 0)) {
        at = (at + 1u) & (cap - 1u);
    }
    return (at == i) ? CF_TRUE : CF_FALSE;
}

/* Doubled at three quarters full. False when there is no room. */
static cf_bool cv_room(cv_tree* t) {
    cv_node** old;
    size_t    old_cap;
    size_t    i;

    if (t->cap != 0 && (t->used + 1u) * 4u <= t->cap * 3u) {
        return CF_TRUE;
    }
    old      = t->slots;
    old_cap  = t->cap;
    t->cap   = (old_cap == 0) ? CV_SLOTS : old_cap * 2u;
    t->slots = (cv_node**)cf_arena_calloc(t->ar, t->cap * sizeof *t->slots);
    if (t->slots == NULL) {
        return CF_FALSE;
    }
    for (i = 0; i < old_cap; ++i) {
        if (old[i] != NULL && (!t->moved || cv_current(old, old_cap, i))) {
            size_t at = old[i]->hash & (t->cap - 1u);

            while (t->slots[at] != NULL) {
                at = (at + 1u) & (t->cap - 1u);
            }
            t->slots[at] = old[i];
        }
    }
    return CF_TRUE;
}

cf_bool cv_adopt(cv_tree* t, cv_node* parent, cv_node* n, cv_node* old) {
    cv_node** slot;

    if (!cv_room(t)) {
        t->nomem = CF_TRUE;
        return CF_FALSE;
    }
    n->hash = cv_hash(t, parent->id, n->name, n->nlen);
    slot    = cv_slot(t, parent, n->name, n->nlen, n->hash);
    if (*slot == NULL) {
        ++t->used;
    }
    *slot     = n;
    t->moved  = CF_TRUE;
    n->parent = parent;
    n->pos    = parent->count++;
    n->prev   = (old != NULL) ? old : parent->last;
    n->next   = (old != NULL) ? old->next : NULL;
    if (old != NULL) {
        old->left_out = CF_TRUE;
    }
    if (n->prev != NULL) {
        n->prev->next = n;
    } else {
        parent->first = n;
    }
    if (n->next != NULL) {
        n->next->prev = n;
    } else {
        parent->last = n;
    }
    return CF_TRUE;
}

void cv_beside(cv_tree* made, const cv_tree* t) {
    *made       = *t;
    made->root  = NULL;
    made->cur   = NULL;
    made->spent = 0;
}

void cv_shared(cv_tree* t, const cv_tree* made) {
    t->slots  = made->slots;
    t->cap    = made->cap;
    t->used   = made->used;
    t->moved  = made->moved;
    t->serial = made->serial;
}

/* A node under `parent`, its name and text copied, paid for out of the
   document's budget. NULL when the budget or the memory is gone, and the
   tree says which. */
static cv_node* cv_new(cv_tree* t, cv_node* parent, cv_nkind kind, const char* name,
                       size_t n, size_t text) {
    size_t   cost = n + text + CV_NODE_COST;
    cv_node* node;

    if (t->over || cost < n || cost > t->budget - t->spent) {
        t->over = CF_TRUE;
        return NULL;
    }
    node = (cv_node*)cf_arena_calloc(t->ar, sizeof *node);
    if (node == NULL) {
        t->nomem = CF_TRUE;
        return NULL;
    }
    t->spent += cost;
    node->kind   = kind;
    node->parent = parent;
    node->id     = (unsigned long)++t->serial;
    if (name != NULL) {
        node->name = (char*)cf_arena_alloc(t->ar, n + 1u);
        if (node->name == NULL) {
            t->nomem = CF_TRUE;
            return NULL;
        }
        memcpy(node->name, name, n);
        node->name[n] = '\0';
        node->nlen    = n;
    }
    node->file = t->file;
    if (parent != NULL) {
        node->pos  = parent->count++;
        node->prev = parent->last;
        if (parent->last != NULL) {
            parent->last->next = node;
        } else {
            parent->first = node;
        }
        parent->last = node;
    }
    return node;
}

/* A table or array opens, or a value arrives: `name` is NULL inside an
   array and for the document. A table that meets an earlier table of its
   name is that table reopened (INI's repeated sections); anything else
   replaces the earlier member, which is left out - the later one wins, as
   the file means it and as a configuration reads it. */
cv_node* cv_member(cv_tree* t, cv_nkind kind, const char* name, size_t n,
                   const cf_value* v) {
    cv_node*  parent = t->cur;
    cv_node*  node;
    cv_node** slot = NULL;
    size_t    text = (v != NULL && v->type == CF_TYPE_TEXT) ? v->u.t.n : 0;

    if (parent == NULL) {
        /* The first root, and a table: a second one is refused. */
        if (kind != CVN_TABLE || t->root != NULL) {
            return NULL;
        }
        t->root = cv_new(t, NULL, kind, NULL, 0, 0);
        return t->root;
    }
    if (parent->kind != CVN_TABLE) {
        name = NULL;
        n    = 0;
    } else if (name == NULL) {
        return NULL;
    }
    if (name != NULL) {
        const size_t hash = cv_hash(t, parent->id, name, n);

        if (!cv_room(t)) {
            t->nomem = CF_TRUE;
            return NULL;
        }
        slot = cv_slot(t, parent, name, n, hash);
        if (*slot != NULL && (*slot)->kind == CVN_TABLE && kind == CVN_TABLE) {
            return *slot; /* reopened */
        }
        node = cv_new(t, parent, kind, name, n, text);
        if (node == NULL) {
            return NULL;
        }
        node->hash = hash;
        if (*slot != NULL) {
            (*slot)->left_out = CF_TRUE;
        } else {
            ++t->used;
        }
        *slot = node;
    } else {
        node = cv_new(t, parent, kind, NULL, 0, text);
        if (node == NULL) {
            return NULL;
        }
    }
    if (v != NULL) {
        node->value = *v;
        if (v->type == CF_TYPE_TEXT) {
            char* copy = (char*)cf_arena_alloc(t->ar, text + 1u);

            if (copy == NULL) {
                t->nomem = CF_TRUE;
                return NULL;
            }
            memcpy(copy, v->u.t.p, text);
            copy[text]        = '\0';
            node->value.u.t.p = copy;
        }
    }
    return node;
}

static cf_bool cv_open(cv_tree* t, cv_nkind kind, const char* name, size_t n) {
    cv_node* node = cv_member(t, kind, name, n, NULL);

    if (node == NULL) {
        return CF_FALSE;
    }
    t->cur = node;
    return CF_TRUE;
}

static cf_bool cv_rec_table(void* ctx, const char* name, size_t n) {
    return cv_open((cv_tree*)ctx, CVN_TABLE, name, n);
}

static cf_bool cv_rec_array(void* ctx, const char* name, size_t n) {
    return cv_open((cv_tree*)ctx, CVN_ARRAY, name, n);
}

static cf_bool cv_rec_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                             cf_bool textual, const cf_loc* at) {
    cv_tree* t = (cv_tree*)ctx;
    cv_node* node;

    if (t->cur == NULL) {
        return CF_FALSE;
    }
    node = cv_member(t, CVN_VALUE, name, n, v);
    if (node == NULL) {
        return CF_FALSE;
    }
    node->textual = textual;
    node->line    = (at != NULL) ? at->line : 0u;
    return CF_TRUE;
}

/* The decimal number `p` into `out` as every text format spells it: no underscore and
   no plus in front, a small e. Its length; 0 when a double holds all of it, having no
   more than 17 digits that say something, and for 0x1 and a point with no digit beside
   it, which stay what they were read as. */
static size_t cv_long_number(const char* p, size_t n, char* out) {
    size_t  i;
    size_t  k      = 0;
    size_t  digits = 0;
    cf_bool whole  = CF_TRUE; /* no exponent yet */

    for (i = 0; i < n; ++i) {
        const char    c   = p[i];
        const cf_bool num = (c >= '0' && c <= '9') ? CF_TRUE : CF_FALSE;

        if (num) {
            digits += (whole && (digits != 0u || c != '0')) ? 1u : 0u;
        } else if (c == 'e' || c == 'E') {
            whole = CF_FALSE;
        } else if (c == '.') {
            if (k == 0u || out[k - 1u] < '0' || i + 1u == n || p[i + 1u] < '0' ||
                p[i + 1u] > '9') {
                return 0u;
            }
        } else if (c != '_' && c != '-' && c != '+') {
            return 0u;
        } else {
            /* a sign, or what stands between two digits */
        }
        if (c != '_' && (c != '+' || i != 0u)) {
            out[k] = c;
            if (c == 'E') {
                out[k] = 'e';
            }
            ++k;
        }
    }
    return (digits > 17u) ? k : 0u;
}

cf_bool cv_digits(cv_tree* t, cv_node* n, const char* p, size_t len) {
    if (len > 17u) {
        char* copy = (char*)cf_arena_alloc(t->ar, len + 1u);

        if (copy == NULL) {
            t->nomem = CF_TRUE;
            return CF_FALSE;
        }
        n->ndigits = cv_long_number(p, len, copy);
        n->digits  = (n->ndigits != 0u) ? copy : NULL;
    }
    return CF_TRUE;
}

static cf_bool cv_rec_number(void* ctx, const char* name, size_t n, const cf_value* v,
                             const char* text, size_t len, const cf_loc* at) {
    cv_tree* t = (cv_tree*)ctx;

    if (!cv_rec_scalar(ctx, name, n, v, CF_FALSE, at)) {
        return CF_FALSE;
    }
    return (v->type == CF_TYPE_REAL) ? cv_digits(t, t->cur->last, text, len) : CF_TRUE;
}

static cf_bool cv_rec_end(void* ctx) {
    cv_tree* t = (cv_tree*)ctx;

    if (t->cur == NULL) {
        return CF_FALSE;
    }
    t->cur = t->cur->parent;
    return CF_TRUE;
}

/* The room a reader asks for is lent from the arena. */
static char* cv_rec_text(void* ctx, size_t n) {
    return (char*)cf_arena_alloc(((cv_tree*)ctx)->ar, n);
}

static void* cv_rec_work(void* ctx, size_t n) {
    return cf_arena_alloc(((cv_tree*)ctx)->ar, n);
}

/* ------------------------------------------------------------------ *
 * Findings
 * ------------------------------------------------------------------ */

const char* cv_words(cv_kind kind) {
    switch (kind) {
    case CV_NAME:
        return "a name it would write unquoted";
    case CV_EMPTY_NAME:
        return "an empty name";
    case CV_ARRAY:
        return "an array";
    case CV_EMPTY_ARRAY:
        return "an empty array";
    case CV_TABLE_ARRAY:
        return "an array of tables";
    case CV_NESTED_ARRAY:
        return "an array of arrays";
    case CV_EMPTY_TABLE:
        return "an empty table";
    case CV_LONG_PATH:
        return "a table path too long";
    case CV_LONG_NAME:
        return "a name too long";
    case CV_NULL:
        return "a null";
    case CV_LINE_BREAK:
        return "text with a line break";
    case CV_NUL:
        return "text with a NUL byte";
    case CV_DEEP:
        return "a table or array nested too deep";
    case CV_NONE:
    case CV_OTHER:
        break;
    }
    return "a value of this kind";
}

/* `n` bytes of text into `out` at `at` (NULL out: only measured), a
   control byte as \xNN. Returns the new position. */
static size_t cv_esc(char* out, size_t at, const char* p, size_t n) {
    static const char hex[] = "0123456789abcdef";
    size_t            i;

    for (i = 0; i < n; ++i) {
        unsigned char ch = (unsigned char)p[i];

        if (tool_is_control(p, i, n)) {
            if (out != NULL) {
                out[at]      = '\\';
                out[at + 1u] = 'x';
                out[at + 2u] = hex[ch >> 4];
                out[at + 3u] = hex[ch & 15u];
            }
            at += 4u;
        } else {
            if (out != NULL) {
                out[at] = (char)ch;
            }
            ++at;
        }
    }
    return at;
}

/* The names from the document down to `n`, joined by '.', an array's
   members by their index, into `out` at `at` (NULL: measured). */
static size_t cv_path(const cv_node* n, char* out, size_t at) {
    if (n->parent == NULL) {
        return at;
    }
    at = cv_path(n->parent, out, at);
    if (n->parent->parent != NULL) {
        if (out != NULL) {
            out[at] = '.';
        }
        ++at;
    }
    if (n->name != NULL) {
        return cv_esc(out, at, n->name, n->nlen);
    }
    {
        char   num[32];
        size_t len;

        sprintf(num, "%lu", (unsigned long)n->pos);
        len = strlen(num);
        if (out != NULL) {
            memcpy(out + at, num, len);
        }
        return at + len;
    }
}

/* A finding of `kind` for `n`, which, with all that is under it, is left
   out. `named` keeps the node's own name for the message. */
static void cv_note(cv_check* k, cv_node* n, cv_kind kind, cf_bool named) {
    cv_finding* f;
    char*       path;
    size_t      len;

    n->left_out = CF_TRUE;
    if (k->nomem) {
        return;
    }
    if (k->n == k->cap) {
        size_t      cap  = (k->cap == 0) ? 16u : k->cap * 2u;
        cv_finding* list = (cv_finding*)cf_arena_alloc(k->ar, cap * sizeof *list);

        if (list == NULL) {
            k->nomem = CF_TRUE;
            return;
        }
        if (k->n > 0) {
            memcpy(list, k->list, k->n * sizeof *list);
        }
        k->list = list;
        k->cap  = cap;
    }
    len  = cv_path(n, NULL, 0);
    path = (char*)cf_arena_alloc(k->ar, len + 1u);
    if (path == NULL) {
        k->nomem = CF_TRUE;
        return;
    }
    (void)cv_path(n, path, 0);
    path[len] = '\0';
    f         = &k->list[k->n++];
    f->kind   = kind;
    f->path   = path;
    f->name   = NULL;
    if (named) {
        size_t nl   = cv_esc(NULL, 0, n->name, n->nlen);
        char*  copy = (char*)cf_arena_alloc(k->ar, nl + 1u);

        if (copy == NULL) {
            k->nomem = CF_TRUE;
            return;
        }
        (void)cv_esc(copy, 0, n->name, n->nlen);
        copy[nl] = '\0';
        f->name  = copy;
    }
}

/* One or more of A-Z, a-z, 0-9, '_' and '-': what an encoder that writes
   a name as it is writes unquoted. */
static cf_bool cv_plain_name(const char* p, size_t n) {
    size_t i;

    for (i = 0; i < n; ++i) {
        char ch = p[i];

        if (!((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
              (ch >= '0' && ch <= '9') || ch == '_' || ch == '-')) {
            return CF_FALSE;
        }
    }
    return n > 0;
}

/* Pass 1: the names. */
static void cv_pass_names(cv_check* k, cv_node* n) {
    cv_node* c;

    for (c = n->first; c != NULL; c = c->next) {
        if (c->left_out) {
            continue;
        }
        if (c->name != NULL && !cv_plain_name(c->name, c->nlen)) {
            cv_note(k, c, CV_NAME, CF_TRUE);
        } else if (c->kind != CVN_VALUE) {
            cv_pass_names(k, c);
        }
    }
}

/* Pass 2: the arrays, by what the target's caps say it writes. An array
   it can write holds nothing a table could be inside. */
static void cv_pass_arrays(cv_check* k, cv_node* n) {
    cv_node* c;
    cf_bool  scalar_only = ((k->target->caps & CF_CODEC_SCALAR_ARRAYS) != 0u);

    for (c = n->first; c != NULL; c = c->next) {
        if (c->left_out) {
            continue;
        }
        if (c->kind == CVN_ARRAY && !scalar_only) {
            cv_note(k, c, CV_ARRAY, CF_FALSE);
        } else if (c->kind == CVN_ARRAY) {
            const cv_node* m;
            cv_kind        what = (c->first == NULL) ? CV_EMPTY_ARRAY : CV_OTHER;

            for (m = c->first; m != NULL && what == CV_OTHER; m = m->next) {
                if (m->kind == CVN_TABLE) {
                    what = CV_TABLE_ARRAY;
                }
            }
            for (m = c->first; m != NULL && what == CV_OTHER; m = m->next) {
                if (m->kind == CVN_ARRAY) {
                    what = CV_NESTED_ARRAY;
                }
            }
            if (what != CV_OTHER) {
                cv_note(k, c, what, CF_FALSE);
            }
        } else if (c->kind == CVN_TABLE) {
            cv_pass_arrays(k, c);
        }
    }
}

/* What kind of finding an array is, by the bits the target holds, judged
   on its children as they were read (whatever a pass has left out
   since): 0 for none. */
static cv_kind cv_array_kind(const cv_node* a, unsigned holds) {
    const cv_node* m;

    if ((holds & CF_HOLDS_ARRAYS) == 0u) {
        return CV_ARRAY;
    }
    if (a->first == NULL) {
        return ((holds & CF_HOLDS_EMPTY_ARRAY) == 0u) ? CV_EMPTY_ARRAY : CV_NONE;
    }
    for (m = a->first; m != NULL; m = m->next) {
        if (m->kind == CVN_TABLE && (holds & CF_HOLDS_TABLE_ARRAYS) == 0u) {
            return CV_TABLE_ARRAY;
        }
    }
    for (m = a->first; m != NULL; m = m->next) {
        if (m->kind == CVN_ARRAY && (holds & CF_HOLDS_NESTED_ARRAYS) == 0u) {
            return CV_NESTED_ARRAY;
        }
    }
    return CV_NONE;
}

/* Passes 1 and 2 for a target the table of what a format holds knows
   (D-109): each member of `n` is judged by the bits and on the document
   as it was read, so that no finding depends on the order of the
   checks. A name is judged first, an empty one by EMPTY_NAME and any
   other by ANY_NAME; then, by its kind, an array, a table's path, an
   empty table. `plen` is the length of the joined path of `n` when it is
   a table written with a header (0 for the document); inside an array
   (`inline_`) a table is written with no path. */
static void cv_pass_bits(cv_check* k, cv_node* n, size_t plen, cf_bool inline_,
                         size_t depth) {
    cv_node* c;
    cf_bool  in_table = (n->kind == CVN_TABLE) ? CF_TRUE : CF_FALSE;

    for (c = n->first; c != NULL; c = c->next) {
        if (c->left_out) {
            continue;
        }
        if (in_table && c->nlen == 0) {
            if ((k->holds & CF_HOLDS_EMPTY_NAME) == 0u ||
                (depth == 0u && strcmp(k->target->name, "hcl") == 0)) {
                cv_note(k, c, CV_EMPTY_NAME, CF_FALSE);
                continue;
            }
        } else if (in_table && !cv_plain_name(c->name, c->nlen) &&
                   (k->holds & CF_HOLDS_ANY_NAME) == 0u) {
            cv_note(k, c, CV_NAME, CF_TRUE);
            continue;
        }
        if (in_table && depth == 0u && strcmp(k->target->name, "hcl") == 0 &&
            (c->name[0] == '-' || (c->name[0] >= '0' && c->name[0] <= '9') ||
             !cv_plain_name(c->name, c->nlen))) {
            cv_note(k, c, CV_NAME, CF_TRUE); /* an identifier, at its top alone */
            continue;
        }
        if (in_table && c->nlen > k->max_name) {
            cv_note(k, c, CV_LONG_NAME, CF_FALSE);
            continue;
        }
        if (c->kind != CVN_VALUE && depth + 1u > k->max_depth) {
            cv_note(k, c, CV_DEEP, CF_FALSE);
            continue;
        }
        if (in_table && !inline_ && c->kind != CVN_TABLE &&
            ((depth == 0) ? c->nlen : plen + 1u + c->nlen) > k->max_path) {
            cv_note(k, c, CV_LONG_PATH, CF_FALSE);
            continue;
        }
        if (c->kind == CVN_ARRAY) {
            cv_kind what = cv_array_kind(c, k->holds);

            if (what != CV_NONE) {
                cv_note(k, c, what, CF_FALSE);
            } else {
                cv_pass_bits(k, c, 0u, CF_TRUE, depth + 1u);
            }
        } else if (c->kind == CVN_TABLE) {
            size_t sub = plen;

            if (in_table && !inline_) {
                /* a dot below the document, though the table's name be empty */
                sub = (depth == 0) ? c->nlen : plen + 1u + c->nlen;
                if (sub > k->max_path) {
                    cv_note(k, c, CV_LONG_PATH, CF_FALSE);
                    continue;
                }
            }
            if (in_table && c->first == NULL &&
                (k->holds & CF_HOLDS_EMPTY_TABLE) == 0u) {
                cv_note(k, c, CV_EMPTY_TABLE, CF_FALSE);
            } else {
                cv_pass_bits(k, c, sub, inline_, depth + 1u);
            }
        }
    }
}

/* ------------------------------------------------------------------ *
 * The replay
 * ------------------------------------------------------------------ */

static void cv_emit(cv_out* o, cv_node* n);

/* Whether the target writes `v` as its text: a value that is not text,
   of a type its format lacks (D-109); a target the table does not know
   is held to its CF_CODEC_TYPED. Only counted in the passes. */
static cf_bool cv_as_text(const cv_check* k, const cf_value* v) {
    if (k == NULL || v->type == CF_TYPE_TEXT) {
        return CF_FALSE;
    }
    if (!k->known) {
        return ((k->target->caps & CF_CODEC_TYPED) == 0u) ? CF_TRUE : CF_FALSE;
    }
    switch (v->type) {
    case CF_TYPE_INT:
        return ((k->holds & CF_HOLDS_INT) == 0u) ? CF_TRUE : CF_FALSE;
    case CF_TYPE_REAL:
        return ((k->holds & CF_HOLDS_REAL) == 0u) ? CF_TRUE : CF_FALSE;
    case CF_TYPE_BOOL:
        return ((k->holds & CF_HOLDS_BOOL) == 0u) ? CF_TRUE : CF_FALSE;
    case CF_TYPE_NULL:
        return ((k->holds & (CF_HOLDS_NULL | CF_REFUSES_NULL)) == 0u) ? CF_TRUE
                                                                      : CF_FALSE;
    case CF_TYPE_TEXT:
        break;
    }
    return CF_FALSE;
}

/* The encoder refused `n`: a finding in the last pass, a bug after it. */
static void cv_refused(cv_out* o, cv_node* n) {
    cv_kind what = CV_OTHER;

    if (o->check == NULL) {
        o->failed = CF_TRUE;
        return;
    }
    if (n->kind == CVN_VALUE && n->value.type == CF_TYPE_NULL) {
        what = CV_NULL;
    } else if (n->kind == CVN_VALUE && n->value.type == CF_TYPE_TEXT &&
               memchr(n->value.u.t.p, '\n', n->value.u.t.n) != NULL) {
        what = CV_LINE_BREAK;
    }
    cv_note(o->check, n, what, CF_FALSE);
}

static cf_bool cv_is_text(const cv_node* n) {
    return (n->nlen == 5u && memcmp(n->name, "#text", 5) == 0) ? CF_TRUE : CF_FALSE;
}

/* The members of a table in the order its target needs - its values,
   then its arrays, then its tables - and of an array in the order they
   came. A node left out is not walked. */
static void cv_emit_members(cv_out* o, cv_node* n) {
    static const cv_nkind order[3] = {CVN_VALUE, CVN_ARRAY, CVN_TABLE};
    const cv_node*        text     = NULL;
    cv_node*              c;
    unsigned              pass;

    if (n->kind == CVN_ARRAY) {
        for (c = n->first; c != NULL && !o->failed; c = c->next) {
            cv_emit(o, c);
        }
        return;
    }
    /* XML's "#text" is the element's text, and its writer takes it first. */
    if (strcmp(o->target->name, "xml") == 0) {
        for (c = n->first; c != NULL && !o->failed; c = c->next) {
            if (c->kind == CVN_VALUE && cv_is_text(c)) {
                cv_emit(o, c);
                text = c;
            }
        }
    }
    for (pass = 0; pass < 3u; ++pass) {
        for (c = n->first; c != NULL && !o->failed; c = c->next) {
            if (c->kind == order[pass] && c != text) {
                cv_emit(o, c);
            }
        }
    }
}

/* Whether a text stood bare in the document (YAML's `true`, TOML's date) and is
   written into the same format: bare again, since a quoted one is another thing
   to who reads the format's types (D-257). Only what is plainly one word or a few:
   any other text is quoted, which loses nothing. */
static cf_bool cv_bare(const cv_out* o, const cv_node* n) {
    const char*  p   = n->value.u.t.p;
    const size_t len = (n->value.type == CF_TYPE_TEXT) ? n->value.u.t.n : 0u;
    size_t       i;

    if (o->head == NULL || n->textual != CF_TRUE || n->file->codec != o->target ||
        len == 0u || p[len - 1u] == ' ' || p[len - 1u] == ':' ||
        strchr("0123456789+-.~_/abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ",
               p[0]) == NULL) {
        return CF_FALSE;
    }
    for (i = 0; i < len; ++i) {
        if (p[i] < ' ' || p[i] > '~' || strchr("#,[]{}", p[i]) != NULL ||
            (p[i] == ' ' && (p[i - 1u] == ':' || i == 1u))) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The longest number TOML's reader takes, its sign, point and exponent counted
   (docs/Limits.md, D-82). */
#define CV_TOML_NUMBER (CF_VALUE_TEXT_MAX + 7u)

/* The number whose digits are kept: as they are in a text format. TOML's integers end
   at 64 bits and its reals at a length, and a binary format has what a double holds.
   `reported`: that what is written instead is a rounded one is to be said. */
static cf_bool cv_spelt(const cv_out* o, const cv_node* n, cf_bool* reported) {
    const cf_bool toml  = (strcmp(o->target->name, "toml") == 0) ? CF_TRUE : CF_FALSE;
    const cf_bool whole = (memchr(n->digits, '.', n->ndigits) == NULL &&
                           memchr(n->digits, 'e', n->ndigits) == NULL &&
                           memchr(n->digits, 'E', n->ndigits) == NULL)
                              ? CF_TRUE
                              : CF_FALSE;
    const cf_bool past =
        (toml && (whole || n->ndigits > (size_t)CV_TOML_NUMBER)) ? CF_TRUE : CF_FALSE;

    *reported = (whole || past) ? CF_TRUE : CF_FALSE;
    return (o->head != NULL && !past) ? CF_TRUE : CF_FALSE;
}

static cf_bool cv_emit_number(cv_out* o, const cv_node* n) {
    const cf_value* v = &n->value;
    cf_value        spelt;
    cf_bool         textual = CF_FALSE;
    cf_bool         reported;

    if (cv_spelt(o, n, &reported)) {
        cf_value_text(&spelt, n->digits, n->ndigits);
        v       = &spelt;
        textual = CFI_TEXTUAL_NUMBER;
    } else if (reported && o->check != NULL) {
        ++o->rounded;
    } else {
        /* a double's digits are what the target has */
    }
    return o->sink->scalar(o->sink->ctx, n->name, n->nlen, v, textual, &o->none);
}

static void cv_emit(cv_out* o, cv_node* n) {
    cf_doc_sink* s = o->sink;
    cf_bool      ok;

    if (n->left_out) {
        return;
    }
    if (n->kind == CVN_VALUE) {
        const cf_bool bare = (o->head != NULL) ? cv_bare(o, n) : CF_FALSE;

        if (bare) {
            o->head->flags |= CFI_ENCODE_TEXT_WRITEBACK;
        }
        ok = (n->digits != NULL)
                 ? cv_emit_number(o, n)
                 : s->scalar(s->ctx, n->name, n->nlen, &n->value, n->textual, &o->none);
        if (bare) {
            o->head->flags &= ~CFI_ENCODE_TEXT_WRITEBACK;
        }
        if (!ok) {
            cv_refused(o, n);
        } else if (cv_as_text(o->check, &n->value)) {
            ++o->non_text;
        }
        return;
    }
    ok = (n->kind == CVN_TABLE) ? s->begin_table(s->ctx, n->name, n->nlen)
                                : s->begin_array(s->ctx, n->name, n->nlen);
    if (!ok) {
        cv_refused(o, n); /* its events are not passed on */
        return;
    }
    cv_emit_members(o, n);
    /* What only its end shows: XML's array of one element. */
    if (!o->failed && !s->end(s->ctx)) {
        cv_refused(o, n);
    }
}

/* The tree into the target's encoder, which writes into `out`. False
   when the encoder or the walk failed. */
static cf_bool cv_run(const cv_tree* t, const cf_codec* c, cv_node* root,
                      cv_check* check, cf_sink* out, cv_result* res,
                      unsigned encode_flags) {
    cf_doc_sink sink;
    cv_out      o;
    /* The encoder's state, as cf_emit holds it, aligned through the
       union because a char array is not aligned for a struct. */
    union {
        cf_i64          align;
        cf_encoder_head head; /* what every encoder's state begins with */
        char            b[CF_ENCODER_STATE_MAX];
    } state;

    memset(&sink, 0, sizeof sink);
    memset(&o, 0, sizeof o);
    if (!c->encoder(out, state.b, &sink)) {
        return CF_FALSE;
    }
    if (t->write_depth > (size_t)CF_MAX_DEPTH) {
        size_t bytes = 0u;
        void*  room  = NULL;

        if (cfi_encoder_room(c, t->write_depth, &bytes)) {
            room = (bytes != 0u) ? cf_arena_alloc(t->ar, bytes) : NULL;
            if (((bytes != 0u) && (room == NULL)) ||
                !cfi_encoder_deepen(c, state.b, room, bytes, t->write_depth)) {
                return CF_FALSE;
            }
        }
    }
    if (encode_flags != 0u) {
        state.head.flags |= encode_flags;
    }
    o.sink   = &sink;
    o.check  = check;
    o.target = c;
    if ((c->caps & CF_CODEC_COMPACT) != 0u) {
        o.head = &state.head;
    }
    cv_emit(&o, root);
    if (res != NULL) {
        res->as_text = o.non_text;
        res->rounded = o.rounded;
    }
    return !o.failed;
}

/* ------------------------------------------------------------------ *
 * The conversion
 * ------------------------------------------------------------------ */

/* The document read and recorded: 0, or the exit code with `err` set. */
static int cv_record(const cf_codec* from, const cf_blob* blob, cv_tree* t,
                     cf_error* err) {
    cf_doc_sink sink;

    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = cv_rec_table;
    sink.begin_array  = cv_rec_array;
    sink.scalar       = cv_rec_scalar;
    sink.number       = cv_rec_number;
    sink.end          = cv_rec_end;
    sink.ctx          = t;
    sink.reserve_text = cv_rec_text;
    sink.reserve_work = cv_rec_work;
    sink.numbers      = CF_SINK_TEXT_LENT;
    if (t->read_depth > (size_t)CF_MAX_DEPTH) {
        sink.max_depth = t->read_depth;
    }
    if (cf_codec_decode(from, blob, &sink, err)) {
        return 0;
    }
    if (t->over) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                           "makes more than %u times its size; refused (D-82's bound)",
                           CV_FACTOR);
        return 2;
    }
    if (t->nomem) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "out of memory");
        return 2;
    }
    return 1;
}

/* A named table emptied by the trial has no separate finding (D-109), nor
   has an array, when the target holds no empty one: a name[] with nothing
   under it is nothing to write. `holds` is the target's. Keep array
   elements so their positions, including empty tables, survive. */
static void cv_drop_empty(cv_node* n, unsigned holds) {
    cv_node* c;
    cf_bool  empty = CF_TRUE;

    for (c = n->first; c != NULL; c = c->next) {
        if (!c->left_out) {
            cv_drop_empty(c, holds);
            if (!c->left_out) {
                empty = CF_FALSE;
            }
        }
    }
    if (!empty) {
        return;
    }
    if ((n->kind == CVN_TABLE && n->name != NULL &&
         (holds & CF_HOLDS_EMPTY_TABLE) == 0u) ||
        (n->kind == CVN_ARRAY && (holds & CF_HOLDS_EMPTY_ARRAY) == 0u)) {
        n->left_out = CF_TRUE;
    }
}

/* Whether nothing is left in `n`. */
static cf_bool cv_empty(const cv_node* n) {
    const cv_node* c = n->first;

    while (c != NULL && c->left_out) {
        c = c->next;
    }
    return (c == NULL) ? CF_TRUE : CF_FALSE;
}

static void cv_emptied_in(cf_arena* ar, cv_node* n, const cf_codec* to,
                          const char* cmd) {
    cv_node* c;

    for (c = n->first; c != NULL; c = c->next) {
        if (c->left_out || c->kind == CVN_VALUE) {
            continue;
        }
        cv_emptied_in(ar, c, to, cmd);
        if (c->kind == CVN_TABLE && c->name != NULL && c->first != NULL &&
            cv_empty(c)) {
            const size_t len  = cv_path(c, NULL, 0);
            char*        path = (char*)cf_arena_alloc(ar, len + 1u);

            if (path != NULL) {
                (void)cv_path(c, path, 0);
                path[len] = '\0';
            }
            fprintf(stderr,
                    "%s: %s: nothing is left in this table, and %s has no empty one; "
                    "left out\n",
                    cmd, (path != NULL) ? path : "a table", to->name);
            c->left_out = CF_TRUE;
        }
    }
}

void cv_emptied(cf_arena* ar, cv_node* n, const cf_codec* to, const char* cmd) {
    unsigned holds = 0u;

    if (cf_format_holds(to->name, &holds) && (holds & CF_HOLDS_EMPTY_TABLE) == 0u) {
        cv_emptied_in(ar, n, to, cmd);
    }
}

/* ------------------------------------------------------------------ *
 * A target that is one table: CSV and TSV
 * ------------------------------------------------------------------ */

#define CV_ROWS "rows"

cf_bool cv_is_table(const cf_codec* c) {
    return (strcmp(c->name, "csv") == 0 || strcmp(c->name, "tsv") == 0) ? CF_TRUE
                                                                        : CF_FALSE;
}

cf_bool cv_is_rows(const cf_codec* c) {
    return (cv_is_table(c) || strcmp(c->name, "jsonl") == 0) ? CF_TRUE : CF_FALSE;
}

/* The one list of the document that is written, in `t->rows`; what stands beside it and
   what of it is no table are findings. 0, or the exit code with `err` set. */
static int cv_find_list(cv_check* k, cv_tree* t, cf_error* err) {
    cv_node* rows =
        (t->rows != NULL) ? t->rows : cv_look(t, t->root, CV_ROWS, sizeof CV_ROWS - 1u);
    cv_node* c;

    if (rows == NULL || rows->kind != CVN_ARRAY) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                           "has no list named '" CV_ROWS
                           "', which %s is written from; --rows <key> names another",
                           k->target->name);
        return 2;
    }
    for (c = t->root->first; c != NULL; c = c->next) {
        if (c != rows && !c->left_out) {
            cv_note(k, c, CV_OTHER, CF_FALSE);
        }
    }
    for (c = rows->first; c != NULL; c = c->next) {
        if (c->kind != CVN_TABLE) {
            cv_note(k, c, CV_OTHER, CF_FALSE);
        }
    }
    t->rows = rows;
    return 0;
}

/* cv_find_list for a target with columns: the records' names, in `t->columns`, in the
   order they are first met; what a field cannot hold is a finding too. */
static int cv_find_rows(cv_check* k, cv_tree* t, cf_error* err) {
    const int rc = cv_find_list(k, t, err);
    cv_node*  c;
    cv_node*  r;

    if (rc != 0) {
        return rc;
    }
    t->columns = (cv_node*)cf_arena_calloc(t->ar, sizeof *t->columns);
    if (t->columns == NULL) {
        k->nomem = CF_TRUE;
        return 0;
    }
    t->columns->kind = CVN_TABLE;
    t->columns->id   = (unsigned long)++t->serial;
    t->cur           = t->columns;
    for (r = t->rows->first; r != NULL; r = r->next) {
        if (r->kind != CVN_TABLE) {
            continue;
        }
        for (c = r->first; c != NULL; c = c->next) {
            if (c->left_out) {
                continue; /* a later one of its name is in its place */
            }
            if (c->kind != CVN_VALUE) {
                cv_note(k, c, (c->kind == CVN_ARRAY) ? CV_ARRAY : CV_OTHER, CF_FALSE);
            } else if (c->value.type == CF_TYPE_NULL) {
                cv_note(k, c, CV_NULL, CF_FALSE);
            } else if (c->value.type == CF_TYPE_TEXT &&
                       memchr(c->value.u.t.p, '\0', c->value.u.t.n) != NULL) {
                cv_note(k, c, CV_NUL, CF_FALSE);
            } else if (c->nlen == 0) {
                cv_note(k, c, CV_EMPTY_NAME, CF_FALSE);
            } else if (cv_look(t, t->columns, c->name, c->nlen) == NULL) {
                cf_value v;

                cf_value_text(&v, c->name, c->nlen);
                if (cv_member(t, CVN_VALUE, c->name, c->nlen, &v) == NULL) {
                    (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "out of memory");
                    return 2;
                }
            } else {
                /* a column that is known */
            }
        }
    }
    t->cur = NULL;
    if (t->columns->first == NULL) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                           "has no record with a value in '" CV_ROWS
                           "', so %s has no columns",
                           k->target->name);
        return 2;
    }
    return 0;
}

/* The list into the writer: its columns, then a value or a null for each of every
   record. */
static cf_bool cv_run_rows(const cv_tree* t, const cf_codec* c, cf_sink* out,
                           cv_result* res) {
    const cv_node* col;
    const cv_node* r;
    cf_doc_sink    s;
    cv_out         o;
    cf_value       none;
    cf_bool        ok;
    union {
        cf_i64 align;
        char   b[CF_ENCODER_STATE_MAX];
    } state;

    memset(&s, 0, sizeof s);
    memset(&o, 0, sizeof o);
    memset(&none, 0, sizeof none);
    none.type = CF_TYPE_NULL;
    o.target  = c;
    ok        = c->encoder(out, state.b, &s) && s.begin_table(s.ctx, NULL, 0) &&
                s.begin_array(s.ctx, CV_ROWS, sizeof CV_ROWS - 1u) &&
                s.begin_array(s.ctx, NULL, 0);
    for (col = t->columns->first; ok && col != NULL; col = col->next) {
        ok = s.scalar(s.ctx, NULL, 0, &col->value, CF_FALSE, &o.none);
    }
    ok = ok && s.end(s.ctx);
    for (r = t->rows->first; ok && r != NULL; r = r->next) {
        const cv_node* next = r->first;

        if (r->left_out) {
            continue;
        }
        ok = s.begin_table(s.ctx, NULL, 0);
        for (col = t->columns->first; ok && col != NULL; col = col->next) {
            /* Most records have their names in the columns' order. */
            const cv_node* n = next;

            /* One left out has another of its name after it, or none. */
            if (n == NULL || n->left_out || n->nlen != col->nlen ||
                memcmp(n->name, col->name, n->nlen) != 0) {
                n = cv_look(t, r, col->name, col->nlen);
            }
            if (n == NULL || n->left_out) {
                ok = s.scalar(s.ctx, col->name, col->nlen, &none, CF_FALSE, &o.none);
                continue;
            }
            next = n->next;
            if (n->digits != NULL) {
                cf_value spelt;

                cf_value_text(&spelt, n->digits, n->ndigits);
                ok = s.scalar(s.ctx, col->name, col->nlen, &spelt, CF_FALSE, &o.none);
            } else {
                ok =
                    s.scalar(s.ctx, col->name, col->nlen, &n->value, CF_FALSE, &o.none);
            }
            if (n->value.type != CF_TYPE_TEXT) {
                ++o.non_text;
            }
        }
        ok = ok && s.end(s.ctx);
    }
    if (res != NULL) {
        res->as_text = o.non_text;
    }
    return ok && s.end(s.ctx) && s.end(s.ctx);
}

int cv_rows(cv_tree* t, const char* name, const cf_codec* from, const cf_codec* to,
            cf_error* err) {
    const char* const was  = cv_is_rows(from) ? CV_ROWS : name;
    cv_node* const    rows = cv_look(t, t->root, was, strlen(was));

    if (rows == NULL || rows->kind != CVN_ARRAY) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL, "has no list named '%s'", was);
        return 2;
    }
    if (cv_is_rows(to)) {
        t->rows = rows;
    } else {
        /* The one member of its document: nothing is there that has the name. */
        rows->name = cf_arena_dup(t->ar, name, strlen(name));
        rows->nlen = strlen(name);
        if (rows->name == NULL) {
            (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "out of memory");
            return 2;
        }
    }
    return 0;
}

/* The three passes. False when the encoder refused the document. */
static cf_bool cv_find(cv_check* k, const cv_tree* t, cv_result* res) {
    const cf_codec* c    = k->target;
    cv_node*        root = t->root;
    size_t          bytes;
    cf_sink         nothing;

    k->known = (c->name != NULL && cf_format_holds(c->name, &k->holds) &&
                cf_format_limits(c->name, &k->max_path, &k->max_depth))
                   ? CF_TRUE
                   : CF_FALSE;
    if (k->known && (t->write_depth > (size_t)CF_MAX_DEPTH) &&
        cfi_encoder_room(c, t->write_depth, &bytes)) {
        k->max_depth += t->write_depth - (size_t)CF_MAX_DEPTH;
    }
    if (k->known) {
        /* Some readers limit each name separately from the path. */
        k->max_name = cv_max_name(c->name);
        cv_pass_bits(k, root, 0u, CF_FALSE, 0u);
    } else {
        /* A codec the table does not know: W5-V1's passes, by its caps. */
        cv_pass_names(k, root);
        if ((c->caps & CF_CODEC_ARRAYS) == 0u) {
            cv_pass_arrays(k, root);
        }
    }
    cf_sink_init(&nothing, NULL, 0);
    if (!cv_run(t, c, root, k, &nothing, res, 0u)) {
        return CF_FALSE;
    }
    if (k->known) {
        cv_drop_empty(root, k->holds);
    }
    return CF_TRUE;
}

static cf_bool cv_pass_out(const cv_tree* t, const cf_codec* target, cf_sink* out,
                           unsigned encode_flags) {
    return cv_is_table(target)
               ? cv_run_rows(t, target, out, NULL)
               : cv_run(t, target, t->root, NULL, out, NULL, encode_flags);
}

/* The tree as bytes in the target's format, from the arena. */
static cf_bool cv_bytes(const cf_codec* target, const cv_tree* t, cf_arena* ar,
                        cf_blob* out, unsigned encode_flags, cf_error* err) {
    cf_sink s;
    char*   buf = NULL;
    cf_bool ok;

    cf_sink_init(&s, NULL, 0);
    ok = cv_pass_out(t, target, &s, encode_flags);
    if (ok) {
        size_t len = s.len;

        buf = (char*)cf_arena_alloc(ar, len + 1u);
        if (buf == NULL) {
            (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "out of memory");
            return CF_FALSE;
        }
        cf_sink_init(&s, buf, len + 1u);
        ok     = cv_pass_out(t, target, &s, encode_flags) && s.len == len;
        out->p = buf;
        out->n = len;
    }
    if (!ok) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                           "the '%s' encoder refused the document (a bug in "
                           "configforge codec: the check let it through)",
                           target->name);
    }
    return ok;
}

/* `t` has its arena; what else it has it keeps. */
static int cv_read_into(const cf_blob* in, const cf_codec* from, cv_tree* t,
                        cf_error* err) {
    t->file = (cv_file*)cf_arena_calloc(t->ar, sizeof *t->file);
    if (t->file == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "out of memory");
        return 2;
    }
    t->file->name  = in->name;
    t->file->codec = from;
    t->budget      = (in->n > ((size_t)-1 - CV_FLOOR) / CV_FACTOR)
                         ? (size_t)-1
                         : in->n * CV_FACTOR + CV_FLOOR;
    return cv_record(from, in, t, err);
}

cf_bool cv_empty_tree(cv_tree* t, cf_arena* ar, const char* name) {
    memset(t, 0, sizeof *t);
    t->ar     = ar;
    t->seed   = cf_text_seed(t);
    t->budget = (size_t)-1;
    t->file   = (cv_file*)cf_arena_calloc(ar, sizeof *t->file);
    if (t->file != NULL) {
        t->file->name = name;
    }
    return (t->file != NULL) ? CF_TRUE : CF_FALSE;
}

int cv_read_within(cf_arena* ar, const cf_blob* in, const cf_codec* from, cv_tree* t,
                   size_t depth, cf_error* err) {
    memset(t, 0, sizeof *t);
    t->ar         = ar;
    t->seed       = cf_text_seed(t);
    t->read_depth = depth;
    return cv_read_into(in, from, t, err);
}

int cv_read(cf_arena* ar, const cf_blob* in, const cf_codec* from, cv_tree* t,
            cf_error* err) {
    return cv_read_within(ar, in, from, t, 0u, err);
}

int cv_read_beside(cv_tree* with, const cf_blob* in, const cf_codec* from, cv_tree* t,
                   cf_error* err) {
    int rc;

    cv_beside(t, with);
    rc = cv_read_into(in, from, t, err);
    cv_shared(with, t);
    return rc;
}

int cv_write(cv_tree* t, const cf_codec* to, cv_result* res, unsigned encode_flags,
             cf_error* err) {
    cv_check k;
    cf_bool  held;

    memset(res, 0, sizeof *res);
    memset(&k, 0, sizeof k);
    k.ar     = t->ar;
    k.target = to;
    if (cv_is_table(to)) {
        cf_sink   nothing;
        const int rc = cv_find_rows(&k, t, err);

        if (rc != 0) {
            return rc;
        }
        cf_sink_init(&nothing, NULL, 0);
        held = k.nomem || cv_run_rows(t, to, &nothing, res);
    } else {
        if (cv_is_rows(to)) {
            const int rc = cv_find_list(&k, t, err);

            if (rc != 0) {
                return rc;
            }
            /* It stands alone: what else had the name is left out. */
            t->rows->name = cf_arena_dup(t->ar, CV_ROWS, sizeof CV_ROWS - 1u);
            t->rows->nlen = sizeof CV_ROWS - 1u;
            k.nomem       = (k.nomem || t->rows->name == NULL) ? CF_TRUE : CF_FALSE;
        }
        held = k.nomem || cv_find(&k, t, res);
    }
    res->findings  = k.list;
    res->nfindings = k.n;
    if (k.nomem) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "out of memory");
        return 2;
    }
    if (!held) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                           "the '%s' encoder refused the document", to->name);
        return 3;
    }
    if (!cv_bytes(to, t, t->ar, &res->out, encode_flags, err)) {
        return (err->code == CF_E_MEMORY) ? 2 : 3;
    }
    return 0;
}

int cv_convert(cf_arena* ar, const cf_blob* in, const cf_codec* from,
               const cf_codec* to, cv_result* res, unsigned encode_flags,
               cf_error* err) {
    cv_tree t;
    int     rc = cv_read(ar, in, from, &t, err);

    memset(res, 0, sizeof *res);
    return (rc != 0) ? rc : cv_write(&t, to, res, encode_flags, err);
}
