/*
 * regex.c - the schema's `pattern` (Y-39-m, D-218). C89.
 *
 * A regular expression as ECMA-262 writes it, less what is not regular: no
 * back-reference and no look-around. It is compiled to a few instructions,
 * and a match walks the text once with the set of the instructions it can be
 * at (Thompson's way), so its time is at most the text times the pattern and
 * nothing in either makes it more. A character is a Unicode scalar value; a
 * byte that is no UTF-8 is a character of its own, which only `.` and a
 * negated class take.
 */

#include "configforge/cf_text.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"

#include <stddef.h>

#if CF_WITH_PATTERN

#include "configforge/cf_numeric.h"

#include <string.h>

/* The most instructions one pattern is: a count in a count multiplies. */
#define RX_CODE_MAX 20000u
/* The most a count says. */
#define RX_COUNT_MAX 1000u
#define RX_GROUPS_MAX 32u
#define RX_NONE ((size_t)-1)
/* After every scalar value: a byte that is not UTF-8. */
#define RX_BYTE 0x110000UL
#define RX_LAST 0x1100ffUL

typedef enum rx_op {
    RX_CHAR,  /* the character `x` */
    RX_SET,   /* one of the `y` ranges from `x` */
    RX_NOT,   /* none of them */
    RX_SPLIT, /* on at both `x` and `y` from here */
    RX_JUMP,  /* on at `x` from here */
    RX_BEGIN,
    RX_END,
    RX_MATCH
} rx_op;

typedef struct rx_inst {
    rx_op op;
    long  x;
    long  y;
} rx_inst;

typedef struct rx_range {
    cf_u32 lo;
    cf_u32 hi;
} rx_range;

struct cf_regex {
    const rx_inst*  code;
    size_t          count;
    const rx_range* sets;
};

/* The classes with a name, their ranges in order. */
static const rx_range rx_digit[] = {{0x30u, 0x39u}};
static const rx_range rx_word[]  = {
    {0x30u, 0x39u}, {0x41u, 0x5au}, {0x5fu, 0x5fu}, {0x61u, 0x7au}};
static const rx_range rx_space[] = {
    {0x09u, 0x0du},     {0x20u, 0x20u},     {0xa0u, 0xa0u},     {0x1680u, 0x1680u},
    {0x2000u, 0x200au}, {0x2028u, 0x2029u}, {0x202fu, 0x202fu}, {0x205fu, 0x205fu},
    {0x3000u, 0x3000u}, {0xfeffu, 0xfeffu}};
static const rx_range rx_line[] = {{0x0au, 0x0au}, {0x0du, 0x0du}, {0x2028u, 0x2029u}};

/* ------------------------------------------------------------------ *
 * Compiling
 * ------------------------------------------------------------------ */

typedef struct rx_build {
    cf_arena*   ar;
    const char* p;
    size_t      n;
    size_t      at;
    rx_inst*    code;
    size_t      used;
    size_t      room;
    rx_range*   sets;
    size_t      nsets;
    size_t      rsets;
    const char* why; /* the first refusal; NULL with `ok` false: no memory */
    size_t      where;
    cf_bool     ok;
} rx_build;

/* An open group, or the whole pattern. */
typedef struct rx_group {
    size_t start; /* its first instruction */
    size_t alt;   /* its current alternative's */
    size_t jumps; /* the last jump to its end, which names the one before in
                     `y`; one more than its place, 0 is none */
} rx_group;

/* One character or a class with a name, as an escape is either. */
typedef struct rx_item {
    cf_u32          cp;
    const rx_range* set; /* NULL: `cp` */
    size_t          count;
    cf_bool         negated;
} rx_item;

static void rx_refuse(rx_build* b, size_t where, const char* why) {
    if (b->ok != CF_FALSE) {
        b->ok    = CF_FALSE;
        b->why   = why;
        b->where = where;
    }
}

/* Room for `more` instructions after the used ones. */
static cf_bool rx_room(rx_build* b, size_t more) {
    if ((b->ok != CF_FALSE) && (more > (RX_CODE_MAX - b->used))) {
        rx_refuse(b, b->at, "too many repetitions, or too long,");
    }
    if ((b->ok != CF_FALSE) && ((b->used + more) > b->room)) {
        size_t   want = b->room + b->room;
        rx_inst* code;

        want = (want < (b->used + more)) ? (b->used + more) : want;
        want = (want < 32u) ? 32u : want;
        code = (rx_inst*)cf_arena_alloc(b->ar, want * sizeof *code);
        if (code == NULL) {
            b->ok = CF_FALSE;
        } else {
            if (b->used != 0u) {
                (void)memcpy(code, b->code, b->used * sizeof *code);
            }
            b->code = code;
            b->room = want;
        }
    }
    return b->ok;
}

static void rx_emit(rx_build* b, rx_op op, long x, long y) {
    if (rx_room(b, 1u) != CF_FALSE) {
        b->code[b->used].op = op;
        b->code[b->used].x  = x;
        b->code[b->used].y  = y;
        ++b->used;
    }
}

static void rx_range_add(rx_build* b, cf_u32 lo, cf_u32 hi) {
    if ((b->ok != CF_FALSE) && (b->nsets == b->rsets)) {
        const size_t want = (b->rsets == 0u) ? 16u : (b->rsets * 2u);
        rx_range*    sets = (rx_range*)cf_arena_alloc(b->ar, want * sizeof *sets);

        if (sets == NULL) {
            b->ok = CF_FALSE;
        } else {
            if (b->nsets != 0u) {
                (void)memcpy(sets, b->sets, b->nsets * sizeof *sets);
            }
            b->sets  = sets;
            b->rsets = want;
        }
    }
    if (b->ok != CF_FALSE) {
        b->sets[b->nsets].lo = lo;
        b->sets[b->nsets].hi = hi;
        ++b->nsets;
    }
}

/* A class with a name inside brackets: its ranges, or those between them. */
static void rx_set_add(rx_build* b, const rx_item* it) {
    cf_u32 from = 0u;
    size_t i;

    for (i = 0u; i < it->count; ++i) {
        if (it->negated == CF_FALSE) {
            rx_range_add(b, it->set[i].lo, it->set[i].hi);
        } else {
            rx_range_add(b, from, it->set[i].lo - 1u);
            from = it->set[i].hi + 1u;
        }
    }
    if (it->negated != CF_FALSE) {
        rx_range_add(b, from, (cf_u32)RX_LAST);
    }
}

/* A class with a name on its own. */
static void rx_set_emit(rx_build* b, const rx_range* set, size_t count,
                        cf_bool negated) {
    const size_t from = b->nsets;
    size_t       i;

    for (i = 0u; i < count; ++i) {
        rx_range_add(b, set[i].lo, set[i].hi);
    }
    rx_emit(b, (negated != CF_FALSE) ? RX_NOT : RX_SET, (long)from, (long)count);
}

static cf_bool rx_is(const rx_build* b, size_t at, char c) {
    return ((at < b->n) && (b->p[at] == c)) ? CF_TRUE : CF_FALSE;
}

/* The character at `*at`, which moves past it. */
static cf_u32 rx_next(const char* p, size_t n, size_t* at) {
    cf_u32       cp   = 0u;
    const size_t took = cf_text_utf8_decode(&p[*at], &p[n], &cp);

    if (took == 0u) {
        cp = (cf_u32)RX_BYTE + (cf_u32)(unsigned char)p[*at];
        ++*at;
    } else {
        *at += took;
    }
    return cp;
}

/* `count` hexadecimal digits at the place, or RX_LAST. */
static cf_u32 rx_hex(rx_build* b, size_t count) {
    cf_u32 v = 0u;
    size_t i;

    for (i = 0u; i < count; ++i) {
        const int d =
            (b->at < b->n) ? cf_text_hex_value((int)(unsigned char)b->p[b->at]) : -1;

        if (d < 0) {
            return (cf_u32)RX_LAST;
        }
        v = (v * 16u) + (cf_u32)d;
        ++b->at;
    }
    return v;
}

/* After "\u": four digits, a pair of surrogates written so, or "{...}". */
static cf_u32 rx_unicode(rx_build* b) {
    cf_u32 v = 0u;

    if (rx_is(b, b->at, '{') != CF_FALSE) {
        const size_t from = ++b->at;

        while ((b->at < b->n) && (b->p[b->at] != '}') && (v < (cf_u32)RX_BYTE)) {
            v = (v * 16u) + rx_hex(b, 1u);
        }
        v = ((b->at == from) || (rx_is(b, b->at, '}') == CF_FALSE)) ? (cf_u32)RX_LAST
                                                                    : v;
        ++b->at;
    } else {
        v = rx_hex(b, 4u);
        if ((v >= 0xd800u) && (v < 0xdc00u) && (rx_is(b, b->at, '\\') != CF_FALSE) &&
            (rx_is(b, b->at + 1u, 'u') != CF_FALSE)) {
            cf_u32 low;

            b->at += 2u;
            low = rx_hex(b, 4u);
            v   = ((low >= 0xdc00u) && (low < 0xe000u))
                      ? (0x10000u + ((v - 0xd800u) * 0x400u) + (low - 0xdc00u))
                      : (cf_u32)RX_LAST;
        }
    }
    return ((v < 0xd800u) || ((v >= 0xe000u) && (v < (cf_u32)RX_BYTE)))
               ? v
               : (cf_u32)RX_LAST;
}

static void rx_named(rx_item* it, const rx_range* set, size_t count, cf_bool negated) {
    it->set     = set;
    it->count   = count;
    it->negated = negated;
}

/* What an escape is, the place after its '\'. */
static void rx_escape(rx_build* b, rx_item* it) {
    const size_t where = b->at - 1u;
    char         c     = '\0';

    if (b->at < b->n) {
        c = b->p[b->at];
    }
    ++b->at;
    switch (c) {
    case 'd':
    case 'D':
        rx_named(it, rx_digit, (sizeof rx_digit) / (sizeof rx_digit[0]),
                 (c == 'D') ? CF_TRUE : CF_FALSE);
        break;
    case 'w':
    case 'W':
        rx_named(it, rx_word, (sizeof rx_word) / (sizeof rx_word[0]),
                 (c == 'W') ? CF_TRUE : CF_FALSE);
        break;
    case 's':
    case 'S':
        rx_named(it, rx_space, (sizeof rx_space) / (sizeof rx_space[0]),
                 (c == 'S') ? CF_TRUE : CF_FALSE);
        break;
    case 't':
        it->cp = 0x09u;
        break;
    case 'n':
        it->cp = 0x0au;
        break;
    case 'v':
        it->cp = 0x0bu;
        break;
    case 'f':
        it->cp = 0x0cu;
        break;
    case 'r':
        it->cp = 0x0du;
        break;
    case 'x':
        it->cp = rx_hex(b, 2u);
        break;
    case 'u':
        it->cp = rx_unicode(b);
        break;
    case 'b':
    case 'B':
        rx_refuse(b, where, "a word boundary is not supported");
        break;
    case 'p':
    case 'P':
        rx_refuse(b, where, "a Unicode property is not supported");
        break;
    case 'k':
    case '1':
    case '2':
    case '3':
    case '4':
    case '5':
    case '6':
    case '7':
    case '8':
    case '9':
        rx_refuse(b, where, "a back-reference is not supported");
        break;
    case '\0':
        rx_refuse(b, where, "nothing follows the '\\'");
        break;
    default:
        it->cp = (cf_u32)(unsigned char)c;
        /* A mark stands for itself; a letter would be an escape that is not
           known, and a byte past ASCII the front of a character. */
        if ((c <= ' ') || (c > '~') || ((c >= '0') && (c <= '9')) ||
            ((c >= 'A') && (c <= 'Z')) || ((c >= 'a') && (c <= 'z'))) {
            rx_refuse(b, where, "an escape that is not known");
        }
        break;
    }
    if ((it->set == NULL) && (it->cp == (cf_u32)RX_LAST)) {
        rx_refuse(b, where, "an escape that names no character");
    }
}

/* One character of a pattern, or an escape. */
static void rx_read(rx_build* b, rx_item* it) {
    it->cp      = 0u;
    it->set     = NULL;
    it->count   = 0u;
    it->negated = CF_FALSE;
    if (rx_is(b, b->at, '\\') != CF_FALSE) {
        ++b->at;
        rx_escape(b, it);
    } else {
        it->cp = rx_next(b->p, b->n, &b->at);
    }
}

/* What is between brackets, the place after the '['. */
static void rx_class(rx_build* b) {
    const size_t  open    = b->at - 1u;
    const size_t  from    = b->nsets;
    const cf_bool negated = rx_is(b, b->at, '^');

    if (negated != CF_FALSE) {
        ++b->at;
    }
    while ((b->ok != CF_FALSE) && (b->at < b->n) && (b->p[b->at] != ']')) {
        const size_t where = b->at;
        rx_item      lo;

        rx_read(b, &lo);
        if (lo.set != NULL) {
            rx_set_add(b, &lo);
        } else if ((rx_is(b, b->at, '-') != CF_FALSE) && ((b->at + 1u) < b->n) &&
                   (b->p[b->at + 1u] != ']')) {
            rx_item hi;

            ++b->at;
            rx_read(b, &hi);
            if (hi.set != NULL) { /* "a-\d": the '-' is a character */
                rx_range_add(b, lo.cp, lo.cp);
                rx_range_add(b, 0x2du, 0x2du);
                rx_set_add(b, &hi);
            } else if (hi.cp < lo.cp) {
                rx_refuse(b, where, "a range out of order");
            } else {
                rx_range_add(b, lo.cp, hi.cp);
            }
        } else {
            rx_range_add(b, lo.cp, lo.cp);
        }
    }
    if (rx_is(b, b->at, ']') == CF_FALSE) {
        rx_refuse(b, open, "a '[' that is not closed");
    }
    ++b->at;
    rx_emit(b, (negated != CF_FALSE) ? RX_NOT : RX_SET, (long)from,
            (long)(b->nsets - from));
}

/* The instructions from `atom` on, `least` to `most` times (RX_NONE: any
   number). Every place in them is relative, so they are copied as they are. */
static void rx_repeat(rx_build* b, size_t atom, size_t least, size_t most) {
    const size_t len  = b->used - atom;
    const size_t each = len * sizeof(rx_inst);
    rx_inst*     body = (rx_inst*)cf_arena_alloc(b->ar, each + 1u);
    size_t       i;

    if (body == NULL) {
        b->ok = CF_FALSE;
        return;
    }
    if (len != 0u) {
        (void)memcpy(body, &b->code[atom], each);
    }
    b->used = atom;
    for (i = 0u; (i < least) || ((most != RX_NONE) && (i < most)) ||
                 ((most == RX_NONE) && (least == 0u) && (i == 0u));
         ++i) {
        if (i >= least) {
            /* Go on, or past every copy that is left. */
            rx_emit(b, RX_SPLIT, 1,
                    (long)((most == RX_NONE) ? (len + 2u) : ((most - i) * (len + 1u))));
        }
        if (rx_room(b, len) == CF_FALSE) {
            return;
        }
        if (len != 0u) {
            (void)memcpy(&b->code[b->used], body, each);
            b->used += len;
        }
    }
    if (most == RX_NONE) {
        if (least == 0u) {
            rx_emit(b, RX_JUMP, -(long)(len + 1u), 0);
        } else {
            rx_emit(b, RX_SPLIT, -(long)len, 1);
        }
    }
}

/* A decimal number at the place; RX_NONE for none, and for one past the
   limit, which is refused. */
static size_t rx_number(rx_build* b) {
    const size_t from = b->at;
    size_t       n    = 0u;
    cf_u64       v    = 0u;

    if ((from >= b->n) || !cf_is_digit((unsigned char)b->p[from])) {
        return RX_NONE;
    }
    if (!cf_text_to_u64(&b->p[from], b->n - from, &v, &n) || (v > RX_COUNT_MAX)) {
        rx_refuse(b, from, "a count over 1000 is not supported");
        return RX_NONE;
    }
    b->at = from + n;
    return (size_t)v;
}

/* '*', '+', '?' or a count, over the instructions from `atom` on. */
static void rx_quantifier(rx_build* b, size_t atom) {
    const size_t where = b->at;
    const char   c     = b->p[b->at];
    size_t       least = (c == '+') ? 1u : 0u;
    size_t       most  = (c == '?') ? 1u : RX_NONE;

    ++b->at;
    if (c == '{') {
        least = rx_number(b);
        most  = least;
        if (rx_is(b, b->at, ',') != CF_FALSE) {
            ++b->at;
            most = rx_number(b);
        }
        if ((least == RX_NONE) || (rx_is(b, b->at, '}') == CF_FALSE)) {
            rx_refuse(b, where, "a '{' that is no count (write '\\{')");
        } else if (most < least) {
            rx_refuse(b, where, "a count out of order");
        } else {
            ++b->at;
        }
    }
    if (atom == RX_NONE) {
        rx_refuse(b, where, "nothing to repeat");
    }
    /* "*?" asks for the shortest: whether there is one is the same question. */
    if (rx_is(b, b->at, '?') != CF_FALSE) {
        ++b->at;
    }
    if (b->ok != CF_FALSE) {
        const size_t end = b->at;

        b->at = where; /* what is too much is refused at the count */
        rx_repeat(b, atom, least, most);
        b->at = end;
    }
}

/* The end of an alternative: its first instruction a choice between it and
   the next one, and a jump after it to the group's end, found later. */
static void rx_alternative(rx_build* b, rx_group* g) {
    const size_t len = b->used - g->alt;

    if (rx_room(b, 2u) == CF_FALSE) {
        return;
    }
    if (len != 0u) {
        (void)memmove(&b->code[g->alt + 1u], &b->code[g->alt], len * sizeof *b->code);
    }
    b->code[g->alt].op = RX_SPLIT;
    b->code[g->alt].x  = 1;
    b->code[g->alt].y  = (long)(len + 2u);
    ++b->used;
    rx_emit(b, RX_JUMP, 0, (long)g->jumps);
    g->jumps = b->used;
    g->alt   = b->used;
}

/* The group's jumps, now that its end is known. */
static void rx_close(rx_build* b, const rx_group* g) {
    size_t j = g->jumps;

    while ((j != 0u) && (b->code != NULL)) {
        rx_inst* jump = &b->code[j - 1u];

        jump->x = (long)(b->used - (j - 1u));
        j       = (size_t)jump->y;
    }
}

/* A '(' that opens a group: its place is after it, or after "(?:". */
static void rx_open(rx_build* b) {
    const size_t where = b->at;

    ++b->at;
    if (rx_is(b, b->at, '?') != CF_FALSE) {
        if (rx_is(b, b->at + 1u, ':') != CF_FALSE) {
            b->at += 2u;
        } else {
            rx_refuse(b, where,
                      ((rx_is(b, b->at + 1u, '<') != CF_FALSE) &&
                       (rx_is(b, b->at + 2u, '=') == CF_FALSE) &&
                       (rx_is(b, b->at + 2u, '!') == CF_FALSE))
                          ? "a group with a name is not supported"
                          : "a look-around is not supported");
        }
    }
}

static void rx_parse(rx_build* b) {
    rx_group group[RX_GROUPS_MAX];
    size_t   opened[RX_GROUPS_MAX];
    size_t   depth = 0u;
    size_t   atom  = RX_NONE; /* what a quantifier repeats */
    rx_item  it;

    (void)memset(&group[0], 0, sizeof group[0]);
    while ((b->ok != CF_FALSE) && (b->at < b->n)) {
        const size_t where = b->at;
        const size_t from  = b->used;

        switch (b->p[b->at]) {
        case '*':
        case '+':
        case '?':
        case '{':
            rx_quantifier(b, atom);
            atom = RX_NONE;
            break;
        case '|':
            ++b->at;
            rx_alternative(b, &group[depth]);
            atom = RX_NONE;
            break;
        case '(':
            rx_open(b);
            atom = RX_NONE;
            if ((depth + 1u) >= RX_GROUPS_MAX) {
                rx_refuse(b, where, "groups nested too deep");
            } else {
                ++depth;
                opened[depth]      = where;
                group[depth].start = from;
                group[depth].alt   = from;
                group[depth].jumps = 0u;
            }
            break;
        case ')':
            ++b->at;
            if (depth == 0u) {
                rx_refuse(b, where, "a ')' that closes nothing");
            } else {
                rx_close(b, &group[depth]);
                atom = group[depth].start;
                --depth;
            }
            break;
        case '^':
        case '$':
            rx_emit(b, (b->p[b->at] == '^') ? RX_BEGIN : RX_END, 0, 0);
            ++b->at;
            atom = RX_NONE;
            break;
        case '.':
            ++b->at;
            rx_set_emit(b, rx_line, (sizeof rx_line) / (sizeof rx_line[0]), CF_TRUE);
            atom = from;
            break;
        case '[':
            ++b->at;
            rx_class(b);
            atom = from;
            break;
        case ']':
        case '}':
            rx_refuse(b, where, "a bracket that closes nothing (write a '\\' first)");
            break;
        default:
            rx_read(b, &it);
            if (it.set != NULL) {
                rx_set_emit(b, it.set, it.count, it.negated);
            } else {
                rx_emit(b, RX_CHAR, (long)it.cp, 0);
            }
            atom = from;
            break;
        }
    }
    if ((b->ok != CF_FALSE) && (depth != 0u)) {
        rx_refuse(b, opened[depth], "a '(' that is not closed");
    }
    if (b->ok != CF_FALSE) {
        rx_close(b, &group[0]);
        rx_emit(b, RX_MATCH, 0, 0);
    }
}

const cf_regex* cf_regex_compile(cf_arena* ar, const char* pattern, cf_error* err) {
    rx_build  b;
    cf_regex* r;

    (void)memset(&b, 0, sizeof b);
    b.ar = ar;
    b.p  = pattern;
    b.n  = strlen(pattern);
    b.ok = CF_TRUE;
    rx_parse(&b);
    r = (b.ok != CF_FALSE) ? (cf_regex*)cf_arena_alloc(ar, sizeof *r) : NULL;
    if (r == NULL) {
        if (b.why == NULL) {
            (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL,
                               "no room for the pattern '%s'", pattern);
        } else {
            size_t column = 1u;
            size_t i;

            for (i = 0u; i < b.where; ++i) {
                column += ((((unsigned char)pattern[i]) & 0xc0u) != 0x80u) ? 1u : 0u;
            }
            (void)cf_error_set(err, CF_E_DEFINITION, NULL, NULL,
                               "pattern '%s': %s at column %zu", pattern, b.why,
                               column);
        }
        return NULL;
    }
    r->code  = b.code;
    r->count = b.used;
    r->sets  = (b.sets != NULL) ? b.sets : rx_digit; /* "[]" has a place in it */
    return r;
}

/* ------------------------------------------------------------------ *
 * Matching
 * ------------------------------------------------------------------ */

/* One walk over a text. */
typedef struct rx_run {
    const cf_regex* r;
    size_t          at;
    size_t          n;
    size_t*         mark;  /* the character each instruction was last at, + 1 */
    size_t*         stack; /* what is still to be followed */
    unsigned long   left;
    cf_bool         counted;
    cf_bool         over;
    cf_bool         matched;
} rx_run;

/* `steps` of the budget; what is over it ends the walk. */
static void rx_step(rx_run* w, size_t steps) {
    if (w->counted != CF_FALSE) {
        if (steps > w->left) {
            w->over = CF_TRUE;
        } else {
            w->left -= (unsigned long)steps;
        }
    }
}

/* Every instruction that takes a character and is reached from `pc` without
   one, into `list` once each. */
static size_t rx_follow(rx_run* w, size_t pc, size_t* list, size_t count) {
    size_t depth = 0u;
    size_t go[2];
    size_t ngo = 1u;

    go[0] = pc;
    for (;;) {
        const rx_inst* c;

        while (ngo != 0u) {
            --ngo;
            if (w->mark[go[ngo]] != (w->at + 1u)) {
                w->mark[go[ngo]] = w->at + 1u;
                w->stack[depth]  = go[ngo];
                ++depth;
            }
        }
        if (depth == 0u) {
            break;
        }
        --depth;
        pc = w->stack[depth];
        c  = &w->r->code[pc];
        rx_step(w, 1u);
        /* A place is relative and may be before this one: unsigned addition
           goes there too. */
        go[0] = pc + 1u;
        ngo   = 1u;
        switch (c->op) {
        case RX_SPLIT:
            go[0] = pc + (size_t)c->y;
            go[1] = pc + (size_t)c->x;
            ngo   = 2u;
            break;
        case RX_JUMP:
            go[0] = pc + (size_t)c->x;
            break;
        case RX_BEGIN:
            ngo = (w->at == 0u) ? 1u : 0u;
            break;
        case RX_END:
            ngo = (w->at == w->n) ? 1u : 0u;
            break;
        case RX_MATCH:
            w->matched = CF_TRUE;
            ngo        = 0u;
            break;
        case RX_CHAR:
        case RX_SET:
        case RX_NOT:
        default:
            list[count] = pc;
            ++count;
            ngo = 0u;
            break;
        }
    }
    return count;
}

static cf_bool rx_takes(rx_run* w, const rx_inst* c, cf_u32 cp) {
    cf_bool in = CF_FALSE;

    if (c->op == RX_CHAR) {
        in = ((cf_u32)c->x == cp) ? CF_TRUE : CF_FALSE;
    } else {
        const rx_range* set   = &w->r->sets[(size_t)c->x];
        const size_t    count = (size_t)c->y;
        size_t          i     = 0u;

        while ((i < count) && ((cp < set[i].lo) || (cp > set[i].hi))) {
            ++i;
        }
        rx_step(w, i);
        in = ((i < count) == (c->op == RX_SET)) ? CF_TRUE : CF_FALSE;
    }
    return in;
}

int cf_regex_match(const cf_regex* r, const char* text, size_t n, unsigned long steps,
                   cf_arena* ar) {
    /* `count` instructions at most in each of the four. */
    size_t* room = (size_t*)cf_arena_calloc(ar, r->count * 4u * sizeof *room);
    size_t* now;
    size_t* next;
    size_t  count = 0u;
    rx_run  w;

    if (room == NULL) {
        return CF_REGEX_MEMORY;
    }
    now       = room;
    next      = &room[r->count];
    w.r       = r;
    w.at      = 0u;
    w.n       = n;
    w.mark    = &room[r->count * 2u];
    w.stack   = &room[r->count * 3u];
    w.left    = steps;
    w.counted = (steps != 0u) ? CF_TRUE : CF_FALSE;
    w.over    = CF_FALSE;
    w.matched = CF_FALSE;
    for (;;) {
        size_t  made = 0u;
        size_t* swap = now;
        size_t  i;
        cf_u32  cp;

        /* A match may start at any character, but not after the first when
           the pattern starts with '^'. */
        if ((w.at == 0u) || (r->code[0].op != RX_BEGIN)) {
            count = rx_follow(&w, 0u, now, count);
        }
        if ((w.matched != CF_FALSE) || (w.over != CF_FALSE) || (w.at == n) ||
            ((count == 0u) && (r->code[0].op == RX_BEGIN))) {
            break;
        }
        cp = rx_next(text, n, &w.at);
        for (i = 0u; (i < count) && (w.over == CF_FALSE); ++i) {
            rx_step(&w, 1u);
            if (rx_takes(&w, &r->code[now[i]], cp) != CF_FALSE) {
                made = rx_follow(&w, now[i] + 1u, next, made);
            }
        }
        now   = next;
        next  = swap;
        count = made;
    }
    return (w.over != CF_FALSE)      ? CF_REGEX_STEPS
           : (w.matched != CF_FALSE) ? CF_REGEX_MATCH
                                     : CF_REGEX_NONE;
}

#else /* !CF_WITH_PATTERN */

const cf_regex* cf_regex_compile(cf_arena* ar, const char* pattern, cf_error* err) {
    (void)ar;
    (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                       "pattern '%s': this build was compiled without CF_WITH_PATTERN",
                       pattern);
    return NULL;
}

int cf_regex_match(const cf_regex* r, const char* text, size_t n, unsigned long steps,
                   cf_arena* ar) {
    (void)r;
    (void)text;
    (void)n;
    (void)steps;
    (void)ar;
    return CF_REGEX_NONE;
}

#endif /* CF_WITH_PATTERN */
