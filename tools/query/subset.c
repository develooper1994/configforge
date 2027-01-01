/*
 * subset.c - the portable subset of configforge-query (Y-44, D-246): the
 * parser and binder of exactly the statements docs/Tools.md lists. A
 * statement is read into a plan; what the subset does not have is refused
 * with the place of the token. The coordinator prepares only the plan
 * written again as SQL (emit.c), never the text read here.
 */

#include "source.h"

#include <configforge/cf_encoding.h>

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ *
 * Messages that point at a place
 * ------------------------------------------------------------------ */

#define OUTSIDE "outside the portable subset"

/* `what` with the line and column of byte `at`, the line, and a caret. */
static void point(char* err, size_t cap, const char* sql, size_t at, const char* what) {
    size_t i, start = 0, line = 1, from, to, len;
    char   text[128];
    char   pad[128];

    for (i = 0; i < at; ++i) {
        if (sql[i] == '\n') {
            start = i + 1u;
            ++line;
        }
    }
    /* A long line is shown around the place. */
    from = (at - start > 60u) ? at - 60u : start;
    for (to = from;
         sql[to] != '\0' && sql[to] != '\n' && sql[to] != '\r' && to - from < 100u;
         ++to) {
    }
    len = to - from;
    for (i = 0; i < len; ++i) {
        text[i] = sql[from + i];
        if (text[i] == '\t' || text[i] == '\r') {
            text[i] = ' ';
        }
    }
    text[len] = '\0';
    memset(pad, ' ', at - from);
    pad[at - from] = '\0';
    (void)cf_fmt(err, cap, "%s at line %zu, column %zu\n  %s\n  %s^", what, line,
                 at - start + 1u, text, pad);
}

/* ------------------------------------------------------------------ *
 * Tokens
 * ------------------------------------------------------------------ */

typedef enum tkind {
    T_END,
    T_WORD,
    T_QUOTED, /* "a delimited identifier" */
    T_STRING,
    T_BLOB, /* X'..', value: the hex digits */
    T_NUMBER,
    T_PUNCT
} tkind;

typedef struct tok {
    tkind       kind;
    size_t      at, end;
    const char* value; /* decoded; a word's and a punct's spelling */
} tok;

typedef struct ps {
    const char* sql;
    cf_arena*   ar;
    tok*        t;
    size_t      n, i;
    char*       err;
    size_t      cap;
    int         failed;
    int         depth;
} ps;

static void fail_at(ps* p, size_t at, const char* what) {
    if (!p->failed) {
        point(p->err, p->cap, p->sql, at, what);
    }
    p->failed = 1;
}

/* "'<token>' <rest>" at the token. */
static void fail_tok(ps* p, const tok* t, const char* rest) {
    char what[160];

    if (t->kind == T_END) {
        (void)cf_fmt(what, sizeof what, "the statement ends too soon: %s", rest);
    } else {
        size_t n = t->end - t->at;
        (void)cf_fmt(what, sizeof what, "'%S' %s", p->sql + t->at,
                     (n > 40u) ? (size_t)40u : n, rest);
    }
    fail_at(p, t->at, what);
}

static void no_room(ps* p) {
    if (!p->failed) {
        (void)cf_fmt(p->err, p->cap, "no room for the statement's plan");
    }
    p->failed = 1;
}

static void* zalloc(ps* p, size_t n) {
    void* v = cf_arena_alloc(p->ar, n);

    if (v == NULL) {
        no_room(p);
        return NULL;
    }
    memset(v, 0, n);
    return v;
}

static const char* keep(ps* p, const char* s, size_t n) {
    char* d = (char*)zalloc(p, n + 1u);

    if (d != NULL) {
        memcpy(d, s, n);
    }
    return d;
}

static int lower(int c) {
    return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c;
}

/* Equal as SQLite compares names: without the case of ASCII letters. */
static int same_name(const char* a, const char* b) {
    for (; *a != '\0' && lower((unsigned char)*a) == lower((unsigned char)*b);
         ++a, ++b) {
    }
    return *a == '\0' && *b == '\0';
}

static int digit(char c) {
    return c >= '0' && c <= '9';
}

static int letter(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

static int hex(char c) {
    return digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

/* The end of a quoted run from its opening quote at `i`, the quote doubled
   standing for itself; 0 when it is not closed. */
static size_t closing(const char* s, size_t i) {
    char q = s[i];

    for (++i; s[i] != '\0'; ++i) {
        if (s[i] == q) {
            if (s[i + 1] != q) {
                return i + 1u;
            }
            ++i;
        }
    }
    return 0;
}

/* The run from `i` to `end`, decoded into `out`, zeroed and of its length. */
static void decode(const char* s, size_t i, size_t end, char* out) {
    char   q = s[i];
    size_t n = 0;

    for (++i; i + 1u < end; ++i) {
        out[n++] = s[i];
        if (s[i] == q) {
            ++i;
        }
    }
}

/* The next token from `*at`; CF_FALSE with the reason when it is none. */
static cf_bool lex(ps* p, size_t* at, tok* t) {
    const char* s = p->sql;
    size_t      i = *at, j;

    for (;;) {
        if (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n' ||
            s[i] == '\f') {
            ++i;
        } else if (s[i] == '-' && s[i + 1] == '-') {
            while (s[i] != '\0' && s[i] != '\n') {
                ++i;
            }
        } else if (s[i] == '/' && s[i + 1] == '*') {
            const char* close = strstr(s + i + 2, "*/");
            if (close == NULL) {
                fail_at(p, i, "a comment is not closed");
                return CF_FALSE;
            }
            i = (size_t)(close - s) + 2u;
        } else {
            break;
        }
    }
    t->at    = i;
    t->value = "";
    if (s[i] == '\0') {
        t->kind = T_END;
        j       = i;
    } else if ((s[i] == 'x' || s[i] == 'X') && s[i + 1] == '\'') {
        for (j = i + 2u; hex(s[j]); ++j) {
        }
        if (s[j] != '\'' || (j - i - 2u) % 2u != 0u) {
            fail_at(p, i, "a binary string is X'..' with pairs of hex digits");
            return CF_FALSE;
        }
        t->kind  = T_BLOB;
        t->value = keep(p, s + i + 2u, j - i - 2u);
        ++j;
    } else if (letter(s[i])) {
        for (j = i + 1u; letter(s[j]) || digit(s[j]); ++j) {
        }
        t->kind  = T_WORD;
        t->value = keep(p, s + i, j - i);
    } else if (digit(s[i]) || (s[i] == '.' && digit(s[i + 1]))) {
        for (j = i; digit(s[j]); ++j) {
        }
        if (s[j] == '.') {
            for (++j; digit(s[j]); ++j) {
            }
        }
        if ((s[j] == 'e' || s[j] == 'E') &&
            (digit(s[j + 1]) ||
             ((s[j + 1] == '+' || s[j + 1] == '-') && digit(s[j + 2])))) {
            for (j += 2u; digit(s[j]); ++j) {
            }
        }
        if (letter(s[j]) || s[j] == '.') {
            fail_at(p, i, "this spelling of a number is " OUTSIDE);
            return CF_FALSE;
        }
        t->kind  = T_NUMBER;
        t->value = keep(p, s + i, j - i);
    } else if (s[i] == '"' || s[i] == '\'') {
        char* out;
        j = closing(s, i);
        if (j == 0) {
            fail_at(p, i,
                    (s[i] == '"') ? "a quoted name is not closed"
                                  : "a string is not closed");
            return CF_FALSE;
        }
        out = (char*)zalloc(p, j - i);
        if (out == NULL) {
            return CF_FALSE;
        }
        decode(s, i, j, out);
        t->kind  = (s[i] == '"') ? T_QUOTED : T_STRING;
        t->value = out;
        if (t->kind == T_QUOTED && out[0] == '\0') {
            fail_at(p, i, "an empty name");
            return CF_FALSE;
        }
    } else if (s[i] == '?' || s[i] == ':' || s[i] == '@' || s[i] == '$') {
        fail_at(p, i, "a parameter has no value: the tool binds none");
        return CF_FALSE;
    } else if (strchr("(),.;*=<>!+-/%|&~", s[i]) != NULL) {
        j = i + 1u;
        if ((s[i] == '<' && (s[j] == '=' || s[j] == '>' || s[j] == '<')) ||
            (s[i] == '>' && (s[j] == '=' || s[j] == '>')) ||
            (s[i] == '!' && s[j] == '=') || (s[i] == '=' && s[j] == '=') ||
            (s[i] == '|' && s[j] == '|')) {
            ++j;
        }
        t->kind  = T_PUNCT;
        t->value = keep(p, s + i, j - i);
    } else {
        fail_at(p, i,
                ((unsigned char)s[i] >= 0x80u) ? "a name with such a letter is quoted"
                                               : "this character is " OUTSIDE);
        return CF_FALSE;
    }
    t->end = j;
    *at    = j;
    return p->failed ? CF_FALSE : CF_TRUE;
}

/* The statement's tokens, T_END last. A statement that does not begin as a
   reading one is refused before the rest of it is read. */
static cf_bool tokens(ps* p) {
    size_t at = 0, cap = 0;

    for (;;) {
        tok t;
        if (!lex(p, &at, &t)) {
            return CF_FALSE;
        }
        if (p->n == 0) {
            if (t.kind == T_END || (t.kind == T_PUNCT && strcmp(t.value, ";") == 0)) {
                (void)cf_fmt(p->err, p->cap, "no statement");
                return CF_FALSE;
            }
            if (t.kind == T_WORD && same_name(t.value, "with")) {
                fail_at(p, t.at, "WITH is " OUTSIDE);
                return CF_FALSE;
            }
            if (t.kind == T_WORD &&
                (same_name(t.value, "insert") || same_name(t.value, "delete"))) {
                fail_at(p, t.at,
                        "not allowed: UPDATE is the one statement that changes a "
                        "document");
                return CF_FALSE;
            }
            if (t.kind != T_WORD ||
                (!same_name(t.value, "select") && !same_name(t.value, "update"))) {
                fail_at(p, t.at, "not allowed: the statement only reads");
                return CF_FALSE;
            }
        }
        if (p->n == cap) {
            tok* grow;
            cap  = (cap == 0) ? 64u : cap * 2u;
            grow = (tok*)realloc(p->t, cap * sizeof *grow);
            if (grow == NULL) {
                no_room(p);
                return CF_FALSE;
            }
            p->t = grow;
        }
        p->t[p->n++] = t;
        if (t.kind == T_END) {
            return CF_TRUE;
        }
        if (p->n > Q_PLAN_TOKENS) {
            (void)cf_fmt(p->err, p->cap,
                         "the statement has more than %zu tokens, the limit",
                         (size_t)Q_PLAN_TOKENS);
            return CF_FALSE;
        }
    }
}

/* ------------------------------------------------------------------ *
 * The parser
 * ------------------------------------------------------------------ */

/* The token `k` places ahead; T_END stays T_END. */
static const tok* peek(const ps* p, size_t k) {
    size_t i = p->i + k;

    return &p->t[(i < p->n) ? i : p->n - 1u];
}

static const tok* take(ps* p) {
    const tok* t = peek(p, 0);

    if (p->i + 1u < p->n) {
        ++p->i;
    }
    return t;
}

static int is_word(const tok* t, const char* w) {
    return t->kind == T_WORD && same_name(t->value, w);
}

static int is_punct(const tok* t, const char* s) {
    return t->kind == T_PUNCT && strcmp(t->value, s) == 0;
}

static int accept_word(ps* p, const char* w) {
    if (!is_word(peek(p, 0), w)) {
        return 0;
    }
    (void)take(p);
    return 1;
}

static int accept_punct(ps* p, const char* s) {
    if (!is_punct(peek(p, 0), s)) {
        return 0;
    }
    (void)take(p);
    return 1;
}

static void expect_punct(ps* p, const char* s) {
    if (!p->failed && !accept_punct(p, s)) {
        char what[64];
        (void)cf_fmt(what, sizeof what, "where '%s' is expected: " OUTSIDE, s);
        fail_tok(p, peek(p, 0), what);
    }
}

/* Words that are never a bare name. */
static int reserved(const char* w) {
    static const char* const words[] = {
        "select", "from",    "where",     "group",  "having",   "order", "fetch",
        "limit",  "offset",  "join",      "inner",  "left",     "right", "full",
        "cross",  "natural", "outer",     "on",     "using",    "as",    "and",
        "or",     "not",     "is",        "null",   "in",       "like",  "between",
        "escape", "union",   "intersect", "except", "distinct", "all",   "case",
        "exists", "true",    "false",     NULL};
    size_t i;

    for (i = 0; words[i] != NULL; ++i) {
        if (same_name(w, words[i])) {
            return 1;
        }
    }
    return 0;
}

static int is_name(const tok* t) {
    return t->kind == T_QUOTED || (t->kind == T_WORD && !reserved(t->value));
}

static const char* take_name(ps* p, const char* what) {
    if (!is_name(peek(p, 0))) {
        fail_tok(p, peek(p, 0), what);
        return "";
    }
    return take(p)->value;
}

static q_expr* node(ps* p, q_xkind kind, size_t at) {
    q_expr* e = (q_expr*)zalloc(p, sizeof *e);

    if (e != NULL) {
        e->kind = kind;
        e->at   = at;
        e->end  = at;
    }
    return e;
}

/* The end of the last token taken. */
static size_t taken_end(const ps* p) {
    return (p->i > 0) ? p->t[p->i - 1u].end : 0u;
}

static int is_value(const q_expr* e) {
    return e->kind == QX_COLUMN || e->kind == QX_NUMBER || e->kind == QX_STRING ||
           e->kind == QX_BLOB || e->kind == QX_CALL || e->kind == QX_TEXT ||
           e->kind == QX_JOIN;
}

static q_expr* need_value(ps* p, q_expr* e) {
    if (e != NULL && !is_value(e)) {
        fail_at(p, e->at, "a value is expected here, not a condition");
    }
    return e;
}

static q_expr* need_condition(ps* p, q_expr* e) {
    if (e != NULL && is_value(e)) {
        fail_at(p, e->at, "a condition is expected here, such as a comparison");
    }
    return e;
}

static q_expr* parse_or(ps* p);

/* A number: 64 bits, a sign taken before it. */
static q_expr* number(ps* p, size_t at, int negated) {
    const tok*  t = take(p);
    const char* s = t->value;
    q_expr*     e = node(p, QX_NUMBER, at);

    if (e == NULL) {
        return NULL;
    }
    if (strpbrk(s, ".eE") == NULL) {
        const char* most = negated ? "9223372036854775808" : "9223372036854775807";
        const char* d    = s;
        while (d[0] == '0' && d[1] != '\0') {
            ++d;
        }
        if (strlen(d) > 19u || (strlen(d) == 19u && strcmp(d, most) > 0)) {
            fail_at(p, at, "an integer past 64 bits");
        }
    }
    e->text    = s;
    e->negated = negated;
    e->end     = t->end;
    return e;
}

/* The functions of one row, with how many arguments each takes. */
typedef struct scalar {
    const char* name;
    size_t      least, most;
    const char* takes;
} scalar;

static const scalar* scalar_named(const char* name) {
    static const scalar all[] = {{"upper", 1, 1, "upper(text)"},
                                 {"lower", 1, 1, "lower(text)"},
                                 {"trim", 1, 1, "trim(text)"},
                                 {"length", 1, 1, "length(text)"},
                                 {"replace", 3, 3, "replace(text, old, new)"},
                                 {"substr", 2, 3, "substr(text, start[, count])"}};
    size_t              i;

    for (i = 0; i < sizeof all / sizeof all[0]; ++i) {
        if (same_name(name, all[i].name)) {
            return &all[i];
        }
    }
    return NULL;
}

/* name '(' value [, value]... ')': a function of one row. */
static q_expr* text_call(ps* p, const scalar* f) {
    const tok* t    = take(p);
    q_expr*    e    = node(p, QX_TEXT, t->at);
    q_expr**   tail = (e != NULL) ? &e->args : NULL;
    size_t     n    = 0;

    if (e == NULL) {
        return NULL;
    }
    e->text = f->name;
    expect_punct(p, "(");
    if (++p->depth > Q_PLAN_DEPTH) {
        fail_at(p, t->at, "the statement is nested too deeply");
        return NULL;
    }
    if (!is_punct(peek(p, 0), ")")) {
        do {
            q_expr* a = need_value(p, parse_or(p));
            if (p->failed || a == NULL) {
                return NULL;
            }
            *tail = a;
            tail  = &a->next;
            ++n;
        } while (accept_punct(p, ","));
    }
    --p->depth;
    expect_punct(p, ")");
    if (!p->failed && (n < f->least || n > f->most)) {
        char what[96];
        (void)cf_fmt(what, sizeof what, "it is written %s", f->takes);
        fail_at(p, t->at, what);
    }
    e->end = taken_end(p);
    return e;
}

/* name '(' ... ')': one of the five aggregates. */
static q_expr* call(ps* p) {
    static const char* const names[] = {"count", "sum", "min", "max", "avg", NULL};
    const tok*               t       = take(p);
    q_expr*                  e;
    size_t                   i;

    for (i = 0; names[i] != NULL && !same_name(t->value, names[i]); ++i) {
    }
    if (names[i] == NULL) {
        char what[128];
        (void)cf_fmt(what, sizeof what, "function '%s' is not allowed: it is " OUTSIDE,
                     t->value);
        fail_at(p, t->at, what);
        return NULL;
    }
    e = node(p, QX_CALL, t->at);
    if (e == NULL) {
        return NULL;
    }
    e->text = names[i];
    expect_punct(p, "(");
    if (is_punct(peek(p, 0), "*")) {
        if (i != 0) {
            fail_tok(p, peek(p, 0), "is only count's: " OUTSIDE);
            return NULL;
        }
        e->args = node(p, QX_STAR, take(p)->at);
    } else if (is_word(peek(p, 0), "distinct") || is_word(peek(p, 0), "all")) {
        fail_tok(p, peek(p, 0), "is " OUTSIDE);
    } else if (++p->depth > Q_PLAN_DEPTH) {
        fail_at(p, t->at, "the statement is nested too deeply");
    } else {
        e->args = need_value(p, parse_or(p));
        --p->depth;
    }
    if (is_punct(peek(p, 0), ",")) {
        fail_tok(p, peek(p, 0), "- an aggregate takes one argument: " OUTSIDE);
    }
    expect_punct(p, ")");
    e->end = taken_end(p);
    if (is_word(peek(p, 0), "over")) {
        fail_tok(p, peek(p, 0), "- a window function is " OUTSIDE);
    } else if (is_word(peek(p, 0), "filter")) {
        fail_tok(p, peek(p, 0), "is " OUTSIDE);
    }
    return e;
}

/* [[schema.]relation.]column */
static q_expr* column(ps* p) {
    const tok*  t = take(p);
    q_expr*     e = node(p, QX_COLUMN, t->at);
    const char* a = t->value;
    const char* b = NULL;
    const char* c = NULL;

    if (e == NULL) {
        return NULL;
    }
    if (accept_punct(p, ".")) {
        b = take_name(p, "where a name is expected");
        if (accept_punct(p, ".")) {
            c = take_name(p, "where a name is expected");
        }
    }
    e->column   = (c != NULL) ? c : (b != NULL) ? b : a;
    e->relation = (c != NULL) ? b : (b != NULL) ? a : NULL;
    e->schema   = (c != NULL) ? a : NULL;
    e->end      = taken_end(p);
    return e;
}

static q_expr* primary(ps* p) {
    const tok* t = peek(p, 0);
    q_expr*    e;

    if (p->failed) {
        return NULL;
    }
    if (is_punct(t, "(")) {
        size_t at = take(p)->at;
        if (++p->depth > Q_PLAN_DEPTH) {
            fail_at(p, at, "the statement is nested too deeply");
            return NULL;
        }
        e = parse_or(p);
        expect_punct(p, ")");
        --p->depth;
        return e;
    }
    if (is_punct(t, "-") && peek(p, 1)->kind == T_NUMBER) {
        size_t at = take(p)->at;
        return number(p, at, 1);
    }
    if (t->kind == T_NUMBER) {
        return number(p, t->at, 0);
    }
    if (t->kind == T_STRING || t->kind == T_BLOB) {
        e = node(p, (t->kind == T_STRING) ? QX_STRING : QX_BLOB, t->at);
        if (e != NULL) {
            e->text = t->value;
            e->end  = take(p)->end;
        }
        return e;
    }
    if (t->kind == T_WORD && is_punct(peek(p, 1), "(") && !reserved(t->value)) {
        const scalar* f = scalar_named(t->value);
        return (f != NULL) ? text_call(p, f) : call(p);
    }
    if (is_name(t)) {
        return column(p);
    }
    if (is_word(t, "select")) {
        fail_tok(p, t, "- a subquery is " OUTSIDE);
    } else if (t->kind == T_WORD &&
               (same_name(t->value, "case") || same_name(t->value, "exists") ||
                same_name(t->value, "true") || same_name(t->value, "false"))) {
        fail_tok(p, t, "is " OUTSIDE);
    } else if (is_word(t, "null")) {
        fail_tok(p, t, "is written only after IS: a NULL value is " OUTSIDE);
    } else if (t->kind == T_PUNCT) {
        fail_tok(p, t, "where a value is expected: " OUTSIDE);
    } else {
        fail_tok(p, t, "where a value is expected");
    }
    return NULL;
}

/* One character of UTF-8, however many bytes it takes. */
static int one_character(const char* s) {
    const size_t n = strlen(s);
    size_t       i = 1;

    while (i < n && ((unsigned char)s[i] & 0xC0u) == 0x80u) {
        ++i; /* a byte that goes on with the character */
    }
    return n != 0u && i == n && cf_encoding_check(NULL, s, n, NULL);
}

/* A value, or several joined by '||'. */
static q_expr* operand(ps* p) {
    q_expr* first = primary(p);
    q_expr* last  = first;
    q_expr* e;

    if (p->failed || first == NULL || !is_punct(peek(p, 0), "||")) {
        return first;
    }
    e = node(p, QX_JOIN, first->at);
    if (e == NULL) {
        return NULL;
    }
    e->args = need_value(p, first);
    while (!p->failed && accept_punct(p, "||")) {
        q_expr* next = need_value(p, primary(p));
        if (p->failed || next == NULL) {
            return NULL;
        }
        last->next = next;
        last       = next;
    }
    e->end = taken_end(p);
    return e;
}

/* "a value", then at most one test of it. */
static q_expr* predicate(ps* p) {
    q_expr*    left = operand(p);
    q_expr*    e    = left;
    const tok* t    = peek(p, 0);
    int        negated;

    if (p->failed || left == NULL) {
        return left;
    }
    negated = is_word(t, "not") &&
              (is_word(peek(p, 1), "in") || is_word(peek(p, 1), "between") ||
               is_word(peek(p, 1), "like"));
    if (negated) {
        (void)take(p);
        t = peek(p, 0);
    }
    if (is_punct(t, "=") || is_punct(t, "<>") || is_punct(t, "!=") ||
        is_punct(t, "<") || is_punct(t, "<=") || is_punct(t, ">") ||
        is_punct(t, ">=")) {
        e = node(p, QX_COMPARE, left->at);
        if (e == NULL) {
            return NULL;
        }
        (void)take(p);
        e->text    = is_punct(t, "!=") ? "<>" : t->value;
        e->args    = need_value(p, left);
        left->next = need_value(p, operand(p));
    } else if (is_word(t, "is")) {
        e = node(p, QX_ISNULL, left->at);
        if (e == NULL) {
            return NULL;
        }
        (void)take(p);
        e->args    = need_value(p, left);
        e->negated = accept_word(p, "not");
        if (!accept_word(p, "null")) {
            fail_tok(p, peek(p, 0), "- only IS [NOT] NULL: " OUTSIDE);
        }
    } else if (is_word(t, "in")) {
        q_expr* last;
        e = node(p, QX_IN, left->at);
        if (e == NULL) {
            return NULL;
        }
        (void)take(p);
        e->args = need_value(p, left);
        last    = left;
        expect_punct(p, "(");
        if (is_punct(peek(p, 0), ")")) {
            fail_tok(p, peek(p, 0), "- an empty IN list is " OUTSIDE);
        }
        do {
            q_expr* item = need_value(p, operand(p));
            if (p->failed || item == NULL) {
                return NULL;
            }
            last->next = item;
            last       = item;
        } while (accept_punct(p, ","));
        expect_punct(p, ")");
    } else if (is_word(t, "between")) {
        q_expr* low;
        e = node(p, QX_BETWEEN, left->at);
        if (e == NULL) {
            return NULL;
        }
        (void)take(p);
        e->args = need_value(p, left);
        low     = need_value(p, operand(p));
        if (!p->failed && !accept_word(p, "and")) {
            fail_tok(p, peek(p, 0), "where AND is expected");
        }
        if (low != NULL) {
            left->next = low;
            low->next  = need_value(p, operand(p));
        }
    } else if (is_word(t, "like")) {
        q_expr* pattern;
        e = node(p, QX_LIKE, left->at);
        if (e == NULL) {
            return NULL;
        }
        (void)take(p);
        e->args = need_value(p, left);
        pattern = need_value(p, operand(p));
        if (pattern == NULL) {
            return NULL;
        }
        left->next = pattern;
        if (accept_word(p, "escape")) {
            if (peek(p, 0)->kind != T_STRING || !one_character(peek(p, 0)->value)) {
                fail_tok(p, peek(p, 0), "- ESCAPE takes one character");
            }
            pattern->next = primary(p);
        }
    }
    if (e == NULL) {
        return NULL;
    }
    if (e != left) {
        e->negated |= negated;
        e->end = taken_end(p);
    }
    t = peek(p, 0);
    if (is_punct(t, "+") || is_punct(t, "-") || is_punct(t, "*") || is_punct(t, "/") ||
        is_punct(t, "%") || is_punct(t, "&") || is_punct(t, "|") || is_punct(t, "~") ||
        is_punct(t, "<<") || is_punct(t, ">>")) {
        fail_tok(p, t, "- arithmetic is " OUTSIDE);
    } else if (t->kind == T_PUNCT && strpbrk(t->value, "=<>!") != NULL) {
        fail_tok(p, t, "- this comparison is " OUTSIDE);
    }
    return e;
}

static q_expr* parse_not(ps* p) {
    q_expr* e;

    if (p->failed) {
        return NULL;
    }
    if (!is_word(peek(p, 0), "not")) {
        return predicate(p);
    }
    e = node(p, QX_NOT, take(p)->at);
    if (e == NULL) {
        return NULL;
    }
    if (++p->depth > Q_PLAN_DEPTH) {
        fail_at(p, e->at, "the statement is nested too deeply");
        return NULL;
    }
    e->args = need_condition(p, parse_not(p));
    --p->depth;
    e->end = taken_end(p);
    return e;
}

/* Conditions joined by one word: AND over NOTs, OR over ANDs. */
static q_expr* joined(ps* p, q_xkind kind, const char* word, q_expr* (*side)(ps*)) {
    q_expr* first = side(p);
    q_expr* last  = first;
    q_expr* e;

    if (p->failed || first == NULL || !is_word(peek(p, 0), word)) {
        return first;
    }
    e = node(p, kind, first->at);
    if (e == NULL) {
        return NULL;
    }
    e->args = need_condition(p, first);
    while (!p->failed && accept_word(p, word)) {
        q_expr* next = need_condition(p, side(p));
        if (next == NULL) {
            return NULL;
        }
        last->next = next;
        last       = next;
    }
    e->end = taken_end(p);
    return e;
}

static q_expr* parse_and(ps* p) {
    return joined(p, QX_AND, "and", parse_not);
}

static q_expr* parse_or(ps* p) {
    return joined(p, QX_OR, "or", parse_and);
}

static void items(ps* p, q_plan* plan) {
    q_item** tail = &plan->items;

    do {
        const tok* t  = peek(p, 0);
        q_item*    it = (q_item*)zalloc(p, sizeof *it);

        if (it == NULL) {
            return;
        }
        it->at = t->at;
        if (accept_punct(p, "*")) {
            /* every column */
        } else if (is_name(t) && is_punct(peek(p, 1), ".") &&
                   is_punct(peek(p, 2), "*")) {
            it->star_of = take(p)->value;
            (void)take(p);
            (void)take(p);
        } else if (is_word(t, "distinct") || is_word(t, "all")) {
            fail_tok(p, t, "is " OUTSIDE);
        } else {
            it->e   = need_value(p, parse_or(p));
            it->end = taken_end(p);
            if (accept_word(p, "as")) {
                it->alias = take_name(p, "where an alias is expected");
            } else if (is_name(peek(p, 0))) {
                it->alias = take(p)->value;
            }
        }
        *tail = it;
        tail  = &it->next;
    } while (!p->failed && accept_punct(p, ","));
}

/* A table, or source('locator'), with its alias. */
static void relation(ps* p, q_plan* plan, int join) {
    q_relation* r;
    const tok*  t = peek(p, 0);

    if (plan->nrel == Q_PLAN_RELATIONS) {
        fail_tok(p, t, "- more relations than the limit of a statement");
        return;
    }
    r       = &plan->rel[plan->nrel++];
    r->join = join;
    r->at   = t->at;
    if (is_punct(t, "(")) {
        fail_tok(p, t, "- a subquery or a join in parentheses is " OUTSIDE);
        return;
    }
    if (is_word(t, "source") && is_punct(peek(p, 1), "(")) {
        (void)take(p);
        (void)take(p);
        t = peek(p, 0);
        if (t->kind != T_STRING) {
            fail_tok(p, t, "- source() takes a string literal");
            return;
        }
        r->at      = t->at;
        r->locator = take(p)->value;
        expect_punct(p, ")");
    } else {
        r->name = take_name(p, "where a table is expected");
        if (accept_punct(p, ".")) {
            r->schema = r->name;
            r->name   = take_name(p, "where a table is expected");
        }
        if (is_punct(peek(p, 0), "(")) {
            fail_tok(p, t, "- a table function other than source() is " OUTSIDE);
            return;
        }
    }
    if (accept_word(p, "as")) {
        r->alias = take_name(p, "where an alias is expected");
    } else if (is_name(peek(p, 0)) &&
               !(plan->items == NULL && is_word(peek(p, 0), "set"))) {
        /* An UPDATE has no items yet, and its SET is no alias. */
        r->alias = take(p)->value;
    }
}

static void from(ps* p, q_plan* plan) {
    do {
        relation(p, plan, 0);
        while (!p->failed) {
            const tok* t = peek(p, 0);
            int        kind;

            if (accept_word(p, "join")) {
                kind = 1;
            } else if (accept_word(p, "inner")) {
                kind = 1;
                if (!accept_word(p, "join")) {
                    fail_tok(p, peek(p, 0), "where JOIN is expected");
                }
            } else if (accept_word(p, "left")) {
                kind = 2;
                (void)accept_word(p, "outer");
                if (!accept_word(p, "join")) {
                    fail_tok(p, peek(p, 0), "where JOIN is expected");
                }
            } else if (is_word(t, "right") || is_word(t, "full") ||
                       is_word(t, "cross") || is_word(t, "natural")) {
                fail_tok(p, t, "- this JOIN is " OUTSIDE);
                return;
            } else {
                break;
            }
            relation(p, plan, kind);
            if (p->failed) {
                return;
            }
            if (!accept_word(p, "on")) {
                fail_tok(p, peek(p, 0), "- a JOIN needs ON");
                return;
            }
            plan->rel[plan->nrel - 1u].on = need_condition(p, parse_or(p));
        }
    } while (!p->failed && accept_punct(p, ","));
}

static void group_by(ps* p, q_plan* plan) {
    q_expr** tail = &plan->group;

    if (!accept_word(p, "by")) {
        fail_tok(p, peek(p, 0), "where BY is expected");
    }
    do {
        q_expr* e = primary(p);
        if (p->failed || e == NULL) {
            return;
        }
        if (e->kind != QX_COLUMN) {
            fail_at(p, e->at, "GROUP BY takes columns");
            return;
        }
        *tail = e;
        tail  = &e->next;
    } while (accept_punct(p, ","));
}

static void order_by(ps* p, q_plan* plan) {
    q_sort** tail = &plan->order;

    if (!accept_word(p, "by")) {
        fail_tok(p, peek(p, 0), "where BY is expected");
    }
    do {
        q_sort* s = (q_sort*)zalloc(p, sizeof *s);
        if (s == NULL) {
            return;
        }
        s->e = need_value(p, operand(p));
        if (p->failed || s->e == NULL) {
            return;
        }
        if (s->e->kind != QX_COLUMN && s->e->kind != QX_CALL && s->e->kind != QX_TEXT &&
            s->e->kind != QX_JOIN) {
            fail_at(p, s->e->at, "a sort key is a column or an expression of columns");
            return;
        }
        if (is_word(peek(p, 0), "collate")) {
            fail_tok(p, peek(p, 0), "is " OUTSIDE);
        }
        if (!accept_word(p, "asc")) {
            s->desc = accept_word(p, "desc");
        }
        if (accept_word(p, "nulls")) {
            if (accept_word(p, "first")) {
                s->nulls = 1;
            } else if (accept_word(p, "last")) {
                s->nulls = 2;
            } else {
                fail_tok(p, peek(p, 0), "where FIRST or LAST is expected");
            }
        }
        *tail = s;
        tail  = &s->next;
    } while (!p->failed && accept_punct(p, ","));
}

/* A row limit's integer. */
static void row_count(ps* p, q_plan* plan) {
    const tok* t = peek(p, 0);

    if (t->kind != T_NUMBER || strpbrk(t->value, ".eE") != NULL) {
        fail_tok(p, t, "- the row limit is an integer that is not negative");
        return;
    }
    plan->limit = take(p)->value;
}

/* FETCH FIRST n ROWS ONLY, or SQLite's LIMIT n, the same plan. */
static void fetch(ps* p, q_plan* plan) {
    const tok* at = peek(p, 0);

    if (accept_word(p, "limit")) {
        row_count(p, plan);
    } else if (accept_word(p, "fetch")) {
        if (!accept_word(p, "first") && !accept_word(p, "next")) {
            fail_tok(p, peek(p, 0), "where FIRST is expected");
        }
        row_count(p, plan);
        if (!p->failed && !accept_word(p, "rows") && !accept_word(p, "row")) {
            fail_tok(p, peek(p, 0), "where ROWS is expected");
        }
        if (!p->failed && !accept_word(p, "only")) {
            fail_tok(p, peek(p, 0), "where ONLY is expected");
        }
    } else {
        return;
    }
    if (!p->failed && plan->order == NULL) {
        fail_at(p, at->at, "a row limit needs an ORDER BY before it");
    }
}

/* One column = literal of an UPDATE. */
static q_set* setting(ps* p, const q_set* before) {
    q_set*     s = (q_set*)zalloc(p, sizeof *s);
    const tok* t = peek(p, 0);

    if (s == NULL) {
        return NULL;
    }
    if (!is_name(t)) {
        fail_tok(p, t, "where a column is expected");
        return NULL;
    }
    s->to = column(p);
    if (!p->failed && s->to->relation != NULL) {
        fail_at(p, t->at, "SET names a column alone, without its table");
    }
    for (; before != NULL && !p->failed; before = before->next) {
        if (same_name(before->to->column, s->to->column)) {
            fail_at(p, t->at, "a column is set twice");
        }
    }
    expect_punct(p, "=");
    t = peek(p, 0);
    if (p->failed) {
        return NULL;
    }
    if (is_word(t, "null") || is_word(t, "true") || is_word(t, "false")) {
        s->word = is_word(t, "null") ? "null" : is_word(t, "true") ? "true" : "false";
        (void)take(p);
    } else {
        q_expr* e = operand(p);

        if (e != NULL && (e->kind == QX_NUMBER || e->kind == QX_STRING)) {
            s->as = e;
        } else if (e != NULL && (e->kind == QX_TEXT || e->kind == QX_JOIN)) {
            s->made = e;
        } else if (!p->failed) {
            fail_tok(p, t,
                     "where a number, a string, TRUE, FALSE, NULL, a function of "
                     "texts or values joined by || are expected");
        } else {
            /* said */
        }
    }
    return p->failed ? NULL : s;
}

/* The value that `s` makes, as the item `at` of the rows. All but length() are
   texts, and are made one here: replace() of a number that finds nothing gives the
   number in some versions of SQLite. */
static q_item* made_item(ps* p, q_set* s, int at) {
    q_item* it = (q_item*)zalloc(p, sizeof *it);

    if (it == NULL) {
        return NULL;
    }
    s->from  = at;
    it->name = "made";
    it->e    = s->made;
    if (s->made->kind == QX_TEXT && strcmp(s->made->text, "length") != 0) {
        q_expr* whole = node(p, QX_JOIN, s->made->at);
        q_expr* none  = node(p, QX_STRING, s->made->at);

        if (whole == NULL || none == NULL) {
            return NULL;
        }
        none->text    = "";
        whole->args   = s->made;
        s->made->next = none;
        it->e         = whole;
        s->made       = whole;
    }
    return it;
}

/* UPDATE <table> SET <column> = <value>[, ...]. The first item of its plan is the
   row, which update.c names, and the others are the values that are made. */
static void update(ps* p, q_plan* plan) {
    q_set** tail = &plan->set;
    q_set*  s;
    q_item* last;
    int     at = 0;

    relation(p, plan, 0);
    if (!p->failed && plan->rel[0].locator != NULL) {
        fail_at(p, plan->rel[0].at, "UPDATE changes a --source, not source()");
    }
    if (!p->failed && !accept_word(p, "set")) {
        fail_tok(p, peek(p, 0), "where SET is expected");
    }
    do {
        *tail = p->failed ? NULL : setting(p, plan->set);
        tail  = (*tail != NULL) ? &(*tail)->next : tail;
    } while (!p->failed && accept_punct(p, ","));
    plan->items = (q_item*)zalloc(p, sizeof *plan->items);
    if (plan->items != NULL) {
        plan->items->e    = node(p, QX_NUMBER, 0);
        plan->items->name = "row";
        if (plan->items->e != NULL) {
            plan->items->e->text = "1";
        }
    }
    last = plan->items;
    for (s = plan->set; s != NULL && last != NULL && !p->failed; s = s->next) {
        if (s->made != NULL) {
            last->next = made_item(p, s, ++at);
            last       = last->next;
        }
    }
}

/* The end of the statement, and nothing behind it. */
static void finished(ps* p) {
    int ended = 0;

    while (!p->failed && accept_punct(p, ";")) {
        ended = 1;
    }
    if (!p->failed && peek(p, 0)->kind != T_END) {
        if (ended) {
            fail_at(p, peek(p, 0)->at, "one statement only: more follows it");
        } else {
            fail_tok(p, peek(p, 0), "is " OUTSIDE);
        }
    }
}

static void statement(ps* p, q_plan* plan) {
    if (accept_word(p, "update")) {
        update(p, plan);
        if (!p->failed && accept_word(p, "where")) {
            plan->where = need_condition(p, parse_or(p));
        }
        finished(p);
        return;
    }
    (void)take(p); /* SELECT */
    items(p, plan);
    if (!p->failed && accept_word(p, "from")) {
        from(p, plan);
    }
    if (!p->failed && accept_word(p, "where")) {
        plan->where = need_condition(p, parse_or(p));
    }
    if (!p->failed && accept_word(p, "group")) {
        group_by(p, plan);
    }
    if (!p->failed && accept_word(p, "having")) {
        plan->having = need_condition(p, parse_or(p));
    }
    if (!p->failed && accept_word(p, "order")) {
        order_by(p, plan);
    }
    if (!p->failed) {
        fetch(p, plan);
    }
    finished(p);
}

q_plan* q_parse(cf_arena* ar, const char* sql, char* err, size_t cap) {
    ps      p;
    q_plan* plan;

    memset(&p, 0, sizeof p);
    p.sql = sql;
    p.ar  = ar;
    p.err = err;
    p.cap = cap;
    plan  = (q_plan*)zalloc(&p, sizeof *plan);
    if (plan != NULL && tokens(&p)) {
        plan->sql = sql;
        statement(&p, plan);
    } else {
        p.failed = 1;
    }
    free(p.t);
    return p.failed ? NULL : plan;
}

/* ------------------------------------------------------------------ *
 * The binder
 * ------------------------------------------------------------------ */

int q_bind_locators(const q_plan* p, char* err, size_t cap) {
    size_t i;

    for (i = 0; i < p->nrel; ++i) {
        q_entry e;
        char    why[384];
        int     rc;

        if (p->rel[i].locator == NULL) {
            continue;
        }
        rc = q_source_locator(p->rel[i].locator, &e, why, sizeof why);
        q_entry_free(&e);
        if (rc != 0) {
            point(err, cap, p->sql, p->rel[i].at, why);
            return 2;
        }
    }
    return 0;
}

typedef struct binder {
    q_plan* p;
    ps      s; /* for the messages and the arena */
} binder;

/* Whether `r` is one `schema`.`relation` can mean. */
static int names(const q_relation* r, const char* schema, const char* relation) {
    if (schema == NULL) {
        return same_name(r->exposed, relation);
    }
    /* An alias hides the schema and the name. */
    return r->alias == NULL && r->name != NULL && same_name(r->table->schema, schema) &&
           same_name(r->table->name, relation);
}

/* The column bound among relations [lo, hi). */
static void bind_column(binder* b, q_expr* e, size_t lo, size_t hi) {
    q_plan* p     = b->p;
    size_t  found = 0, i, j;
    char    what[256];

    for (i = lo; i < hi; ++i) {
        const q_table* t = p->rel[i].table;

        if (e->relation != NULL && !names(&p->rel[i], e->schema, e->relation)) {
            continue;
        }
        for (j = 0; j < t->ncols; ++j) {
            if (same_name(t->column[j], e->column)) {
                e->rel = (int)i;
                e->col = (int)j;
                ++found;
            }
        }
    }
    if (found != 1u) {
        (void)cf_fmt(what, sizeof what, "%s column '%s%s%s'",
                     (found == 0) ? "no such" : "ambiguous",
                     (e->relation != NULL) ? e->relation : "",
                     (e->relation != NULL) ? "." : "", e->column);
        fail_at(&b->s, e->at, what);
    }
}

/* Every column of `e` bound among relations [lo, hi); an aggregate only
   where `aggregates` says, and none inside one. Returns whether `e` holds
   an aggregate. */
static int bind_expr(binder* b, q_expr* e, size_t lo, size_t hi, int aggregates) {
    q_expr* a;
    int     found = 0;

    if (e == NULL || b->s.failed) {
        return 0;
    }
    if (e->kind == QX_COLUMN) {
        bind_column(b, e, lo, hi);
        return 0;
    }
    if (e->kind == QX_CALL) {
        if (!aggregates) {
            fail_at(&b->s, e->at, "an aggregate is not allowed here");
        }
        aggregates = 0;
        found      = 1;
    }
    for (a = e->args; a != NULL; a = a->next) {
        found |= bind_expr(b, a, lo, hi, aggregates);
    }
    return found;
}

/* In a grouped query, a column outside an aggregate is a column of GROUP
   BY. */
static void check_grouped(binder* b, const q_expr* e) {
    const q_expr* a;

    if (e == NULL || b->s.failed || e->kind == QX_CALL) {
        return;
    }
    if (e->kind == QX_COLUMN) {
        for (a = b->p->group; a != NULL; a = a->next) {
            if (a->rel == e->rel && a->col == e->col) {
                return;
            }
        }
        {
            char what[256];
            (void)cf_fmt(what, sizeof what,
                         "column '%s' is neither in GROUP BY nor in an aggregate",
                         e->column);
            fail_at(&b->s, e->at, what);
        }
        return;
    }
    for (a = e->args; a != NULL; a = a->next) {
        check_grouped(b, a);
    }
}

/* The relation's table among the bound sources: by schema and name, or by
   name alone, temp and main first as SQLite looks. */
static const q_table* find_table(binder* b, const q_relation* r, const q_table* tables,
                                 size_t n) {
    static const char* const first[] = {"temp", "main"};
    const q_table*           found   = NULL;
    size_t                   i, k, count = 0;
    char                     what[256];

    for (k = 0; r->schema == NULL && k < 2u; ++k) {
        for (i = 0; i < n; ++i) {
            if (same_name(tables[i].schema, first[k]) &&
                same_name(tables[i].name, r->name)) {
                return &tables[i];
            }
        }
    }
    for (i = 0; i < n; ++i) {
        if (same_name(tables[i].name, r->name) &&
            (r->schema == NULL || same_name(tables[i].schema, r->schema))) {
            found = &tables[i];
            ++count;
        }
    }
    if (count != 1u) {
        (void)cf_fmt(what, sizeof what, "%s: %s%s%s",
                     (count == 0) ? "no such table" : "ambiguous table",
                     (r->schema != NULL) ? r->schema : "",
                     (r->schema != NULL) ? "." : "", r->name);
        fail_at(&b->s, r->at, what);
        return NULL;
    }
    return found;
}

/* Whether SQLite keeps the name for itself: an alias may be it, no table. */
static int reserved_name(const char* name) {
    static const char prefix[] = "sqlite_";
    size_t            i;

    for (i = 0; i < sizeof prefix - 1u; ++i) {
        if (lower((unsigned char)name[i]) != prefix[i]) {
            return 0;
        }
    }
    return 1;
}

/* Whether a relation of the manifest's default namespace has the name. */
static int name_taken(const q_plan* p, const char* name) {
    size_t i;

    for (i = 0; i < p->nrel; ++i) {
        const q_relation* r = &p->rel[i];

        if (r->locator == NULL && same_name(r->table->name, name)) {
            return 1;
        }
        if (r->lowered != NULL && same_name(r->lowered, name)) {
            return 1;
        }
    }
    return 0;
}

/* Whether two relations are tables of one name in two schemas, with no alias:
   `schema.name` still says which is meant. */
static int two_tables(const q_relation* a, const q_relation* b) {
    return a->locator == NULL && b->locator == NULL && a->alias == NULL &&
           b->alias == NULL && !same_name(a->table->schema, b->table->schema);
}

/* The name each relation is written under: the one it is read under, or for
   the second table of that name one with a number no other relation has. */
static void write_names(binder* b) {
    q_plan* p = b->p;
    size_t  i, j, next;

    for (i = 0; i < p->nrel; ++i) {
        q_relation* r    = &p->rel[i];
        int         used = 0;

        r->written = r->exposed;
        for (j = 0; j < p->nrel; ++j) {
            const q_relation* o = &p->rel[j];

            used |= j < i && same_name(o->written, r->written);
            r->main_named |= r->locator == NULL && o->locator == NULL &&
                             same_name(r->table->schema, "main") &&
                             !same_name(o->table->schema, "main") &&
                             same_name(o->table->name, r->table->name);
        }
        for (next = 2; used; ++next) {
            const size_t cap  = strlen(r->exposed) + 24u;
            char*        text = (char*)zalloc(&b->s, cap);

            if (text == NULL) {
                return;
            }
            (void)cf_fmt(text, cap, "%s_%zu", r->exposed, next);
            r->written = text;
            used       = 0;
            for (j = 0; j < p->nrel; ++j) {
                used |= j != i && (same_name(p->rel[j].exposed, r->written) ||
                                   (j < i && same_name(p->rel[j].written, r->written)));
            }
        }
    }
}

/* The name of each source() relation: its alias, or source_1, source_2 in
   order of appearance, passing over a name already used. */
static void name_relations(binder* b) {
    q_plan* p = b->p;
    size_t  i, j, k = 0, next;
    char    name[32];

    for (i = 0; i < p->nrel; ++i) {
        q_relation* r = &p->rel[i];

        if (r->locator == NULL) {
            r->exposed = (r->alias != NULL) ? r->alias : r->table->name;
            continue;
        }
        ++k;
        if (r->alias != NULL && !reserved_name(r->alias) && !name_taken(p, r->alias)) {
            r->lowered = r->alias;
        } else {
            for (next = k;; ++next) {
                int used = 0;
                (void)cf_fmt(name, sizeof name, "source_%zu", next);
                for (j = 0; j < p->nrel; ++j) {
                    used |= p->rel[j].alias != NULL && same_name(p->rel[j].alias, name);
                }
                if (!used && !name_taken(p, name)) {
                    break;
                }
            }
            r->lowered = keep(&b->s, name, strlen(name));
            if (r->lowered == NULL) {
                return;
            }
        }
        r->exposed = (r->alias != NULL) ? r->alias : r->lowered;
    }
    for (i = 0; i < p->nrel; ++i) {
        for (j = 0; j < i; ++j) {
            if (same_name(p->rel[i].exposed, p->rel[j].exposed) &&
                !two_tables(&p->rel[i], &p->rel[j])) {
                char what[256];
                (void)cf_fmt(what, sizeof what,
                             "two relations are named '%s' here: give one an alias",
                             p->rel[i].exposed);
                fail_at(&b->s, p->rel[i].at, what);
                return;
            }
        }
    }
    write_names(b);
}

/* Each '*' replaced by its columns. */
static void expand_stars(binder* b) {
    q_item** at = &b->p->items;

    while (*at != NULL && !b->s.failed) {
        q_item*  star = *at;
        q_item*  rest = star->next;
        q_item** tail = at;
        size_t   i, j, matched = 0;

        if (star->e != NULL) {
            at = &star->next;
            continue;
        }
        for (i = 0; i < b->p->nrel; ++i) {
            const q_relation* r = &b->p->rel[i];

            if (star->star_of != NULL && !same_name(r->exposed, star->star_of)) {
                continue;
            }
            ++matched;
            for (j = 0; j < r->table->ncols; ++j) {
                q_item* it = (q_item*)zalloc(&b->s, sizeof *it);
                q_expr* e  = node(&b->s, QX_COLUMN, star->at);

                if (it == NULL || e == NULL) {
                    return;
                }
                e->column = r->table->column[j];
                e->rel    = (int)i;
                e->col    = (int)j;
                it->e     = e;
                it->at    = star->at;
                it->name  = e->column;
                *tail     = it;
                tail      = &it->next;
            }
        }
        if (matched == 0) {
            fail_at(&b->s, star->at,
                    (star->star_of != NULL) ? "no such table before '.*'"
                                            : "'*' needs a FROM");
            return;
        }
        *tail = rest;
        at    = tail;
    }
}

/* The result's column names, as SQLite gives them: the alias, a column's
   own name, or the expression as it was written. */
static void name_items(binder* b) {
    q_item* it;
    size_t  n = 0;

    for (it = b->p->items; it != NULL && !b->s.failed; it = it->next) {
        if (++n > Q_PLAN_COLUMNS) {
            fail_at(&b->s, it->at, "more than 2000 result columns, the limit");
            return;
        }
        if (it->name != NULL) {
            continue; /* from a '*' */
        }
        if (it->alias != NULL) {
            it->name = it->alias;
        } else if (it->e->kind == QX_COLUMN) {
            it->name = b->p->rel[it->e->rel].table->column[it->e->col];
        } else {
            it->name = keep(&b->s, b->p->sql + it->at, it->end - it->at);
        }
    }
}

/* A sort key that is a bare name of a result column is that column. */
static int bind_sort(binder* b, q_sort* s) {
    q_item* it;
    size_t  found = 0;

    if (s->e->kind == QX_COLUMN && s->e->relation == NULL) {
        for (it = b->p->items; it != NULL; it = it->next) {
            if (same_name(it->name, s->e->column)) {
                s->output = it->name;
                ++found;
            }
        }
        if (found > 1u) {
            char what[256];
            (void)cf_fmt(what, sizeof what, "ambiguous column '%s'", s->e->column);
            fail_at(&b->s, s->e->at, what);
        }
        if (found != 0) {
            return 0;
        }
    }
    return bind_expr(b, s->e, 0, b->p->nrel, 1);
}

int q_bind(cf_arena* ar, q_plan* p, const q_table* tables, size_t ntables,
           const q_table* const* views, char* err, size_t cap) {
    binder  b;
    q_item* it;
    q_sort* s;
    q_set*  u;
    q_expr* g;
    size_t  i, chain = 0;
    int     grouped;

    memset(&b, 0, sizeof b);
    b.p     = p;
    b.s.sql = p->sql;
    b.s.ar  = ar;
    b.s.err = err;
    b.s.cap = cap;
    for (i = 0; i < p->nrel; ++i) {
        p->rel[i].table = (p->rel[i].locator != NULL)
                              ? views[i]
                              : find_table(&b, &p->rel[i], tables, ntables);
        if (b.s.failed) {
            return 2;
        }
    }
    name_relations(&b);
    if (!b.s.failed) {
        expand_stars(&b);
    }
    /* An ON sees the relations of its own chain of joins, up to its own:
       then ',' binds alike in SQLite and in the standard. */
    for (i = 0; i < p->nrel; ++i) {
        if (p->rel[i].join == 0) {
            chain = i;
        }
        (void)bind_expr(&b, p->rel[i].on, chain, i + 1u, 0);
    }
    grouped = p->group != NULL;
    for (it = p->items; it != NULL; it = it->next) {
        grouped |= bind_expr(&b, it->e, 0, p->nrel, 1);
    }
    (void)bind_expr(&b, p->where, 0, p->nrel, 0);
    for (u = p->set; u != NULL; u = u->next) {
        (void)bind_expr(&b, u->to, 0, p->nrel, 0);
        /* Bound as an item already; here to have no aggregate. */
        (void)bind_expr(&b, u->made, 0, p->nrel, 0);
    }
    for (g = p->group; g != NULL; g = g->next) {
        (void)bind_expr(&b, g, 0, p->nrel, 0);
    }
    grouped |= bind_expr(&b, p->having, 0, p->nrel, 1);
    name_items(&b);
    for (s = p->order; s != NULL && !b.s.failed; s = s->next) {
        grouped |= bind_sort(&b, s);
    }
    if (b.s.failed) {
        return 2;
    }
    if (grouped) {
        for (it = p->items; it != NULL; it = it->next) {
            check_grouped(&b, it->e);
        }
        check_grouped(&b, p->having);
        for (s = p->order; s != NULL; s = s->next) {
            if (s->output == NULL) {
                check_grouped(&b, s->e);
            }
        }
    } else if (p->having != NULL) {
        fail_at(&b.s, p->having->at, "HAVING needs GROUP BY or an aggregate");
    }
    return b.s.failed ? 2 : 0;
}
