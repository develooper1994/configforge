/*
 * validate.c - applying the contract. C89.
 *
 * Conversion and validation happen here, once, at construction. That
 * is what lets every read afterwards be infallible: if resolution
 * succeeded, every key with a definition or a default holds a value of
 * the declared type, inside its declared bounds.
 */

#include "configforge/cf_define.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include <string.h>
#include <limits.h>

/* ------------------------------------------------------------------ *
 * Validation of one value against one definition
 * ------------------------------------------------------------------ */

/* The reason of a refusal of `kind`, for a sensitive key: the kind's
   fixed wording and nothing else. A reason is stored on the candidate,
   shown by explain(), written to the report and carried in the error a
   strict definition raises, and an out-of-range PIN is still a PIN - so
   not the value, not its length, not a byte of it, and not the bounds or
   the permitted values either, which a sensitive key keeps to itself. The
   kind is decided by the code that refuses, before any message is
   formatted, and passed on in *kind; no message is read back. */
static const char* sealed(cf_refusal kind, char* reason, size_t rcap) {
    (void)cf_fmt(reason, rcap, "%s", cf_refusal_text(kind));
    return reason;
}

/* The program's own check, last: it may rely on all that the contract says. */
static const char* value_asked(const cf_def* d, const cf_value* v, char* reason,
                               size_t rcap, cf_refusal* kind) {
    const char* why = NULL;

    if (d->check != NULL) {
        why = cfi_def_asked(d, v, reason, rcap);
        if (why != NULL) {
            *kind = CF_REFUSAL_CHECK;
        }
    }
    return why;
}

static const char* validate_value(const cf_def* d, const cf_value* v, char* reason,
                                  size_t rcap, cf_refusal* kind) {
    cf_bool secret = cfi_named_secret(d, d->key, strlen(d->key), d->type);
    char    range[CF_RANGE_TEXT_MAX];

    if (d->has_range && (d->type == CF_TYPE_INT)) {
        if ((v->u.i < d->imin) || (v->u.i > d->imax)) {
            *kind = CF_REFUSAL_RANGE;
            if (secret != CF_FALSE) {
                return sealed(*kind, reason, rcap);
            }
            (void)cf_fmt(reason, rcap, "%I is outside %s", v->u.i,
                         cf_def_range_text(d, range, sizeof range));
            return reason;
        }
    }
    if ((d->step > 1) && ((v->u.i % d->step) != 0)) {
        *kind = CF_REFUSAL_STEP;
        if (secret != CF_FALSE) {
            return sealed(*kind, reason, rcap);
        }
        (void)cf_fmt(reason, rcap, "%I is not a multiple of %I", v->u.i, d->step);
        return reason;
    }
#if CF_WITH_REAL
    if (d->has_range && d->type == CF_TYPE_REAL) {
        if (!(v->u.r >= d->rmin && v->u.r <= d->rmax)) { /* and NaN */
            char got[CF_F64_DIGITS];
            *kind = CF_REFUSAL_RANGE;
            if (secret) {
                return sealed(*kind, reason, rcap);
            }
            cf_value_to_text(v, got, sizeof got);
            (void)cf_fmt(reason, rcap, "%s is outside %s", got,
                         cf_def_range_text(d, range, sizeof range));
            return reason;
        }
    }
#endif
    if (d->type == CF_TYPE_TEXT) {
        /* A program reads the text to its first NUL, and a bound is on all of it. */
        if (((d->min_len != 0u) || (d->max_len != 0u)) && (v->u.t.n != 0u) &&
            (memchr(v->u.t.p, '\0', v->u.t.n) != NULL)) {
            *kind = CF_REFUSAL_FORMAT;
            if (secret != CF_FALSE) {
                return sealed(*kind, reason, rcap);
            }
            (void)cf_fmt(reason, rcap, "holds a NUL byte");
            return reason;
        }
        if ((d->min_len != 0u) && (v->u.t.n < d->min_len)) {
            *kind = CF_REFUSAL_TOO_SHORT;
            if (secret != CF_FALSE) {
                return sealed(*kind, reason, rcap);
            }
            (void)cf_fmt(reason, rcap, "shorter than %zu characters", d->min_len);
            return reason;
        }
        if ((d->max_len != 0u) && (v->u.t.n > d->max_len)) {
            *kind = CF_REFUSAL_TOO_LONG;
            if (secret != CF_FALSE) {
                return sealed(*kind, reason, rcap);
            }
            (void)cf_fmt(reason, rcap, "longer than %zu characters", d->max_len);
            return reason;
        }
        if (!cfi_text_format_holds(d->format, v->u.t.p, v->u.t.n)) {
            *kind = CF_REFUSAL_FORMAT;
            if (secret != CF_FALSE) {
                return sealed(*kind, reason, rcap);
            }
            (void)cf_fmt(reason, rcap, "not in the format %s",
                         cfi_text_format_name(d->format));
            return reason;
        }
        if (d->allowed != NULL) {
            size_t i = 0;
            while ((d->allowed[i] != NULL) &&
                   (cf_cmp_bytes(v->u.t.p, v->u.t.n, d->allowed[i],
                                 strlen(d->allowed[i])) != 0)) {
                ++i;
            }
            if (d->allowed[i] != NULL) {
                return value_asked(d, v, reason, rcap, kind);
            }
            *kind = CF_REFUSAL_ALLOWED;
            if (secret != CF_FALSE) {
                return sealed(*kind, reason, rcap);
            }
            /* Naming what was permitted matters more than naming what
               was given: the reader already knows what they wrote. */
            {
                size_t at = 0;
                size_t i2;
                at = cf_fmt_append(reason, rcap, at, "not one of");
                for (i2 = 0; (i2 < 8u) && (d->allowed[i2] != NULL); ++i2) {
                    at = cf_fmt_append(reason, rcap, at, " %s", d->allowed[i2]);
                }
                if (d->allowed[i2] != NULL) {
                    (void)cf_fmt_append(reason, rcap, at, " ...");
                }
            }
            return reason;
        }
    }
    return value_asked(d, v, reason, rcap, kind);
}

/* Whether a value of the definition's own type holds, as the kind of the
   refusal and nothing else (D-115): CF_REFUSAL_NONE when it holds. The
   caller has typed the value; no message leaves this function. */
cf_refusal cf_def_refusal(const cf_def* d, const cf_value* v) {
    cf_refusal kind = CF_REFUSAL_NONE;

    if ((d != NULL) && (v != NULL) && (v->type == d->type)) {
        char reason[CF_MESSAGE_MAX];

        (void)validate_value(d, v, reason, sizeof reason, &kind);
    }
    return kind;
}

/* ------------------------------------------------------------------ *
 * References (D-10)
 *
 * ${key} in a value somebody wrote is the value of another key, after
 * precedence has chosen it - url = http://${server.host}:${server.port}.
 * Three decisions make it explainable rather than a second resolver:
 *
 *   order    precedence first, references after. Each key's winner is
 *            chosen as if nothing referred to anything; then a winner
 *            with references has them replaced, a referenced key being
 *            finished first. So a reference reads exactly what a program
 *            reading that key would get, and explain() of the referenced
 *            key is the whole story of the part it supplied.
 *   typing   the result is text, typed by the contract like a value from
 *            the environment, so port = ${base.port} is an integer.
 *   absence  ${key:-text} is the text where the key has no value or an empty
 *            one, and the text may refer in its turn (D-299).
 *   decoding ${name::text} is what the program's decoder of that name makes of
 *            the text (D-300).
 *   names    only keys: ${env:HOME} would be a second environment source
 *            with no name in explain(), and the environment is already
 *            a source. A name that is not a key is refused, which keeps
 *            ${HOME}/cache from becoming a directory called "${HOME}".
 *
 * Refused, each naming the key: a reference to a key with no value; a
 * cycle; and a key that is not sensitive referring to one that is,
 * because its value would show the secret. $${ is a literal ${.
 * ------------------------------------------------------------------ */

/* Where the "}" that closes the expression of a "${=" is, `start` being the
   byte after the "=": its index, or (size_t)-1 when there is none. A "${"
   inside opens a reference, and a "}" in a text in single quotes closes
   nothing (Y-41-m). */
static size_t expr_extent(const char* p, size_t n, size_t start) {
    size_t  j     = start;
    size_t  depth = 1;
    cf_bool quote = CF_FALSE;

    for (; j < n; ++j) {
        if (quote != CF_FALSE) {
            if (p[j] == '\'') {
                quote = CF_FALSE;
            }
        } else if (p[j] == '\'') {
            quote = CF_TRUE;
        } else if ((p[j] == '$') && ((j + 2u) < n) && (p[j + 1u] == '$') &&
                   (p[j + 2u] == '{')) {
            j += 2u;
        } else if ((p[j] == '$') && ((j + 1u) < n) && (p[j + 1u] == '{')) {
            ++depth;
            ++j;
        } else if (p[j] == '}') {
            --depth;
            if (depth == 0u) {
                return j;
            }
        } else {
            /* every other case needs nothing */
        }
    }
    return (size_t)-1;
}

/* The "}" that ends the text of a "${key:-text}" which starts at `start`: its
   index, or (size_t)-1. A "${" inside opens one more, and with `expr` a "${=" an
   expression, whose quoted "}" closes nothing. */
static size_t fallback_extent(const char* p, size_t n, size_t start, cf_bool expr) {
    size_t j     = start;
    size_t depth = 1;

    while (j < n) {
        if ((p[j] == '$') && ((j + 2u) < n) && (p[j + 1u] == '$') &&
            (p[j + 2u] == '{')) {
            j += 3u;
        } else if ((expr != CF_FALSE) && (p[j] == '$') && ((j + 2u) < n) &&
                   (p[j + 1u] == '{') && (p[j + 2u] == '=')) {
            j = expr_extent(p, n, j + 3u);
            if (j == (size_t)-1) {
                return j;
            }
            ++j;
        } else if ((p[j] == '$') && ((j + 1u) < n) && (p[j + 1u] == '{')) {
            ++depth;
            j += 2u;
        } else if (p[j] == '}') {
            --depth;
            if (depth == 0u) {
                return j;
            }
            ++j;
        } else {
            ++j;
        }
    }
    return (size_t)-1;
}

/* What a "${" opens, as ref_next says it: 0 is the end of the text. */
enum {
    REF_BAD      = -1,
    REF_KEY      = 1,
    REF_EXPR     = 2,
    REF_FALLBACK = 3,
    REF_DECODE   = 4,
    REF_NO_END   = 5
};

/* The length of the name of a reference, from the byte after its "${", and what
   its end makes of it: "}" a key, ":-" one with a text for its absence, "::" a
   decoder with the text it reads. (size_t)-1 when nothing ends it. */
static size_t ref_name(const char* p, size_t n, int* kind) {
    size_t k;

    for (k = 0; k < n; ++k) {
        if (p[k] == '}') {
            *kind = REF_KEY;
            return k;
        }
        if ((p[k] == ':') && ((k + 1u) < n) &&
            ((p[k + 1u] == '-') || (p[k + 1u] == ':'))) {
            *kind = (p[k + 1u] == '-') ? REF_FALLBACK : REF_DECODE;
            return k;
        }
    }
    return (size_t)-1;
}

/* The "}" that ends the text of a "${name::text}", which starts at `at`; (size_t)-1
   when there is none before the next "${". */
static size_t decode_extent(const char* p, size_t n, size_t at) {
    size_t k;

    for (k = at; k < n; ++k) {
        if (p[k] == '}') {
            return k;
        }
        if ((p[k] == '$') && ((k + 1u) < n) && (p[k + 1u] == '{')) {
            break;
        }
    }
    return (size_t)-1;
}

/* The next ${name} at or after *i: REF_KEY with its name and *i past the '}';
   REF_FALLBACK for a ${name:-text}, *i at its text, the references in which
   follow; REF_DECODE for a ${name::text}, *i past its '}', or REF_NO_END without
   one; 0 at the end; REF_BAD for a "${" that names no key. "$${" is skipped. With
   `expr` (the `expr` extension is on for the value) a "${=" is REF_EXPR, *i past
   its "=": the references in the expression follow as references. */
static int ref_next(const char* p, size_t n, size_t* i, const char** name, size_t* nlen,
                    cf_bool expr) {
    while ((*i + 1u) < n) {
        size_t k = *i;

        if ((p[k] == '$') && (p[k + 1u] == '$') && ((k + 2u) < n) &&
            (p[k + 2u] == '{')) {
            *i = k + 3u;
        } else if ((expr != CF_FALSE) && (p[k] == '$') && (p[k + 1u] == '{') &&
                   ((k + 2u) < n) && (p[k + 2u] == '=')) {
            *i = k + 3u; /* an unclosed one is refused when it is evaluated */
            return REF_EXPR;
        } else if ((p[k] == '$') && (p[k + 1u] == '{')) {
            int          kind = REF_KEY;
            const size_t end  = ref_name(p + k + 2u, n - k - 2u, &kind);

            *name = p + k + 2u;
            *nlen = (end != (size_t)-1) ? end : (n - k - 2u);
            if ((end == (size_t)-1) || (end == 0u) || !cf_key_valid(*name, end)) {
                return REF_BAD;
            }
            *i = k + 2u + end + ((kind == REF_KEY) ? 1u : 2u);
            if (kind == REF_DECODE) {
                *i = decode_extent(p, n, *i);
                if (*i == (size_t)-1) {
                    return REF_NO_END;
                }
                ++*i;
            }
            return kind;
        } else {
            ++*i; /* any other character, a lone '$' among them */
        }
    }
    return 0;
}

/* $${ undone, once, into the arena. */
static char* unescape(cf_arena* ar, const char* p, size_t n, size_t* out_n) {
    char*  out = (char*)cf_arena_alloc(ar, n + 1u);
    size_t m;

    if (out == NULL) {
        return NULL;
    }
    m      = cf_text_ref_unescape(p, n, out);
    out[m] = '\0';
    *out_n = m;
    return out;
}

/* Whether each "${key:-" from the first, whose text starts at `at`, has its "}".
   One pass: a value of nothing but openings is read once. An expression with no
   end is refused as one. */
static cf_bool fallbacks_end(const char* p, size_t n, size_t at, cf_bool expr) {
    size_t depth = 1;

    while (at < n) {
        if ((p[at] == '$') && ((at + 2u) < n) && (p[at + 1u] == '$') &&
            (p[at + 2u] == '{')) {
            at += 3u;
        } else if ((expr != CF_FALSE) && (p[at] == '$') && ((at + 2u) < n) &&
                   (p[at + 1u] == '{') && (p[at + 2u] == '=')) {
            at = expr_extent(p, n, at + 3u);
            if (at == (size_t)-1) {
                return CF_TRUE;
            }
            ++at;
        } else if ((p[at] == '$') && ((at + 1u) < n) && (p[at + 1u] == '{')) {
            ++depth;
            at += 2u;
        } else {
            if ((p[at] == '}') && (depth > 0u)) {
                --depth;
            }
            ++at;
        }
    }
    return (depth == 0u) ? CF_TRUE : CF_FALSE;
}

/* Whether a value somebody wrote has references, and whether they are
   well formed. One with none is unescaped now; one with some waits, as
   written, for the keys it names. The refusal of a `secret` one quotes
   none of it: what follows a stray "${" in a password is the password. */
static const char* reference_syntax(cf_arena* ar, cf_candidate* c, cf_bool secret,
                                    char* reason, size_t rcap, cf_refusal* kind) {
    const char* p;
    const char* name = NULL;
    size_t      n;
    size_t      i    = 0;
    size_t      nlen = 0;
    size_t      refs = 0;
    size_t      text = 0; /* where the first text for an absence starts */
    int         r;
    cf_bool     expr;
    cf_bool     sums = CF_FALSE; /* an expression is in it */

    if (((c->flags & CF_CAND_AUTHORED) == 0u) || (c->value.type != CF_TYPE_TEXT)) {
        return NULL;
    }
    c->flags &= ~(unsigned)CF_CAND_AUTHORED; /* read once */
    p    = c->value.u.t.p;
    n    = c->value.u.t.n;
    expr = ((c->flags & CF_CAND_EXPR) != 0u) ? CF_TRUE : CF_FALSE;
    r    = ref_next(p, n, &i, &name, &nlen, expr);
    while ((r > 0) && (r != REF_NO_END)) {
        ++refs; /* an expression counts: it too waits for the references */
        if ((r == REF_FALLBACK) && (text == 0u)) {
            text = i;
        }
        if (r == REF_EXPR) {
            sums = CF_TRUE;
        }
        r = ref_next(p, n, &i, &name, &nlen, expr);
    }
    if ((r == 0) && (text != 0u) && !fallbacks_end(p, n, text, expr)) {
        *kind = CF_REFUSAL_REFERENCE;
        if (secret != CF_FALSE) {
            return sealed(*kind, reason, rcap);
        }
        (void)cf_fmt(reason, rcap, "a '${key:-' has no '}' that ends its text");
        return reason;
    }
    if (r != 0) {
        *kind = CF_REFUSAL_REFERENCE;
        if (secret != CF_FALSE) {
            return sealed(*kind, reason, rcap);
        }
        if (r == REF_NO_END) {
            (void)cf_fmt(reason, rcap, "'${%S::' has no '}' that ends its text", name,
                         (nlen > 40u) ? (size_t)40 : nlen);
            return reason;
        }
        (void)cf_fmt(reason, rcap,
                     "'${%S' refers to no key: a reference is ${key}, the key as the "
                     "program names it; write '$${' for a literal '${'",
                     name, (nlen > 40u) ? (size_t)40 : nlen);
        return reason;
    }
    if (refs > 0u) {
        if (sums == CF_FALSE) { /* it reads alike where expressions are none */
            c->flags &= ~(unsigned)CF_CAND_EXPR;
        }
        c->flags |= CF_CAND_TEMPLATE;
        c->written = p;
        return NULL;
    }
    if (memchr(p, '$', n) != NULL) {
        size_t      m   = 0;
        const char* out = unescape(ar, p, n, &m);
        if (out == NULL) {
            (void)cf_fmt(reason, rcap, "no room to unescape '$${'");
            return reason;
        }
        c->value.u.t.p = out;
        c->value.u.t.n = m;
    }
    return NULL;
}

/* ------------------------------------------------------------------ *
 * Applying the whole contract
 * ------------------------------------------------------------------ */

cf_bool cfi_read_defined_text(const cf_def* d, const cf_text* text, cf_value* out,
                              const char** why) {
    cf_bool ok;
    if (d->unit == NULL) {
        ok = cf_value_from_text(d->type, text->p, text->n, out);
    } else {
        ok = cf_unit_parse(d->unit, text->p, text->n, &out->u.i, why);
        if (ok != CF_FALSE) {
            out->type = CF_TYPE_INT;
        }
    }
    return ok;
}

/* Whether `v`, read from `text`, is a zero the text does not say, and the
   program asked to be told (cf_number_options.underflow). */
static cf_bool underflowed(const cf_keyspace* ks, const cf_text* text,
                           const cf_value* v) {
#if CF_WITH_REAL
    double   d     = 0.0;
    unsigned flags = 0u;

    if ((ks->numbers & CF_NUMBERS_NO_UNDERFLOW) == 0u || v->type != CF_TYPE_REAL) {
        return CF_FALSE;
    }
    return (cf_text_to_f64_flags(text->p, text->n, &d, NULL, &flags) &&
            (flags & CF_F64_UNDERFLOW) != 0u)
               ? CF_TRUE
               : CF_FALSE;
#else
    (void)ks;
    (void)text;
    (void)v;
    return CF_FALSE;
#endif
}

/* The refusal of such a value where no definition refuses it. */
static cf_bool underflow_refused(cf_error* err, const cf_entry* e,
                                 const cf_candidate* c) {
    (void)cf_error_set(err, CF_E_VALIDATE, e->key, (c->at != NULL) ? c->at : "",
                       "%s: a real too small for a double", e->key);
    cf_error_place(err, CF_REASON_NUMBER_RANGE, 0, 0);
    return CF_FALSE;
}

/* A null where there may be one: it stays in the chain, and is no value. */
static void null_said(cf_candidate* c) {
    c->outcome = CF_OUT_NULL;
    c->reason  = "null, which says nothing";
}

/* Whether a refusal may not quote what `c` holds: a secret by its definition, or by
   its name as what was declared or as what was given (D-329). */
static cf_bool value_secret(const cf_def* d, const cf_candidate* c) {
    const size_t n = strlen(d->key);

    return (cfi_named_secret(d, d->key, n, d->type) ||
            cfi_named_secret(d, d->key, n, c->value.type))
               ? CF_TRUE
               : CF_FALSE;
}

/* One candidate against its definition: converted, type-checked and
   validated. NULL when it passes; a template passes until it is one. */
static const char* apply_candidate(const cf_keyspace* ks, const cf_def* d,
                                   cf_candidate* c, cf_apply_report* rep, char* reason,
                                   size_t rcap, cf_refusal* kind) {
    cf_bool textual;
    cf_bool has_unit;

    if ((c->flags & CF_CAND_TEMPLATE) != 0u) {
        return NULL;
    }
    textual = ((c->flags & CF_CAND_TEXTUAL) != 0u) ? CF_TRUE : CF_FALSE;
    /* A typed source's quoted string gets the same unit conversion as
       plain text, but only when the definition gave it a unit. */
    has_unit = ((d->unit != NULL) &&
                ((textual != CF_FALSE) || (c->value.type == CF_TYPE_TEXT)))
                   ? CF_TRUE
                   : CF_FALSE;
    if (textual || has_unit) {
        cf_value    converted;
        const char* why = NULL;
        /* Values are copied wholesale; clear the padding before conversion. */
        (void)memset(&converted, 0, sizeof converted);
        if (!cfi_read_defined_text(d, &c->value.u.t, &converted, &why)) {
            *kind = CF_REFUSAL_TYPE;
            if (value_secret(d, c) != CF_FALSE) {
                return sealed(*kind, reason, rcap);
            }
            {
                const char* type = has_unit ? d->unit->name : cf_type_name(d->type);
                const char* separator = ": ";
                if (why == NULL) {
                    separator = "";
                    why       = "";
                }
                (void)cf_fmt(reason, rcap, "\"%s\" is not a valid %s%s%s",
                             c->value.u.t.p, (type != NULL) ? type : "unit", separator,
                             why);
            }
            return reason;
        }
        if (underflowed(ks, &c->value.u.t, &converted) != CF_FALSE) {
            *kind = CF_REFUSAL_NUMBER;
            if (value_secret(d, c) != CF_FALSE) {
                return sealed(*kind, reason, rcap);
            }
            (void)cf_fmt(reason, rcap, "\"%s\" is a real too small for a double",
                         c->value.u.t.p);
            return reason;
        }
        if ((has_unit != CF_FALSE) && (c->written == NULL)) {
            c->written = c->value.u.t.p;
        }
        /* The converted text is already in the arena when the type is
           text; for the others the value is inline. The flag was already
           clear on a typed source, so clearing it there changes nothing. */
        c->value = converted;
        c->flags &= ~(unsigned)CF_CAND_TEXTUAL;
        ++rep->converted;
    } else if (((c->flags & CF_CAND_NUMBER_TEXT) != 0u) && (d->type != CF_TYPE_TEXT)) {
        *kind = CF_REFUSAL_NUMBER;
        if (value_secret(d, c) != CF_FALSE) {
            return sealed(*kind, reason, rcap);
        }
        (void)cf_fmt(reason, rcap, "%s is a number no %s holds", c->value.u.t.p,
                     cf_type_name(d->type));
        return reason;
    } else if ((c->value.type == CF_TYPE_NULL) &&
               ((d->flags & (unsigned)CF_NULLABLE) != 0u)) {
        null_said(c);
        return NULL;
    } else if (c->value.type != d->type) {
        /* A typed source said something different from the declaration.
           Coercing here would undo the only reason to have a typed
           source at all. */
        *kind = CF_REFUSAL_TYPE;
        if (value_secret(d, c) != CF_FALSE) {
            return sealed(*kind, reason, rcap);
        }
        (void)cf_fmt(reason, rcap, "source supplied %s where %s was declared",
                     cf_type_name(c->value.type), cf_type_name(d->type));
        return reason;
    } else {
        /* every other case needs nothing */
    }
    return validate_value(d, &c->value, reason, rcap, kind);
}

/* Refuse a candidate: rejected, with its reason and its kind, and the
   whole construction failed when the definition is strict. */
static cf_bool reject(cf_keyspace* ks, const cf_def* d, const cf_entry* e,
                      cf_candidate* c, const char* why, cf_refusal kind,
                      cf_apply_report* rep, cf_error* err) {
    char* stored = cf_arena_dup(ks->arena, why, strlen(why));
    c->outcome   = CF_OUT_REJECTED;
    c->flags =
        (c->flags & ~CF_CAND_REFUSAL_MASK) | ((unsigned)kind << CF_CAND_REFUSAL_SHIFT);
    c->reason = (stored != NULL) ? stored : "invalid";
    ++rep->rejected;
    if ((d == NULL) || (d->on_invalid == CF_INVALID_STRICT)) {
        /* A member of a table in a list is named with its element's index. */
        const char* key = (d == NULL) ? NULL : cfi_member_key(d->key) ? e->key : d->key;
        (void)cf_error_set(err, CF_E_VALIDATE, key, (c->at != NULL) ? c->at : "",
                           "%s: %s", (key != NULL) ? key : "", c->reason);
        if (kind == CF_REFUSAL_NUMBER) {
            cf_error_place(err, CF_REASON_NUMBER_RANGE, 0, 0);
        }
        return CF_FALSE;
    }
    return CF_TRUE;
}

static cf_bool apply_entry(cf_keyspace* ks, const cf_def* d, cf_entry* e,
                           cf_apply_report* rep, cfi_errors* errors, cf_error* err) {
    cf_candidate* c;
    char          reason[CF_MESSAGE_MAX];

    for (c = e->chain; c != NULL; c = c->next) {
        const char* why;
        cf_refusal  kind = CF_REFUSAL_NONE;

        if (!cf_outcome_can_win(c->outcome)) {
            continue;
        }
        why = reference_syntax(ks->arena, c,
                               cfi_named_secret(d, d->key, strlen(d->key), d->type),
                               reason, sizeof reason, &kind);
        if (why == NULL) {
            why = apply_candidate(ks, d, c, rep, reason, sizeof reason, &kind);
        }
        if ((why != NULL) && !reject(ks, d, e, c, why, kind, rep, err)) {
            if (!cfi_errors_keep(errors, err)) {
                return CF_FALSE;
            }
            cfi_entry_fail(e);
        }
    }
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * Replacing references
 * ------------------------------------------------------------------ */

/* The entry for a key, mutable: this pass changes outcomes. */
static cf_entry* find_mut(cf_keyspace* ks, const char* key, size_t n) {
    size_t    i = cf_ks_lower_bound(ks, key, n);
    cf_entry* e = (i < cf_ks_count(ks)) ? cf_ks_at_mut(ks, i) : NULL;

    return ((e != NULL) && (e->keylen == n) && (memcmp(e->key, key, n) == 0)) ? e
                                                                              : NULL;
}

/* A referenced key's value as text: one append to the result. */
static size_t ref_text(const cf_entry* t, char* tmp, size_t cap, const char** out) {
    const cf_value* v = &t->selected->value;

    if (v->type == CF_TYPE_TEXT) {
        *out = v->u.t.p;
        return v->u.t.n;
    }
    *out = tmp;
    return cf_value_to_text(v, tmp, cap);
}

/* Whether `add` more bytes keep an expansion of `j` bytes within `cap`.
   Asked before adding, in a form that cannot wrap: a chain of doublings
   passes any size_t, and on a 32-bit one a sum that wrapped would
   measure small, allocate small and then copy the lot. */
static cf_bool expand_fits(size_t j, size_t add, size_t cap) {
    return ((add <= cap) && (j <= (cap - add))) ? CF_TRUE : CF_FALSE;
}

enum {
    VALIDATE_EXPAND_OK,
    VALIDATE_EXPAND_NO_ROOM,
    VALIDATE_EXPAND_TOO_LARGE,
    VALIDATE_EXPAND_TOTAL,
    VALIDATE_EXPAND_EXPR,
    VALIDATE_EXPAND_DECODER
};

/* The result of one expression of a value, kept from the measuring pass to
   the writing one. */
typedef struct expand_result {
    struct expand_result* next;
    const char*           p;
    size_t                n;
} expand_result;

typedef struct expand_ctx {
    cf_keyspace*     ks;
    const cf_defset* ds;
    cf_apply_report* rep;
    cfi_errors*      errors;
    cf_error*        err;
    cf_bool          predicted;
    size_t           total; /* bytes every expansion so far has made */
    size_t           col;   /* where in the value an expression is refused */
    char             reason[CF_MESSAGE_MAX]; /* one, not one a level */
} expand_ctx;

/* Refuse an expression for `what`, at the byte `at` of the value. */
static int expand_bad(expand_ctx* x, size_t at, const char* what) {
    (void)cf_fmt(x->reason, sizeof x->reason, "%s", what);
    x->col = at + 1u;
    return VALIDATE_EXPAND_EXPR;
}

/* Whether a key gives a "${key:-text}" its value: not without one, nor with an
   empty text. */
static cf_bool ref_given(const cf_entry* t) {
    if ((t == NULL) || (t->selected == NULL)) {
        return CF_FALSE;
    }
    return ((t->selected->value.type != CF_TYPE_TEXT) ||
            (t->selected->value.u.t.n != 0u))
               ? CF_TRUE
               : CF_FALSE;
}

enum { EXPAND_REF_BAD, EXPAND_REF_VALUE, EXPAND_REF_TEXT, EXPAND_REF_DECODE };

/* The reference at p[i], before `end`: its key in *t and *next past the whole of
   it; or its text is to be read, from *next up to its "}"; or a decoder's, from
   *next too; or it is none to a key with a finished value. */
static int expand_ref(const cf_keyspace* ks, const char* p, size_t i, size_t end,
                      cf_bool expr, size_t* next, const cf_entry** t) {
    const char*  name = p + i + 2u;
    int          kind = REF_KEY;
    const size_t n    = ref_name(name, end - i - 2u, &kind);

    if (n == (size_t)-1) {
        return EXPAND_REF_BAD;
    }
    *next = i + 2u + n + 1u;
    if (kind == REF_DECODE) {
        ++*next;
        return EXPAND_REF_DECODE;
    }
    *t = cf_ks_find(ks, name, n);
    if (kind == REF_FALLBACK) {
        ++*next;
        if (ref_given(*t) == CF_FALSE) {
            return EXPAND_REF_TEXT;
        }
        *next = fallback_extent(p, end, *next, expr);
        if (*next == (size_t)-1) {
            return EXPAND_REF_BAD;
        }
        ++*next;
    }
    return ((*t != NULL) && ((*t)->selected != NULL) &&
            (((*t)->selected->flags & CF_CAND_TEMPLATE) == 0u))
               ? EXPAND_REF_VALUE
               : EXPAND_REF_BAD;
}

/* The expression of the "${=" in `p` that starts at `from` (the byte after
   the "=") and ends at the "}" `close`: its references replaced - a text
   reference inside quotes with its quotes doubled, so that no value can
   end the text - then evaluated by the hook the source gave the key space,
   held to `max_ops`, the bound of the candidate's own source. The result, or
   VALIDATE_EXPAND_EXPR with the reason and the column (in the whole value)
   set. What it takes from the arena counts as expanded text. */
static int expand_expr(expand_ctx* x, size_t max_ops, const char* p, size_t from,
                       size_t close, expand_result* res) {
    cf_keyspace* ks   = x->ks;
    char*        buf  = NULL;
    size_t       len  = 0;
    size_t       ecol = 0;
    size_t       used = cf_arena_used(ks->arena);
    int          pass;

    if (ks->expr_eval == NULL) {
        return expand_bad(x, from, "expressions are not turned on");
    }
    for (pass = 0; pass < 2; ++pass) {
        size_t  i     = from;
        size_t  j     = 0;
        size_t  texts = 0; /* of absent keys, which their "}" ends */
        cf_bool quote = CF_FALSE;

        while (i < close) {
            if ((p[i] == '$') && ((i + 2u) < close) && (p[i + 1u] == '$') &&
                (p[i + 2u] == '{')) {
                if (buf != NULL) {
                    buf[j]      = '$';
                    buf[j + 1u] = '{';
                }
                j += 2u;
                i += 3u;
            } else if ((p[i] == '$') && ((i + 1u) < close) && (p[i + 1u] == '{')) {
                size_t          next = 0;
                const cf_entry* t    = NULL;
                const int       ref  = expand_ref(ks, p, i, close, CF_FALSE, &next, &t);
                const char*     s;
                char            tmp[CF_VALUE_TEXT_MAX];
                size_t          sn;
                size_t          k;

                if (ref == EXPAND_REF_BAD) {
                    return expand_bad(x, i, "'${' in an expression opens no reference");
                }
                if (ref == EXPAND_REF_DECODE) {
                    return expand_bad(x, i, "a decoder in an expression");
                }
                if (ref == EXPAND_REF_TEXT) {
                    ++texts;
                    i = next;
                    continue;
                }
                sn = ref_text(t, tmp, sizeof tmp, &s);
                for (k = 0; k < sn; ++k) {
                    if (buf != NULL) {
                        buf[j] = s[k];
                        if ((quote != CF_FALSE) && (s[k] == '\'')) {
                            buf[j + 1u] = '\'';
                        }
                    }
                    j += ((quote != CF_FALSE) && (s[k] == '\'')) ? 2 : 1;
                }
                i = next;
            } else if ((texts > 0u) && (p[i] == '}')) {
                --texts;
                ++i;
            } else {
                if (p[i] == '\'') {
                    quote = (quote != CF_FALSE) ? CF_FALSE : CF_TRUE;
                }
                if (buf != NULL) {
                    buf[j] = p[i];
                }
                ++j;
                ++i;
            }
            if (j > (size_t)CF_EXPAND_MAX) {
                return expand_bad(x, from, "the expression is too long");
            }
        }
        if (texts != 0u) {
            return expand_bad(x, from, "a '${key:-' has no '}' that ends its text");
        }
        if (pass == 0) {
            len = j;
            if (!expand_fits(x->total, len, (size_t)CF_EXPAND_TOTAL_MAX)) {
                return VALIDATE_EXPAND_TOTAL;
            }
            buf = (char*)cf_arena_alloc(ks->arena, len + 1u);
            if (buf == NULL) {
                return VALIDATE_EXPAND_NO_ROOM;
            }
        } else {
            buf[len] = '\0';
        }
    }
    if (!ks->expr_eval(ks->arena, buf, len, max_ops, &res->p, &res->n, x->reason,
                       sizeof x->reason, &ecol)) {
        x->col = from + ecol;
        return VALIDATE_EXPAND_EXPR;
    }
    used = cf_arena_used(ks->arena) - used;
    if (!expand_fits(x->total, used, (size_t)CF_EXPAND_TOTAL_MAX)) {
        return VALIDATE_EXPAND_TOTAL;
    }
    x->total += used;
    return VALIDATE_EXPAND_OK;
}

/* The program's decoder that the "${name::" of `n` bytes at `name` asks for. */
static const cf_decoder* decoder_find(const cf_defset* ds, const char* name, size_t n) {
    const cf_decoder* k = ds->decoders;

    while ((k != NULL) && ((strlen(k->name) != n) || (memcmp(k->name, name, n) != 0))) {
        k = k->next;
    }
    return k;
}

/* What the decoder of the "${name::text}" at p[i] makes of its text, which is
   p[from, to). A decoder that needs more room than the text had is called once
   more, with what it asked for. What it takes from the arena counts as expanded
   text. */
static int expand_decode(expand_ctx* x, const char* p, size_t i, size_t from, size_t to,
                         size_t cap, expand_result* res) {
    const cf_decoder* k    = decoder_find(x->ds, p + i + 2u, from - i - 4u);
    size_t            room = (to - from) + 64u;
    int               turn;

    x->col = i + 1u;
    if (k == NULL) {
        (void)cf_fmt(x->reason, sizeof x->reason, "no such decoder");
        return VALIDATE_EXPAND_DECODER;
    }
    for (turn = 0; turn < 2; ++turn) {
        char*  buf  = NULL;
        size_t need = 0;

        if (!expand_fits(x->total, room, (size_t)CF_EXPAND_TOTAL_MAX)) {
            return VALIDATE_EXPAND_TOTAL;
        }
        buf = (char*)cf_arena_alloc(x->ks->arena, room);
        if (buf == NULL) {
            return VALIDATE_EXPAND_NO_ROOM;
        }
        x->total += room;
        x->reason[0] = '\0';
        if (!k->fn(p + from, to - from, buf, room, &need, k->user, x->reason,
                   sizeof x->reason)) {
            x->reason[sizeof x->reason - 1u] = '\0';
            if (x->reason[0] == '\0') {
                (void)cf_fmt(x->reason, sizeof x->reason, "its decoder refuses it");
            }
            return VALIDATE_EXPAND_DECODER;
        }
        if (need <= room) {
            if (cf_text_utf8_valid(buf, need) != need) {
                (void)cf_fmt(x->reason, sizeof x->reason,
                             "what its decoder gives is not UTF-8");
                return VALIDATE_EXPAND_DECODER;
            }
            res->p = buf;
            res->n = need;
            return VALIDATE_EXPAND_OK;
        }
        if (need > cap) {
            return VALIDATE_EXPAND_TOO_LARGE;
        }
        room = need;
    }
    (void)cf_fmt(x->reason, sizeof x->reason,
                 "its decoder asks for more room than it asked for");
    return VALIDATE_EXPAND_DECODER;
}

/* The template with each reference replaced, measured and then written,
   into the arena. Every key it names is finished by now. The measuring
   pass refuses a result past `cap` - CF_EXPAND_MAX, or what is left of
   CF_EXPAND_TOTAL_MAX if that is less - so nothing is allocated for
   one. The template is the candidate's value until then, with its length:
   a text may hold a NUL. */
static int expand_build(expand_ctx* x, cf_candidate* c, size_t cap) {
    cf_keyspace*    ks      = x->ks;
    const char*     p       = c->value.u.t.p;
    const size_t    n       = c->value.u.t.n;
    expand_result*  results = NULL;
    expand_result** tail    = &results;
    char*           out     = NULL;
    size_t          len     = 0;
    int             pass;

    for (pass = 0; pass < 2; ++pass) {
        expand_result* res   = results;
        size_t         i     = 0;
        size_t         j     = 0;
        size_t         texts = 0; /* of absent keys, which their "}" ends */

        while (i < n) {
            if ((p[i] == '$') && ((i + 2u) < n) && (p[i + 1u] == '$') &&
                (p[i + 2u] == '{')) {
                if (!expand_fits(j, 2, cap)) {
                    return VALIDATE_EXPAND_TOO_LARGE;
                }
                if (out != NULL) {
                    out[j]      = '$';
                    out[j + 1u] = '{';
                }
                j += 2u;
                i += 3u;
            } else if (((c->flags & CF_CAND_EXPR) != 0u) && (p[i] == '$') &&
                       ((i + 2u) < n) && (p[i + 1u] == '{') && (p[i + 2u] == '=')) {
                const size_t close = expr_extent(p, n, i + 3u);

                if (close == (size_t)-1) {
                    return expand_bad(x, i, "an expression with no closing '}'");
                }
                if (out == NULL) {
                    int er;

                    res = (expand_result*)cf_arena_calloc(ks->arena, sizeof *res);
                    if (res == NULL) {
                        return VALIDATE_EXPAND_NO_ROOM;
                    }
                    er = expand_expr(x, c->expr_max_ops, p, i + 3u, close, res);
                    if (er != VALIDATE_EXPAND_OK) {
                        return er;
                    }
                    if (!expand_fits(j, res->n, cap)) {
                        return VALIDATE_EXPAND_TOO_LARGE;
                    }
                    *tail = res;
                    tail  = &res->next;
                } else {
                    (void)memcpy(out + j, res->p, res->n);
                }
                j += res->n;
                res = res->next;
                i   = close + 1u;
            } else if ((p[i] == '$') && ((i + 1u) < n) && (p[i + 1u] == '{')) {
                size_t          next = 0;
                const cf_entry* t    = NULL;
                const int       ref  = expand_ref(
                    ks, p, i, n, ((c->flags & CF_CAND_EXPR) != 0u) ? CF_TRUE : CF_FALSE,
                    &next, &t);
                const char* s;
                char        tmp[CF_VALUE_TEXT_MAX];
                size_t      sn;

                if (ref == EXPAND_REF_BAD) {
                    return expand_bad(x, i, "'${' opens no reference");
                }
                if (ref == EXPAND_REF_TEXT) {
                    ++texts;
                    i = next;
                    continue;
                }
                if (ref == EXPAND_REF_DECODE) {
                    const size_t close = decode_extent(p, n, next);

                    if (close == (size_t)-1) {
                        return expand_bad(x, i, "'${' opens no reference");
                    }
                    if (out == NULL) {
                        int er;

                        res = (expand_result*)cf_arena_calloc(ks->arena, sizeof *res);
                        if (res == NULL) {
                            return VALIDATE_EXPAND_NO_ROOM;
                        }
                        er = expand_decode(x, p, i, next, close, cap, res);
                        if (er != VALIDATE_EXPAND_OK) {
                            return er;
                        }
                        *tail = res;
                        tail  = &res->next;
                    }
                    s    = res->p;
                    sn   = res->n;
                    res  = res->next;
                    next = close + 1u;
                } else {
                    sn = ref_text(t, tmp, sizeof tmp, &s);
                }
                if (!expand_fits(j, sn, cap)) {
                    return VALIDATE_EXPAND_TOO_LARGE;
                }
                if (out != NULL) {
                    (void)memcpy(out + j, s, sn);
                }
                j += sn;
                i = next;
            } else if ((texts > 0u) && (p[i] == '}')) {
                --texts;
                ++i;
            } else {
                if (!expand_fits(j, 1, cap)) {
                    return VALIDATE_EXPAND_TOO_LARGE;
                }
                if (out != NULL) {
                    out[j] = p[i];
                }
                ++j;
                ++i;
            }
        }
        if (pass == 0) {
            len = j;
            /* `cap` is from before the expressions, which took their share. */
            if (!expand_fits(x->total, len, (size_t)CF_EXPAND_TOTAL_MAX)) {
                return VALIDATE_EXPAND_TOTAL;
            }
            out = (char*)cf_arena_alloc(ks->arena, len + 1u);
            if (out == NULL) {
                return VALIDATE_EXPAND_NO_ROOM;
            }
        } else {
            out[len] = '\0';
        }
    }
    cf_value_text(&c->value, out, len);
    c->flags = (c->flags & ~(unsigned)CF_CAND_TEMPLATE) | CF_CAND_TEXTUAL;
    return VALIDATE_EXPAND_OK;
}

/* Past the "}" of the "${key:-text}" of `c` whose text starts at `i`; `inside` is
   where the expression around it ends, if it is in one. */
static size_t expand_past(const cf_candidate* c, size_t i, size_t inside) {
    const cf_bool in = (i <= inside) ? CF_TRUE : CF_FALSE;
    const size_t  n  = c->value.u.t.n;
    const cf_bool expr =
        ((in == CF_FALSE) && ((c->flags & CF_CAND_EXPR) != 0u)) ? CF_TRUE : CF_FALSE;
    const size_t end = fallback_extent(
        c->value.u.t.p, ((in != CF_FALSE) && (inside < n)) ? inside : n, i, expr);

    return (end == (size_t)-1) ? n : (end + 1u);
}

/* A reference in `c`, the winner of `e`, names a key with no value. The
   name is part of what was written, so for a sensitive key it is not
   quoted: "${mark}" in a password is eight bytes of the password. */
static cf_bool expand_no_value(expand_ctx* x, const cf_entry* e, const cf_candidate* c,
                               const char* name, size_t nlen) {
    if (cfi_entry_secret(x->ds, e) != CF_FALSE) {
        return cf_error_set(x->err, CF_E_VALIDATE, e->key, (c->at != NULL) ? c->at : "",
                            "%s: %s", e->key, cf_refusal_text(CF_REFUSAL_NO_VALUE));
    }
    return cf_error_set(x->err, CF_E_VALIDATE, e->key, (c->at != NULL) ? c->at : "",
                        x->ds->open_run
                            ? "%s: ${%S} names a key with no value; one the program's "
                              "run gives cannot be part of a value made now"
                            : "%s: ${%S} names a key with no value",
                        e->key, name, nlen);
}

/* Whether `e` may hold what the decoder called `name` gives. A name that is none of
   the program's is not quoted for a sensitive key: it is part of its value. */
static cf_bool decoder_allowed(expand_ctx* x, const cf_entry* e, const cf_def* d,
                               const cf_candidate* c, const char* name, size_t nlen) {
    const cf_decoder* k  = decoder_find(x->ds, name, nlen);
    const char*       at = (c->at != NULL) ? c->at : "";
    const cf_bool     secret =
        ((d != NULL) && ((d->flags & CF_SENSITIVE) != 0u)) ? CF_TRUE : CF_FALSE;

    if (k == NULL) {
        if (cfi_entry_secret(x->ds, e) != CF_FALSE) {
            (void)cf_error_set(
                x->err, CF_E_VALIDATE, e->key, at,
                "%s: a '${name::' that names no decoder of the program's", e->key);
        } else {
            (void)cf_error_set(x->err, CF_E_VALIDATE, e->key, at,
                               "%s: ${%S:: names no decoder of the program's", e->key,
                               name, nlen);
        }
    } else if ((secret == CF_FALSE) && ((k->flags & CF_DECODES_PLAIN) == 0u)) {
        (void)cf_error_set(x->err, CF_E_VALIDATE, e->key, at,
                           "%s is decoded by %s and is not sensitive, so it would show "
                           "the secret",
                           e->key, k->name);
    } else {
        return CF_TRUE;
    }
    cf_error_place(x->err, CF_REASON_DECODER, 0, 0);
    return CF_FALSE;
}

/* Move to the next eligible candidate after the current winner is refused. */
static void expand_next(cf_entry* e, const cf_candidate* rejected) {
    cf_candidate* k;

    for (k = rejected->next; (k != NULL) && !cf_outcome_can_win(k->outcome);
         k = k->next) {
    }
    if (k != NULL) {
        k->outcome = CF_OUT_SELECTED;
    }
    e->selected = k;
}

/* Finish `e`: its winner's references replaced, each key they name
   finished first, and the result typed and validated. A result the
   contract refuses hands over to the next candidate, as any refused
   value does under fallback. */
static cf_bool expand_entry(expand_ctx* x, cf_entry* e, int depth) {
    const cf_def* d;

    if ((e->selected == NULL) || ((e->selected->flags & CF_CAND_TEMPLATE) == 0u)) {
        return CF_TRUE; /* most keys */
    }
    d = cf_defset_find(x->ds, e->key, e->keylen);
    for (;;) {
        cf_candidate* c = e->selected;
        const char*   name;
        const char*   why;
        cf_refusal    kind = CF_REFUSAL_NONE;
        size_t        i    = 0;
        size_t        nlen = 0;
        size_t        left;
        size_t        cap;
        size_t        inside  = 0; /* where the expression being read ends */
        cf_bool       missing = CF_FALSE;
        int           built;
        int           rn;

        if ((c == NULL) || ((c->flags & CF_CAND_TEMPLATE) == 0u)) {
            return CF_TRUE;
        }
        if ((c->flags & CF_CAND_EXPANDING) != 0u) {
            return cf_error_set(x->err, CF_E_VALIDATE, e->key,
                                (c->at != NULL) ? c->at : "",
                                "%s: its references lead back to it", e->key);
        }
        if (depth >= CF_MAX_DEPTH) {
            return cf_error_set(
                x->err, CF_E_VALIDATE, e->key, (c->at != NULL) ? c->at : "",
                "%s: references nest deeper than %d", e->key, CF_MAX_DEPTH);
        }
        c->flags |= CF_CAND_EXPANDING;
        while ((rn = ref_next(c->value.u.t.p, c->value.u.t.n, &i, &name, &nlen,
                              ((c->flags & CF_CAND_EXPR) != 0u) ? CF_TRUE : CF_FALSE)) >
               0) {
            cf_entry*     t;
            const cf_def* td;

            if (rn == REF_DECODE) {
                if (!decoder_allowed(x, e, d, c, name, nlen)) {
                    return CF_FALSE;
                }
                continue;
            }
            if (rn == REF_EXPR) {
                /* An expression starts: its references follow. */
                if (i > inside) {
                    inside = expr_extent(c->value.u.t.p, c->value.u.t.n, i);
                }
                continue;
            }
            t  = find_mut(x->ks, name, nlen);
            td = (t != NULL) ? cf_defset_find(x->ds, t->key, t->keylen) : NULL;

            if ((t != NULL) && (t->selected != NULL)) {
                if ((td != NULL) && ((td->flags & CF_SENSITIVE) != 0u) &&
                    ((d == NULL) || ((d->flags & CF_SENSITIVE) == 0u))) {
                    return cf_error_set(
                        x->err, CF_E_VALIDATE, e->key, (c->at != NULL) ? c->at : "",
                        "%s refers to the sensitive %S and is not sensitive "
                        "itself, so it would show the secret",
                        e->key, name, nlen);
                }
                if ((td == NULL) &&
                    ((t->selected->flags & CF_CAND_SECRET_LIKE) != 0u) &&
                    ((d == NULL) || ((d->flags & CF_SENSITIVE) == 0u))) {
                    return cf_error_set(
                        x->err, CF_E_VALIDATE, e->key, (c->at != NULL) ? c->at : "",
                        "%s refers to %S, which is not defined and is named almost "
                        "as a sensitive key, and is not sensitive itself",
                        e->key, name, nlen);
                }
                /* A key with an error has said so: the ones that need it end
                   here without a second one. */
                if (cfi_entry_failed(t) != CF_FALSE) {
                    cfi_entry_fail(e);
                    return CF_FALSE;
                }
                if (!expand_entry(x, t, depth + 1)) {
                    cfi_entry_fail(t);
                    cfi_entry_fail(e);
                    return CF_FALSE;
                }
            }
            if (rn == REF_FALLBACK) {
                /* A key that gives the value ends it here, and what its text would
                   refer to is not asked for. As expand_ref does it. */
                if (ref_given(t) != CF_FALSE) {
                    i = expand_past(c, i, inside);
                    continue;
                }
                if (x->ds->open_run == CF_FALSE) {
                    continue;
                }
            }
            /* Its own selected candidate may have been refused, too. */
            if ((t == NULL) || (t->selected == NULL)) {
                if (!x->predicted || (d == NULL) || (d->list_mode != CF_LIST_NONE) ||
                    (cf_defset_list(x->ds, e->key, e->keylen) != NULL)) {
                    return expand_no_value(x, e, c, name, nlen);
                }
                missing = CF_TRUE;
                break;
            }
        }
        c->flags &= ~(unsigned)CF_CAND_EXPANDING;
        if (missing != CF_FALSE) {
            kind = CF_REFUSAL_NO_VALUE;
            if (!reject(x->ks, d, e, c, cf_refusal_text(kind), kind, x->rep, x->err)) {
                return CF_FALSE;
            }
            expand_next(e, c);
            continue;
        }

        /* Each key is held to CF_EXPAND_MAX and all of them together to
           CF_EXPAND_TOTAL_MAX: one value just under the first, named by
           ten thousand short lines, is gigabytes with no key over it.
           Whichever is nearer is the limit for this one. */
        left  = (size_t)CF_EXPAND_TOTAL_MAX - x->total;
        cap   = (left < (size_t)CF_EXPAND_MAX) ? left : (size_t)CF_EXPAND_MAX;
        built = expand_build(x, c, cap);
        if ((built == VALIDATE_EXPAND_EXPR) || (built == VALIDATE_EXPAND_DECODER)) {
            /* The reason names no operand: the key may be sensitive. */
            (void)cf_error_set(
                x->err, CF_E_CONVERT, e->key, (c->at != NULL) ? c->at : "",
                "%s: %s (column %U of the value)", e->key, x->reason, (cf_u64)x->col);
            cf_error_place(x->err,
                           (built == VALIDATE_EXPAND_DECODER) ? CF_REASON_DECODER
                                                              : CF_REASON_EXPRESSION,
                           0, 0);
            return CF_FALSE;
        }
        if ((built == VALIDATE_EXPAND_TOTAL) ||
            ((built == VALIDATE_EXPAND_TOO_LARGE) && (cap < (size_t)CF_EXPAND_MAX))) {
            return cf_error_set(
                x->err, CF_E_VALIDATE, e->key, (c->at != NULL) ? c->at : "",
                "%s: its references and those before it expand to more than %U "
                "bytes in all",
                e->key, (cf_u64)CF_EXPAND_TOTAL_MAX);
        }
        if (built == VALIDATE_EXPAND_TOO_LARGE) {
            return cf_error_set(x->err, CF_E_VALIDATE, e->key,
                                (c->at != NULL) ? c->at : "",
                                "%s: its references expand to more than %U bytes",
                                e->key, (cf_u64)CF_EXPAND_MAX);
        }
        if (built != VALIDATE_EXPAND_OK) {
            return cf_error_set(x->err, CF_E_MEMORY, e->key, NULL,
                                "no room to replace the references in '%s'", e->key);
        }
        /* Within `left`, so the total never passes the bound. A result
           the contract then refuses still took its memory, so it
           counts. */
        x->total += c->value.u.t.n;
        if (d == NULL) {
            /* No contract: Tier 0 inference, as for any text. */
            cf_value v;
            if (cf_value_infer(c->value.u.t.p, c->value.u.t.n, &v) != CF_FALSE) {
                if (underflowed(x->ks, &c->value.u.t, &v) != CF_FALSE) {
                    return underflow_refused(x->err, e, c);
                }
                c->value = v;
            }
            c->flags &= ~(unsigned)CF_CAND_TEXTUAL;
            return CF_TRUE;
        }
        why = apply_candidate(x->ks, d, c, x->rep, x->reason, sizeof x->reason, &kind);
        if (why == NULL) {
            return CF_TRUE;
        }
        if (!reject(x->ks, d, e, c, why, kind, x->rep, x->err)) {
            return CF_FALSE;
        }
        expand_next(e, c);
    }
}

static cf_bool expand_all(cf_keyspace* ks, const cf_defset* ds, cf_apply_report* rep,
                          cfi_errors* errors, cf_error* err, cf_bool predicted) {
    expand_ctx x; /* once in a call: a device's buffer has no room to give */
    size_t     i;

    (void)memset(&x, 0, sizeof x);
    x.ks        = ks;
    x.ds        = ds;
    x.rep       = rep;
    x.errors    = errors;
    x.err       = err;
    x.predicted = predicted;
    for (i = 0; i < cf_ks_count(ks); ++i) {
        cf_entry* e = cf_ks_at_mut(ks, i);
        if ((e != NULL) && !cfi_entry_failed(e) && !expand_entry(&x, e, 0)) {
            /* No error: a key it needs had one. */
            if ((err == NULL) ||
                ((err->code != CF_OK) && !cfi_errors_keep(errors, err))) {
                return CF_FALSE;
            }
            cfi_entry_fail(e);
        }
    }
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * Per-parameter policy
 *
 * The specification writes it as "database.password: Environment >
 * Local", and the definition carries exactly that: the source names
 * permitted to supply the key, in decreasing precedence. One list does
 * both jobs - a source not named may not set the key, and the named
 * ones are tried in this order rather than the global one, which is how
 * an operator-controlled setting survives a command line that tries to
 * override it.
 *
 * A violation is a rejected candidate with a reason, not a failed
 * construction. Two arguments for that. Refusing to start would let any
 * user stop the program by passing a locked option, which turns a
 * policy into a denial of service. And for the secret case the damage
 * is already done: a password on the command line is in `ps` whether or
 * not this library uses it, so the useful response is to say so loudly
 * - in explain(), in the report, and at error severity in Doctor -
 * rather than to refuse to run.
 * ------------------------------------------------------------------ */

const char* cfi_candidate_name(const cfi_names* names, const cf_candidate* c) {
    if (names->of != NULL) {
        return names->of(names->ctx, c);
    }
    if ((names->ranks == NULL) || (names->ranks->name_of == NULL)) {
        return NULL;
    }
    return names->ranks->name_of(names->ranks->ctx, c->source);
}

/* Position in the policy list, or -1 when the source is not permitted. */
static int policy_index(const char* const* policy, const char* name) {
    int i;

    if ((policy == NULL) || (name == NULL)) {
        return -1;
    }
    for (i = 0; policy[i] != NULL; ++i) {
        if (strcmp(policy[i], name) == 0) {
            return i;
        }
    }
    return -1;
}

void cf_policy_text(const char* const* policy, char* buf, size_t cap) {
    size_t at = 0;
    int    i;

    for (i = 0; (policy != NULL) && (policy[i] != NULL); ++i) {
        if (i > 0) {
            at = cf_fmt_append(buf, cap, at, " > ");
        }
        at = cf_fmt_append(buf, cap, at, "%s", policy[i]);
    }
    if ((at == 0u) && (cap > 0u) && (buf != NULL)) {
        buf[0] = '\0';
    }
}

/* Re-selects one entry under its policy. The chain keeps its rank order
   so explain() shows what actually happened; the reason on each loser
   says why the usual answer is not the answer. */
static void apply_policy(cf_entry* e, const cf_def* d, const cfi_names* names,
                         cf_arena* arena) {
    char          list[CF_MESSAGE_MAX];
    cf_candidate* c;
    cf_candidate* best    = NULL;
    int           best_at = -1;

    cf_policy_text(d->policy, list, sizeof list);

    for (c = e->chain; c != NULL; c = c->next) {
        const char* name = cfi_candidate_name(names, c);
        int         at;

        if (!cf_outcome_can_win(c->outcome)) {
            continue;
        }
        if ((c->flags & CF_CAND_PINNED) != 0u) {
            if ((best == NULL) || ((best->flags & CF_CAND_PINNED) == 0u)) {
                best    = c;
                best_at = -1;
            }
            continue;
        }
        if ((c->flags & CF_CAND_DEFAULT) != 0u) {
            /* Not set by anyone, so not refused: the answer when no
               permitted source has one, below every one that has. */
            if (best == NULL) {
                best    = c;
                best_at = 1 << 14;
            }
            continue;
        }
        at = policy_index(d->policy, name);
        if (at < 0) {
            char msg[CF_MESSAGE_MAX];
            c->outcome = CF_OUT_REJECTED;
            (void)cf_fmt(msg, sizeof msg, "policy: '%s' may only be set from %s",
                         e->key, list);
            c->reason = cf_arena_dup(arena, msg, cf_fmt(NULL, 0, "%s", msg));
            continue;
        }
        if ((best == NULL) || (at < best_at)) {
            best    = c;
            best_at = at;
        }
    }

    for (c = e->chain; c != NULL; c = c->next) {
        if (c == best) {
            c->outcome = CF_OUT_SELECTED;
        } else if (c->outcome == CF_OUT_SELECTED) {
            char msg[CF_MESSAGE_MAX];
            c->outcome = CF_OUT_SHADOWED;
            (void)cf_fmt(msg, sizeof msg, "policy puts %s first for this key",
                         (best != NULL) ? cfi_candidate_name(names, best) : "nothing");
            c->reason = cf_arena_dup(arena, msg, cf_fmt(NULL, 0, "%s", msg));
        } else {
            /* every other case needs nothing */
        }
    }
    e->selected = best;
}

void cfi_entry_choose(cf_entry* e, const cf_def* d, const cfi_names* names,
                      cf_arena* arena) {
    cf_candidate* c;

    e->selected = NULL;
    for (c = e->chain; c != NULL; c = c->next) {
        if (!cf_outcome_can_win(c->outcome)) {
            continue;
        }
        if (e->selected == NULL) {
            c->outcome  = CF_OUT_SELECTED;
            e->selected = c;
        } else {
            c->outcome = CF_OUT_SHADOWED;
        }
    }
    if ((d != NULL) && (d->policy != NULL)) {
        apply_policy(e, d, names, arena);
    }
}

/* ------------------------------------------------------------------ *
 * The length of an array
 *
 * An array is index keys and a length key, `<key>.count`, and the source
 * that wins the length fixes it: an element whose index is not below it
 * is not part of the array, whichever source supplied it (D-02).
 * Without this, a command line that shortens a file's array leaves the
 * file's extra elements behind as ghosts - readable by index, written
 * out by cf_emit - and that is the whole reason the length is a key.
 *
 * What is cut is not deleted. Each candidate stays in its chain with
 * the outcome "truncated" and the reason, so explain() and the report
 * still say that the value was there and why nothing reads it, and
 * Doctor's CFD015 reports from that.
 *
 * What an array is, here, is the group of keys that are all index keys
 * but for the length. A group with any other member is a table that
 * happens to have a member called count - a pool size, a retry count -
 * and is left alone. cf_emit is stricter about what it writes as an
 * array, because it has to write what reads back as it was: a group with
 * an index left out, or with a length that is not how many there are, is
 * written as a table. What is cut here is cut whatever it would be
 * written as.
 * ------------------------------------------------------------------ */

#define COUNT_KEY_TAIL ".count"
#define COUNT_KEY_TAIL_LEN 6u

/* How many unknown keys a load compares with the names of secrets letter by letter:
   a document that has more of them is not worth the time, and what is left is held
   to be a secret's. */
#define NEAREST_COMPARED 65536u

enum { ARRAY_INDEX, ARRAY_LENGTH, ARRAY_OTHER };

/* What the key is to the array whose name, and the dot after it, end at
   `from`: an index, the length itself, or something that makes the group
   a table. `n` is the length of the first segment. */
static int array_member(const cf_entry* e, size_t from, size_t* n) {
    size_t  j      = from;
    cf_bool digits = CF_TRUE;

    while ((j < e->keylen) && (e->key[j] != '.')) {
        if (!cf_is_digit((unsigned char)e->key[j])) {
            digits = CF_FALSE;
        }
        ++j;
    }
    *n = j - from;
    if ((*n == 5u) && (j == e->keylen) && (memcmp(e->key + from, "count", 5) == 0)) {
        return ARRAY_LENGTH;
    }
    return (digits && (*n > 0u)) ? ARRAY_INDEX : ARRAY_OTHER;
}

/* Whether the digits are a number that reaches `limit`, given as text.
   Compared as text, because the index is whatever a source wrote and a
   number it cannot be held in is not a reason to misjudge it; leading
   zeros do not change it, so "007" is 7. */
static cf_bool index_reaches(const char* d, size_t n, const char* limit, size_t lim) {
    while ((n > 1u) && (*d == '0')) {
        ++d;
        --n;
    }
    if (n != lim) {
        return (n > lim) ? CF_TRUE : CF_FALSE;
    }
    return (memcmp(d, limit, n) >= 0) ? CF_TRUE : CF_FALSE;
}

/* What is said once for the whole array, because it is the same for every
   element: whose length it is that they are beyond. `shown` is that length
   as text; a reason does not quote a sensitive value, so for one it is a
   placeholder, and where the length came from is said either way, as
   explain() says it. */
static const char* cut_reason(const cf_keyspace* ks, const cf_entry* length,
                              const char* shown, const cfi_names* names) {
    const cf_candidate* w = length->selected;
    const char*         from;
    const char*         sep;
    char*               msg;
    size_t              n;

    if ((w->flags & CF_CAND_DEFAULT) != 0u) {
        from = "the default";
    } else {
        from = cfi_candidate_name(names, w);
    }
    sep = (from != NULL) ? ", from " : "";
    if (from == NULL) {
        from = "";
    }
    n   = cf_fmt(NULL, 0, "past the end: %s is %s%s%s", length->key, shown, sep, from);
    msg = (char*)cf_arena_alloc(cf_ks_arena(ks), n + 1u);
    if (msg == NULL) {
        return "past the end of the array";
    }
    (void)cf_fmt(msg, n + 1u, "past the end: %s is %s%s%s", length->key, shown, sep,
                 from);
    return msg;
}

/* One array: the keys under "<array>." are the contiguous run that
   starts at its length key's prefix. */
static void cut_array(cf_keyspace* ks, const cf_defset* ds, const cf_entry* length,
                      const cfi_names* names) {
    size_t        plen   = length->keylen - COUNT_KEY_TAIL_LEN;
    size_t        first  = cf_ks_lower_bound(ks, length->key, plen + 1u);
    size_t        last   = first;
    const char*   reason = NULL;
    const cf_def* d;
    char          limit[CF_I64_DIGITS];
    size_t        lim;
    size_t        i;
    size_t        n;

    if ((ds->tables != NULL) && cfi_member_map(ds, length->key, plen)) {
        return; /* a name that a user picked, and not a length */
    }
    while (last < cf_ks_count(ks)) {
        const cf_entry* m = cf_ks_at(ks, last);
        if ((m->keylen <= plen) || (memcmp(m->key, length->key, plen + 1u) != 0)) {
            break;
        }
        ++last;
    }
    /* A contract says that it is a list, whatever stands beside its elements. */
    for (i = ((ds->tables != NULL) && cfi_members_length(ds, length)) ? last : first;
         i < last; ++i) {
        const cf_entry* m = cf_ks_at(ks, i);
        if ((m->selected != NULL) && (array_member(m, plen + 1u, &n) == ARRAY_OTHER)) {
            return;
        }
    }

    lim = cf_u64_to_text((cf_u64)length->selected->value.u.i, limit, sizeof limit);
    d   = cf_defset_find(ds, length->key, length->keylen);
    for (i = first; i < last; ++i) {
        cf_entry*     m = cf_ks_at_mut(ks, i);
        cf_candidate* c;

        if ((m->selected == NULL) || (array_member(m, plen + 1u, &n) != ARRAY_INDEX) ||
            !index_reaches(m->key + plen + 1, n, limit, lim)) {
            continue;
        }
        if (reason == NULL) {
            reason = cut_reason(ks, length,
                                ((d != NULL) && ((d->flags & CF_SENSITIVE) != 0u))
                                    ? "<sensitive>"
                                    : limit,
                                names);
        }
        /* A candidate refused for its own value keeps that, which says
           more; everything that could have been the answer is cut. */
        for (c = m->chain; c != NULL; c = c->next) {
            if (cf_outcome_can_win(c->outcome) != CF_FALSE) {
                c->outcome = CF_OUT_TRUNCATED;
                c->reason  = reason;
            }
        }
        m->selected = NULL;
    }
}

/* Every array whose length is settled. A length that is not an integer,
   or is negative, fixes nothing. Nor does one that is still a template:
   it is a number only once its references are in, and this runs before
   they are read. */
static void cut_arrays(cf_keyspace* ks, const cf_defset* ds, const cfi_names* names) {
    size_t i = cf_ks_count(ks);

    /* Last key first. An array's length key sorts after those of the
       arrays inside it - "t.count" after "t.0.u.count", since a digit
       sorts before a letter - so the outer array is cut first, its
       inner ones have no value left to fix a length by, and the reason
       an element gives is the outermost that took it out. */
    while (i-- > 0u) {
        const cf_entry* e = cf_ks_at(ks, i);
        const cf_value* v;

        if ((e == NULL) || (e->selected == NULL) || (e->keylen <= COUNT_KEY_TAIL_LEN) ||
            (memcmp(e->key + e->keylen - COUNT_KEY_TAIL_LEN, COUNT_KEY_TAIL,
                    COUNT_KEY_TAIL_LEN) != 0)) {
            continue;
        }
        v = &e->selected->value;
        if ((v->type == CF_TYPE_INT) && (v->u.i >= 0)) {
            cut_array(ks, ds, e, names);
        }
    }
}

struct validate_list_plan {
    const cf_def*              def;
    cf_list_part*              parts;
    size_t                     count;
    cf_candidate               result;
    cf_bool                    have_result;
    struct validate_list_plan* next;
};

static void validate_policies(cf_keyspace* ks, const cf_defset* ds,
                              const cfi_names* names) {
    size_t i;
    size_t walk = 0;

    for (i = 0; (i < ds->count) && (ds->defs[i].policy == NULL); ++i) {
        /* most contracts have none */
    }
    if (i == ds->count) {
        return;
    }
    for (i = 0; i < cf_ks_count(ks); ++i) {
        cf_entry*     e = cf_ks_at_mut(ks, i);
        const cf_def* d = cfi_defset_near(ds, e->key, e->keylen, &walk);
        if ((d != NULL) && (d->policy != NULL)) {
            apply_policy(e, d, names, cf_ks_arena(ks));
        }
    }
}

static cf_bool validate_part_later(const cf_list_part* a, const cf_list_part* b) {
    /* INT_MIN is also a valid source rank, not an exclusive pin priority. */
    if (((a->flags ^ b->flags) & CF_CAND_PINNED) != 0u) {
        return (a->flags & CF_CAND_PINNED) != 0u;
    }
    if (a->priority != b->priority) {
        return a->priority < b->priority;
    }
    if (a->source != b->source) {
        return a->source < b->source;
    }
    /* Within one rank the source added later is the higher. */
    return a->origin > b->origin;
}

static cf_bool validate_append_lists(cf_keyspace* ks, const cf_defset* ds,
                                     const cfi_names* names, cf_error* err) {
    struct validate_list_plan* plans = NULL;
    struct validate_list_plan* p;
    size_t                     i;
    if (ds->partial || ks->lists_merged) {
        return CF_TRUE;
    }
    for (i = 0; i < ds->count; ++i) {
        const cf_def*       d = &ds->defs[i];
        const cf_entry*     e;
        const cf_candidate* c;
        char                key[CF_KEY_MAX];
        size_t              n;
        size_t              j;
        size_t              capacity = 0;
        size_t              barrier  = 0;
        cf_i64              total    = 0;
        if (d->list_mode != CF_LIST_APPEND) {
            continue;
        }
        n = cf_fmt(key, sizeof key, "%s.count", d->key);
        e = cf_ks_find(ks, key, n);
        if (e == NULL) {
            continue;
        }
        for (c = e->chain; c != NULL; c = c->next) {
            ++capacity;
        }
        p = (struct validate_list_plan*)cf_arena_calloc(ks->arena, sizeof *p);
        if ((p == NULL) || (capacity > ((size_t)-1 / sizeof *p->parts))) {
            return cf_error_set(err, CF_E_MEMORY, d->key, NULL,
                                "no room for a list append plan");
        }
        p->parts =
            (cf_list_part*)cf_arena_calloc(ks->arena, capacity * sizeof *p->parts);
        if (p->parts == NULL) {
            return cf_error_set(err, CF_E_MEMORY, d->key, NULL,
                                "no room for list source bounds");
        }
        p->def         = d;
        p->have_result = e->selected != NULL;
        if (p->have_result != CF_FALSE) {
            p->result = *e->selected;
        }
        for (c = e->chain; c != NULL; c = c->next) {
            cf_list_part* part;
            for (j = 0; (j < p->count) && ((p->parts[j].source != c->source) ||
                                           (p->parts[j].origin != c->origin));
                 ++j) {
            }
            part = &p->parts[j];
            if (j == p->count) {
                ++p->count;
                part->source   = c->source;
                part->origin   = c->origin;
                part->length   = -1;
                part->priority = c->source;
            }
            if ((part->length >= 0) || !cf_outcome_can_win(c->outcome)) {
                continue;
            }
            if ((c->value.type != CF_TYPE_INT) ||
                ((c->flags & CF_CAND_TEMPLATE) != 0u)) {
                return cf_error_set(err, CF_E_VALIDATE, key, c->at,
                                    "append list counts must be literal integers");
            }
            part->length = c->value.u.i;
            part->flags  = c->flags;
            if ((c->flags & CF_CAND_PINNED) != 0u) {
                part->priority = INT_MIN;
            } else if (d->policy != NULL) {
                part->priority =
                    ((c->flags & CF_CAND_DEFAULT) != 0u)
                        ? INT_MAX
                        : policy_index(d->policy, cfi_candidate_name(names, c));
            } else {
                /* every other case needs nothing */
            }
        }
        for (j = 1; j < p->count; ++j) {
            size_t       k    = j;
            cf_list_part part = p->parts[j];
            while ((k > 0u) && validate_part_later(&p->parts[k - 1u], &part)) {
                p->parts[k] = p->parts[k - 1u];
                --k;
            }
            p->parts[k] = part;
        }
        for (j = 0; j < p->count; ++j) {
            if ((p->parts[j].length >= 0) &&
                ((p->parts[j].flags & CF_CAND_RESOLVED) != 0u)) {
                barrier = j;
            }
        }
        for (j = 0; j < p->count; ++j) {
            cf_list_part* part = &p->parts[j];
            part->included     = (j >= barrier) && (part->length >= 0);
            part->offset       = total;
            if (!part->included) {
                continue;
            }
            if (part->length > (CF_I64_MAX - total)) {
                return cf_error_set(err, CF_E_VALIDATE, key, NULL,
                                    "appended list length overflows");
            }
            total += part->length;
        }
        cf_value_int(&p->result.value, total);
        p->next = plans;
        plans   = p;
    }
    for (p = plans; p != NULL; p = p->next) {
        if (!cf_ks_append_list(ks, p->def->key, strlen(p->def->key), p->parts, p->count,
                               p->have_result ? &p->result : NULL, err)) {
            return CF_FALSE;
        }
    }
    if (plans != NULL) {
        if (!cf_ks_resolve(ks)) {
            return cf_error_set(err, CF_E_MEMORY, NULL, NULL,
                                "no room to index appended lists");
        }
        ks->lists_merged = CF_TRUE;
        validate_policies(ks, ds, names);
    }
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * CF_UNIQUE (D-289)
 * ------------------------------------------------------------------ */

/* The number at the end of an element's key; its length was held to the list's. */
static size_t element_index(const cf_entry* e) {
    size_t i = e->keylen;
    cf_u64 n = 0u;

    while (e->key[i - 1u] != '.') {
        --i;
    }
    return cf_text_to_u64(&e->key[i], e->keylen - i, &n, NULL) ? (size_t)n : 0u;
}

/* Values in their order, and equal ones as they are in the list. */
static cf_bool element_after(const cf_entry* a, const cf_entry* b) {
    const int c = cf_value_cmp(&a->selected->value, &b->selected->value);

    return ((c > 0) || ((c == 0) && (element_index(a) > element_index(b)))) ? CF_TRUE
                                                                            : CF_FALSE;
}

/* A heap's element `at` down to its place, of `n`. */
static void element_sift(const cf_entry** v, size_t at, size_t n) {
    for (;;) {
        size_t          child = (2u * at) + 1u;
        const cf_entry* moved = v[at];

        if (child >= n) {
            return;
        }
        if (((child + 1u) < n) && element_after(v[child + 1u], v[child])) {
            ++child;
        }
        if (!element_after(v[child], moved)) {
            return;
        }
        v[at]    = v[child];
        v[child] = moved;
        at       = child;
    }
}

/* That no value is twice in the `n` elements, whose entries are from `from` on: they
   are sorted, so that a long list from outside takes no square of its length. */
static cf_bool list_unique(const cf_keyspace* ks, const cf_def* d, size_t from,
                           size_t n, cf_error* err) {
    const size_t     len = strlen(d->key);
    const cf_entry*  few[32];
    const cf_entry** v      = few;
    const cf_entry*  second = NULL;
    const cf_entry*  first  = NULL;
    size_t           have   = 0u;
    size_t           i;

    if (n > (sizeof(few) / sizeof(few[0]))) {
        v = (n <= ((size_t)-1 / sizeof *v))
                ? (const cf_entry**)cf_arena_alloc(ks->arena, n * sizeof *v)
                : NULL;
        if (v == NULL) {
            return cf_error_set(err, CF_E_MEMORY, d->key, NULL,
                                "no room to compare the elements of '%s'", d->key);
        }
    }
    for (i = from; (i < cf_ks_count(ks)) && (have < n); ++i) {
        const cf_entry* e = cf_ks_at(ks, i);

        if ((e->selected != NULL) && (e->keylen > (len + 1u)) && (e->key[len] == '.') &&
            cf_is_digit((unsigned char)e->key[len + 1u])) {
            v[have] = e;
            ++have;
        }
    }
    for (i = have / 2u; i > 0u; --i) {
        element_sift(v, i - 1u, have);
    }
    for (i = have; i > 1u; --i) {
        const cf_entry* last = v[0];

        v[0]      = v[i - 1u];
        v[i - 1u] = last;
        element_sift(v, 0u, i - 1u);
    }
    for (i = 1u; i < have; ++i) {
        if (cf_value_equal(&v[i - 1u]->selected->value, &v[i]->selected->value) &&
            ((second == NULL) || (element_index(v[i]) < element_index(second)))) {
            first  = v[i - 1u];
            second = v[i];
        }
    }
    return (second == NULL)
               ? CF_TRUE
               : cf_error_set(err, CF_E_VALIDATE, second->key, second->selected->at,
                              "'%s' has the value of '%s', and a value is once in '%s'",
                              second->key, first->key, d->key);
}

cf_bool cfi_list_whole(const cf_keyspace* ks, const cf_def* d, const cf_entry* count,
                       cf_bool* default_used, cf_error* err) {
    size_t  i;
    size_t  members = 0;
    size_t  n       = strlen(d->key);
    cf_bool present = (count != NULL) && (count->selected != NULL);
    *default_used   = present && ((count->selected->flags & CF_CAND_DEFAULT) != 0u);
    for (i = cf_ks_lower_bound(ks, d->key, n); i < cf_ks_count(ks); ++i) {
        const cf_entry* e = cf_ks_at(ks, i);
        if ((e->keylen < n) || (memcmp(e->key, d->key, n) != 0)) {
            break;
        }
        if ((e->keylen > (n + 1u)) && (e->key[n] == '.') &&
            (memcmp(e->key, d->key, n) == 0) &&
            cf_is_digit((unsigned char)e->key[n + 1u]) && (e->selected != NULL)) {
            ++members;
            if ((e->selected->flags & CF_CAND_DEFAULT) != 0u) {
                *default_used = CF_TRUE;
            }
        }
    }
    if (!present && (members != 0u)) {
        return cf_error_set(err, CF_E_VALIDATE, d->key, NULL,
                            "'%s': list elements need a .count value", d->key);
    }
    /* Canonical, distinct indices below the count were checked and
       truncated already. Equality proves density without iterating an
       attacker-supplied count up to INT64_MAX. */
    if (present && ((cf_u64)members != (cf_u64)count->selected->value.u.i)) {
        /* The length of a sensitive list is its own value, and is not
           quoted, as cut_reason does not quote it. */
        if ((d->flags & CF_SENSITIVE) != 0u) {
            return cf_error_set(err, CF_E_VALIDATE, d->key, count->selected->at,
                                "'%s': list count is not its %zu selected elements",
                                d->key, members);
        }
        return cf_error_set(err, CF_E_VALIDATE, d->key, count->selected->at,
                            "'%s': list count %I has only %zu selected elements",
                            d->key, count->selected->value.u.i, members);
    }
    return (((d->flags & (unsigned)CF_UNIQUE) == 0u) || (members < 2u))
               ? CF_TRUE
               : list_unique(ks, d, cf_ks_lower_bound(ks, d->key, n), members, err);
}

/* "<map>.count" is a name as any other: marked, that no writer takes it for a length.
   CF_FALSE where a document has an array there. */
static cf_bool named_count(const cf_defset* ds, const cf_entry* e) {
    cf_candidate* c;
    cf_bool       ok = CF_TRUE;

    if ((e->keylen > COUNT_KEY_TAIL_LEN) &&
        (memcmp(&e->key[e->keylen - COUNT_KEY_TAIL_LEN], COUNT_KEY_TAIL,
                COUNT_KEY_TAIL_LEN) == 0) &&
        cfi_member_map(ds, e->key, e->keylen - COUNT_KEY_TAIL_LEN)) {
        for (c = e->chain; c != NULL; c = c->next) {
            ok = ((c->flags & CFI_CAND_ARRAY_COUNT) != 0u) ? CF_FALSE : ok;
            c->flags |= CFI_CAND_NAMED_COUNT;
        }
    }
    return ok;
}

/* Whether a key belongs to a command that was not given (D-296). */
static cf_bool elsewhere(const cf_keyspace* ks, const cf_defset* ds, const char* key) {
    char scope[CF_KEY_MAX];

    if (ds->commands == NULL) {
        return CF_FALSE;
    }
    cfi_command_scope(ds, ks, scope, sizeof scope);
    return (cfi_command_in(ds, scope, key) != CFI_COMMAND_IN) ? CF_TRUE : CF_FALSE;
}

/* Whether a table of the contract has the name key[0, n), which is no element of a
   list. The definitions are sorted. */
static cf_bool table_named(const cf_defset* ds, const char* key, size_t n) {
    char         pattern[CF_KEY_MAX];
    char         under[CF_KEY_MAX];
    const size_t len = cfi_member_pattern(ds, key, n, pattern, sizeof pattern);
    const size_t m   = (len != 0u) ? len : n;
    size_t       lo  = 0u;
    size_t       hi  = ds->count;

    if ((m + 2u) > sizeof under) {
        return CF_FALSE;
    }
    (void)memcpy(under, (len != 0u) ? pattern : key, m);
    under[m]      = '.';
    under[m + 1u] = '\0';
    if (!ds->sealed || (under[m - 1u] == '*')) {
        return CF_FALSE;
    }
    while (lo < hi) {
        const size_t mid = lo + ((hi - lo) / 2u);
        const char*  at  = ds->defs[mid].key;

        if (cf_key_cmp(at, strlen(at), under, m + 1u) < 0) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return ((lo < ds->count) && (strncmp(ds->defs[lo].key, under, m + 1u) == 0) &&
            (ds->defs[lo].key[m + 1u] != '*'))
               ? CF_TRUE
               : CF_FALSE;
}

/* The definition of the list key[0, n) that may be null, or NULL: a list of values has
   its own, and one of tables that of its length. */
static const cf_def* list_nullable(const cf_defset* ds, const char* key, size_t n) {
    char          length[(size_t)CF_KEY_MAX + sizeof COUNT_KEY_TAIL];
    const cf_def* d = cf_defset_find(ds, key, n);

    if ((d == NULL) && (n < (size_t)CF_KEY_MAX)) {
        (void)memcpy(length, key, n);
        (void)memcpy(&length[n], COUNT_KEY_TAIL, sizeof COUNT_KEY_TAIL);
        d = cf_defset_find(ds, length, n + COUNT_KEY_TAIL_LEN);
    }
    return ((d != NULL) && ((d->flags & (unsigned)CF_NULLABLE) != 0u)) ? d : NULL;
}

/* Whether each source that has the key says a null where the contract has a table, or
   a list that may be null: that it has nothing there, which is what an empty table
   says. */
static cf_bool null_holder(const cf_defset* ds, cf_entry* e) {
    cf_candidate* c = e->chain;

    while ((c != NULL) && (c->value.type == CF_TYPE_NULL)) {
        c = c->next;
    }
    if ((c != NULL) || (!table_named(ds, e->key, e->keylen) &&
                        (list_nullable(ds, e->key, e->keylen) == NULL))) {
        return CF_FALSE;
    }
    for (c = e->chain; c != NULL; c = c->next) {
        null_said(c);
    }
    return CF_TRUE;
}

cf_bool cfi_said_null(const cf_keyspace* ks, const cf_def* d, const char* key,
                      const cf_entry* e) {
    const size_t n = strlen(key);
    size_t       m = n;

    if ((d->flags & (unsigned)CF_NULLABLE) == 0u) {
        return CF_FALSE;
    }
    if ((d->list_mode == CF_LIST_NONE) && (n > COUNT_KEY_TAIL_LEN) &&
        (strcmp(&key[n - COUNT_KEY_TAIL_LEN], COUNT_KEY_TAIL) == 0)) {
        m = n - COUNT_KEY_TAIL_LEN; /* the length of a list of tables */
    }
    return (cfi_entry_null(e) || (((m != n) || (d->list_mode != CF_LIST_NONE)) &&
                                  cfi_entry_null(cf_ks_find(ks, key, m))))
               ? CF_TRUE
               : CF_FALSE;
}

static cf_bool defs_apply(cf_keyspace* ks, const cf_defset* ds, const cfi_names* names,
                          cf_unknown_policy unknown, cf_apply_report* report,
                          cf_error* err, cf_bool predicted) {
    cf_apply_report local;
    size_t          i;
    size_t          walk = 0;
    cf_bool         whole;
    cf_bool         lists; /* whether the contract has any, of values or tables */
    const cf_def**  secrets  = NULL;
    size_t          nsecrets = (size_t)-1; /* gathered at the first unknown key */
    size_t          compare  = NEAREST_COMPARED;
    cfi_errors*     errors   = names->errors;

    if (report == NULL) {
        report = &local;
    }
    (void)memset(report, 0, sizeof *report);

    if ((ks == NULL) || (ds == NULL)) {
        return cf_error_set(err, CF_E_MEMORY, NULL, NULL,
                            "apply called with nothing to apply");
    }
    for (i = 0; i < ds->count; ++i) {
        const cf_def* d = &ds->defs[i];
        const cf_def* replacement;
        if ((d->list_mode == CF_LIST_NONE) || (d->replaced_by == NULL)) {
            continue;
        }
        replacement = cf_defset_find(ds, d->replaced_by, strlen(d->replaced_by));
        if ((replacement == NULL) || (replacement->list_mode == CF_LIST_NONE) ||
            (replacement->type != d->type) ||
            (((d->flags & CF_SENSITIVE) != 0u) &&
             ((replacement->flags & CF_SENSITIVE) == 0u))) {
            return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                                "list replacement must be a declared list of the same "
                                "element type and must retain sensitivity");
        }
    }

    if ((ds->tables != NULL) && !ds->partial && !cfi_members_defaults(ks, ds, err)) {
        return CF_FALSE;
    }

    lists = ((ds->lists != NULL) || (ds->tables != NULL)) ? CF_TRUE : CF_FALSE;
    for (i = 0; i < cf_ks_count(ks); ++i) {
        cf_entry*     e = cf_ks_at_mut(ks, i);
        const cf_def* d;

        if (e == NULL) {
            continue;
        }
        d = cfi_defset_near(ds, e->key, e->keylen, &walk);

        if (((d != NULL) && (d->list_mode != CF_LIST_NONE)) ||
            ((d == NULL) && lists && (cf_defset_list(ds, e->key, e->keylen) != NULL))) {
            if (null_holder(ds, e) != CF_FALSE) {
                continue;
            }
            (void)cf_error_set(err, CF_E_KEY, e->key, NULL,
                               "'%s': a declared list uses .count and canonical "
                               "decimal indices, not scalar or nested members",
                               e->key);
            if (!cfi_errors_keep(errors, err)) {
                return CF_FALSE;
            }
            cfi_entry_fail(e);
            continue;
        }
        if (d == NULL) {
            cf_candidate* c;
            cf_bool       closed_unknown = CF_FALSE;

            if ((e->chain != NULL) && (e->chain->value.type == CF_TYPE_NULL) &&
                null_holder(ds, e)) {
                continue;
            }
            if ((unknown == CF_UNKNOWN_REJECT) &&
                !cf_defset_is_open(ds, e->key, e->keylen)) {
                closed_unknown = CF_TRUE;
            }

            ++report->unknown;
            /* A typo of a secret's name is kept as that secret (D-84). */
            if (nsecrets == (size_t)-1) {
                nsecrets = cfi_defset_secrets(ds, cf_ks_arena(ks), &secrets);
                if ((nsecrets != 0u) && (secrets == NULL)) {
                    return cf_error_set(err, CF_E_MEMORY, e->key, NULL,
                                        "no room to look for a secret's name");
                }
            }
            if ((nsecrets != 0u) &&
                (cfi_defset_nearest_secret(ds, secrets, nsecrets, e->key, e->keylen,
                                           &compare) != NULL)) {
                for (c = e->chain; c != NULL; c = c->next) {
                    c->flags |= CF_CAND_SECRET_LIKE;
                }
            }
            /* No contract, so Tier 0 inference decides. Doing it here
               rather than in the source is what lets a declared type
               win over a guess. */
            for (c = e->chain; c != NULL; c = c->next) {
                cf_value   v;
                char       why[CF_MESSAGE_MAX];
                cf_refusal kind = CF_REFUSAL_NONE; /* no candidate to carry it */
                cf_bool    like = ((c->flags & CF_CAND_SECRET_LIKE) != 0u);

                if (predicted && closed_unknown && cf_outcome_can_win(c->outcome)) {
                    c->outcome = CF_OUT_REJECTED;
                    c->reason  = "unknown key outside the closed contract";
                    ++report->rejected;
                }
                /* No definition, so no fallback to ask for: the
                   reserved syntax fails construction, as any invalid
                   value does by default (D-05). */
                if (cf_outcome_can_win(c->outcome) &&
                    (reference_syntax(cf_ks_arena(ks), c, like, why, sizeof why,
                                      &kind) != NULL)) {
                    (void)cf_error_set(err, CF_E_VALIDATE, e->key,
                                       (c->at != NULL) ? c->at : "", "%s: %s", e->key,
                                       why);
                    if (!cfi_errors_keep(errors, err)) {
                        return CF_FALSE;
                    }
                    cfi_entry_fail(e);
                    continue;
                }
                /* A template is inferred once its references are in. */
                if (((c->flags & CF_CAND_TEXTUAL) == 0u) ||
                    ((c->flags & CF_CAND_TEMPLATE) != 0u)) {
                    continue;
                }
                if (cf_value_infer(c->value.u.t.p, c->value.u.t.n, &v) != CF_FALSE) {
                    if (cf_outcome_can_win(c->outcome) &&
                        underflowed(ks, &c->value.u.t, &v)) {
                        (void)underflow_refused(err, e, c);
                        if (!cfi_errors_keep(errors, err)) {
                            return CF_FALSE;
                        }
                        cfi_entry_fail(e);
                        continue;
                    }
                    c->value = v;
                    c->flags &= ~(unsigned)CF_CAND_TEXTUAL;
                }
            }
            if (closed_unknown && !predicted) {
                size_t        dist = 0;
                const cf_def* hint = cf_defset_nearest(ds, e->key, e->keylen, &dist);
                const char*   at =
                    ((e->chain != NULL) && (e->chain->at != NULL)) ? e->chain->at : "";
                if (hint != NULL) {
                    (void)cf_error_set(err, CF_E_KEY, e->key, at,
                                       "unknown key '%s'; did you mean '%s'?", e->key,
                                       hint->key);
                } else {
                    (void)cf_error_set(err, CF_E_KEY, e->key, at, "unknown key '%s'",
                                       e->key);
                }
                if (!cfi_errors_keep(errors, err)) {
                    return CF_FALSE;
                }
                cfi_entry_fail(e);
            }
            continue;
        }
        if ((d->flags & CF_DEPRECATED) != 0u) {
            ++report->deprecated;
        }
        if ((ds->tables != NULL) && !named_count(ds, e)) {
            (void)cf_error_set(err, CF_E_KEY, e->key,
                               (e->chain->at != NULL) ? e->chain->at : "",
                               "'%S' is an array, and holds names that the user picks",
                               e->key, e->keylen - COUNT_KEY_TAIL_LEN);
            if (!cfi_errors_keep(errors, err)) {
                return CF_FALSE;
            }
            cfi_entry_fail(e);
            continue;
        }
        if (!apply_entry(ks, d, e, report, errors, err)) {
            return CF_FALSE;
        }
    }

    cf_ks_reselect(ks);

    /* Policy after reselection, because it re-selects: a candidate
       rejected for its type is out of the running before policy looks
       at the rest, and a policy that picked a rejected candidate would
       hand back a value the contract already refused. */
    validate_policies(ks, ds, names);
    whole = ((errors == NULL) || (errors->count == 0u)) ? CF_TRUE : CF_FALSE;
    if (whole && !validate_append_lists(ks, ds, names, err)) {
        if (!cfi_errors_keep(errors, err)) {
            return CF_FALSE;
        }
        whole = CF_FALSE;
    }

    /* Arrays are cut to their length once every winner is chosen and
       before references are read: a value that names an element which
       was cut then fails as naming a key with no value, and does not
       read what a program asking for that key would not get. */
    if (whole && (ds->tables != NULL) && !ds->partial) {
        cfi_members_own(ks, ds, names);
    }
    if (whole != CF_FALSE) {
        cut_arrays(ks, ds, names);
    }

    /* References last: every winner is chosen, so a reference reads what
       a program reading that key would. */
    if (whole && !expand_all(ks, ds, report, errors, err, predicted)) {
        return CF_FALSE;
    }
    if ((errors != NULL) && errors->unread) {
        return CF_TRUE; /* what is not there may be in what was not read */
    }

    /* Required parameters, and defaults that ended up being the
       answer. Both are counted after reselection, because a rejected
       winner can hand over to a default. */
    walk = 0;
    for (i = 0; i < ds->count; ++i) {
        const cf_def*   d            = &ds->defs[i];
        const cf_entry* e            = cfi_ks_near(ks, d->key, strlen(d->key), &walk);
        cf_bool         list_default = CF_FALSE;
        if ((ds->tables != NULL) && cfi_member_key(d->key)) {
            continue; /* asked of each element, below */
        }
        if (d->list_mode != CF_LIST_NONE) {
            char   key[CF_KEY_MAX];
            size_t n = cf_fmt(key, sizeof key, "%s.count", d->key);
            e        = cf_ks_find(ks, key, n);
            if (!whole) {
                continue; /* a list is whole or nothing is known of it */
            }
            if (!ds->partial && !cfi_list_whole(ks, d, e, &list_default, err)) {
                if (!cfi_errors_keep(errors, err)) {
                    return CF_FALSE;
                }
                continue;
            }
        }

        if ((e == NULL) || (e->selected == NULL)) {
            if (((d->flags & CF_REQUIRED) != 0u) && !predicted && !ds->open_run &&
                !cfi_entry_failed(e) && !elsewhere(ks, ds, d->key) &&
                !cfi_said_null(ks, d, d->key, e)) {
                (void)cf_error_set(err, CF_E_REQUIRED, d->key, NULL,
                                   "'%s' is required and has no value", d->key);
                if (!cfi_errors_keep(errors, err)) {
                    return CF_FALSE;
                }
            }
            continue;
        }
        if (d->has_default &&
            (((d->list_mode != CF_LIST_NONE) && list_default) ||
             ((d->list_mode == CF_LIST_NONE) && (e->selected->at == NULL) &&
              cf_value_equal(&e->selected->value, &d->default_value)))) {
            ++report->defaults_used;
        }
    }
    if (whole && (ds->tables != NULL) && !ds->partial &&
        !cfi_members_whole(ks, ds, names,
                           (predicted || ds->open_run) ? CF_TRUE : CF_FALSE, report,
                           err)) {
        return CF_FALSE;
    }
    /* A write has only the keys it writes; the rest of a relation is not
       here to be asked. */
    return ((ds->partial != CF_FALSE) || (ds->relate == NULL))
               ? CF_TRUE
               : ds->relate(ks, ds, names, NULL,
                            (predicted || ds->open_run) ? CF_TRUE : CF_FALSE, err);
}

cf_bool cf_defs_apply(cf_keyspace* ks, const cf_defset* ds, const cf_rank_names* names,
                      cf_unknown_policy unknown, cf_apply_report* report,
                      cf_error* err) {
    cfi_names by_rank;

    by_rank.of     = NULL;
    by_rank.ctx    = NULL;
    by_rank.ranks  = names;
    by_rank.errors = NULL;
    return defs_apply(ks, ds, &by_rank, unknown, report, err, CF_FALSE);
}

cf_bool cfi_defs_apply(cf_keyspace* ks, const cf_defset* ds, const cfi_names* names,
                       cf_unknown_policy unknown, cf_apply_report* report,
                       cf_error* err, cf_bool predicted) {
    return defs_apply(ks, ds, names, unknown, report, err, predicted);
}
