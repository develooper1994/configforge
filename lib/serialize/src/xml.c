/*
 * xml.c - XML, read; the writer is xml_emit.c. C89, and by no other library.
 *
 * XML has no canonical mapping onto keys, so this reader declares one
 * (D-23) and refuses what falls outside it by name:
 *
 *   <config port="8080">       the root's name is not part of any key;
 *     <server>                 its attributes and children are the top
 *       <host>a.example</host> level: port, server.host
 *     </server>
 *     <peer>x</peer>           repeated siblings are a list - peer.0,
 *     <peer>y</peer>           peer.1 - and must be next to each other
 *   </config>
 *
 *   attributes and children   one namespace: an attribute and a child
 *                             element of one name are an error
 *   text                      an element holding only text is a value,
 *                             its surrounding whitespace trimmed; beside
 *                             attributes it is the key "#text" of the
 *                             element's table, after them; beside child
 *                             elements it is mixed content, refused
 *   types                     none: every value is text, typed by its
 *                             definition, as an INI value is (D-24)
 *   names with a prefix       the key as written, "xsi:schemaLocation"; the
 *                             prefix is one an open element declares, and
 *                             "xmlns:xsi" is an attribute like another. Names
 *                             are compared, not namespaces (D-308)
 *   DOCTYPE                   one that names the root, and may name a DTD,
 *                             is passed over and nothing is opened; one with
 *                             an internal subset is refused: entities and
 *                             external references are how XML configuration
 *                             gets attacked
 *
 * All else is XML 1.0, fifth edition: what is not well-formed is refused.
 *
 * "Repeated siblings are a list" needs to know at the first <peer>
 * whether a second follows. A value waits until what is after it is seen.
 * An element with attributes or children cannot wait, so a look ahead goes
 * over the tags up to its end and to the sibling after it, and notes the
 * same of every such element inside, a byte each, for when it is met: no
 * part of a document is gone over more than twice (D-306).
 */

#include "codecs_internal.h"
#include "doc_sink_internal.h"
#include "treescan_internal.h"
#include "window_internal.h"
#include "xml_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_encoding.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_XML

#define XML_INPUT_MAX 0x7FFFFFFFu
#define XML_NONE 0xFFFFFFFFu

/* Whether the open levels are in a frame of their own. A program that keeps its keys
   this short counts its stack, and one frame with all of it is past a kilobyte; the
   others have the levels in the reader itself, which is faster by a twentieth. */
#define XML_APART (CF_KEY_MAX < 128)

/* What there is room for in the reader itself; past it the sink's workspace is
   asked for more. */
#define XML_NAMES (XML_APART ? 16u : 32u)
#define XML_NOTES 64u
#define XML_TEXT (XML_APART ? 64u : 128u)

/* A level is asked through the index when it has more names than this. */
#define XML_FEW 8u

/* What is known of an open element. */
enum {
    XML_IS_KIDS   = 1,  /* it has a child element                     */
    XML_IS_ATTRS  = 2,  /* it has an attribute                        */
    XML_IS_TEXT   = 4,  /* it has text other than whitespace          */
    XML_IS_BEGUN  = 8,  /* the sink has its table                     */
    XML_IS_MEMBER = 16, /* it is one of a list                       */
    XML_IS_RUN    = 32, /* the sink has a list that its last child is of */
    XML_IS_SCOPE  = 64, /* it declares a prefix                       */
    XML_IS_SORTED =
        128 /* its names, which are many, are in order and not in the index */
};

/* A name at an open level, an attribute's or a child's, where the document has it. */
typedef struct xml_name {
    cf_u32 at;
    cf_u32 n; /* its length twice, and 1 for an attribute's */
} xml_name;

/* A slot of the index over the names of the levels that have many. A level has a
   number of its own, and a slot of one that is closed is free without being cleared:
   a probe passes only slots of its own level or one open above it, which close after
   it does, so it never finds a gap a closed level left. */
typedef struct xml_slot {
    cf_u32 entry;
    cf_u32 owner; /* the level's number; 0 is free */
    cf_u32 mark;  /* the level's depth, and above XML_DEPTH_BITS the name's hash */
} xml_slot;

#define XML_DEPTH_BITS 0xFFFFu

typedef struct xml_level {
    cf_u32   at; /* the element's name */
    cf_u32   n;
    cf_u32   first; /* its first entry among the names */
    cf_u32   prev;  /* the entry of its last child, or XML_NONE */
    cf_u32   owner; /* its number */
    unsigned is;
} xml_level;

/* A place or a count of the document, of which each level has four. */
#if XML_APART
typedef cf_u32 xml_far;
#else
typedef size_t xml_far;
#endif

/* An element on the way: its name, its last child's, and their notes. */
typedef struct xml_ahead {
    xml_far prev;      /* the last child's name in the document */
    xml_far nprev;     /* 0 without one */
    xml_far prev_note; /* the note of the run the last child is of */
    xml_far note;      /* its own, XML_NO_NOTE without one */
    cf_bool member;    /* one of a run whose first has the note */
} xml_ahead;

typedef struct xml_scan {
    cfi_cur c;
    cf_u32  depth; /* elements open; 0 outside the root */
    cf_u32  opened;

    xml_name* names;
    size_t    nnames;
    size_t    capnames; /* in bytes */
    xml_slot* index;
    size_t    capindex; /* a power of two, or 0 */
    size_t    seed;

    /* The look ahead's notes: whether an element with a table of its own is the first
       of a list, in the order that they begin. */
    char*  notes;
    size_t capnotes;
    size_t nnotes;
    size_t note;

    /* The text of the element that is open last: a piece of the document while it is
       one, and gathered when it is more. */
    const char* text;
    size_t      ntext;
    cf_bool     gathered;
    cfi_gather  room;
    cfi_spot    at; /* where that element begins */

    cf_bool prefixed; /* the start tag being read has a name with a colon */

    /* The prefix found declared last, and the level that declares it, by its owner. */
    cf_u32 pre_at;
    cf_u32 pre_n;
    cf_u32 pre_depth; /* 0 for none */
    cf_u32 pre_owner;

    /* The name a DOCTYPE gave the root element; dtd_n is 0 without one. */
    cf_u32 dtd_at;
    cf_u32 dtd_n;

    /* A value that waits for what is after it. */
    cf_bool  waits;
    cf_u32   wait_at;
    cf_u32   wait_n;
    cfi_spot wait_spot;

    xml_level* level; /* most + 1 of them */
#if !XML_APART
    xml_level own[CF_MAX_DEPTH + 1];
#endif
    xml_ahead* up;   /* xml_look's room, or NULL for its own */
    cf_u32     most; /* the levels it allows, the document the first */
} xml_scan;

/* ================================================================== *
 * Characters and names
 * ================================================================== */

static cf_bool xml_space(char c) {
    return ((c == ' ') || (c == '\n') || (c == '\t') || (c == '\r')) ? CF_TRUE
                                                                     : CF_FALSE;
}

/* The first byte from p that a scan of text has to look at. */
static const char* xml_stop(const char* p, const char* end, char quote) {
    return &p[cfi_text_markup(p, (size_t)(end - p), quote)];
}

/* Whether the byte at p, one that xml_stop stopped at, is of no character XML has. */
static cf_bool xml_no_char(const char* p, const char* end) {
    if ((unsigned char)*p < 0x20u) {
        return (xml_space(*p) != CF_FALSE) ? CF_FALSE : CF_TRUE;
    }
    return ((*p == '\xEF') && ((size_t)(end - p) >= 3u) && (p[1] == '\xBF') &&
            ((p[2] == '\xBE') || (p[2] == '\xBF')))
               ? CF_TRUE
               : CF_FALSE;
}

static cf_bool xml_not_a_char(xml_scan* s, const char* p) {
    cfi_cur_steps(&s->c, (size_t)(p - s->c.p));
    return cfi_cur_fail(&s->c, CF_REASON_SYNTAX, "a character that XML does not have");
}

/* What XML 1.0 (2.3) has a name begin with, past ASCII; and what else may be in one. */
static cf_bool xml_name_wide(cf_u32 cp, cf_bool first) {
    static const cf_u32 from_to[][2] = {
        {0xC0u, 0xD6u},     {0xD8u, 0xF6u},     {0xF8u, 0x2FFu},
        {0x370u, 0x37Du},   {0x37Fu, 0x1FFFu},  {0x200Cu, 0x200Du},
        {0x2070u, 0x218Fu}, {0x2C00u, 0x2FEFu}, {0x3001u, 0xD7FFu},
        {0xF900u, 0xFDCFu}, {0xFDF0u, 0xFFFDu}, {0x10000u, 0xEFFFFu}};
    size_t i;

    for (i = 0u; i < (sizeof from_to / sizeof from_to[0]); ++i) {
        if ((cp >= from_to[i][0]) && (cp <= from_to[i][1])) {
            return CF_TRUE;
        }
    }
    return (!first && ((cp == 0xB7u) || ((cp >= 0x300u) && (cp <= 0x36Fu)) ||
                       (cp == 0x203Fu) || (cp == 0x2040u)))
               ? CF_TRUE
               : CF_FALSE;
}

/* What a byte is in a name. */
enum {
    XML_NAME       = 1, /* of a name, in ASCII */
    XML_NAME_LATER = 3, /* and not its first   */
    XML_NAME_COLON = 4,
    XML_NAME_WIDE  = 8 /* of a character past ASCII, which is decoded */
};

#define N XML_NAME
#define L XML_NAME_LATER
#define C XML_NAME_COLON
#define W XML_NAME_WIDE
/* clang-format off */
static const unsigned char xml_class[256] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, L, L, 0,
    L, L, L, L, L, L, L, L, L, L, C, 0, 0, 0, 0, 0,
    0, N, N, N, N, N, N, N, N, N, N, N, N, N, N, N,
    N, N, N, N, N, N, N, N, N, N, N, 0, 0, 0, 0, N,
    0, N, N, N, N, N, N, N, N, N, N, N, N, N, N, N,
    N, N, N, N, N, N, N, N, N, N, N, 0, 0, 0, 0, 0,
    W, W, W, W, W, W, W, W, W, W, W, W, W, W, W, W,
    W, W, W, W, W, W, W, W, W, W, W, W, W, W, W, W,
    W, W, W, W, W, W, W, W, W, W, W, W, W, W, W, W,
    W, W, W, W, W, W, W, W, W, W, W, W, W, W, W, W,
    W, W, W, W, W, W, W, W, W, W, W, W, W, W, W, W,
    W, W, W, W, W, W, W, W, W, W, W, W, W, W, W, W,
    W, W, W, W, W, W, W, W, W, W, W, W, W, W, W, W,
    W, W, W, W, W, W, W, W, W, W, W, W, W, W, W, W};
/* clang-format on */
#undef N
#undef L
#undef C
#undef W

/* xml_name_length for every name. */
static CF_NOINLINE size_t xml_name_any(const char* p, const char* end, cf_bool colon) {
    const char* const start = p;

    if ((p < end) && (xml_class[(unsigned char)*p] == XML_NAME_LATER)) {
        return 0u;
    }
    for (;;) {
        unsigned c = 0u;

        while (p < end) {
            c = xml_class[(unsigned char)*p];
            if ((c & (unsigned)XML_NAME) == 0u) {
                break;
            }
            ++p;
        }
        if (p >= end) {
            break;
        }
        if (colon && (c == (unsigned)XML_NAME_COLON)) {
            ++p;
        } else if (c == (unsigned)XML_NAME_WIDE) {
            cf_u32       cp = 0u;
            const size_t n  = cf_text_utf8_decode(p, end, &cp);

            if ((n == 0u) || !xml_name_wide(cp, (p == start) ? CF_TRUE : CF_FALSE)) {
                break;
            }
            p = &p[n];
        } else {
            break;
        }
    }
    return (size_t)(p - start);
}

/* The length of the name at p, with a colon in it only where `colon` is set; 0 where
   none begins. Most are of ASCII and have no colon. */
CF_INLINE size_t xml_name_length(const char* p, const char* end, cf_bool colon) {
    const char* q = p;

    if ((p < end) && (xml_class[(unsigned char)*p] != XML_NAME_LATER)) {
        while ((q < end) &&
               ((xml_class[(unsigned char)*q] & (unsigned)XML_NAME) != 0u)) {
            ++q;
        }
        if ((q != p) && (q < end) && ((unsigned char)*q < 0x80u) && (*q != ':')) {
            return (size_t)(q - p);
        }
    }
    return xml_name_any(p, end, colon);
}

/* Whether the n bytes at a, one or more, are those at b: a name of one needs no call.
 */
CF_INLINE cf_bool xml_alike(const char* a, const char* b, size_t n) {
    return ((*a == *b) && ((n == 1u) || (memcmp(a, b, n) == 0))) ? CF_TRUE : CF_FALSE;
}

/* cfi_cur_here, asked for at each tag. */
CF_INLINE void xml_here(const cfi_cur* c, cfi_spot* w) {
    w->at   = c->p;
    w->line = c->tr.line;
    w->col  = (unsigned int)(c->p - c->tr.line_start) + 1u;
}

/* What is said of a tag or a declaration that is not one: that it is cut when it has
   no end. */
static int xml_cut(const xml_scan* s) {
    const size_t left = (size_t)(s->c.end - s->c.p);

    return ((left == 0u) || (memchr(s->c.p, (int)'>', left) == NULL))
               ? CF_REASON_TRUNCATED
               : CF_REASON_SYNTAX;
}

/* Past `mark` and all before it, which is characters; `what` is said of one that is
   not there. */
static cf_bool xml_past(xml_scan* s, const char* mark, const char* what) {
    const size_t      n   = strlen(mark);
    const char* const end = s->c.end;
    const char*       p   = s->c.p;
    cfi_spot          w;

    cfi_cur_here(&s->c, &w);
    for (;;) {
        p = xml_stop(p, end, mark[0]);
        if (p >= end) {
            return cfi_cur_fail_at(&s->c, &w, CF_REASON_TRUNCATED, what);
        }
        if (*p == mark[0]) {
            if (((size_t)(end - p) >= n) && (memcmp(p, mark, n) == 0)) {
                cfi_cur_steps(&s->c, (size_t)(p - s->c.p) + n);
                return CF_TRUE;
            }
        } else if (xml_no_char(p, end)) {
            return xml_not_a_char(s, p);
        } else {
            /* a blank or a letter */
        }
        ++p;
    }
}

/* One blank is the rule in a tag, a long run of them between two tags. */
static void xml_spaces(xml_scan* s) {
    const char*       p   = s->c.p;
    const char* const end = s->c.end;

    while ((p < end) && xml_space(*p)) {
        if ((*p != '\r') && ((end - p) >= 2) && ((unsigned char)p[1] <= 0x20u)) {
            p = cfi_text_blank_run(&s->c.tr, p, end);
            continue;
        }
        ++p;
        if (p[-1] == '\n') {
            cf_text_track_line(&s->c.tr, p);
        }
    }
    s->c.p = p;
}

static cf_bool xml_comment(xml_scan* s) {
    s->c.p = &s->c.p[4];
    if (!xml_past(s, "--", "a comment that does not end")) {
        return CF_FALSE;
    }
    if ((s->c.p >= s->c.end) || (*s->c.p != '>')) {
        return cfi_cur_fail(
            &s->c, (s->c.p >= s->c.end) ? CF_REASON_TRUNCATED : CF_REASON_SYNTAX,
            "a comment with -- in it");
    }
    ++s->c.p;
    return CF_TRUE;
}

/* The processing instruction at the cursor, read past. */
static cf_bool xml_instruction(xml_scan* s) {
    const char* const p = &s->c.p[2];
    const size_t      n = xml_name_length(p, s->c.end, CF_TRUE);

    if (n == 0u) {
        return cfi_cur_fail(&s->c,
                            (p >= s->c.end) ? CF_REASON_TRUNCATED : CF_REASON_SYNTAX,
                            "a processing instruction without a name");
    }
    if ((n == 3u) && ((p[0] == 'x') || (p[0] == 'X')) &&
        ((p[1] == 'm') || (p[1] == 'M')) && ((p[2] == 'l') || (p[2] == 'L'))) {
        return cfi_cur_fail(
            &s->c, (&p[n] >= s->c.end) ? CF_REASON_TRUNCATED : CF_REASON_SYNTAX,
            "an XML declaration that is not at the start");
    }
    if ((&p[n] < s->c.end) && (p[n] != '?') && !xml_space(p[n])) {
        return cfi_cur_fail(&s->c, CF_REASON_SYNTAX,
                            "a processing instruction whose name is none");
    }
    s->c.p = &p[n];
    if ((s->c.p < s->c.end) && (*s->c.p == '?') && !cfi_cur_sees(&s->c, "?>") &&
        (&s->c.p[1] < s->c.end)) {
        return cfi_cur_fail(&s->c, CF_REASON_SYNTAX,
                            "a processing instruction whose name is none");
    }
    return xml_past(s, "?>", "a processing instruction that does not end");
}

/* ================================================================== *
 * The names of a level
 * ================================================================== */

/* "<what> (<name>)" */
static cf_bool xml_fail_name(xml_scan* s, const cfi_spot* w, int reason,
                             const char* what, cf_u32 at, size_t n) {
    return cf_text_fail_at(s->c.err, CF_E_SOURCE, s->c.file, w->line, w->col,
                           (size_t)(w->at - s->c.base), reason, "%s (%S)", what,
                           &s->c.base[at], n);
}

static cf_bool xml_no_room(xml_scan* s) {
    return cfi_cur_fail(&s->c, CF_REASON_STORAGE, "no room to read the document");
}

static cf_bool xml_same(const xml_scan* s, const xml_name* e, const char* name,
                        size_t n) {
    return (((size_t)(e->n >> 1) == n) && (memcmp(&s->c.base[e->at], name, n) == 0))
               ? CF_TRUE
               : CF_FALSE;
}

/* The slot that has the name at the level, or the free one where it would go, and in
   `mark` what a slot of the name has. A name is compared only where the hash is its. */
static xml_slot* xml_slot_of(const xml_scan* s, const char* name, size_t n,
                             cf_u32 depth, cf_u32* mark) {
    const cf_u32 owner = s->level[depth].owner;
    const size_t hash  = cf_text_hash(s->seed, name, n);
    const cf_u32 want  = ((cf_u32)hash & ~(cf_u32)XML_DEPTH_BITS) | depth;
    size_t       i     = hash & (s->capindex - 1u);

    *mark = want;
    for (;;) {
        xml_slot*    x  = &s->index[i];
        const cf_u32 at = x->mark & (cf_u32)XML_DEPTH_BITS;

        /* `at` is no deeper than s->depth, which is no deeper than the levels. */
        CF_ANALYZER_COUNTED;
        if ((x->owner == 0u) || (at > s->depth) || (s->level[at].owner != x->owner)) {
            return x;
        }
        if ((x->owner == owner) && (x->mark == want) &&
            xml_same(s, &s->names[x->entry], name, n)) {
            return x;
        }
        i = (i + 1u) & (s->capindex - 1u);
    }
}

static void xml_slot_fill(xml_scan* s, xml_slot* x, cf_u32 entry, cf_u32 depth,
                          cf_u32 mark) {
    x->entry = entry;
    x->owner = s->level[depth].owner;
    x->mark  = mark;
}

static void xml_slot_put(xml_scan* s, cf_u32 entry, cf_u32 depth) {
    const xml_name* e    = &s->names[entry];
    cf_u32          mark = 0u;
    xml_slot* x = xml_slot_of(s, &s->c.base[e->at], (size_t)(e->n >> 1), depth, &mark);

    xml_slot_fill(s, x, entry, depth, mark);
}

/* Where the names of the level at `depth` end. */
static size_t xml_names_end(const xml_scan* s, cf_u32 depth) {
    return (depth < s->depth) ? (size_t)s->level[depth + 1u].first : s->nnames;
}

static cf_bool xml_many(const xml_scan* s, cf_u32 depth) {
    return ((xml_names_end(s, depth) - s->level[depth].first) > XML_FEW) ? CF_TRUE
                                                                         : CF_FALSE;
}

/* Whether the names of the level are asked by the index, where there is one. */
static cf_bool xml_indexed(const xml_scan* s, cf_u32 depth) {
    return (((s->level[depth].is & (unsigned)XML_IS_SORTED) == 0u) &&
            xml_many(s, depth))
               ? CF_TRUE
               : CF_FALSE;
}

/* The name beside that of the entry, in the order of their bytes: below 0, 0 or
   above 0. */
static int xml_order(const xml_scan* s, const char* name, size_t n, size_t entry) {
    const xml_name* const e    = &s->names[entry];
    const size_t          have = (size_t)(e->n >> 1);
    const int             c    = memcmp(name, &s->c.base[e->at], (n < have) ? n : have);

    if ((c != 0) || (n == have)) {
        return c;
    }
    return (n < have) ? -1 : 1;
}

/* Whether the names of the level that is open last are each above the one before. */
static cf_bool xml_ascending(const xml_scan* s) {
    size_t i = (size_t)s->level[s->depth].first + 1u;

    while (i < s->nnames) {
        const xml_name* const e = &s->names[i];

        if (xml_order(s, &s->c.base[e->at], (size_t)(e->n >> 1), i - 1u) <= 0) {
            return CF_FALSE;
        }
        ++i;
    }
    return CF_TRUE;
}

/* Room in the index for the names as they are: twice the room when it is half full,
   and the open levels that have many moved over. CF_FALSE leaves the names to be
   asked one after another, which answers the same. */
static cf_bool xml_index_room(xml_scan* s) {
    size_t    c = (s->capindex == 0u) ? 64u : s->capindex;
    xml_slot* slot;
    size_t    i;
    cf_u32    d;

    if ((s->nnames * 2u) <= s->capindex) {
        return CF_TRUE;
    }
    while (c < (s->nnames * 2u)) {
        c *= 2u;
    }
    if (!cfi_doc_sink_has_work(s->c.out) || (c > ((size_t)-1 / sizeof *slot))) {
        return CF_FALSE;
    }
    slot = (xml_slot*)s->c.out->reserve_work(s->c.out->ctx, c * sizeof *slot);
    if (slot == NULL) {
        return CF_FALSE;
    }
    (void)memset(slot, 0, c * sizeof *slot);
    s->index    = slot;
    s->capindex = c;
    for (d = 1u; d <= s->depth; ++d) {
        if (xml_indexed(s, d) != CF_FALSE) {
            for (i = s->level[d].first; i < xml_names_end(s, d); ++i) {
                xml_slot_put(s, (cf_u32)i, d);
            }
        }
    }
    return CF_TRUE;
}

/* The names of the level that is open last are in order no more: they go into the
   index. */
static void xml_unsorted(xml_scan* s) {
    const size_t was = s->capindex;

    s->level[s->depth].is &= ~(unsigned)XML_IS_SORTED;
    if (!xml_index_room(s)) {
        s->capindex = 0u;
    } else if (was == s->capindex) {
        size_t i;

        for (i = s->level[s->depth].first; i < s->nnames; ++i) {
            xml_slot_put(s, (cf_u32)i, s->depth);
        }
    } else {
        /* made with them in it */
    }
}

/* xml_find where the level has many names. While they come in order, one above the last
   is none of them, and the index, whose slots are all over its memory, is not asked. */
static CF_NOINLINE cf_u32 xml_find_many(xml_scan* s, const char* name, size_t n,
                                        xml_slot** gap, cf_u32* mark) {
    size_t i;

    if ((s->level[s->depth].is & (unsigned)XML_IS_SORTED) != 0u) {
        if (xml_order(s, name, n, s->nnames - 1u) > 0) {
            return XML_NONE;
        }
        xml_unsorted(s);
    }
    if (s->capindex != 0u) {
        xml_slot* x = xml_slot_of(s, name, n, s->depth, mark);

        if (x->owner == s->level[s->depth].owner) {
            return x->entry;
        }
        *gap = x;
        return XML_NONE;
    }
    for (i = s->level[s->depth].first; i < s->nnames; ++i) {
        if (xml_same(s, &s->names[i], name, n) != CF_FALSE) {
            return (cf_u32)i;
        }
    }
    return XML_NONE;
}

/* A name at the level that is open last, or XML_NONE. Where the index was asked and
   has it not, `gap` is the slot where it goes and `mark` what goes in it. */
static cf_u32 xml_find(xml_scan* s, const char* name, size_t n, xml_slot** gap,
                       cf_u32* mark) {
    size_t i = s->level[s->depth].first;

    *gap = NULL;
    if ((s->nnames - i) > XML_FEW) {
        return xml_find_many(s, name, n, gap, mark);
    }
    for (; i < s->nnames; ++i) {
        if (xml_same(s, &s->names[i], name, n) != CF_FALSE) {
            return (cf_u32)i;
        }
    }
    return XML_NONE;
}

/* The last of the `many` names of a level goes into the index, at `gap` if any, unless
   they are in order. */
static CF_NOINLINE void xml_index_name(xml_scan* s, size_t many, xml_slot* gap,
                                       cf_u32 mark) {
    const size_t was = s->capindex;

    if ((many == (XML_FEW + 1u)) && xml_ascending(s)) {
        s->level[s->depth].is |= (unsigned)XML_IS_SORTED;
    }
    if ((s->level[s->depth].is & (unsigned)XML_IS_SORTED) != 0u) {
        return;
    }
    if (!xml_index_room(s)) {
        s->capindex = 0u; /* and what it had is made again if there is room */
    } else if (was != s->capindex) {
        /* made with this name in it */
    } else if (many == (XML_FEW + 1u)) {
        size_t i;

        for (i = s->level[s->depth].first; i < s->nnames; ++i) {
            xml_slot_put(s, (cf_u32)i, s->depth);
        }
    } else if (gap != NULL) {
        xml_slot_fill(s, gap, (cf_u32)(s->nnames - 1u), s->depth, mark);
    } else {
        xml_slot_put(s, (cf_u32)(s->nnames - 1u), s->depth);
    }
}

/* Room for a name more than there are. */
static CF_NOINLINE cf_bool xml_names_room(xml_scan* s) {
    const size_t used = s->nnames * sizeof(xml_name);
    void*        any  = s->names;
    char*        room = (char*)any;

    if (!cf_sink_grow(s->c.out, &room, &s->capnames, used, used + sizeof(xml_name))) {
        return xml_no_room(s);
    }
    any      = room;
    s->names = (xml_name*)any;
    return CF_TRUE;
}

/* The name that xml_find has not found is one of the level's, at `gap` if any. */
CF_INLINE cf_bool xml_remember(xml_scan* s, cf_u32 at, size_t n, cf_bool attr,
                               xml_slot* gap, cf_u32 mark) {
    size_t many;

    if ((((s->nnames + 1u) * sizeof(xml_name)) > s->capnames) && !xml_names_room(s)) {
        return CF_FALSE;
    }
    s->names[s->nnames].at = at;
    s->names[s->nnames].n  = ((cf_u32)n << 1) | (attr ? 1u : 0u);
    ++s->nnames;
    many = s->nnames - s->level[s->depth].first;
    if (many > XML_FEW) {
        xml_index_name(s, many, gap, mark);
    }
    return CF_TRUE;
}

/* ================================================================== *
 * The look ahead
 * ================================================================== */

#define XML_NO_NOTE 0xFFFFFFFFu

/* Past the rest of a tag. Whether it has attributes and whether it is empty; NULL
   where the document ends in it. */
CF_INLINE const char* xml_tag_end(const char* p, const char* end, cf_bool* attrs,
                                  cf_bool* empty) {
    *attrs = CF_FALSE;
    *empty = CF_FALSE;
    if ((p < end) && (*p == '>')) {
        return &p[1];
    }
    while (p < end) {
        const char c = *p;

        ++p;
        if (c == '>') {
            return p;
        }
        if ((c == '"') || (c == '\'')) {
            p = (const char*)memchr(p, (int)c, (size_t)(end - p));
            if (p == NULL) {
                return NULL;
            }
            ++p;
        } else if (c == '/') {
            *empty = CF_TRUE;
        } else if (!xml_space(c)) {
            *attrs = CF_TRUE;
        } else {
            /* between them */
        }
    }
    return NULL;
}

/* Past what is no element and begins at p with "<!" or "<?"; NULL where that does not
   end. */
static const char* xml_no_element(const char* p, const char* end) {
    const char*  mark = "?>";
    const size_t left = (size_t)(end - p);

    if (p[1] == '!') {
        if ((left > 4u) && (p[2] == '-')) {
            mark = "-->";
        } else if ((left > 9u) && (p[2] == '[')) {
            mark = "]]>";
        } else {
            return NULL;
        }
        p = &p[4];
    }
    {
        const size_t n = strlen(mark);

        while ((p != NULL) && ((size_t)(end - p) >= n)) {
            if (memcmp(p, mark, n) == 0) {
                return &p[n];
            }
            ++p;
            p = (const char*)memchr(p, (int)mark[0], (size_t)(end - p));
        }
    }
    return NULL;
}

/* The first `c` from p, or NULL. In tags with nothing between them it is at p or the
   byte after, which needs no call. */
static const char* xml_seek(const char* p, const char* end, char c) {
    if (((size_t)(end - p) >= 2u) && ((p[0] == c) || (p[1] == c))) {
        return (p[0] == c) ? p : &p[1];
    }
    return (const char*)memchr(p, (int)c, (size_t)(end - p));
}

/* One more note, or XML_NO_NOTE when there is no room: those there are stay right,
   and what comes after them is looked at again. */
static xml_far xml_note_new(xml_scan* s, cf_bool* full) {
    if (*full ||
        ((s->nnotes == s->capnotes) &&
         !cf_sink_grow(s->c.out, &s->notes, &s->capnotes, s->nnotes, s->nnotes + 1u))) {
        *full = CF_TRUE;
        return XML_NO_NOTE;
    }
    s->notes[s->nnotes] = '\0';
    ++s->nnotes;
    return (xml_far)(s->nnotes - 1u);
}

/* Makes the notes from the element whose name ends at p. What is wrong in the
   document ends the look, and is found when it is read. */
static CF_NOINLINE void xml_look(xml_scan* s, const char* name, size_t n) {
    xml_ahead         own[CF_MAX_DEPTH + 1];
    xml_ahead* const  up    = (s->up != NULL) ? s->up : own;
    const char* const base  = s->c.base;
    const char* const end   = s->c.end;
    const char*       p     = &name[n];
    size_t            d     = 0u;
    cf_bool           full  = CF_FALSE;
    cf_bool           attrs = CF_FALSE;
    cf_bool           empty = CF_FALSE;

    s->nnotes = 0u;
    s->note   = 0u;

    up[0].prev      = (xml_far)(name - base);
    up[0].nprev     = (xml_far)n;
    up[0].prev_note = xml_note_new(s, &full);
    p               = xml_tag_end(p, end, &attrs, &empty);
    if (!empty) {
        d            = 1u;
        up[1].nprev  = 0u;
        up[1].note   = 0u;
        up[1].member = CF_FALSE;
    }
    while (p != NULL) {
        cf_bool same;
        xml_far note = XML_NO_NOTE;

        p = xml_seek(p, end, '<');
        if ((p == NULL) || ((size_t)(end - p) < 3u)) {
            break;
        }
        if (p[1] == '/') {
            if (d == 0u) {
                break;
            }
            --d;
            p = xml_seek(&p[2], end, '>');
            if (p != NULL) {
                ++p; /* behind the tag, where the next begins or a line ends */
            }
            continue;
        }
        if ((p[1] == '!') || (p[1] == '?')) {
            p = xml_no_element(p, end);
            continue;
        }
        ++p;
        n    = xml_name_length(p, end, CF_TRUE);
        same = ((n != 0u) && (up[d].nprev == n) && xml_alike(&base[up[d].prev], p, n))
                   ? CF_TRUE
                   : CF_FALSE;
        if (same && (up[d].prev_note != XML_NO_NOTE)) {
            s->notes[up[d].prev_note] = '\1';
        }
        if ((d == 0u) || (n == 0u)) {
            break;
        }
        if ((up[d].note == XML_NO_NOTE) && !up[d].member) {
            /* Its table begins here, at its first child. */
            up[d].note           = xml_note_new(s, &full);
            up[d - 1u].prev_note = up[d].note;
        }
        name = p;
        p    = xml_tag_end(&p[n], end, &attrs, &empty);
        if (attrs && !same) {
            note = xml_note_new(s, &full);
        }
        up[d].prev  = (xml_far)(name - base);
        up[d].nprev = (xml_far)n;
        if (!same) {
            up[d].prev_note = note;
        }
        if (!empty) {
            if (d >= (size_t)s->most) {
                break;
            }
            ++d;
            up[d].nprev  = 0u;
            up[d].note   = note;
            up[d].member = same;
        }
    }
}

/* Whether the element, which has a table and is no member yet, is the first of a
   list. */
static cf_bool xml_first_of_list(xml_scan* s, const xml_level* l) {
    cf_bool first;

    if (s->note >= s->nnotes) {
        xml_look(s, &s->c.base[l->at], (size_t)l->n);
    }
    first = ((s->note < s->nnotes) && (s->notes[s->note] != '\0')) ? CF_TRUE : CF_FALSE;
    ++s->note;
    return first;
}

/* ================================================================== *
 * The events
 * ================================================================== */

static cf_bool xml_refused(xml_scan* s, const cfi_spot* w, cf_u32 at, size_t n) {
    return xml_fail_name(s, w, CF_REASON_KEY, "not a valid key", at, n);
}

static cf_bool xml_scalar(xml_scan* s, const cfi_spot* w, cf_u32 at, size_t n,
                          cf_bool named, const char* p, size_t len) {
    const cf_doc_sink* out = s->c.out;
    cf_value           v;
    cf_loc             loc;

    loc.file = s->c.file;
    loc.line = w->line;
    loc.col  = w->col;
    cf_value_text(&v, p, len);
    return (out->scalar(out->ctx, named ? &s->c.base[at] : NULL, named ? n : 0u, &v,
                        CF_TRUE, &loc) != CF_FALSE)
               ? CF_TRUE
               : xml_refused(s, w, at, n);
}

/* The value that waits is given: it is the first of a list when what is after it has
   its name. */
static cf_bool xml_settle(xml_scan* s, xml_level* parent, cf_bool list) {
    const cf_doc_sink* out = s->c.out;

    if (!s->waits) {
        return CF_TRUE;
    }
    s->waits = CF_FALSE;
    if (list != CF_FALSE) {
        if (!out->begin_array(out->ctx, &s->c.base[s->wait_at], (size_t)s->wait_n)) {
            return xml_refused(s, &s->wait_spot, s->wait_at, (size_t)s->wait_n);
        }
        parent->is |= (unsigned)XML_IS_RUN;
    }
    return xml_scalar(s, &s->wait_spot, s->wait_at, (size_t)s->wait_n,
                      list ? CF_FALSE : CF_TRUE, s->text, s->ntext);
}

/* The last child is the last of its name. */
CF_INLINE cf_bool xml_run_over(xml_scan* s, xml_level* l) {
    if ((l->is & (unsigned)XML_IS_RUN) != 0u) {
        l->is &= ~(unsigned)XML_IS_RUN;
        if (!s->c.out->end(s->c.out->ctx)) {
            return xml_refused(s, &s->at, l->at, (size_t)l->n);
        }
    }
    return CF_TRUE;
}

/* The element that is open last is a table. */
static cf_bool xml_begin(xml_scan* s) {
    const cf_doc_sink* out = s->c.out;
    xml_level*         l   = &s->level[s->depth];
    const char*        name;
    size_t             n = 0u;

    l->is |= (unsigned)XML_IS_BEGUN;
    if ((s->depth > 1u) && ((l->is & (unsigned)XML_IS_MEMBER) == 0u)) {
        n = (size_t)l->n;
    }
    name = (n != 0u) ? &s->c.base[l->at] : NULL;
    if ((n != 0u) && xml_first_of_list(s, l)) {
        if (!out->begin_array(out->ctx, name, n)) {
            return xml_refused(s, &s->at, l->at, n);
        }
        s->level[s->depth - 1u].is |= (unsigned)XML_IS_RUN;
        l->is |= (unsigned)XML_IS_MEMBER;
        name = NULL;
        n    = 0u;
    }
    return (out->begin_table(out->ctx, name, n) != CF_FALSE)
               ? CF_TRUE
               : xml_refused(s, &s->at, l->at, (size_t)l->n);
}

/* ================================================================== *
 * Text
 * ================================================================== */

/* More of the text of the element that is open last. */
static cf_bool xml_text_add(xml_scan* s, const char* p, size_t n) {
    xml_level* const l = &s->level[s->depth];
    size_t           i = 0u;

    if ((l->is & (unsigned)XML_IS_TEXT) == 0u) {
        while ((i < n) && xml_space(p[i])) {
            ++i;
        }
        if (i == n) {
            return CF_TRUE; /* blanks before the text are none of it */
        }
        l->is |= (unsigned)XML_IS_TEXT;
    }
    if ((l->is & (unsigned)XML_IS_KIDS) != 0u) {
        return CF_TRUE; /* refused where the element ends */
    }
    if (s->ntext == 0u) {
        s->text     = &p[i];
        s->ntext    = n - i;
        s->gathered = CF_FALSE;
        return CF_TRUE;
    }
    if (!s->gathered) {
        size_t have = 0u;

        if (!cfi_cur_put(&s->c, &s->room, &have, s->text, s->ntext)) {
            return CF_FALSE;
        }
        s->gathered = CF_TRUE;
    }
    if (!cfi_cur_put(&s->c, &s->room, &s->ntext, p, n)) {
        return CF_FALSE;
    }
    s->text = s->room.p;
    return CF_TRUE;
}

/* The number of the character reference whose "&#" p is past: past its ';', or NULL
   where it is not one of a character XML has. */
static const char* xml_ref_number(const char* p, const char* end, cf_u32* cp) {
    const char* digits;
    cf_u32      v = 0u;

    if ((p < end) && (*p == 'x')) {
        digits = ++p;
        while (p < end) {
            const int d = cf_text_hex_value((int)(unsigned char)*p);

            if (d < 0) {
                break;
            }
            v = (v > 0x10FFFFu) ? v : ((v * 16u) + (cf_u32)d);
            ++p;
        }
    } else {
        digits = p;
        while (p < end) {
            if (!cf_is_digit((unsigned char)*p)) {
                break;
            }
            v = (v > 0x10FFFFu) ? v : ((v * 10u) + (cf_u32)(*p - '0'));
            ++p;
        }
    }
    if ((p >= end) || (*p != ';') || (p == digits) || (v > 0x10FFFFu) ||
        ((v >= 0xD800u) && (v <= 0xDFFFu)) || (v == 0xFFFEu) || (v == 0xFFFFu) ||
        ((v < 0x20u) && (v != 0x9u) && (v != 0xAu) && (v != 0xDu))) {
        return NULL;
    }
    *cp = v;
    return &p[1];
}

/* The reference at p, an '&': the bytes of its character in out, *n of them, and past
   it; NULL where there is none. */
static const char* xml_ref(const char* p, const char* end, char* out, size_t* n) {
    const size_t left = (size_t)(end - p);
    char         is   = '\0';
    size_t       len  = 4u;

    if (left < 4u) {
        return NULL;
    }
    switch (p[1]) {
    case '#': {
        cf_u32 cp = 0u;

        p = xml_ref_number(&p[2], end, &cp);
        if (p == NULL) {
            return NULL;
        }
        if (cp < 0x80u) {
            out[0] = (char)cp;
            *n     = 1u;
        } else {
            *n = cf_text_utf8_encode(cp, out);
        }
        return p;
    }
    case 'l':
        is = ((p[2] == 't') && (p[3] == ';')) ? '<' : '\0';
        break;
    case 'g':
        is = ((p[2] == 't') && (p[3] == ';')) ? '>' : '\0';
        break;
    case 'a':
        if ((p[2] == 'm') && (left >= 5u) && (p[3] == 'p') && (p[4] == ';')) {
            is  = '&';
            len = 5u;
        } else if ((left >= 6u) && (memcmp(&p[2], "pos;", 4u) == 0)) {
            is  = '\'';
            len = 6u;
        } else {
            /* none */
        }
        break;
    case 'q':
        if ((left >= 6u) && (memcmp(&p[2], "uot;", 4u) == 0)) {
            is  = '"';
            len = 6u;
        }
        break;
    default:
        break;
    }
    if (is == '\0') {
        return NULL;
    }
    out[0] = is;
    *n     = 1u;
    return &p[len];
}

/* What is wrong with the reference at the cursor, which xml_ref has refused. */
static cf_bool xml_ref_fail(xml_scan* s) {
    const char*       p   = &s->c.p[1];
    const char* const end = s->c.end;

    if ((p < end) && (*p == '#')) {
        unsigned base = 10u;

        ++p;
        if ((p < end) && (*p == 'x')) {
            base = 16u;
            ++p;
        }
        while ((p < end) && (*p != ';')) {
            const int d = cf_text_hex_value((int)(unsigned char)*p);

            if ((d < 0) || (d >= (int)base)) {
                return cfi_cur_fail(&s->c, CF_REASON_SYNTAX,
                                    "a character reference that is no number");
            }
            ++p;
        }
        return (p >= end)
                   ? cfi_cur_fail(&s->c, CF_REASON_TRUNCATED,
                                  "a reference that does not end")
                   : cfi_cur_fail(&s->c, CF_REASON_SYNTAX,
                                  "a reference to a character that XML does not have");
    }
    return cfi_cur_fail(&s->c,
                        (memchr(p, (int)';', (size_t)(end - p)) == NULL) &&
                                ((size_t)(end - p) < 5u)
                            ? CF_REASON_TRUNCATED
                            : CF_REASON_SYNTAX,
                        "an entity that XML does not have of itself, or an & that "
                        "should be &amp;");
}

/* A character of the text that the document does not have as it is. */
static cf_bool xml_text_char(xml_scan* s, const char* out, size_t n) {
    /* What a slice of the document cannot be is gathered from the start. */
    if (((s->level[s->depth].is & (unsigned)XML_IS_KIDS) == 0u) && (s->ntext == 0u) &&
        !xml_space(out[0])) {
        if (!cfi_cur_put(&s->c, &s->room, &s->ntext, out, n)) {
            return CF_FALSE;
        }
        s->text     = s->room.p;
        s->gathered = CF_TRUE;
        s->level[s->depth].is |= (unsigned)XML_IS_TEXT;
        return CF_TRUE;
    }
    return xml_text_add(s, out, n);
}

/* The references at the cursor, one after another. Once the text is gathered and has
   room for one, its bytes are written there. */
static cf_bool xml_references(xml_scan* s) {
    const char* const end = s->c.end;

    do {
        char        spare[4];
        const char* p;
        size_t      n = 0u;
        /* A table's ntext is of a child of it, whose value may wait. */
        const int here = ((s->level[s->depth].is & (unsigned)XML_IS_KIDS) == 0u) &&
                         (s->gathered != CF_FALSE) && (s->ntext != 0u) &&
                         ((s->room.cap - s->ntext) > sizeof spare);

        p = xml_ref(s->c.p, end, here ? &s->room.p[s->ntext] : spare, &n);
        if (p == NULL) {
            return xml_ref_fail(s);
        }
        s->c.p = p;
        if (here) {
            s->ntext += n;
        } else if (!xml_text_char(s, spare, n)) {
            return CF_FALSE;
        } else {
            /* gathered, or none of the value */
        }
    } while ((s->c.p < end) && (*s->c.p == '&'));
    return CF_TRUE;
}

/* A line break of any kind is a line feed: past the one at the cursor, a CR. */
static void xml_break(xml_scan* s) {
    ++s->c.p;
    if ((s->c.p < s->c.end) && (*s->c.p == '\n')) {
        ++s->c.p;
        cf_text_track_line(&s->c.tr, s->c.p);
    }
}

/* The blanks at the cursor, a CR not among them, at once. Those before the text are
   none of it, so where the piece that is open begins with them it begins after. */
static const char* xml_blank_run(xml_scan* s, const char* start) {
    const char* const p = s->c.p;

    /* One line feed before what is no blank is no run. */
    if ((*p == '\n') && ((s->c.end - p) >= 2) && ((unsigned char)p[1] > 0x20u)) {
        s->c.p = &p[1];
        cf_text_track_line(&s->c.tr, s->c.p);
    } else {
        s->c.p = cfi_text_blank_run(&s->c.tr, p, s->c.end);
    }
    return ((p == start) && ((s->level[s->depth].is & (unsigned)XML_IS_TEXT) == 0u))
               ? s->c.p
               : start;
}

/* The text at the cursor, up to a '<' or the end. */
static cf_bool xml_content(xml_scan* s) {
    const char* const end   = s->c.end;
    const char*       start = s->c.p;

    /* One line feed between two tags. */
    if (((end - start) >= 2) && (start[0] == '\n') && (start[1] == '<') &&
        ((s->level[s->depth].is & (unsigned)XML_IS_TEXT) == 0u)) {
        s->c.p             = &start[1];
        s->c.tr.line_start = s->c.p;
        ++s->c.tr.line;
        return CF_TRUE;
    }
    if ((start < end) && ((unsigned char)*start <= 0x20u)) {
        start = xml_blank_run(s, start);
    }
    for (;;) {
        const char* p = s->c.p;

        /* After blanks, a tag is most often what is there. */
        if ((p < end) && (*p != '<')) {
            p = xml_stop(p, end, ']');
        }
        s->c.p = p;
        if ((p >= end) || (*p == '<')) {
            return (p == start) ? CF_TRUE : xml_text_add(s, start, (size_t)(p - start));
        }
        if (*p == '\n') {
            start = xml_blank_run(s, start);
        } else if ((*p == '&') || (*p == '\r')) {
            if ((p != start) && !xml_text_add(s, start, (size_t)(p - start))) {
                return CF_FALSE;
            }
            if (*p == '\r') {
                xml_break(s);
                if (!xml_text_char(s, "\n", 1u)) {
                    return CF_FALSE;
                }
            } else if (!xml_references(s)) {
                return CF_FALSE;
            } else {
                /* characters by their numbers or their names */
            }
            start = s->c.p;
        } else if (*p == ']') {
            if (cfi_cur_sees(&s->c, "]]>") != CF_FALSE) {
                return cfi_cur_fail(&s->c, CF_REASON_SYNTAX,
                                    "a ]]> that is not at the end of a CDATA section");
            }
            ++s->c.p;
        } else if (xml_no_char(p, end)) {
            return xml_not_a_char(s, p);
        } else {
            ++s->c.p;
        }
    }
}

/* The CDATA section at the cursor. */
static cf_bool xml_cdata(xml_scan* s) {
    static const char line[] = "\n";
    const char*       p;
    const char*       stop;

    cfi_cur_steps(&s->c, 9u);
    p = s->c.p;
    if (!xml_past(s, "]]>", "a CDATA section that does not end")) {
        return CF_FALSE;
    }
    stop = &s->c.p[-3];
    while (p < stop) {
        const char* const cr   = (const char*)memchr(p, (int)'\r', (size_t)(stop - p));
        const char* const upto = (cr != NULL) ? cr : stop;

        if ((upto != p) && !xml_text_add(s, p, (size_t)(upto - p))) {
            return CF_FALSE;
        }
        p = upto;
        if (cr != NULL) {
            if (!xml_text_add(s, line, 1u)) {
                return CF_FALSE;
            }
            p = &p[((&p[1] < stop) && (p[1] == '\n')) ? 2u : 1u];
        }
    }
    return CF_TRUE;
}

/* ================================================================== *
 * Tags
 * ================================================================== */

static cf_bool xml_is(const char* p, size_t n, const char* word) {
    return ((n == strlen(word)) && (memcmp(p, word, n) == 0)) ? CF_TRUE : CF_FALSE;
}

/* The name at the cursor, which has a colon, and past it: a prefix and a name, each
   without one. Whether the prefix is declared is asked where the tag ends. */
static CF_NOINLINE cf_bool xml_take_prefixed(xml_scan* s, cf_bool attr, size_t* n) {
    const char* const p    = s->c.p;
    const size_t      all  = xml_name_length(p, s->c.end, CF_TRUE);
    const cf_u32      at   = (cf_u32)(size_t)(p - s->c.base);
    const char*       what = NULL;
    size_t            pre;
    size_t            post;
    cfi_spot          w;

    *n = all;
    if (&p[all] >= s->c.end) { /* cut: said where the tag is not found to end */
        cfi_cur_steps(&s->c, all);
        return CF_TRUE;
    }
    pre  = (size_t)((const char*)memchr(p, (int)':', all) - p);
    post = all - pre - 1u;
    if ((pre == 0u) || (post == 0u)) {
        what = "a name with an empty side of its colon";
    } else if (memchr(&p[pre + 1u], (int)':', post) != NULL) {
        what = "a name with two colons";
    } else if (xml_name_length(&p[pre + 1u], &p[all], CF_FALSE) != post) {
        what = "a name whose part after the colon is no name";
    } else if (xml_is(p, pre, "xmlns")) {
        if (!attr) {
            what = "an element's prefix cannot be xmlns";
        } else if (xml_is(&p[pre + 1u], post, "xmlns")) {
            what = "a declaration of the prefix that declares, xmlns:xmlns";
        } else {
            /* a declaration */
        }
    } else {
        /* any other prefix */
    }
    if (what != NULL) {
        cfi_cur_here(&s->c, &w);
        return xml_fail_name(s, &w, CF_REASON_SYNTAX, what, at, all);
    }
    s->prefixed = CF_TRUE;
    cfi_cur_steps(&s->c, all);
    return CF_TRUE;
}

/* The name at the cursor and past it; `attr` for an attribute's. */
CF_INLINE cf_bool xml_take_name(xml_scan* s, const char* what, cf_bool attr, cf_u32* at,
                                size_t* n) {
    *n  = xml_name_length(s->c.p, s->c.end, CF_FALSE);
    *at = (cf_u32)(size_t)(s->c.p - s->c.base);
    if ((&s->c.p[*n] < s->c.end) && (s->c.p[*n] == ':')) {
        return xml_take_prefixed(s, attr, n);
    }
    if (*n == 0u) {
        return cfi_cur_fail(
            &s->c, (s->c.p >= s->c.end) ? CF_REASON_TRUNCATED : CF_REASON_SYNTAX, what);
    }
    s->c.p = &s->c.p[*n];
    return CF_TRUE;
}

/* An attribute's value, the cursor on its quote: a blank of any kind in it is a
   space. */
static cf_bool xml_attribute_value(xml_scan* s, const char** text, size_t* len) {
    const char* const end   = s->c.end;
    const char        quote = *s->c.p;
    const char*       start = &s->c.p[1];
    size_t            have  = 0u;
    cf_bool           whole = CF_TRUE;

    s->c.p = start;
    for (;;) {
        const char* p = xml_stop(s->c.p, end, quote);

        s->c.p = p;
        if (p >= end) {
            return cfi_cur_fail(&s->c, CF_REASON_TRUNCATED,
                                "an attribute's value that does not end");
        }
        if ((*p == quote) || (*p == '&') || (*p == '\n') || (*p == '\r') ||
            (*p == '\t')) {
            char   out[4] = {' ', '\0', '\0', '\0'};
            size_t n      = 1u;

            if ((*p == quote) && whole) {
                *text  = start;
                *len   = (size_t)(p - start);
                s->c.p = &p[1];
                return CF_TRUE;
            }
            whole = CF_FALSE;
            if (!cfi_cur_put(&s->c, &s->room, &have, start, (size_t)(p - start))) {
                return CF_FALSE;
            }
            if (*p == quote) {
                *text  = s->room.p;
                *len   = have;
                s->c.p = &p[1];
                return CF_TRUE;
            }
            if (*p == '\r') {
                xml_break(s);
            } else if (*p != '&') {
                cfi_cur_step(&s->c);
            } else {
                const char* const after = xml_ref(p, end, out, &n);

                if (after == NULL) {
                    return xml_ref_fail(s);
                }
                s->c.p = after;
            }
            if (!cfi_cur_put(&s->c, &s->room, &have, out, n)) {
                return CF_FALSE;
            }
            start = s->c.p;
        } else if (*p == '<') {
            return cfi_cur_fail(&s->c, CF_REASON_SYNTAX, "a < in an attribute's value");
        } else if (xml_no_char(p, end)) {
            return xml_not_a_char(s, p);
        } else {
            ++s->c.p; /* a letter that begins as the two do */
        }
    }
}

static cf_bool xml_equals(xml_scan* s) {
    xml_spaces(s);
    if ((s->c.p < s->c.end) && (*s->c.p == '=')) {
        ++s->c.p;
        xml_spaces(s);
        if ((s->c.p < s->c.end) && ((*s->c.p == '"') || (*s->c.p == '\''))) {
            return CF_TRUE;
        }
    }
    return cfi_cur_fail(&s->c,
                        (s->c.p >= s->c.end) ? CF_REASON_TRUNCATED : CF_REASON_SYNTAX,
                        "an attribute without a value in quotes");
}

static cf_bool xml_attribute(xml_scan* s) {
    cf_u32      at   = 0u;
    size_t      n    = 0u;
    const char* p    = NULL;
    size_t      len  = 0u;
    xml_slot*   gap  = NULL;
    cf_u32      mark = 0u;
    cfi_spot    w;

    cfi_cur_here(&s->c, &w);
    if (!xml_take_name(s, "a tag with what is no attribute", CF_TRUE, &at, &n)) {
        return CF_FALSE;
    }
    if ((s->level[s->depth].is & (unsigned)XML_IS_ATTRS) == 0u) {
        s->level[s->depth].is |= (unsigned)XML_IS_ATTRS;
        if (!xml_begin(s)) {
            return CF_FALSE;
        }
    }
    if (xml_find(s, &s->c.base[at], n, &gap, &mark) != XML_NONE) {
        return xml_fail_name(s, &w, CF_REASON_DUPLICATE_KEY, "an attribute twice", at,
                             n);
    }
    if (!xml_remember(s, at, n, CF_TRUE, gap, mark) || !xml_equals(s) ||
        !xml_attribute_value(s, &p, &len)) {
        return CF_FALSE;
    }
    if ((n > 6u) && (memcmp(&s->c.base[at], "xmlns:", 6u) == 0)) {
        if (len == 0u) {
            return xml_fail_name(s, &w, CF_REASON_SYNTAX,
                                 "a prefix declared as nothing", at, n);
        }
        s->level[s->depth].is |= (unsigned)XML_IS_SCOPE;
    }
    return xml_scalar(s, &s->at, at, n, CF_TRUE, p, len);
}

/* A child of the element that is open last: a list, a collision, or new. */
static cf_bool xml_child(xml_scan* s, const cfi_spot* w, cf_u32 at, size_t n,
                         cf_bool* member) {
    xml_level* const  l    = &s->level[s->depth];
    const char* const name = &s->c.base[at];
    xml_slot*         gap  = NULL;
    cf_u32            mark = 0u;
    cf_u32            found;

    l->is |= (unsigned)XML_IS_KIDS;
    if ((l->is & (unsigned)XML_IS_TEXT) != 0u) {
        return xml_fail_name(s, w, CF_REASON_STRUCTURE,
                             "text beside child elements: an element holds a value or "
                             "settings, not both",
                             l->at, (size_t)l->n);
    }
    if (((l->is & (unsigned)XML_IS_BEGUN) == 0u) && !xml_begin(s)) {
        return CF_FALSE;
    }
    if ((l->prev != XML_NONE) && xml_same(s, &s->names[l->prev], name, n)) {
        *member = CF_TRUE;
        return xml_settle(s, l, CF_TRUE);
    }
    *member = CF_FALSE;
    /* The first has none before it to be compared with. */
    found =
        (s->nnames == (size_t)l->first) ? XML_NONE : xml_find(s, name, n, &gap, &mark);
    if (found != XML_NONE) {
        return ((s->names[found].n & 1u) != 0u)
                   ? xml_fail_name(s, w, CF_REASON_STRUCTURE,
                                   "an attribute and a child element have the same "
                                   "name; one key cannot be both",
                                   at, n)
                   : xml_fail_name(s, w, CF_REASON_STRUCTURE,
                                   "elements of one name are a list, and a list's "
                                   "elements must be next to each other",
                                   at, n);
    }
    if (!xml_settle(s, l, CF_FALSE) || !xml_run_over(s, l) ||
        !xml_remember(s, at, n, CF_FALSE, gap, mark)) {
        return CF_FALSE;
    }
    l->prev = (cf_u32)(s->nnames - 1u);
    return CF_TRUE;
}

/* ================================================================== *
 * Prefixes
 * ================================================================== */

/* The level of the open element that has the attribute `name`, a declaration, or 0. A
   level's attributes are among its names, and go with it, so these are the declarations
   in scope and no others. */
static cf_u32 xml_in_scope(const xml_scan* s, const char* name, size_t n) {
    cf_u32 d;

    for (d = s->depth; d > 0u; --d) {
        if ((s->level[d].is & (unsigned)XML_IS_SCOPE) == 0u) {
            continue; /* most declare none, and may have many names */
        }
        if ((s->level[d].is & (unsigned)XML_IS_SORTED) != 0u) {
            size_t low  = s->level[d].first;
            size_t high = xml_names_end(s, d);

            while (low < high) {
                const size_t mid = low + ((high - low) / 2u);
                const int    c   = xml_order(s, name, n, mid);

                if (c == 0) {
                    return d;
                }
                if (c < 0) {
                    high = mid;
                } else {
                    low = mid + 1u;
                }
            }
        } else if ((s->capindex != 0u) && xml_many(s, d)) {
            cf_u32 mark = 0u;

            if (xml_slot_of(s, name, n, d, &mark)->owner == s->level[d].owner) {
                return d;
            }
        } else {
            size_t i;

            for (i = s->level[d].first; i < xml_names_end(s, d); ++i) {
                if (xml_same(s, &s->names[i], name, n) != CF_FALSE) {
                    return d;
                }
            }
        }
    }
    return 0u;
}

/* The prefix of the name at `at`, when it has one, is declared. The name is in the tag
   that begins at `tag`. */
static cf_bool xml_prefix(xml_scan* s, const cfi_spot* tag, cf_u32 at, size_t n) {
    const char* const name  = &s->c.base[at];
    const char* const colon = (const char*)memchr(name, (int)':', n);
    const char*       p;
    size_t            pre;
    size_t            have = 0u;
    cf_u32            d;
    cfi_spot          w;

    if (colon == NULL) {
        return CF_TRUE;
    }
    pre = (size_t)(colon - name);
    if (xml_is(name, pre, "xml") || xml_is(name, pre, "xmlns")) {
        return CF_TRUE;
    }
    if ((s->pre_depth != 0u) && (s->pre_depth <= s->depth) &&
        (s->level[s->pre_depth].owner == s->pre_owner) && (s->pre_n == (cf_u32)pre) &&
        (memcmp(&s->c.base[s->pre_at], name, pre) == 0)) {
        return CF_TRUE;
    }
    if (!cfi_cur_put(&s->c, &s->room, &have, "xmlns:", 6u) ||
        !cfi_cur_put(&s->c, &s->room, &have, name, pre)) {
        return CF_FALSE;
    }
    d = xml_in_scope(s, s->room.p, have);
    if (d != 0u) {
        s->pre_at    = at;
        s->pre_n     = (cf_u32)pre;
        s->pre_depth = d;
        s->pre_owner = s->level[d].owner;
        return CF_TRUE;
    }
    w = *tag;
    for (p = tag->at; p < name; ++p) {
        ++w.col;
        if (*p == '\n') {
            ++w.line;
            w.col = 1u;
        }
    }
    w.at = name;
    return xml_fail_name(s, &w, CF_REASON_SYNTAX,
                         "a prefix that no element here declares", at, n);
}

/* The prefixes of the start tag that ends: its own attributes, all read by now, count
   for every name of it. */
static CF_NOINLINE cf_bool xml_prefixes(xml_scan* s, const cfi_spot* tag) {
    const xml_level* const l = &s->level[s->depth];
    size_t                 i;

    s->prefixed = CF_FALSE;
    if (!xml_prefix(s, tag, l->at, (size_t)l->n)) {
        return CF_FALSE;
    }
    for (i = l->first; i < s->nnames; ++i) {
        if (!xml_prefix(s, tag, s->names[i].at, (size_t)(s->names[i].n >> 1))) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* ================================================================== *
 * The end of an element
 * ================================================================== */

/* The blanks at the ends of an element's text are none of its value. */
CF_INLINE void xml_trim(xml_scan* s) {
    while ((s->ntext > 0u) && xml_space(s->text[0])) {
        ++s->text;
        --s->ntext;
    }
    while ((s->ntext > 0u) && xml_space(s->text[s->ntext - 1u])) {
        --s->ntext;
    }
}

/* The text of an element that has attributes and no child: the key "#text" of its
   table, after them. No element or attribute has that name. */
static CF_NOINLINE cf_bool xml_hash_text(xml_scan* s) {
    const cf_doc_sink* out = s->c.out;
    const xml_level*   l   = &s->level[s->depth];
    cf_value           v;
    cf_loc             loc;

    xml_trim(s);
    loc.file = s->c.file;
    loc.line = s->at.line;
    loc.col  = s->at.col;
    cf_value_text(&v, s->text, s->ntext);
    return (out->scalar(out->ctx, "#text", 5u, &v, CF_TRUE, &loc) != CF_FALSE)
               ? CF_TRUE
               : xml_fail_name(s, &s->at, CF_REASON_KEY,
                               "not a valid key: #text, the text of an element with "
                               "attributes",
                               l->at, (size_t)l->n);
}

/* The element that is open last ends, the cursor after its tag. */
static cf_bool xml_close(xml_scan* s, const cfi_spot* w) {
    xml_level* const l = &s->level[s->depth];

    if ((l->is & (unsigned)XML_IS_BEGUN) != 0u) {
        if ((l->is & (unsigned)XML_IS_TEXT) != 0u) {
            if ((l->is & (unsigned)XML_IS_KIDS) != 0u) {
                return xml_fail_name(s, w, CF_REASON_STRUCTURE,
                                     "text beside child elements: an element holds a "
                                     "value or settings, not both",
                                     l->at, (size_t)l->n);
            }
            if (!xml_hash_text(s)) {
                return CF_FALSE;
            }
        }
        if (!xml_settle(s, l, CF_FALSE) || !xml_run_over(s, l)) {
            return CF_FALSE;
        }
        if (!s->c.out->end(s->c.out->ctx)) {
            return xml_refused(s, w, l->at, (size_t)l->n);
        }
    } else if (s->depth == 1u) {
        if ((l->is & (unsigned)XML_IS_TEXT) != 0u) {
            return xml_fail_name(s, w, CF_REASON_STRUCTURE,
                                 "the root element holds settings, not a value", l->at,
                                 (size_t)l->n);
        }
        if (!xml_begin(s) || !s->c.out->end(s->c.out->ctx)) {
            return xml_refused(s, w, l->at, (size_t)l->n);
        }
    } else {
        xml_trim(s);
        if (l->n >= (cf_u32)CF_KEY_MAX) {
            return xml_fail_name(s, &s->at, CF_REASON_TOO_LONG, "the key is too long",
                                 l->at, (size_t)l->n);
        }
        if ((l->is & (unsigned)XML_IS_MEMBER) != 0u) {
            if (!xml_scalar(s, &s->at, l->at, (size_t)l->n, CF_FALSE, s->text,
                            s->ntext)) {
                return CF_FALSE;
            }
        } else {
            s->waits     = CF_TRUE;
            s->wait_at   = l->at;
            s->wait_n    = l->n;
            s->wait_spot = s->at;
        }
    }
    s->nnames = (size_t)l->first;
    --s->depth;
    return CF_TRUE;
}

/* The end of an element that is a text of one piece and nothing more, `>80</port>` from
   the cursor on: its text is *text and *len, and the cursor is behind its end tag.
   CF_FALSE, and the cursor where it was, for any other. */
CF_IN_PLACE cf_bool xml_leaf(xml_scan* s, const char* name, size_t n, const char** text,
                             size_t* len) {
    const char* const end = s->c.end;
    const char* const p   = &s->c.p[1];
    const char*       q;

    /* Most often it is a line's end or a tag that begins here, and no text. */
    if ((p >= end) || ((unsigned char)*p <= (unsigned char)' ') || (*p == '<') ||
        (p[-1] != '>') || s->prefixed || (n >= (size_t)CF_KEY_MAX)) {
        return CF_FALSE;
    }
    q = xml_stop(p, end, ']');
    if (((size_t)(end - q) < (n + 3u)) || (q[0] != '<') || (q[1] != '/') ||
        (q[n + 2u] != '>') || xml_space(q[-1]) || !xml_alike(&q[2], name, n)) {
        return CF_FALSE;
    }
    *text  = p;
    *len   = (size_t)(q - p);
    s->c.p = &q[n + 3u];
    return CF_TRUE;
}

/* The start tag at the cursor, and the element's end when it is empty. */
static cf_bool xml_open(xml_scan* s) {
    cf_u32     at     = 0u;
    size_t     n      = 0u;
    cf_bool    member = CF_FALSE;
    cfi_spot   w;
    xml_level* l;

    xml_here(&s->c, &w);
    ++s->c.p;
    if (!xml_take_name(s, "a < that begins no tag", CF_FALSE, &at, &n)) {
        return CF_FALSE;
    }
    if (s->depth >= s->most) {
        return xml_fail_name(s, &w, CF_REASON_DEPTH, "nesting is too deep", at, n);
    }
    if (s->depth > 0u) {
        if (!xml_child(s, &w, at, n, &member)) {
            return CF_FALSE;
        }
        if (xml_leaf(s, &s->c.base[at], n, &s->text, &s->ntext)) {
            s->at = w;
            ++s->opened;
            if (member) {
                return xml_scalar(s, &w, at, n, CF_FALSE, s->text, s->ntext);
            }
            s->waits     = CF_TRUE;
            s->wait_at   = at;
            s->wait_n    = (cf_u32)n;
            s->wait_spot = w;
            return CF_TRUE;
        }
    } else if ((s->dtd_n != 0u) && (s->c.p < s->c.end) &&
               ((n != (size_t)s->dtd_n) ||
                (memcmp(&s->c.base[at], &s->c.base[s->dtd_at], n) != 0))) {
        /* A name that is cut is said of where the tag does not end. */
        return xml_fail_name(s, &w, CF_REASON_SYNTAX,
                             "a root element whose name is not the DOCTYPE's", at, n);
    } else {
        /* the root a DOCTYPE names, or none named one */
    }
    ++s->depth;
    ++s->opened;
    l        = &s->level[s->depth];
    l->at    = at;
    l->n     = (cf_u32)n;
    l->first = (cf_u32)s->nnames;
    l->prev  = XML_NONE;
    l->owner = s->opened;
    l->is    = member ? (unsigned)XML_IS_MEMBER : 0u;
    s->at    = w;
    s->text  = "";
    s->ntext = 0u;
    for (;;) {
        const char* const before = s->c.p;

        if ((before < s->c.end) && (*before != '>')) {
            xml_spaces(s);
        }
        if (s->c.p >= s->c.end) {
            return cfi_cur_fail(&s->c, CF_REASON_TRUNCATED, "a tag that does not end");
        }
        if (*s->c.p == '>') {
            ++s->c.p;
            return s->prefixed ? xml_prefixes(s, &w) : CF_TRUE;
        }
        if (*s->c.p == '/') {
            if (!cfi_cur_sees(&s->c, "/>")) {
                return cfi_cur_fail(&s->c,
                                    ((s->c.end - s->c.p) == 1) ? CF_REASON_TRUNCATED
                                                               : CF_REASON_SYNTAX,
                                    "a tag with a / that is not at its end");
            }
            s->c.p = &s->c.p[2];
            if (s->prefixed && !xml_prefixes(s, &w)) {
                return CF_FALSE;
            }
            return xml_close(s, &w);
        }
        if (s->c.p == before) {
            return cfi_cur_fail(&s->c, CF_REASON_SYNTAX,
                                "a tag with no space before an attribute");
        }
        if (!xml_attribute(s)) {
            return CF_FALSE;
        }
    }
}

/* The end tag at the cursor. */
static cf_bool xml_end_tag(xml_scan* s) {
    const xml_level* const l    = &s->level[s->depth];
    const char* const      name = &s->c.p[2];
    const size_t           n    = (size_t)l->n;
    cfi_spot               w;

    xml_here(&s->c, &w);
    if ((s->depth == 0u) || ((size_t)(s->c.end - name) < n) ||
        !xml_alike(name, &s->c.base[l->at], n) ||
        ((&name[n] < s->c.end) && (name[n] != '>') && !xml_space(name[n]))) {
        return cfi_cur_fail(&s->c,
                            (memchr(name, (int)'>', (size_t)(s->c.end - name)) == NULL)
                                ? CF_REASON_TRUNCATED
                                : CF_REASON_SYNTAX,
                            "an end tag that is not of the element that is open");
    }
    s->c.p = &name[n];
    if ((s->c.p < s->c.end) && (*s->c.p != '>')) {
        xml_spaces(s);
    }
    if (s->c.p >= s->c.end) {
        return cfi_cur_fail(&s->c, CF_REASON_TRUNCATED, "a tag that does not end");
    }
    if (*s->c.p != '>') {
        return cfi_cur_fail(&s->c, CF_REASON_SYNTAX,
                            "an end tag with more than a name");
    }
    ++s->c.p;
    return xml_close(s, &w);
}

/* ================================================================== *
 * The document
 * ================================================================== */

/* XML 1.0 2.3, PubidChar. */
static cf_bool xml_pubid(char c) {
    return (cf_is_alpha((unsigned char)c) || cf_is_digit((unsigned char)c) ||
            ((c != '\0') && (strchr(" \r\n-'()+,./:=?;!*#@$_%", (int)c) != NULL)))
               ? CF_TRUE
               : CF_FALSE;
}

/* Blanks and a literal in quotes, past them: a DOCTYPE's system identifier, or with
   `pubid` its public one. */
static cf_bool xml_literal(xml_scan* s, cf_bool pubid) {
    const char* const before = s->c.p;
    char              mark[2];
    const char*       p;

    xml_spaces(s);
    if ((s->c.p == before) || (s->c.p >= s->c.end) ||
        ((*s->c.p != '"') && (*s->c.p != '\''))) {
        return cfi_cur_fail(&s->c, xml_cut(s),
                            "a DOCTYPE without a literal where one is due");
    }
    mark[0] = *s->c.p;
    mark[1] = '\0';
    ++s->c.p;
    if (!pubid) {
        return xml_past(s, mark, "a DOCTYPE that does not end");
    }
    p = s->c.p;
    while ((p < s->c.end) && (*p != mark[0]) && xml_pubid(*p)) {
        ++p;
    }
    cfi_cur_steps(&s->c, (size_t)(p - s->c.p));
    if (p >= s->c.end) {
        return cfi_cur_fail(&s->c, CF_REASON_TRUNCATED, "a DOCTYPE that does not end");
    }
    if (*p != mark[0]) {
        return cfi_cur_fail(&s->c, CF_REASON_SYNTAX,
                            "a character that a public identifier does not have");
    }
    ++s->c.p;
    return CF_TRUE;
}

/* The DOCTYPE at the cursor, passed over: it names the root element and may name a
   DTD, which is never opened. One with declarations of its own is refused. */
static cf_bool xml_doctype(xml_scan* s) {
    const char* before;
    size_t      n;
    cfi_spot    w;

    cfi_cur_here(&s->c, &w);
    if (s->opened != 0u) {
        return cfi_cur_fail(&s->c, CF_REASON_SYNTAX,
                            "a DOCTYPE that is not before the root element");
    }
    if (s->dtd_n != 0u) {
        return cfi_cur_fail(&s->c, CF_REASON_SYNTAX, "a second DOCTYPE");
    }
    s->c.p = &s->c.p[9];
    before = s->c.p;
    xml_spaces(s);
    n = xml_name_length(s->c.p, s->c.end, CF_TRUE);
    if ((s->c.p == before) || (n == 0u)) {
        return cfi_cur_fail(&s->c, xml_cut(s), "a DOCTYPE without a name");
    }
    s->dtd_at = (cf_u32)(size_t)(s->c.p - s->c.base);
    s->dtd_n  = (cf_u32)n;
    cfi_cur_steps(&s->c, n);
    before = s->c.p;
    xml_spaces(s);
    if (s->c.p != before) {
        const cf_bool pubid = cfi_cur_sees(&s->c, "PUBLIC");

        if (pubid || cfi_cur_sees(&s->c, "SYSTEM")) {
            s->c.p = &s->c.p[6];
            if ((pubid && !xml_literal(s, CF_TRUE)) || !xml_literal(s, CF_FALSE)) {
                return CF_FALSE;
            }
            xml_spaces(s);
        }
    }
    if ((s->c.p < s->c.end) && (*s->c.p == '>')) {
        ++s->c.p;
        return CF_TRUE;
    }
    if ((s->c.p < s->c.end) && (*s->c.p == '[')) {
        return cfi_cur_fail_at(
            &s->c, &w, CF_REASON_UNSUPPORTED,
            "a DOCTYPE is not read: entities and external references are how XML "
            "configuration is attacked, and configuration needs neither");
    }
    return cfi_cur_fail(&s->c, xml_cut(s), "a DOCTYPE with what is not of one");
}

/* What begins with "<!" at the cursor. */
static cf_bool xml_marked(xml_scan* s) {
    if (cfi_cur_sees(&s->c, "<!--") != CF_FALSE) {
        return xml_comment(s);
    }
    if ((s->depth > 0u) && cfi_cur_sees(&s->c, "<![CDATA[")) {
        return xml_cdata(s);
    }
    if (cfi_cur_sees(&s->c, "<!DOCTYPE") != CF_FALSE) {
        return xml_doctype(s);
    }
    return cfi_cur_fail(&s->c,
                        ((size_t)(s->c.end - s->c.p) < 9u) ? CF_REASON_TRUNCATED
                                                           : CF_REASON_SYNTAX,
                        "a <! that begins nothing XML has here");
}

/* One value of the declaration, `name` having been seen after a space. */
static cf_bool xml_declared(xml_scan* s, const char* name, const char** p, size_t* n) {
    const char* const before = s->c.p;
    const char*       close;

    *p = NULL;
    *n = 0u;
    xml_spaces(s);
    if ((s->c.p == before) || !cfi_cur_sees(&s->c, name)) {
        return CF_TRUE;
    }
    s->c.p = &s->c.p[strlen(name)];
    if (!xml_equals(s)) {
        return CF_FALSE;
    }
    *p    = &s->c.p[1];
    close = (const char*)memchr(*p, (int)*s->c.p, (size_t)(s->c.end - *p));
    if (close == NULL) {
        return cfi_cur_fail(&s->c, CF_REASON_TRUNCATED,
                            "an XML declaration that does not end");
    }
    *n     = (size_t)(close - *p);
    s->c.p = &close[1];
    return CF_TRUE;
}

/* XML 1.0 2.8: VersionNum ::= '1.' [0-9]+ */
static cf_bool xml_version(const char* p, size_t n) {
    size_t i = 2u;

    if ((n < 3u) || (p[0] != '1') || (p[1] != '.')) {
        return CF_FALSE;
    }
    while ((i < n) && cf_is_digit((unsigned char)p[i])) {
        ++i;
    }
    return (i == n) ? CF_TRUE : CF_FALSE;
}

/* XML 1.0 4.3.3: EncName ::= [A-Za-z] ([A-Za-z0-9._] | '-')* */
static cf_bool xml_encoding_name(const char* p, size_t n) {
    size_t i = 0u;

    if ((n == 0u) || !cf_is_alpha((unsigned char)p[0])) {
        return CF_FALSE;
    }
    while ((i < n) && (cf_is_alnum((unsigned char)p[i]) || (p[i] == '.') ||
                       (p[i] == '_') || (p[i] == '-'))) {
        ++i;
    }
    return (i == n) ? CF_TRUE : CF_FALSE;
}

/* The declaration, when there is one, and the encoding it names in `name`, which is
   empty without. */
static cf_bool xml_declaration(xml_scan* s, char* name, size_t cap) {
    const char* p = NULL;
    size_t      n = 0u;
    cfi_spot    w;

    name[0] = '\0';
    if (!cfi_cur_sees(&s->c, "<?xml") || ((size_t)(s->c.end - s->c.p) < 6u) ||
        !xml_space(s->c.p[5])) {
        return CF_TRUE;
    }
    s->c.p = &s->c.p[5];
    if (!xml_declared(s, "version", &p, &n)) {
        return CF_FALSE;
    }
    if ((p == NULL) || !xml_version(p, n)) {
        return cfi_cur_fail(&s->c, (p == NULL) ? xml_cut(s) : CF_REASON_SYNTAX,
                            "the XML declaration's version is not 1.<digits>");
    }
    cfi_cur_here(&s->c, &w);
    if (!xml_declared(s, "encoding", &p, &n)) {
        return CF_FALSE;
    }
    if (p != NULL) {
        if ((n >= cap) || (xml_encoding_name(p, n) == CF_FALSE)) {
            return cfi_cur_fail_at(&s->c, &w, CF_REASON_ENCODING, "unknown encoding");
        }
        (void)memcpy(name, p, n);
        name[n] = '\0';
        /* The spaces after a value are the next one's. */
        if (!xml_declared(s, "standalone", &p, &n)) {
            return CF_FALSE;
        }
    } else if (cfi_cur_sees(&s->c, "standalone")) {
        --s->c.p; /* the space before it */
        if (!xml_declared(s, "standalone", &p, &n)) {
            return CF_FALSE;
        }
    } else {
        /* neither */
    }
    if ((p != NULL) && !((n == 3u) && (memcmp(p, "yes", 3u) == 0)) &&
        !((n == 2u) && (memcmp(p, "no", 2u) == 0))) {
        return cfi_cur_fail(&s->c, CF_REASON_SYNTAX,
                            "an XML declaration's standalone is yes or no");
    }
    xml_spaces(s);
    if (!cfi_cur_sees(&s->c, "?>")) {
        return cfi_cur_fail(&s->c, xml_cut(s),
                            "an XML declaration with what is not of one");
    }
    s->c.p = &s->c.p[2];
    return CF_TRUE;
}

/* The document in UTF-8, in the sink's workspace. */
static cf_bool xml_recode(xml_scan* s, unsigned from, const cf_blob* in, size_t skip,
                          cf_blob* to) {
    const size_t n    = in->n - skip;
    const size_t most = ((from == CF_ENCODING_UTF16LE) || (from == CF_ENCODING_UTF16BE))
                            ? (((n / 2u) + 1u) * 3u)
                            : (n * 3u);
    char*        room = NULL;
    size_t       cap  = 0u;
    size_t       bad  = 0u;

    if (!cf_sink_grow(s->c.out, &room, &cap, 0u, most + 1u)) {
        return xml_no_room(s);
    }
    to->p = room;
    to->n = cf_encoding_recode(from, &in->p[skip], n, room, cap, &bad);
    if (to->n == (size_t)-1) {
        return cf_text_fail_at(s->c.err, CF_E_SOURCE, s->c.file, 1u, 0u, skip + bad,
                               CF_REASON_ENCODING, "%s",
                               "a byte that the document's encoding does not have");
    }
    return CF_TRUE;
}

/* The encoding of a document that says it by its first bytes (XML 1.0, F): how many
   of them only say it, in *mark. */
static unsigned xml_wide(const cf_blob* in, size_t* mark) {
    const char* const p = in->p;

    *mark = 0u;
    if (in->n >= 2u) {
        if ((p[0] == '\xFF') && (p[1] == '\xFE')) {
            *mark = 2u;
            return CF_ENCODING_UTF16LE;
        }
        if ((p[0] == '\xFE') && (p[1] == '\xFF')) {
            *mark = 2u;
            return CF_ENCODING_UTF16BE;
        }
        if ((p[0] == '<') && (p[1] == '\0')) {
            return CF_ENCODING_UTF16LE;
        }
        if ((p[0] == '\0') && (p[1] == '<')) {
            return CF_ENCODING_UTF16BE;
        }
    }
    return CF_ENCODING_UTF8;
}

static cf_bool xml_named(const char* name, const char* lower) {
    while ((*name != '\0') && (*lower != '\0') &&
           ((*name == *lower) ||
            ((*name >= 'A') && (*name <= 'Z') &&
             ((int)*name == ((int)*lower - ((int)'a' - (int)'A')))))) {
        ++name;
        ++lower;
    }
    return ((*name == '\0') && (*lower == '\0')) ? CF_TRUE : CF_FALSE;
}

/* The cursor past the declaration, over a document in UTF-8. */
static cf_bool xml_start(xml_scan* s, const cf_blob* in, const cf_doc_sink* out,
                         cf_error* err) {
    char     name[24];
    cf_blob  text = *in;
    size_t   mark = 0u;
    unsigned wide = CF_ENCODING_UTF8;
    unsigned said = CF_ENCODING_UTF8;
    size_t   good;
    cf_bool  ascii = CF_FALSE;

    if (in->n > (size_t)XML_INPUT_MAX) { /* before a pointer to its end is made */
        (void)cf_text_fail_at(err, CF_E_SOURCE, (in->name != NULL) ? in->name : "<xml>",
                              1u, 0u, 0u, CF_REASON_BUDGET, "%s",
                              "too large for this XML reader");
        return CF_FALSE;
    }
    cfi_cur_open(&s->c, in, out, "<xml>", err);
    if (in->n != 0u) {
        wide = xml_wide(in, &mark);
    }
    if (wide != CF_ENCODING_UTF8) {
        if (!xml_recode(s, wide, in, mark, &text)) {
            return CF_FALSE;
        }
        cfi_cur_open(&s->c, &text, out, "<xml>", err);
    }
    if (!xml_declaration(s, name, sizeof name)) {
        return CF_FALSE;
    }
    if (name[0] != '\0') {
        const cf_bool any16 = xml_named(name, "utf-16");
        cf_bool       fits;

        ascii = xml_named(name, "us-ascii");
        if (!any16 && !ascii && !cf_encoding_by_name(name, &said)) {
            return cfi_cur_fail(&s->c, CF_REASON_ENCODING, "unknown encoding");
        }
        fits = (any16 || (said == CF_ENCODING_UTF16LE) || (said == CF_ENCODING_UTF16BE))
                   ? CF_TRUE
                   : CF_FALSE;
        /* a mark of UTF-8 says the encoding as one of UTF-16 does */
        if ((fits != ((wide != CF_ENCODING_UTF8) ? CF_TRUE : CF_FALSE)) ||
            (fits && !any16 && (said != wide)) ||
            ((said != CF_ENCODING_UTF8) && (in->n >= 3u) &&
             (memcmp(in->p, "\xEF\xBB\xBF", 3) == 0))) {
            return cfi_cur_fail(&s->c, CF_REASON_ENCODING,
                                "the encoding that is declared is not the document's");
        }
        if ((wide == CF_ENCODING_UTF8) && (said != CF_ENCODING_UTF8)) {
            if (!xml_recode(s, said, in, 0u, &text)) {
                return CF_FALSE;
            }
            cfi_cur_open(&s->c, &text, out, "<xml>", err);
            if (!xml_declaration(s, name, sizeof name)) {
                return CF_FALSE;
            }
        }
    }
    good = cf_text_utf8_valid(s->c.p, (size_t)(s->c.end - s->c.p));
    if (ascii != CF_FALSE) {
        size_t i = 0u;

        while ((i < good) && ((unsigned char)s->c.p[i] < 0x80u)) {
            ++i;
        }
        good = i;
    }
    if (good != (size_t)(s->c.end - s->c.p)) {
        cfi_cur_steps(&s->c, good);
        return cfi_cur_fail(&s->c, CF_REASON_ENCODING,
                            ascii ? "a byte that is not US-ASCII"
                                  : "a byte that is not UTF-8");
    }
    return CF_TRUE;
}

/* The room for the levels past the build's that the sink asks for (D-331). */
static cf_bool xml_raise(xml_scan* s) {
    const cf_doc_sink* const out  = s->c.out;
    const size_t             most = cfi_doc_sink_depth(out);

    if (most > (size_t)CF_MAX_DEPTH) {
        s->level =
            (xml_level*)cfi_doc_sink_room(out, NULL, 0u, most + 1u, sizeof *s->level);
        s->up = (xml_ahead*)cfi_doc_sink_room(out, NULL, 0u, most + 1u, sizeof *s->up);
        if ((s->level == NULL) || (s->up == NULL)) {
            return cfi_cur_fail(&s->c, CF_REASON_STORAGE,
                                "no work storage for the levels asked for");
        }
        s->most = (cf_u32)most;
    }
    return CF_TRUE;
}

static cf_bool xml_read(xml_scan* s) {
    cf_bool rooted = CF_FALSE;

    for (;;) {
        cf_bool ok;

        if (s->depth > 0u) {
            if ((s->c.p < s->c.end) && (*s->c.p != '<') && !xml_content(s)) {
                return CF_FALSE;
            }
        } else {
            xml_spaces(s);
        }
        if (s->c.p >= s->c.end) {
            break;
        }
        if (*s->c.p != '<') {
            return cfi_cur_fail(&s->c, rooted ? CF_REASON_TRAILING : CF_REASON_SYNTAX,
                                rooted ? "more after the root element"
                                       : "a document that begins with no element");
        }
        if (&s->c.p[1] >= s->c.end) {
            return cfi_cur_fail(&s->c, CF_REASON_TRUNCATED, "a tag that does not end");
        }
        if (s->c.p[1] == '/') {
            ok = xml_end_tag(s);
        } else if (s->c.p[1] == '!') {
            ok = xml_marked(s);
        } else if (s->c.p[1] == '?') {
            ok = xml_instruction(s);
        } else if ((s->depth == 0u) && rooted) {
            return cfi_cur_fail(&s->c, CF_REASON_TRAILING,
                                "more after the root element");
        } else {
            rooted = CF_TRUE;
            ok     = xml_open(s);
        }
        if (!ok) {
            return CF_FALSE;
        }
    }
    if (s->depth > 0u) {
        const xml_level* const l = &s->level[s->depth];
        cfi_spot               w;

        cfi_cur_here(&s->c, &w);
        return xml_fail_name(s, &w, CF_REASON_TRUNCATED, "an element that does not end",
                             l->at, (size_t)l->n);
    }
    return rooted ? CF_TRUE
                  : cfi_cur_fail(&s->c,
                                 (s->c.end == s->c.base) ? CF_REASON_EMPTY
                                                         : CF_REASON_TRUNCATED,
                                 "a document without an element");
}

#if XML_APART
static CF_NOINLINE cf_bool xml_decode_in(const cf_blob* in, const cf_doc_sink* out,
                                         xml_level* level, cf_error* err) {
#else
static cf_bool xml_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
#endif
    xml_scan s;
    xml_name names[XML_NAMES];
    char     notes[XML_NOTES];
    char     text[XML_TEXT];

#if XML_APART
    s.level = level;
#else
    s.level = s.own;
#endif
    s.up        = NULL;
    s.most      = (cf_u32)CF_MAX_DEPTH;
    s.depth     = 0u;
    s.opened    = 0u;
    s.names     = names;
    s.nnames    = 0u;
    s.capnames  = sizeof names;
    s.index     = NULL;
    s.capindex  = 0u;
    s.seed      = cf_text_seed(&s);
    s.notes     = notes;
    s.capnotes  = sizeof notes;
    s.nnotes    = 0u;
    s.note      = 0u;
    s.text      = "";
    s.ntext     = 0u;
    s.gathered  = CF_FALSE;
    s.room.p    = text;
    s.room.cap  = sizeof text;
    s.waits     = CF_FALSE;
    s.prefixed  = CF_FALSE;
    s.pre_at    = 0u;
    s.pre_n     = 0u;
    s.pre_depth = 0u;
    s.pre_owner = 0u;
    s.dtd_at    = 0u;
    s.dtd_n     = 0u;
    s.at.at     = NULL;
    s.at.line   = 1u;
    s.at.col    = 1u;
    return (xml_start(&s, in, out, err) && xml_raise(&s) && xml_read(&s)) ? CF_TRUE
                                                                          : CF_FALSE;
}

#if XML_APART
static cf_bool xml_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    xml_level level[CF_MAX_DEPTH + 1];

    return xml_decode_in(in, out, level, err);
}
#endif

#if CF_WITH_EMIT

cf_bool cfi_xml_name_ok(const char* p, size_t n) {
    return ((n != 0u) && (xml_name_length(p, &p[n], CF_FALSE) == n)) ? CF_TRUE
                                                                     : CF_FALSE;
}

const cf_codec cf_codec_xml = {sizeof(cf_codec),
                               "xml",
                               ".xml",
                               CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_ARRAYS |
                                   CF_CODEC_SELF_ENCODED | CF_CODEC_COMPACT,
                               xml_decode,
                               cfi_xml_encoder,
                               sizeof(xml_enc),
                               NULL,
                               NULL,
                               NULL,
                               NULL};

#else /* !CF_WITH_EMIT: read only */

const cf_codec cf_codec_xml = {sizeof(cf_codec),
                               "xml",
                               ".xml",
                               CF_CODEC_READ | CF_CODEC_ARRAYS | CF_CODEC_SELF_ENCODED,
                               xml_decode,
                               NULL,
                               0,
                               NULL,
                               NULL,
                               NULL,
                               NULL};

#endif /* CF_WITH_EMIT */

#endif /* CF_WITH_XML */
