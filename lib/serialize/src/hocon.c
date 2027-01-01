/*
 * hocon.c - HOCON (github.com/lightbend/config, HOCON.md), the language of the JVM's
 * application.conf, one document of it alone (D-145). C89.
 *
 * JSON with less to write: the outer braces, the commas at a line's end and most quotes
 * may go; a key may be a path, `a.b = 1`; what stands beside each other on a line is
 * joined, words to one text, arrays to one array, objects to one object; and an object
 * whose key is there already is merged into it.
 *
 * What takes its value from somewhere else is refused by name at its place: `${path}`,
 * `include` and `+=`. To find a value elsewhere is the work of the configuration's own
 * references and sources, and a second way inside of a reader would contradict it.
 *
 * The document is read into a tree (treescan.c), because of the merging. Nothing
 * recurses: the container that is open is a node, and what was open before it is found
 * from its parent.
 */

#include "braces_internal.h"
#include "codecs_internal.h"
#include "treescan_internal.h"
#include "window_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_HOCON

/* Flags of a node. OPEN: its closing brace is still to come. */
#define HO_OPEN 1u
#define HO_VALUE 2u /* a value was read, and what may follow it did not */
#define HO_BRACE 4u /* the table at the top was opened with a brace */
#define HO_ALONE 8u /* an object right after its key, to which nothing is joined */

/* What a word at the cursor is, when it stands alone. */
typedef enum ho_word {
    HO_TEXT = 0,
    HO_QUOTED,
    HO_NUMBER,
    HO_TRUE,
    HO_FALSE,
    HO_NULL
} ho_word;

typedef struct ho_scan {
    cfi_cur    c;
    cfi_tree   t;
    cf_u32     open; /* the container that is read */
    cfi_gather text;
    /* The words joined so far: a slice of the document for as long as they lie there as
       they are, and otherwise the first `have` bytes of `text`. */
    const char* slice;
    size_t      have;
    unsigned    words;
    cf_bool     gathered;
} ho_scan;

/* Letters after a backslash in a quoted string: JSON's. */
static const cf_text_esc_simple ho_simple[] = {{'"', 34}, {'\\', 92}, {'/', 47},
                                               {'b', 8},  {'f', 12},  {'n', 10},
                                               {'r', 13}, {'t', 9},   {0, 0}};
static const cf_text_esc_family ho_family   = {
    ho_simple, "", "u", "", CF_ESC_PAIRS, CF_ESC_AT_LETTER, CF_NL_NONE};

static const char ho_substitution[] =
    "a substitution, which takes its value from elsewhere; the configuration has its "
    "own references";
static const char ho_mixed[] =
    "values of different kinds beside each other, which cannot be joined";

/* The length of the whitespace at `p`, a line feed left out, for it means something:
   ASCII's and its separators, Unicode's spaces and the byte order mark. */
static size_t ho_space_at(const char* p, const char* end) {
    const unsigned char b  = (unsigned char)*p;
    cf_u32              cp = 0u;
    size_t              n;

    if (b < 0x80u) {
        return ((b == 0x20u) || (b == 0x09u) || ((b >= 0x0Bu) && (b <= 0x0Du)) ||
                ((b >= 0x1Cu) && (b <= 0x1Fu)))
                   ? 1u
                   : 0u;
    }
    if ((b != 0xC2u) && (b != 0xE1u) && (b != 0xE2u) && (b != 0xE3u) && (b != 0xEFu)) {
        return 0u;
    }
    n = cf_text_utf8_decode(p, end, &cp);
    return ((cp == 0xA0u) || (cp == 0x1680u) || ((cp >= 0x2000u) && (cp <= 0x200Au)) ||
            (cp == 0x2028u) || (cp == 0x2029u) || (cp == 0x202Fu) || (cp == 0x205Fu) ||
            (cp == 0x3000u) || (cp == 0xFEFFu))
               ? n
               : 0u;
}

/* Past whitespace that is no line's end; how much there was. */
static size_t ho_spaces(ho_scan* s) {
    const char* from = s->c.p;

    while (s->c.p < s->c.end) {
        const size_t n = ho_space_at(s->c.p, s->c.end);

        if (n == 0u) {
            break;
        }
        cfi_cur_steps(&s->c, n);
    }
    return (size_t)(s->c.p - from);
}

/* Past whitespace, comments and line breaks; whether there was a break. */
static cf_bool ho_blanks(ho_scan* s) {
    cfi_cur* c     = &s->c;
    cf_bool  broke = CF_FALSE;

    for (;;) {
        (void)ho_spaces(s);
        if (cfi_cur_sees(c, "#") || cfi_cur_sees(c, "//")) {
            cfi_cur_line(c);
        } else if (cfi_cur_sees(c, "\n") != CF_FALSE) {
            broke = CF_TRUE;
            cfi_cur_step(c);
        } else {
            break;
        }
    }
    return broke;
}

/* Whether `b` ends a word that has no quotes: what the language keeps for itself. */
static cf_bool ho_is_reserved(char b) {
    return ((b != '\0') && (strchr("$\"{}[]:=,+#`^?!@*&\\\n", (int)b) != NULL))
               ? CF_TRUE
               : CF_FALSE;
}

/* Whether the byte at `p`, which is before the end, may stand in a word without quotes.
 */
static cf_bool ho_is_bare(const char* p, const char* end) {
    return (!ho_is_reserved(*p) && (ho_space_at(p, end) == 0u) &&
            !((*p == '/') && (&p[1] < end) && (p[1] == '/')))
               ? CF_TRUE
               : CF_FALSE;
}

/* The length of the word without quotes at `p`. */
static size_t ho_run(const char* p, const char* end) {
    size_t n = 0u;

    while ((&p[n] < end) && ho_is_bare(&p[n], end)) {
        ++n;
    }
    return n;
}

/* Whether a word of a value is at the cursor. */
static cf_bool ho_is_word(const ho_scan* s) {
    return ((s->c.p < s->c.end) && ((*s->c.p == '"') || ho_is_bare(s->c.p, s->c.end)))
               ? CF_TRUE
               : CF_FALSE;
}

/* `n` bytes of the document after the words before them. */
static cf_bool ho_join(ho_scan* s, const char* p, size_t n) {
    if (s->slice == NULL) {
        s->slice = p;
        s->have  = n;
        return CF_TRUE;
    }
    if ((s->gathered == CF_FALSE) && (p == &s->slice[s->have])) {
        s->have += n;
        return CF_TRUE;
    }
    if (s->gathered == CF_FALSE) {
        const size_t first = s->have;

        s->gathered = CF_TRUE;
        s->have     = 0u;
        if (!cfi_cur_put(&s->c, &s->text, &s->have, s->slice, first)) {
            return CF_FALSE;
        }
    }
    return cfi_cur_put(&s->c, &s->text, &s->have, p, n);
}

static void ho_join_start(ho_scan* s) {
    s->slice    = NULL;
    s->have     = 0u;
    s->words    = 0u;
    s->gathered = CF_FALSE;
}

/* The words that were joined, as bytes that stay. */
static cf_bool ho_joined(ho_scan* s, const char** p, size_t* n) {
    *n = s->have;
    if (s->gathered != CF_FALSE) {
        return cfi_tree_keep(&s->c, s->text.p, s->have, p);
    }
    *p = (s->slice != NULL) ? s->slice : "";
    return CF_TRUE;
}

/* The string in three quotes at the cursor: as it is, to the last three of the quotes
   that end it. */
static cf_bool ho_triple(ho_scan* s, const cfi_spot* w) {
    cfi_cur*    c = &s->c;
    const char* from;

    cfi_cur_steps(c, 3u);
    from = c->p;
    while ((c->p < c->end) && !cfi_cur_sees(c, "\"\"\"")) {
        cfi_cur_step(c);
    }
    if (c->p >= c->end) {
        return cfi_cur_fail_at(c, w, CF_REASON_TRUNCATED, "a string that does not end");
    }
    cfi_cur_steps(c, 3u);
    while (cfi_cur_sees(c, "\"") != CF_FALSE) {
        cfi_cur_step(c);
    }
    return ho_join(s, from, (size_t)(c->p - from) - 3u);
}

/* The quoted string at the cursor. */
static cf_bool ho_string(ho_scan* s) {
    cfi_cur* c = &s->c;
    cfi_spot w;

    cfi_cur_here(c, &w);
    if (cfi_cur_sees(c, "\"\"\"") != CF_FALSE) {
        return ho_triple(s, &w);
    }
    cfi_cur_step(c);
    for (;;) {
        const size_t n = cfi_cur_plain(c);

        if (!ho_join(s, c->p, n)) {
            return CF_FALSE;
        }
        cfi_cur_past(c, n);
        if (c->p >= c->end) {
            return cfi_cur_fail_at(c, &w, CF_REASON_TRUNCATED,
                                   "a string that does not end");
        }
        if (*c->p == '"') {
            cfi_cur_step(c);
            return CF_TRUE;
        }
        if (*c->p != '\\') {
            return cfi_cur_fail(c, CF_REASON_SYNTAX,
                                "a control character in a string, which has to be "
                                "written as an escape");
        }
        /* The bytes of an escape are not the document's. */
        if (s->gathered == CF_FALSE) {
            const size_t first = s->have;

            s->gathered = CF_TRUE;
            s->have     = 0u;
            if (!cfi_cur_put(c, &s->text, &s->have, s->slice, first)) {
                return CF_FALSE;
            }
        }
        cfi_cur_step(c);
        if (!cfi_cur_escape(c, &ho_family, &s->text, &s->have)) {
            return CF_FALSE;
        }
    }
}

/* Digits at p[*n], stepped past; whether there was one. */
static cf_bool ho_digits(const char* p, size_t len, size_t* n) {
    const size_t from = *n;

    while ((*n < len) && (p[*n] >= '0') && (p[*n] <= '9')) {
        ++*n;
    }
    return (*n != from) ? CF_TRUE : CF_FALSE;
}

/* Whether the bytes are a number: JSON's, and as the language's own reader has it with
   zeros before it, and with no digit after its point. */
static cf_bool ho_is_number(const char* p, size_t len, cf_bool* real) {
    size_t n = (p[0] == '-') ? 1u : 0u;

    *real = CF_FALSE;
    if (!ho_digits(p, len, &n)) {
        return CF_FALSE;
    }
    if ((n < len) && (p[n] == '.')) {
        *real = CF_TRUE;
        ++n;
        (void)ho_digits(p, len, &n);
    }
    if ((n < len) && ((p[n] == 'e') || (p[n] == 'E'))) {
        *real = CF_TRUE;
        ++n;
        if ((n < len) && ((p[n] == '+') || (p[n] == '-'))) {
            ++n;
        }
        if (!ho_digits(p, len, &n)) {
            return CF_FALSE;
        }
    }
    return (n == len) ? CF_TRUE : CF_FALSE;
}

/* The byte at the cursor belongs to no word and to nothing else that may stand there.
 */
static cf_bool ho_unexpected(ho_scan* s) {
    cfi_cur* c = &s->c;
    cfi_spot w;

    if (cfi_cur_sees(c, "${") != CF_FALSE) {
        return cfi_cur_fail(c, CF_REASON_UNSUPPORTED, ho_substitution);
    }
    if (cfi_cur_sees(c, "+=") != CF_FALSE) {
        return cfi_cur_fail(c, CF_REASON_UNSUPPORTED,
                            "an append, which needs the value that its key had");
    }
    if (c->p >= c->end) {
        return cfi_cur_fail(c, CF_REASON_TRUNCATED, "no value where one belongs");
    }
    if (*c->p == '\n') {
        return cfi_cur_fail(c, CF_REASON_SYNTAX, "a line that ends too early");
    }
    cfi_cur_here(c, &w);
    return cfi_cur_fail_text(c, &w, CF_REASON_SYNTAX,
                             "a character that means something else outside of quotes,",
                             c->p, 1u);
}

/* The word at the cursor without quotes, its length and what it is. A word that begins
   as a number goes on while a number's characters do, which may be a '+'; one that
   begins with true, false or null ends there. */
static cf_bool ho_bare(ho_scan* s, size_t* len, ho_word* kind) {
    static const char* const names[3] = {"true", "false", "null"};
    static const ho_word     kinds[3] = {HO_TRUE, HO_FALSE, HO_NULL};
    const char*              p        = s->c.p;
    const size_t             left     = (size_t)(s->c.end - p);
    size_t                   i;

    *kind = HO_TEXT;
    if ((*p == '-') || ((*p >= '0') && (*p <= '9'))) {
        cf_bool real = CF_FALSE;
        size_t  n    = 0u;

        while ((n < left) && (p[n] != '\0') &&
               (strchr("0123456789eE+-.", (int)p[n]) != NULL)) {
            ++n;
        }
        if (ho_is_number(p, n, &real) != CF_FALSE) {
            *kind = HO_NUMBER;
        } else {
            const char* plus = (const char*)memchr(p, '+', n);

            if (plus != NULL) {
                cfi_cur_steps(&s->c, (size_t)(plus - p));
                return ho_unexpected(s);
            }
        }
        *len = n;
        return CF_TRUE;
    }
    for (i = 0u; i < 3u; ++i) {
        if (cfi_cur_sees(&s->c, names[i]) != CF_FALSE) {
            *kind = kinds[i];
            *len  = strlen(names[i]);
            return CF_TRUE;
        }
    }
    *len = ho_run(p, s->c.end);
    return (*len != 0u) ? CF_TRUE : ho_unexpected(s);
}

/* The value of words at the cursor, to the end of the last on the line: one alone is
   what it is, and more are one text, with what is between them. */
static cf_bool ho_scalar(ho_scan* s, cf_value* v, cf_bool* number) {
    cfi_cur*    c    = &s->c;
    ho_word     kind = HO_TEXT;
    const char* p;
    size_t      n;
    cfi_spot    w;

    cfi_cur_here(c, &w);
    ho_join_start(s);
    for (;;) {
        ho_word     one = HO_QUOTED;
        const char* gap;
        size_t      blanks;

        if (*c->p == '"') {
            if (!ho_string(s)) {
                return CF_FALSE;
            }
        } else {
            size_t len = 0u;

            if (!ho_bare(s, &len, &one) || !ho_join(s, c->p, len)) {
                return CF_FALSE;
            }
            cfi_cur_steps(c, len);
        }
        ++s->words;
        kind   = (s->words == 1u) ? one : HO_TEXT;
        gap    = c->p;
        blanks = ho_spaces(s);
        if (!ho_is_word(s)) {
            break;
        }
        if ((blanks != 0u) && !ho_join(s, gap, blanks)) {
            return CF_FALSE;
        }
    }
    if ((c->p < c->end) && ((*c->p == '{') || (*c->p == '['))) {
        return cfi_cur_fail(c, CF_REASON_STRUCTURE, ho_mixed);
    }
    if (!ho_joined(s, &p, &n)) {
        return CF_FALSE;
    }
    if (kind == HO_NUMBER) {
        cf_bool real = CF_FALSE;

        (void)ho_is_number(p, n, &real);
        *number = CF_TRUE;
        return cfi_cur_number(c, &w, p, n, real, v);
    }
    if (kind == HO_NULL) {
        cf_value_null(v);
    } else if ((kind == HO_TRUE) || (kind == HO_FALSE)) {
        cf_value_bool(v, (kind == HO_TRUE) ? CF_TRUE : CF_FALSE);
    } else {
        cf_value_text(v, p, n);
    }
    return CF_TRUE;
}

/* The value at the cursor as the member `name` of `in`, or the next of an array: words
   are read, a container opened. An object is merged into the one that is there. */
static cf_bool ho_value(ho_scan* s, cf_u32 in, const char* name, size_t nlen) {
    cfi_cur* c    = &s->c;
    cfi_kind kind = CFI_SCALAR;
    cf_u32   id   = 0u;
    cf_bool  num  = CF_FALSE;
    cf_value v;
    cfi_spot w;

    cfi_cur_here(c, &w);
    cf_value_null(&v);
    if ((c->p >= c->end) || (*c->p == '}') || (*c->p == ']') || (*c->p == ',')) {
        return cfi_cur_fail_at(
            c, &w, (c->p >= c->end) ? CF_REASON_TRUNCATED : CF_REASON_SYNTAX,
            "no value where one belongs");
    }
    if ((*c->p == '{') || (*c->p == '[')) {
        kind = (*c->p == '[') ? CFI_ARRAY : CFI_TABLE;
        cfi_cur_step(c);
    } else if (!ho_scalar(s, &v, &num)) {
        return CF_FALSE;
    } else {
        /* read */
    }
    if (name != NULL) {
        id = cfi_tree_find(&s->t, in, name, nlen);
        if ((id != 0u) &&
            ((kind != CFI_TABLE) || (s->t.is[id].kind != (unsigned char)CFI_TABLE))) {
            cfi_tree_replace(&s->t, id, kind);
            id = 0u;
        }
    }
    if ((id == 0u) && !cfi_tree_add(&s->t, in, kind, name, nlen, &w, &id)) {
        return CF_FALSE;
    }
    if (kind != CFI_SCALAR) {
        s->t.is[id].flags = HO_OPEN;
        s->open           = id;
    } else {
        s->t.is[id].v          = v;
        s->t.is[id].number     = (num != CF_FALSE) ? 1u : 0u;
        s->t.is[s->open].flags = (unsigned char)(s->t.is[s->open].flags | HO_VALUE);
    }
    return CF_TRUE;
}

/* The container that is open closes, its brace read; when another of its kind stands
   beside it, that one goes on in it. */
static cf_bool ho_close(ho_scan* s) {
    cfi_cur*      c = &s->c;
    const cf_bool table =
        (s->t.is[s->open].kind == (unsigned char)CFI_TABLE) ? CF_TRUE : CF_FALSE;
    cf_u32 i = s->open;

    (void)ho_spaces(s);
    if (((s->t.is[i].flags & HO_ALONE) != 0u) &&
        (cfi_cur_sees(c, "{") || cfi_cur_sees(c, "[") || ho_is_word(s))) {
        return cfi_cur_fail(c, CF_REASON_STRUCTURE,
                            "something to join to an object that has no : or = before "
                            "it");
    }
    if (cfi_cur_sees(c, (table != CF_FALSE) ? "{" : "[") != CF_FALSE) {
        cfi_cur_step(c);
        s->t.is[i].flags = HO_OPEN;
        return CF_TRUE;
    }
    if (cfi_cur_sees(c, "{") || cfi_cur_sees(c, "[") || ho_is_word(s)) {
        return cfi_cur_fail(c, CF_REASON_STRUCTURE, ho_mixed);
    }
    s->t.is[i].flags = 0u;
    do {
        i = s->t.is[i].parent;
    } while ((i != 0u) && ((s->t.is[i].flags & HO_OPEN) == 0u));
    s->open          = i;
    s->t.is[i].flags = (unsigned char)(s->t.is[i].flags | HO_VALUE);
    return CF_TRUE;
}

/* The table `name` in `in`, which is what one element of a path stands for. */
static cf_bool ho_descend(ho_scan* s, cf_u32* in, const cfi_spot* w) {
    const char* name = NULL;
    size_t      nlen = 0u;
    cf_u32      id;

    if (!ho_joined(s, &name, &nlen)) {
        return CF_FALSE;
    }
    id = cfi_tree_find(&s->t, *in, name, nlen);
    if ((id != 0u) && (s->t.is[id].kind != (unsigned char)CFI_TABLE)) {
        cfi_tree_replace(&s->t, id, CFI_TABLE);
        id = 0u;
    }
    if ((id == 0u) && !cfi_tree_add(&s->t, *in, CFI_TABLE, name, nlen, w, &id)) {
        return CF_FALSE;
    }
    *in = id;
    ho_join_start(s);
    return CF_TRUE;
}

/* An element of a path without a byte in it, and without the quotes that would say so.
 */
static cf_bool ho_no_element(ho_scan* s, const cfi_spot* w) {
    return cfi_cur_fail_at(&s->c, w, CF_REASON_SYNTAX,
                           "a path with nothing between its points");
}

/* The word at the cursor without quotes, in a key: a point in it parts the path. */
static cf_bool ho_key_bare(ho_scan* s, cf_u32* in, const cfi_spot* w) {
    size_t  len  = 0u;
    size_t  from = 0u;
    size_t  i;
    ho_word kind = HO_TEXT;

    if (!ho_bare(s, &len, &kind)) {
        return CF_FALSE;
    }
    for (i = 0u; i <= len; ++i) {
        if ((i != len) && (s->c.p[i] != '.')) {
            continue;
        }
        if ((i != from) && !ho_join(s, &s->c.p[from], i - from)) {
            return CF_FALSE;
        }
        if (i != len) {
            if (s->slice == NULL) {
                return ho_no_element(s, w);
            }
            if (!ho_descend(s, in, w)) {
                return CF_FALSE;
            }
        }
        from = i + 1u;
    }
    cfi_cur_steps(&s->c, len);
    return CF_TRUE;
}

/* The key at the cursor, a path of one or more: the tables before its last element are
   made, *in is the last of them, and the last element is what was joined. */
static cf_bool ho_key(ho_scan* s, cf_u32* in, const cfi_spot* w) {
    cfi_cur* c = &s->c;

    ho_join_start(s);
    if ((ho_run(c->p, c->end) == 7u) && (memcmp(c->p, "include", 7u) == 0)) {
        return cfi_cur_fail(c, CF_REASON_UNSUPPORTED,
                            "an include, which a document that is read alone cannot "
                            "follow");
    }
    for (;;) {
        const char* gap;
        size_t      blanks;

        if (*c->p == '"') {
            if (!ho_string(s)) {
                return CF_FALSE;
            }
        } else if (!ho_key_bare(s, in, w)) {
            return CF_FALSE;
        } else {
            /* joined */
        }
        gap    = c->p;
        blanks = ho_spaces(s);
        if (!ho_is_word(s)) {
            break;
        }
        if ((blanks != 0u) && !ho_join(s, gap, blanks)) {
            return CF_FALSE;
        }
    }
    return (s->slice != NULL) ? CF_TRUE : ho_no_element(s, w);
}

/* The next member of an object at the cursor. */
static cf_bool ho_member(ho_scan* s) {
    cfi_cur*    c    = &s->c;
    cf_u32      in   = s->open;
    const char* name = NULL;
    size_t      nlen = 0u;
    cfi_spot    w;

    cfi_cur_here(c, &w);
    if (!ho_key(s, &in, &w) || !ho_joined(s, &name, &nlen)) {
        return CF_FALSE;
    }
    (void)ho_blanks(s);
    if (cfi_cur_sees(c, "+=") != CF_FALSE) {
        return ho_unexpected(s);
    }
    if (cfi_cur_sees(c, ":") || cfi_cur_sees(c, "=")) {
        cfi_cur_step(c);
        (void)ho_blanks(s);
    } else if (cfi_cur_sees(c, "{") != CF_FALSE) {
        if (!ho_value(s, in, name, nlen)) {
            return CF_FALSE;
        }
        s->t.is[s->open].flags = (unsigned char)(s->t.is[s->open].flags | HO_ALONE);
        return CF_TRUE;
    } else {
        return cfi_cur_fail_at(
            c, &w, (c->p >= c->end) ? CF_REASON_TRUNCATED : CF_REASON_SYNTAX,
            "a key without : or = and its value, or {, after it");
    }
    return ho_value(s, in, name, nlen);
}

/* The next of the container that is open: what parts two values, a value, or its end.
 */
static cf_bool ho_next(ho_scan* s, cf_bool* done) {
    cfi_cur*      c    = &s->c;
    cfi_node*     x    = &s->t.is[s->open];
    const cf_bool list = (x->kind == (unsigned char)CFI_ARRAY) ? CF_TRUE : CF_FALSE;
    const cf_bool bare =
        ((s->open == 0u) && ((x->flags & HO_BRACE) == 0u)) ? CF_TRUE : CF_FALSE;
    const cf_bool broke = ho_blanks(s);

    if (c->p >= c->end) {
        *done = CF_TRUE;
        return (bare != CF_FALSE)
                   ? CF_TRUE
                   : cfi_cur_fail_at(c, &x->at, CF_REASON_TRUNCATED,
                                     (list != CF_FALSE)
                                         ? "an array that does not end"
                                         : "an object that does not end");
    }
    if ((*c->p == ((list != CF_FALSE) ? ']' : '}')) && (bare == CF_FALSE)) {
        cfi_cur_step(c);
        if (s->open != 0u) {
            return ho_close(s);
        }
        *done = CF_TRUE;
        (void)ho_blanks(s);
        return (c->p >= c->end) ? CF_TRUE
                                : cfi_cur_fail(c, CF_REASON_SYNTAX,
                                               "something after the document's object");
    }
    if ((x->flags & HO_VALUE) != 0u) {
        x->flags = (unsigned char)(x->flags & (unsigned)~HO_VALUE);
        if (*c->p == ',') {
            cfi_cur_step(c);
            return CF_TRUE;
        }
        if (broke == CF_FALSE) {
            return ho_unexpected(s);
        }
    }
    return (list != CF_FALSE) ? ho_value(s, s->open, NULL, 0u) : ho_member(s);
}

static cf_bool ho_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    ho_scan  s;
    cfi_spot w;
    cf_bool  done = CF_FALSE;

    (void)memset(&s, 0, sizeof s);
    cfi_cur_open(&s.c, in, out, "<hocon>", err);
    (void)ho_blanks(&s);
    cfi_cur_here(&s.c, &w);
    if (cfi_cur_sees(&s.c, "[") != CF_FALSE) {
        return cfi_cur_fail(&s.c, CF_REASON_TOP_LEVEL,
                            "a document that is an array, and not an object");
    }
    if (!cfi_tree_open(&s.t, &s.c, &w)) {
        return CF_FALSE;
    }
    if (cfi_cur_sees(&s.c, "{") != CF_FALSE) {
        cfi_cur_step(&s.c);
        s.t.is[0].flags = HO_BRACE;
    }
    while (done == CF_FALSE) {
        if (!ho_next(&s, &done)) {
            return CF_FALSE;
        }
    }
    return cfi_tree_emit(&s.t);
}

#if CF_WITH_EMIT
const cf_codec cf_codec_hocon = {sizeof(cf_codec),
                                 "hocon",
                                 ".hocon",
                                 CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_TYPED |
                                     CF_CODEC_ARRAYS,
                                 ho_decode,
                                 cfi_hocon_encoder,
                                 sizeof(brace_enc),
                                 NULL,
                                 NULL,
                                 NULL,
                                 NULL};
#else
const cf_codec cf_codec_hocon = {sizeof(cf_codec),
                                 "hocon",
                                 ".hocon",
                                 CF_CODEC_READ | CF_CODEC_TYPED | CF_CODEC_ARRAYS,
                                 ho_decode,
                                 NULL,
                                 0,
                                 NULL,
                                 NULL,
                                 NULL,
                                 NULL};
#endif

#endif /* CF_WITH_HOCON */
