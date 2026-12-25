/*
 * expr.c - "${= 8000 + 80}": simple expressions in a string (Y-41-m, D-228). C89.
 *
 * The evaluator of the `expr` extension. It is handed one expression - the
 * bytes between "${=" and its "}", the references in it already replaced by
 * the key space (validate.c) - and returns its result written as text. It is
 * small and total: integer and real literals, text literals in single
 * quotes, parentheses, unary minus and the binary + - * /, with the usual
 * precedence, left to right. No function, loop, condition or variable; a
 * recursive descent that consumes at least one byte at each step, so it
 * ends. Its size is bounded by `max_ops` (operations and literals), its
 * nesting by EXPR_DEPTH, and a result of text is no longer than the
 * expression that made it.
 *
 * The types: integer and integer give integer (a division is refused when
 * it leaves a remainder); an integer and a real give a real; `+` on two
 * texts concatenates; a text and a number, and every other operator on a
 * text, are refused. Integer overflow past 64 bits, a division by zero and
 * a real that is not finite are refused. A message never quotes the text of
 * the expression: the key may be sensitive.
 */

#include "configforge/configforge.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_define.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_INCLUDE

/* How deep parentheses and unary minus signs nest. */
#define EXPR_DEPTH 32

typedef enum expr_kind { EXPR_INT, EXPR_REAL, EXPR_TEXT } expr_kind;

typedef struct expr_val {
    expr_kind   kind;
    cf_i64      i;
    double      d;
    const char* p; /* a text: not NUL-terminated */
    size_t      n;
} expr_val;

typedef struct expr_state {
    cf_arena*   ar;
    const char* s;
    size_t      n;
    size_t      pos;
    size_t      ops;
    size_t      max_ops;
    size_t      joined; /* bytes of every text made by a "+" */
    int         depth;
    char*       why;
    size_t      whycap;
    size_t*     col;
} expr_state;

static const char* kind_name(expr_kind k) {
    return (k == EXPR_INT) ? "int" : (k == EXPR_REAL) ? "real" : "text";
}

/* Refuse at the byte `at` of the expression; always CF_FALSE. */
static cf_bool fail(expr_state* x, size_t at, const char* what) {
    (void)cf_fmt(x->why, x->whycap, "%s", what);
    *x->col = at + 1u;
    return CF_FALSE;
}

static cf_bool fail_pair(expr_state* x, size_t at, const char* what, expr_kind a,
                         expr_kind b) {
    (void)cf_fmt(x->why, x->whycap, "%s %s and %s", what, kind_name(a), kind_name(b));
    *x->col = at + 1u;
    return CF_FALSE;
}

static void skip_space(expr_state* x) {
    while ((x->pos < x->n) && ((x->s[x->pos] == ' ') || (x->s[x->pos] == '\t') ||
                               (x->s[x->pos] == '\n') || (x->s[x->pos] == '\r'))) {
        ++x->pos;
    }
}

/* One more operation or literal. */
static cf_bool count_op(expr_state* x, size_t at) {
    ++x->ops;
    if ((x->max_ops != 0u) && (x->ops > x->max_ops)) {
        (void)cf_fmt(x->why, x->whycap, "an expression of more than %U operations",
                     (cf_u64)x->max_ops);
        *x->col = at + 1u;
        return CF_FALSE;
    }
    return CF_TRUE;
}

static cf_bool is_digit(char c) {
    return ((c >= '0') && (c <= '9')) ? CF_TRUE : CF_FALSE;
}

/* ------------------------------------------------------------------ *
 * Arithmetic
 * ------------------------------------------------------------------ */

#define EXPR_MIN_MAG ((cf_u64)CF_I64_MAX + 1u)

static cf_u64 magnitude(cf_i64 v) {
    return (v < 0) ? ((cf_u64)(-(v + 1)) + 1u) : (cf_u64)v;
}

static cf_bool int_add(cf_i64 a, cf_i64 b, cf_i64* r) {
    if ((b > 0) ? (a > (CF_I64_MAX - b)) : (a < (CF_I64_MIN - b))) {
        return CF_FALSE;
    }
    *r = a + b;
    return CF_TRUE;
}

static cf_bool int_sub(cf_i64 a, cf_i64 b, cf_i64* r) {
    if ((b > 0) ? (a < (CF_I64_MIN + b)) : (a > (CF_I64_MAX + b))) {
        return CF_FALSE;
    }
    *r = a - b;
    return CF_TRUE;
}

/* The magnitude `m` with the sign `neg` as a cf_i64, or CF_FALSE. */
static cf_bool int_signed(cf_u64 m, cf_bool neg, cf_i64* r) {
    if (neg != CF_FALSE) {
        if (m > EXPR_MIN_MAG) {
            return CF_FALSE;
        }
        *r = (m == EXPR_MIN_MAG) ? CF_I64_MIN : -(cf_i64)m;
    } else {
        if (m > (cf_u64)CF_I64_MAX) {
            return CF_FALSE;
        }
        *r = (cf_i64)m;
    }
    return CF_TRUE;
}

static cf_bool int_mul(cf_i64 a, cf_i64 b, cf_i64* r) {
    cf_u64 ma = magnitude(a);
    cf_u64 mb = magnitude(b);

    if ((ma == 0u) || (mb == 0u)) {
        *r = 0;
        return CF_TRUE;
    }
    if (mb > (CF_U64_MAX / ma)) {
        return CF_FALSE;
    }
    return int_signed(ma * mb, ((a < 0) != (b < 0)) ? CF_TRUE : CF_FALSE, r);
}

#if CF_WITH_REAL
#define EXPR_REAL_MAX 1.7976931348623157e308

static cf_bool real_finite(double v) {
    return (v == v && v <= EXPR_REAL_MAX && v >= -EXPR_REAL_MAX) ? CF_TRUE : CF_FALSE;
}

static double as_real(const expr_val* v) {
    return (v->kind == EXPR_INT) ? (double)v->i : v->d;
}
#endif

/* The most bytes the joins of one expression make together. */
#define EXPR_JOINED_MAX (4u * (size_t)CF_EXPAND_MAX)

/* `a op b`, op one of + - * /, into *r. */
static cf_bool apply(expr_state* x, size_t at, char op, const expr_val* a,
                     const expr_val* b, expr_val* r) {
    if ((a->kind == EXPR_TEXT) || (b->kind == EXPR_TEXT)) {
        char* out;

        if (op != '+') {
            (void)cf_fmt(x->why, x->whycap, "'%c' does not apply to text", op);
            *x->col = at + 1u;
            return CF_FALSE;
        }
        if (a->kind != b->kind) {
            return fail_pair(x, at, "cannot add", a->kind, b->kind);
        }
        /* Each join is a new copy: a long text joined a hundred times is a
           hundred of it. */
        if ((a->n > (EXPR_JOINED_MAX - x->joined)) ||
            (b->n > (EXPR_JOINED_MAX - x->joined - a->n))) {
            return fail(x, at, "the texts joined are too long");
        }
        x->joined += a->n + b->n;
        out = (char*)cf_arena_alloc(x->ar, a->n + b->n + 1u);
        if (out == NULL) {
            return fail(x, at, "no room to join the texts");
        }
        (void)memcpy(out, a->p, a->n);
        (void)memcpy(out + a->n, b->p, b->n);
        r->kind = EXPR_TEXT;
        r->p    = out;
        r->n    = a->n + b->n;
        return CF_TRUE;
    }
    if ((a->kind == EXPR_INT) && (b->kind == EXPR_INT)) {
        cf_bool ok;

        r->kind = EXPR_INT;
        if (op == '+') {
            ok = int_add(a->i, b->i, &r->i);
        } else if (op == '-') {
            ok = int_sub(a->i, b->i, &r->i);
        } else if (op == '*') {
            ok = int_mul(a->i, b->i, &r->i);
        } else {
            cf_u64 ma;
            cf_u64 mb;

            if (b->i == 0) {
                return fail(x, at, "division by zero");
            }
            ma = magnitude(a->i);
            mb = magnitude(b->i);
            if ((ma % mb) != 0u) {
                return fail(x, at,
                            "an integer division that leaves a remainder: write a "
                            "real, 7.0 / 2");
            }
            ok = int_signed(ma / mb, ((a->i < 0) != (b->i < 0)) ? CF_TRUE : CF_FALSE,
                            &r->i);
        }
        return (ok != CF_FALSE) ? CF_TRUE : fail(x, at, "integer overflow");
    }
#if CF_WITH_REAL
    {
        double u = as_real(a);
        double w = as_real(b);
        double v;

        if (op == '/' && w == 0.0) {
            return fail(x, at, "division by zero");
        }
        v = (op == '+') ? u + w : (op == '-') ? u - w : (op == '*') ? u * w : u / w;
        if (real_finite(v) == CF_FALSE) {
            return fail(x, at, "not a finite number");
        }
        r->kind = EXPR_REAL;
        r->d    = v;
        return CF_TRUE;
    }
#else
    return fail(x, at, "reals are not built into this library");
#endif
}

/* ------------------------------------------------------------------ *
 * Parsing and evaluating, in one pass
 * ------------------------------------------------------------------ */

static cf_bool parse_sum(expr_state* x, expr_val* out);

/* A number: an optional '-', digits, and a point or an exponent for a
   real. The position is at its first byte. */
static cf_bool parse_number(expr_state* x, expr_val* out) {
    size_t  start = x->pos;
    size_t  i     = x->pos;
    cf_bool real  = CF_FALSE;

    if (x->s[i] == '-') {
        ++i;
    }
    while ((i < x->n) && is_digit(x->s[i])) {
        ++i;
    }
    if (((i + 1u) < x->n) && (x->s[i] == '.') && is_digit(x->s[i + 1u])) {
        real = CF_TRUE;
        ++i;
        while ((i < x->n) && is_digit(x->s[i])) {
            ++i;
        }
    }
    if ((i < x->n) && ((x->s[i] == 'e') || (x->s[i] == 'E'))) {
        size_t k = i + 1u;

        if ((k < x->n) && ((x->s[k] == '+') || (x->s[k] == '-'))) {
            ++k;
        }
        if ((k < x->n) && is_digit(x->s[k])) {
            real = CF_TRUE;
            while ((k < x->n) && is_digit(x->s[k])) {
                ++k;
            }
            i = k;
        }
    }
    if ((i < x->n) && ((x->s[i] == '.') || (x->s[i] == '_') ||
                       ((x->s[i] >= 'a') && (x->s[i] <= 'z')) ||
                       ((x->s[i] >= 'A') && (x->s[i] <= 'Z')))) {
        return fail(x, i, "a number followed by a character that is not an operator");
    }
    if (real != CF_FALSE) {
#if CF_WITH_REAL
        double v;

        if (!cf_text_to_f64(x->s + start, i - start, &v, NULL) ||
            real_finite(v) == CF_FALSE) {
            return fail(x, start, "not a finite number");
        }
        out->kind = EXPR_REAL;
        out->d    = v;
#else
        return fail(x, start, "reals are not built into this library");
#endif
    } else {
        cf_i64 v;

        if (!cf_text_to_i64(x->s + start, i - start, &v, NULL)) {
            return fail(x, start, "integer overflow");
        }
        out->kind = EXPR_INT;
        out->i    = v;
    }
    x->pos = i;
    return CF_TRUE;
}

/* A text in single quotes, a quote doubled to write one. */
static cf_bool parse_text(expr_state* x, expr_val* out) {
    size_t start = x->pos;
    size_t i     = x->pos + 1u;
    size_t m     = 0;
    size_t end   = x->pos + 1u;
    char*  buf;

    /* Its own length, not the rest of the expression's: there may be many. */
    while ((end < x->n) &&
           ((x->s[end] != '\'') || (((end + 1u) < x->n) && (x->s[end + 1u] == '\'')))) {
        end += (x->s[end] == '\'') ? 2u : 1u;
    }
    buf = (char*)cf_arena_alloc(x->ar, end - start);
    if (buf == NULL) {
        return fail(x, start, "no room for a text");
    }
    for (;;) {
        if (i >= x->n) {
            return fail(x, start, "a text with no closing quote");
        }
        if (x->s[i] == '\'') {
            if (((i + 1u) < x->n) && (x->s[i + 1u] == '\'')) {
                buf[m++] = '\'';
                i += 2u;
                continue;
            }
            break;
        }
        buf[m++] = x->s[i++];
    }
    out->kind = EXPR_TEXT;
    out->p    = buf;
    out->n    = m;
    x->pos    = i + 1u;
    return CF_TRUE;
}

static cf_bool parse_unary(expr_state* x, expr_val* out) {
    size_t at;

    skip_space(x);
    at = x->pos;
    if (x->pos >= x->n) {
        return fail(x, at, "the expression ends where a value is expected");
    }
    if (++x->depth > EXPR_DEPTH) {
        return fail(x, at, "an expression nested deeper than 32");
    }
    if (!count_op(x, at)) {
        return CF_FALSE;
    }
    if (is_digit(x->s[at]) ||
        ((x->s[at] == '-') && ((at + 1u) < x->n) && is_digit(x->s[at + 1u]))) {
        if (!parse_number(x, out)) {
            return CF_FALSE;
        }
    } else if (x->s[at] == '-') {
        expr_val v;
        expr_val zero;

        ++x->pos;
        (void)memset(&v, 0, sizeof v);
        if (!parse_unary(x, &v)) {
            return CF_FALSE;
        }
        if (v.kind == EXPR_TEXT) {
            return fail(x, at, "'-' does not apply to text");
        }
        (void)memset(&zero, 0, sizeof zero);
        zero.kind = (v.kind == EXPR_INT) ? EXPR_INT : EXPR_REAL;
        if (!apply(x, at, '-', &zero, &v, out)) {
            return CF_FALSE;
        }
    } else if (x->s[at] == '(') {
        ++x->pos;
        if (!parse_sum(x, out)) {
            return CF_FALSE;
        }
        skip_space(x);
        if ((x->pos >= x->n) || (x->s[x->pos] != ')')) {
            return fail(x, (x->pos < x->n) ? x->pos : at, "a '(' with no closing ')'");
        }
        ++x->pos;
    } else if (x->s[at] == '\'') {
        if (!parse_text(x, out)) {
            return CF_FALSE;
        }
    } else {
        return fail(x, at, "a character that starts no value");
    }
    --x->depth;
    return CF_TRUE;
}

static cf_bool parse_product(expr_state* x, expr_val* out) {
    if (!parse_unary(x, out)) {
        return CF_FALSE;
    }
    for (;;) {
        expr_val rhs;
        expr_val res;
        size_t   at;
        char     op;

        (void)memset(&rhs, 0, sizeof rhs);
        (void)memset(&res, 0, sizeof res);
        skip_space(x);
        if ((x->pos >= x->n) || ((x->s[x->pos] != '*') && (x->s[x->pos] != '/'))) {
            return CF_TRUE;
        }
        at = x->pos;
        op = x->s[x->pos++];
        if (!count_op(x, at) || !parse_unary(x, &rhs) ||
            !apply(x, at, op, out, &rhs, &res)) {
            return CF_FALSE;
        }
        *out = res;
    }
}

static cf_bool parse_sum(expr_state* x, expr_val* out) {
    if (!parse_product(x, out)) {
        return CF_FALSE;
    }
    for (;;) {
        expr_val rhs;
        expr_val res;
        size_t   at;
        char     op;

        (void)memset(&rhs, 0, sizeof rhs);
        (void)memset(&res, 0, sizeof res);
        skip_space(x);
        if ((x->pos >= x->n) || ((x->s[x->pos] != '+') && (x->s[x->pos] != '-'))) {
            return CF_TRUE;
        }
        at = x->pos;
        op = x->s[x->pos++];
        if (!count_op(x, at) || !parse_product(x, &rhs) ||
            !apply(x, at, op, out, &rhs, &res)) {
            return CF_FALSE;
        }
        *out = res;
    }
}

/* The room for a number's text: an int's digits, and a real's when built. */
#if CF_WITH_REAL
#define EXPR_NUM_MAX (CF_F64_DIGITS + CF_I64_DIGITS)
#else
#define EXPR_NUM_MAX CF_I64_DIGITS
#endif

cf_bool cfi_expr_eval(cf_arena* ar, const char* expr, size_t n, size_t max_ops,
                      const char** out, size_t* outn, char* why, size_t whycap,
                      size_t* col) {
    expr_state x;
    expr_val   v;
    char       num[EXPR_NUM_MAX];
    size_t     len;
    char*      copy;

    x.ar      = ar;
    x.s       = expr;
    x.n       = n;
    x.pos     = 0;
    x.ops     = 0;
    x.max_ops = max_ops;
    x.joined  = 0;
    x.depth   = 0;
    x.why     = why;
    x.whycap  = whycap;
    x.col     = col;
    *col      = 0;
    (void)memset(&v, 0, sizeof v);
    if (!parse_sum(&x, &v)) {
        return CF_FALSE;
    }
    skip_space(&x);
    if (x.pos < n) {
        return fail(&x, x.pos, "a character where an operator or the end is expected");
    }
    if (v.kind == EXPR_TEXT) {
        *out  = v.p;
        *outn = v.n;
        return CF_TRUE;
    }
    if (v.kind == EXPR_INT) {
        len = cf_i64_to_text(v.i, num, sizeof num);
    } else {
#if CF_WITH_REAL
        len = cf_f64_to_text(v.d, num, sizeof num);
#else
        len = 0;
#endif
    }
    if (len == 0u) {
        return fail(&x, 0, "not a finite number");
    }
    copy = (char*)cf_arena_alloc(ar, len + 1u);
    if (copy == NULL) {
        return fail(&x, 0, "no room for the result");
    }
    (void)memcpy(copy, num, len);
    copy[len] = '\0';
    *out      = copy;
    *outn     = len;
    return CF_TRUE;
}

#else

typedef int cfi_expr_unused;

#endif /* CF_WITH_INCLUDE */
