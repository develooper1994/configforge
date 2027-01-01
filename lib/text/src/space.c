/*
 * space.c - blanks, comments and line breaks, by syntax. C89.
 */

#include "configforge/cf_text.h"
#include "configforge/cf_port.h"

#include "vector_internal.h"
#include "word_internal.h"

#include <stddef.h>

size_t cf_text_break(unsigned rule, const char* p, const char* end) {
    if ((p == end) || (rule == CF_NL_NONE)) {
        return 0;
    }
    if (*p == '\n') {
        return 1;
    }
    if ((*p == '\r') && (rule != CF_NL_LF)) {
        if (((end - p) >= 2) && (p[1] == '\n')) {
            return 2;
        }
        return (rule == CF_NL_TOML) ? 0 : 1;
    }
    if ((rule == CF_NL_JSON5) && ((end - p) >= 3) && ((unsigned char)p[0] == 0xE2u) &&
        ((unsigned char)p[1] == 0x80u) &&
        (((unsigned char)p[2] == 0xA8u) || ((unsigned char)p[2] == 0xA9u))) {
        return 3;
    }
    return 0;
}

const char* cf_text_eol(unsigned rule, const char* p, const char* end) {
    while ((p < end) && (cf_text_break(rule, p, end) == 0u)) {
        ++p;
    }
    return p;
}

const char* cf_text_blanks(unsigned set, const char* p, const char* end) {
    while ((p < end) &&
           ((*p == ' ') || (*p == '\t') || ((set == CF_BLANK_PROP) && (*p == '\f')) ||
            ((*p == '\r') &&
             ((set == CF_BLANK_INI) ||
              ((set == CF_BLANK_TOML) && ((end - p) >= 2) && (p[1] == '\n')))))) {
        ++p;
    }
    return p;
}

size_t cf_text_trim(const char* p, size_t n, const char** out) {
    const char* end = p + n;

    p = cf_text_blanks(CF_BLANK_INI, p, end);
    while ((end > p) && ((end[-1] == ' ') || (end[-1] == '\t') || (end[-1] == '\r'))) {
        --end;
    }
    *out = p;
    return (size_t)(end - p);
}

cf_bool cf_text_is_ecma_space(cf_u32 cp) {
    return ((cp == 0x0Bu) || (cp == 0x0Cu) || (cp == 0xA0u) || (cp == 0xFEFFu) ||
            (cp == 0x1680u) || ((cp >= 0x2000u) && (cp <= 0x200Au)) ||
            (cp == 0x2028u) || (cp == 0x2029u) || (cp == 0x202Fu) || (cp == 0x205Fu) ||
            (cp == 0x3000u))
               ? CF_TRUE
               : CF_FALSE;
}

int cf_text_comment(const cf_text_syntax* sy, const char** pp, const char* end,
                    const char** bad) {
    const char* p = *pp;

    if (!(sy->flags & CF_SYN_TOML_COMMENT)) {
        *pp = cf_text_eol(sy->rule, p, end);
        return CF_SKIP_OK;
    }
    while ((p < end) && (*p != '\n')) {
        unsigned char c;
        cf_u32        cp;
        size_t        n;

        /* It stops at a backslash too, which is a byte like another here. */
        n = cf_text_plain_ascii(p, (size_t)(end - p), '\\');
        if (n != 0u) {
            p += n;
            continue;
        }
        c = (unsigned char)*p;
        if ((c == '\r') && ((end - p) >= 2) && (p[1] == '\n')) {
            ++p;
            continue;
        }
        if (((c < 0x20u) && (c != '\t')) || (c == 0x7Fu)) {
            *pp = *bad = p;
            return CF_SKIP_CONTROL;
        }
        n = cf_text_utf8_decode(p, end, &cp);
        if (n == 0u) {
            *pp = *bad = p;
            return CF_SKIP_UTF8;
        }
        p += n;
    }
    *pp = p;
    return CF_SKIP_OK;
}

/* Inside a block comment, where only the closing marker and breaks matter. */
static int text_block_comment(unsigned rule, cf_text_track* t, const char** pp,
                              const char* end, const char** bad) {
    const char* p = *pp;

    while (p < end) {
        size_t n;

        if ((*p == '*') && ((end - p) >= 2) && (p[1] == '/')) {
            *pp = p + 2;
            return CF_SKIP_OK;
        }
        n = cf_text_break(rule, p, end);
        if (n != 0u) {
            p += n;
            cf_text_track_line(t, p);
        } else {
            ++p;
        }
    }
    *pp = *bad = end;
    return CF_SKIP_UNCLOSED;
}

#ifdef VECTOR_BYTES
#define SPACE_BLOCK (4u * VECTOR_BYTES)

/* The sixteen bytes at p: *all keeps its ones where they are spaces, tabs and line
   feeds, and each byte of *many is one more where they are line feeds. */
CF_INLINE void space_sixteen(const char* p, vector* all, vector* many) {
    const vector v     = vector_load(p);
    const vector feeds = vector_is(v, 0x0Au);

    *all = vector_and(
        *all, vector_or(feeds, vector_or(vector_is(v, 0x20u), vector_is(v, 0x09u))));
    *many = vector_minus(*many, feeds); /* all ones are -1 */
}

/* Past the blocks of 64 bytes at p that are all spaces, tabs and line feeds. The lines
   are added up in the vectors, and where the last begins is looked for once, at the
   end: both for each sixteen bytes were most of the time of a long run. */
static const char* space_blocks(cf_text_track* t, const char* p, const char* end) {
    unsigned lines = 0u;

    while ((size_t)(end - p) >= SPACE_BLOCK) {
        vector all  = vector_all(0xFFu);
        vector many = vector_all(0u);

        space_sixteen(p, &all, &many);
        space_sixteen(p + VECTOR_BYTES, &all, &many);
        space_sixteen(p + (2u * VECTOR_BYTES), &all, &many);
        space_sixteen(p + (3u * VECTOR_BYTES), &all, &many);
        if (vector_mask(all) != 0xFFFFu) {
            break;
        }
        lines += vector_sum(many);
        p += SPACE_BLOCK;
    }
    if (lines != 0u) {
        const char* at = p;
        unsigned    feeds;

        do {
            at -= VECTOR_BYTES;
            feeds = vector_mask(vector_is(vector_load(at), 0x0Au));
        } while (feeds == 0u);
        t->line += lines;
        t->line_start = &at[vector_last(feeds) + 1u];
    }
    return p;
}
#endif

#if CF_WORD_LITTLE || defined(VECTOR_BYTES)
/* Past the spaces, tabs and line feeds at p, eight at a time and the lines counted:
   simdjson's classes of bytes, in a word for a vector. Up to seven are left. */
static const char* space_words(cf_text_track* t, const char* p, const char* end) {
#ifdef VECTOR_BYTES
    while ((size_t)(end - p) >= VECTOR_BYTES) {
        const vector v     = vector_load(p);
        const vector feeds = vector_is(v, 0x0Au);
        unsigned     lines = vector_mask(feeds);
        unsigned     other =
            0xFFFFu ^ vector_mask(vector_or(
                          feeds, vector_or(vector_is(v, 0x20u), vector_is(v, 0x09u))));
        size_t n = VECTOR_BYTES;

        if (other != 0u) {
            n = vector_first(other);
            lines &= (other - 1u) & ~other; /* those below its first */
        }
        if (lines != 0u) {
            unsigned many = lines - ((lines >> 1) & 0x5555u);

            many = (many & 0x3333u) + ((many >> 2) & 0x3333u);
            many = (many + (many >> 4)) & 0x0F0Fu;
            t->line += (many + (many >> 8)) & 0x1Fu;
            t->line_start = &p[vector_last(lines) + 1u];
        }
        p += n;
        if (n != VECTOR_BYTES) {
            return p;
        }
        if ((size_t)(end - p) >= SPACE_BLOCK) {
#ifdef VECTOR_WIDE
            /* Long by its look: a byte of the next sixteen is asked first. */
            if (((unsigned char)p[VECTOR_BYTES - 1u] <= 0x20u) && vector_wide()) {
                p = cfi_wide_blanks(p, end, &t->line, &t->line_start);
                if ((size_t)(end - p) >= SPACE_BLOCK) {
                    return p;
                }
                continue;
            }
#endif
            p = space_blocks(t, p, end);
        }
    }
#endif
#if CF_WORD_LITTLE
    while ((size_t)(end - p) >= sizeof(cf_u64)) {
        const cf_u64 w = word_load(p);
        cf_u64       other;
        cf_u64       lines;
        size_t       n = sizeof w;

        lines = word_nonzero(w ^ WORD_ALL(0x0Au)) & WORD_TOP;
        other = word_nonzero(w ^ WORD_ALL(0x20u)) & word_nonzero(w ^ WORD_ALL(0x09u)) &
                lines;
        lines ^= WORD_ALL(0x80u);
        if (other != (cf_u64)0) {
            n = word_first(other);
            lines &= (other - (cf_u64)1) & ~other; /* those below its first */
        }
        if (lines != (cf_u64)0) {
            t->line += (unsigned)(((lines >> 7) * WORD_ALL(1u)) >> 56);
            t->line_start = &p[8 - (__builtin_clzll(lines) / 8)];
        }
        p += n;
        if (n != sizeof w) {
            break;
        }
    }
#endif
    return p;
}
#endif

const char* cfi_text_blank_run(cf_text_track* t, const char* p, const char* end) {
#if CF_WORD_LITTLE
    p = space_words(t, p, end);
#endif
    while ((p < end) && ((*p == ' ') || (*p == '\t') || (*p == '\n'))) {
        ++p;
        if (p[-1] == '\n') {
            cf_text_track_line(t, p);
        }
    }
    return p;
}

/* What most often ends white space, a value or a mark: no blank of any set, and
   nothing that begins a comment. */
CF_INLINE cf_bool space_ends(char c) {
    return (((unsigned char)c > 0x20u) && ((unsigned char)c < 0x7Fu) && (c != '/') &&
            (c != '#'))
               ? CF_TRUE
               : CF_FALSE;
}

int cf_text_skip(const cf_text_syntax* sy, cf_text_track* t, const char** pp,
                 const char* end, const char** bad) {
    const char* p = *pp;

#if CF_WORD_LITTLE || defined(VECTOR_BYTES)
    /* Where two bytes in a row are white space, more are likely. */
    if ((sy->rule != CF_NL_NONE) && ((end - p) >= 2) &&
        ((unsigned char)p[0] <= 0x20u) && ((unsigned char)p[1] <= 0x20u)) {
        p = space_words(t, p, end);
    }
#endif
    while ((p < end) && !space_ends(*p)) {
        size_t      n;
        const char* next;

        if (*p == ' ') { /* a blank of every set: the indentation */
            ++p;
            continue;
        }
        n = cf_text_break(sy->rule, p, end);
        if (n != 0u) {
            p += n;
            cf_text_track_line(t, p);
            continue;
        }
        next = cf_text_blanks(sy->blanks, p, end);
        if (next != p) {
            p = next;
            continue;
        }
        if (sy->flags & CF_SYN_SLASH) {
            cf_u32 cp;

            if ((*p == '/') && ((end - p) >= 2) && (p[1] == '/')) {
                p = cf_text_eol(sy->rule, p + 2, end);
                continue;
            }
            if ((*p == '/') && ((end - p) >= 2) && (p[1] == '*')) {
                p += 2;
                if (text_block_comment(sy->rule, t, &p, end, bad) != CF_SKIP_OK) {
                    *pp = p;
                    return CF_SKIP_UNCLOSED;
                }
                continue;
            }
            n = cf_text_utf8_decode(p, end, &cp);
            if ((n != 0u) && cf_text_is_ecma_space(cp)) {
                p += n;
                continue;
            }
        }
        if ((sy->flags & CF_SYN_HASH) && (*p == '#') &&
            (!(sy->flags & CF_SYN_HASH_BLANK) || (p == t->line_start) ||
             (p[-1] == ' ') || (p[-1] == '\t'))) {
            int result = cf_text_comment(sy, &p, end, bad);
            if (result != CF_SKIP_OK) {
                *pp = p;
                return result;
            }
#if CF_WORD_LITTLE || defined(VECTOR_BYTES)
            if (sy->rule != CF_NL_NONE) {
                p = space_words(t, p, end); /* its break, and the lines behind it */
            }
#endif
            continue;
        }
        break;
    }
    *pp = p;
    return CF_SKIP_OK;
}
