/*
 * keyspace.c - the flat key space and the provenance chain. C89.
 */

#include "configforge/cf_keyspace.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

/* cf_candidate reaches a program only through the library's own pointers
   (an entry's chain, cf_diff's callback) and is never allocated or
   indexed by one, so a member is appended and every earlier one keeps
   its offset (Y-41-m, D-249). These hold that rule where it can break:
   the last two members stay last and in this order. cf_keyspace's
   members are internal (D-51, D-88) and get no such check. */
CF_STATIC_ASSERT(offsetof(cf_candidate, origin) > offsetof(cf_candidate, expr_max_ops),
                 candidate_origin_appended);
CF_STATIC_ASSERT(offsetof(cf_candidate, origin) + sizeof(int) <= sizeof(cf_candidate),
                 candidate_origin_last_fits);

/* ================================================================== *
 * Keys
 * ================================================================== */

size_t cf_key_segments(const char* key, size_t len) {
    size_t i;
    size_t n = 1;

    if (!cf_key_valid(key, len)) {
        return 0;
    }
    for (i = 0; i < len; ++i) {
        if (key[i] == '.') {
            ++n;
        }
    }
    return n;
}

int cf_key_cmp(const char* a, size_t alen, const char* b, size_t blen) {
    return cf_cmp_bytes(a, alen, b, blen);
}

const char* cf_outcome_name(cf_outcome o) {
    const char* result;

    switch (o) {
#define CF_OUTCOME_X(sym, name, wins)                                                  \
    case sym:                                                                          \
        result = name;                                                                 \
        break;
#include "configforge/cf_outcome.def"
#undef CF_OUTCOME_X
    default:
        result = "?";
        break;
    }
    return result;
}

/* One row per kind, in the enum's order: the name the report writes and
   the wording a sensitive key's reason takes. */
static const struct {
    const char* name;
    const char* text;
} refusal_rows[] = {{"", ""},
                    {"type", "wrong type"},
                    {"range", "out of range"},
                    {"allowed", "not one of the permitted values"},
                    {"too-short", "too short"},
                    {"too-long", "too long"},
                    {"reference", "a malformed reference"},
                    {"no-value", "a reference names a key with no value"},
                    {"number-range", "a number its type cannot hold"},
                    {"check", "refused by the program"},
                    {"format", "not in its format"},
                    {"step", "not a multiple of its step"}};

const char* cf_refusal_name(cf_refusal k) {
    return ((unsigned)k < (sizeof refusal_rows / sizeof refusal_rows[0]))
               ? refusal_rows[k].name
               : "";
}

const char* cf_refusal_text(cf_refusal k) {
    return ((unsigned)k < (sizeof refusal_rows / sizeof refusal_rows[0]))
               ? refusal_rows[k].text
               : "";
}

cf_bool cf_outcome_can_win(cf_outcome o) {
    cf_bool result;

    switch (o) {
#define CF_OUTCOME_X(sym, name, wins)                                                  \
    case sym:                                                                          \
        result = (wins) ? CF_TRUE : CF_FALSE;                                          \
        break;
#include "configforge/cf_outcome.def"
#undef CF_OUTCOME_X
    default:
        result = CF_FALSE;
        break;
    }
    return result;
}

/* ================================================================== *
 * Key space
 * ================================================================== */

struct cf_cand_rec {
    const char*  key;
    size_t       keylen;
    size_t       seq; /* insertion order, part of the sort key */
    cf_candidate cand;
};

/* A candidate's number literal (D-241), and whether a typed reader gave
   it with the value, or a textual source wrote it as the value's text. */
typedef struct cf_number_lit {
    const char* p;
    cf_bool     typed;
} cf_number_lit;

cf_bool cf_ks_init(cf_keyspace* ks, cf_arena* arena, size_t hint) {
    if (ks == NULL) {
        return CF_FALSE;
    }
    /* Every member defined before anything can fail: a key space whose
       init failed is an empty one that refuses work, never one whose
       fields are whatever the stack held (Valgrind found a refusal that
       read `resolved` uninitialised). */
    (void)memset(ks, 0, sizeof *ks);
    if (arena == NULL) {
        return CF_FALSE;
    }
    if (hint < 16u) {
        hint = 16;
    }
    ks->arena    = arena;
    ks->ncand    = 0;
    ks->ccand    = hint;
    ks->entries  = NULL;
    ks->count    = 0;
    ks->resolved = CF_FALSE;
    ks->cands    = (cf_cand_rec*)cf_arena_alloc(arena, hint * sizeof(cf_cand_rec));
    return (ks->cands != NULL) ? CF_TRUE : CF_FALSE;
}

size_t cfi_ks_key_limit(const cf_keyspace* ks) {
    return ((ks != NULL) && (ks->key_limit != 0u)) ? ks->key_limit
                                                   : ((size_t)CF_KEY_MAX - 1u);
}

void cfi_ks_limits(cf_keyspace* ks, size_t key_limit, size_t text_limit) {
    if (ks != NULL) {
        ks->key_limit  = key_limit;
        ks->text_limit = text_limit;
    }
}

/* `s` as the arena holds it, "" when there is none or no room. */
static const char* refuse_text(const cf_keyspace* ks, const char* s) {
    const char* dup;

    if ((s == NULL) || (s[0] == '\0')) {
        return "";
    }
    dup = cf_arena_dup(ks->arena, s, strlen(s));
    return (dup != NULL) ? dup : "";
}

void cfi_ks_refuse(cf_keyspace* ks, const cf_error* err) {
    cf_error* copy;

    if ((ks == NULL) || (err == NULL) ||
        ((err->code != (int)CF_E_SOURCE) && (err->code != (int)CF_E_KEY) &&
         (err->code != (int)CF_E_CAPABILITY)) ||
        (ks->refusal != NULL) || (ks->arena == NULL)) {
        return;
    }
    copy = (cf_error*)cf_arena_alloc(ks->arena, sizeof(cf_error));
    if (copy == NULL) {
        return;
    }
    /* The arena releases this copy and cannot release a block of its own
       that a long text would take: the texts go into the arena too. */
    (void)memset(copy, 0, sizeof *copy);
    copy->size = sizeof(cf_error);
    /* of a word that is no option too; a part left out of the build says so */
    copy->code =
        (err->code == (int)CF_E_CAPABILITY) ? (int)CF_E_CAPABILITY : (int)CF_E_SOURCE;
    copy->key     = refuse_text(ks, err->key);
    copy->source  = refuse_text(ks, err->source);
    copy->message = refuse_text(ks, err->message);
    cf_error_place_at(copy, err->reason, err->where.line, err->where.col, err->offset);
    ks->refusal = copy;
}

const cf_error* cfi_ks_refusal(const cf_keyspace* ks) {
    return (ks != NULL) ? ks->refusal : NULL;
}

cf_arena* cf_ks_arena(const cf_keyspace* ks) {
    return (ks != NULL) ? ks->arena : NULL;
}

/* The array moved to room for `ncap`. The abandoned block stays in the
   arena, which costs at most the same again and buys a single release
   for the whole space. */
static cf_bool cf_ks_resize(cf_keyspace* ks, size_t ncap) {
    cf_cand_rec* nc =
        (cf_cand_rec*)cf_arena_alloc(ks->arena, ncap * sizeof(cf_cand_rec));
    if (nc == NULL) {
        return CF_FALSE;
    }
    (void)memcpy(nc, ks->cands, ks->ncand * sizeof(cf_cand_rec));
    if (ks->number_text != NULL) {
        cf_number_lit* nl =
            (cf_number_lit*)cf_arena_calloc(ks->arena, ncap * sizeof(cf_number_lit));
        if (nl == NULL) {
            return CF_FALSE;
        }
        (void)memcpy(nl, ks->number_text, ks->ncand * sizeof(cf_number_lit));
        ks->number_text = nl;
    }
    ks->cands = nc;
    ks->ccand = ncap;
    return CF_TRUE;
}

/* Doubling. */
static cf_bool cf_ks_grow(cf_keyspace* ks) {
    return cf_ks_resize(ks, ks->ccand * 2u);
}

/* The most a guess may ask for at once: 2^20 candidates, a few tens of
   megabytes. Beyond it, doubling. */
#define CF_KS_EXPECT_MAX ((size_t)1 << 20)

void cfi_ks_expect(cf_keyspace* ks, size_t more) {
    size_t want;

    if ((ks == NULL) || (ks->cands == NULL) || ks->resolved || (ks->arena == NULL) ||
        cf_arena_is_fixed(ks->arena) || (more == 0u)) {
        return;
    }
    if (more > CF_KS_EXPECT_MAX) {
        more = CF_KS_EXPECT_MAX;
    }
    want = ks->ncand + more;
    if (want > CF_KS_EXPECT_MAX) {
        want = CF_KS_EXPECT_MAX;
    }
    if (want <= ks->ccand) {
        return;
    }
    (void)cf_ks_resize(ks, want); /* refused: the doubling still works */
}

/* About a key a line: the lines that start like a key - not blank, not
   a comment (# ; ! /), not a section header or a brace or bracket on
   its own - are the guess. A count of bytes divided by a typical line
   (32) was tried first and was off by a factor of 5 either way for short
   or long values; every line, comments too, reserved 350 KB for a
   200 KB file holding one key. Minified text is one line and gets the
   doubling it always had. A line count alone is fooled by one multi-line
   string, whose every line starts like a key: a million short lines in
   2 MB reserved 2^20 records, some 90 MB, for one key. No record comes
   from fewer bytes than `k=v` and its line break, so the guess is held
   to one record per CF_KS_MIN_KEY_BYTES of input; a file denser than
   that only doubles a little at the end. */
#define CF_KS_MIN_KEY_BYTES 4

/* A document in braces has a value before each comma, on however many lines it is:
   as many as three looks into it say. Commas in texts make it a little more. */
#define CF_KS_LOOK ((size_t)2048u)

static size_t commas_of(const char* text, size_t n) {
    const size_t look = (n < (3u * CF_KS_LOOK)) ? (n / 3u) : CF_KS_LOOK;
    size_t       seen = 0u;
    size_t       part;
    size_t       i;

    for (part = 0u; part < 3u; ++part) {
        const char* at = &text[(part * (n - look)) / 2u];

        for (i = 0u; i < look; ++i) {
            seen += (at[i] == ',') ? 1u : 0u;
        }
    }
    /* A sixteenth more, for looks that fell where there are few. */
    seen += (seen / 16u) + 1u;
    return (look != 0u) ? (seen * ((n / (3u * look)) + 1u)) : 0u;
}

void cfi_ks_expect_lines(cf_keyspace* ks, const char* text, size_t n) {
    size_t  keys   = 0;
    size_t  i      = 0;
    cf_bool braces = CF_FALSE;

    if ((ks == NULL) || (text == NULL) || (n == 0u)) {
        return;
    }
    /* A small one fits as it is, or is copied once. */
    if ((ks->ncand < ks->ccand) && ((n / 16u) < (ks->ccand - ks->ncand))) {
        return;
    }
    while (i < n) {
        const char  c = text[i];
        const char* line;

        if ((c == '\n') || (c == ' ') || (c == '\t') || (c == '\r')) {
            ++i;
            continue;
        }
        braces = ((i == 0u) && (c == '{')) ? CF_TRUE : braces;
        /* The line's first byte that is no blank tells what it is. */
        if ((c != '#') && (c != ';') && (c != '!') && (c != '/') && (c != '[') &&
            (c != ']') && (c != '{') && (c != '}')) {
            ++keys;
        }
        line = (const char*)memchr(text + i, '\n', n - i);
        i    = (line != NULL) ? ((size_t)(line - text) + 1u) : n;
    }
    if (braces != CF_FALSE) {
        const size_t values = commas_of(text, n);

        keys = (values > keys) ? values : keys;
    }
    if (keys > (n / CF_KS_MIN_KEY_BYTES)) {
        keys = n / CF_KS_MIN_KEY_BYTES;
    }
    cfi_ks_expect(ks, keys);
}

/* These byte strings share the candidate lifetime and do not need separate
   arena alignment. The caller has validated the key and text span. */
static CF_NOINLINE const char* ks_pack_strings(cf_arena* arena, const char* key,
                                               size_t keylen, const cf_value* value,
                                               const char* at, const char** text_copy,
                                               const char** at_copy) {
    const size_t key_size  = keylen + 1u;
    const size_t text_size = (value->type == CF_TYPE_TEXT) ? (value->u.t.n + 1u) : 0u;
    const size_t at_size   = (at != NULL) ? (strlen(at) + 1u) : 0u;
    const size_t room      = (size_t)-1 - key_size;
    size_t       tail      = key_size;
    char*        block;

    if ((text_size > room) || (at_size > (room - text_size))) {
        /* Retain the arena's sticky refusal for an unrepresentable request. */
        (void)cf_arena_alloc(arena, (size_t)-1);
        return NULL;
    }
    block = cfi_arena_bytes(arena, key_size + text_size + at_size);
    if (block == NULL) {
        return NULL;
    }
    (void)memcpy(block, key, keylen);
    block[keylen] = '\0';
    if (text_size != 0u) {
        if (text_size > 1u) {
            (void)memcpy(&block[tail], value->u.t.p, text_size - 1u);
        }
        block[(tail + text_size) - 1u] = '\0';
        *text_copy                     = &block[tail];
        tail += text_size;
    }
    if (at_size != 0u) {
        (void)memcpy(&block[tail], at, at_size);
        *at_copy = &block[tail];
    }
    return block;
}

/* The candidate; `kept`: the key is valid, and it and a text stay as long as the key
   space does. */
static cf_bool cf_ks_push_as(cf_keyspace* ks, const char* key, size_t keylen,
                             int source, const cf_value* value, const char* at,
                             cf_outcome outcome, const char* reason, unsigned flags,
                             cf_bool kept) {
    cf_cand_rec* r;
    const char*  k;
    const char*  packed_text = NULL;
    const char*  packed_at   = NULL;
    cf_bool      packed;

    /* cands is NULL when init could not allocate, which happens in a
       fixed arena that is simply too small. A caller that ignored the
       init result must not be rewarded with a crash. */
    if ((ks == NULL) || (value == NULL) || ks->resolved || (ks->cands == NULL)) {
        return CF_FALSE;
    }
    if ((kept == CF_FALSE) ? !cfi_key_valid_n(key, keylen, cfi_ks_key_limit(ks))
                           : (keylen > cfi_ks_key_limit(ks))) {
        return CF_FALSE;
    }
    if ((ks->ncand == ks->ccand) && !cf_ks_grow(ks)) {
        return CF_FALSE;
    }
    /* Custom/dynamic allocators keep the original individual request
       sizes and order. Invalid text also retains the original path. */
    packed = CF_FALSE;
    if ((kept == CF_FALSE) && ((at != NULL) || (value->type == CF_TYPE_TEXT)) &&
        (cf_arena_is_fixed(ks->arena) == CF_TRUE) &&
        ((value->type != CF_TYPE_TEXT) ||
         ((value->u.t.p != NULL) && (value->u.t.n != (size_t)-1)))) {
        packed = CF_TRUE;
    }
    if (packed == CF_TRUE) {
        k = ks_pack_strings(ks->arena, key, keylen, value, at, &packed_text,
                            &packed_at);
    } else if (kept == CF_TRUE) {
        k = key;
    } else {
        k = cf_arena_dup(ks->arena, key, keylen);
    }
    if (k == NULL) {
        return CF_FALSE;
    }

    r         = &ks->cands[ks->ncand];
    r->key    = k;
    r->keylen = keylen;
    r->seq    = ks->ncand;

    r->cand.source       = source;
    r->cand.flags        = flags;
    r->cand.expr_max_ops = 0;
    r->cand.origin       = ks->loading;
    if (ks->expr_on && ((flags & CF_CAND_AUTHORED) != 0u)) {
        r->cand.flags |= CF_CAND_EXPR;
        r->cand.expr_max_ops = ks->expr_max_ops;
    }
    r->cand.value   = *value;
    r->cand.at      = NULL;
    r->cand.outcome = outcome;
    r->cand.reason  = reason;
    r->cand.written = NULL;
    r->cand.next    = NULL;

    if (packed == CF_TRUE) {
        if (packed_text != NULL) {
            r->cand.value.u.t.p = packed_text;
        }
        r->cand.at = packed_at;
    } else if (kept == CF_FALSE) {
        /* Text is copied so the caller's buffer need not outlive the call. */
        if (value->type == CF_TYPE_TEXT) {
            const char* p = cf_arena_dup(ks->arena, value->u.t.p, value->u.t.n);
            if (p == NULL) {
                return CF_FALSE;
            }
            r->cand.value.u.t.p = p;
        }
        if (at != NULL) {
            r->cand.at = cf_arena_dup(ks->arena, at, strlen(at));
            if (r->cand.at == NULL) {
                return CF_FALSE;
            }
        }
    } else {
        /* the texts are where they stay */
    }
    ++ks->ncand;
    return CF_TRUE;
}

static cf_bool cf_ks_push(cf_keyspace* ks, const char* key, size_t keylen, int source,
                          const cf_value* value, const char* at, cf_outcome outcome,
                          const char* reason, unsigned flags) {
    return cf_ks_push_as(ks, key, keylen, source, value, at, outcome, reason, flags,
                         CF_FALSE);
}

cf_bool cfi_ks_add_kept_default(cf_keyspace* ks, const char* key, size_t keylen,
                                int source, const cf_value* value) {
    return cf_ks_push_as(ks, key, keylen, source, value, NULL, CF_OUT_PENDING, NULL,
                         CF_CAND_DEFAULT, CF_TRUE);
}

cf_bool cf_ks_add(cf_keyspace* ks, const char* key, size_t keylen, int source,
                  const cf_value* value, const char* at) {
    return cf_ks_push(ks, key, keylen, source, value, at, CF_OUT_PENDING, NULL, 0u);
}

cf_bool cfi_ks_add_array_count(cf_keyspace* ks, const char* key, size_t keylen,
                               int source, const cf_value* value) {
    return cf_ks_push(ks, key, keylen, source, value, NULL, CF_OUT_PENDING, NULL,
                      CFI_CAND_ARRAY_COUNT);
}

cf_bool cf_ks_add_text(cf_keyspace* ks, const char* key, size_t keylen, int source,
                       const char* text, size_t textlen, const char* at) {
    cf_value v;

    if (text == NULL) {
        return CF_FALSE;
    }
    cf_value_text(&v, text, textlen);
    if (!cf_ks_push(ks, key, keylen, source, &v, at, CF_OUT_PENDING, NULL,
                    CF_CAND_TEXTUAL | CF_CAND_AUTHORED)) {
        return CF_FALSE;
    }
    /* A text that becomes a number is that number's literal: the copy the
       candidate holds, no second one (D-241). */
    if (ks->number_text != NULL) {
        const cf_candidate* c                 = &ks->cands[ks->ncand - 1u].cand;
        ks->number_text[ks->ncand - 1u].p     = c->value.u.t.p;
        ks->number_text[ks->ncand - 1u].typed = CF_FALSE;
    }
    return CF_TRUE;
}

cf_bool cfi_ks_keep_numbers(cf_keyspace* ks) {
    if ((ks == NULL) || (ks->cands == NULL)) {
        return CF_FALSE;
    }
    if (ks->number_text == NULL) {
        ks->number_text = (cf_number_lit*)cf_arena_calloc(
            ks->arena, ks->ccand * sizeof(cf_number_lit));
    }
    return (ks->number_text != NULL) ? CF_TRUE : CF_FALSE;
}

cf_bool cfi_ks_add_number(cf_keyspace* ks, const char* key, size_t keylen, int source,
                          const cf_value* value, const char* text, size_t len,
                          const char* at) {
    if (value->type == CF_TYPE_TEXT) {
        /* Past the range: the value is the literal, and no reference. */
        return cf_ks_push(ks, key, keylen, source, value, at, CF_OUT_PENDING, NULL,
                          CF_CAND_NUMBER_TEXT);
    }
    if (!cf_ks_add_authored(ks, key, keylen, source, value, at)) {
        return CF_FALSE;
    }
    if ((ks->number_text != NULL) && (text != NULL)) {
        const char* p = cf_arena_dup(ks->arena, text, len);
        if (p == NULL) {
            return CF_FALSE;
        }
        ks->number_text[ks->ncand - 1u].p     = p;
        ks->number_text[ks->ncand - 1u].typed = CF_TRUE;
    }
    return CF_TRUE;
}

cf_bool cf_ks_add_authored(cf_keyspace* ks, const char* key, size_t keylen, int source,
                           const cf_value* value, const char* at) {
    return cf_ks_push(ks, key, keylen, source, value, at, CF_OUT_PENDING, NULL,
                      CF_CAND_AUTHORED);
}

cf_bool cf_ks_add_default(cf_keyspace* ks, const char* key, size_t keylen, int source,
                          const cf_value* value) {
    return cf_ks_push(ks, key, keylen, source, value, NULL, CF_OUT_PENDING, NULL,
                      CF_CAND_DEFAULT);
}

static cf_bool cf_ks_remember_original(cf_keyspace* ks, size_t index, const char* key) {
    if (index >= ks->original_capacity) {
        const char** originals;
        if (ks->ccand > ((size_t)-1 / sizeof *originals)) {
            return CF_FALSE;
        }
        originals =
            (const char**)cf_arena_calloc(ks->arena, ks->ccand * sizeof *originals);
        if (originals == NULL) {
            return CF_FALSE;
        }
        if (ks->original_capacity != 0u) {
            (void)memcpy((void*)originals, (const void*)ks->original_keys,
                         ks->original_capacity * sizeof *originals);
        }
        ks->original_keys     = originals;
        ks->original_capacity = ks->ccand;
    }
    if (ks->original_keys[index] == NULL) {
        ks->original_keys[index] = key;
    }
    return CF_TRUE;
}

static cf_bool cf_ks_rename_impl(cf_keyspace* ks, const char* from, size_t fromlen,
                                 const char* to, size_t tolen, cf_bool members,
                                 cf_ks_convert_fn conv, void* ctx) {
    size_t i;
    size_t n;

    if ((ks == NULL) || ks->resolved || (ks->cands == NULL) ||
        !cfi_key_valid_n(to, tolen, cfi_ks_key_limit(ks))) {
        return CF_FALSE;
    }
    n = ks->ncand; /* what is there now: the copies are not copied again */
    for (i = 0; i < n; ++i) {
        cf_candidate c;
        size_t       len;
        char*        at;
        char         stack[CF_KEY_MAX];
        char*        target       = stack;
        const char*  original     = ks->cands[i].key;
        size_t       original_len = ks->cands[i].keylen;
        size_t       target_len;
        cf_bool      converted;
        const char*  how;
        const char*  tail;

        if ((original_len < fromlen) || (memcmp(original, from, fromlen) != 0) ||
            ((original_len != fromlen) && (!members || (original[fromlen] != '.'))) ||
            ((ks->cands[i].cand.flags & CF_CAND_RENAMED) != 0u)) {
            continue;
        }
        target_len = tolen + (original_len - fromlen);
        if (target_len > cfi_ks_key_limit(ks)) {
            return CF_FALSE;
        }
        if (target_len >= sizeof stack) {
            /* Only where the mode lets a key outgrow the build's buffer. */
            target = (char*)cf_arena_alloc(ks->arena, target_len + 1u);
            if (target == NULL) {
                return CF_FALSE;
            }
        }
        (void)cf_fmt(target, target_len + 1u, "%S%S", to, tolen, original + fromlen,
                     original_len - fromlen);
        c         = ks->cands[i].cand; /* a copy: pushing may move the array */
        converted = CF_FALSE;
        if (conv != NULL) {
            int verdict = conv(ctx, &c);
            if (verdict == CF_KS_CONV_FAIL) {
                return CF_FALSE;
            }
            if (verdict == CF_KS_CONV_SKIP) {
                continue;
            }
            converted = CF_TRUE;
        }
        how  = converted ? "from" : "as";
        tail = converted ? ", converted" : "";
        len  = cf_fmt(NULL, 0, "%s%s(%s %S%s)", (c.at != NULL) ? c.at : "",
                      (c.at != NULL) ? " " : "", how, original, original_len, tail);
        at   = (char*)cf_arena_alloc(ks->arena, len + 1u);
        if (at == NULL) {
            return CF_FALSE;
        }
        (void)cf_fmt(at, len + 1u, "%s%s(%s %S%s)", (c.at != NULL) ? c.at : "",
                     (c.at != NULL) ? " " : "", how, original, original_len, tail);
        if (!cf_ks_push(ks, target, target_len, c.source, &c.value, at, c.outcome,
                        c.reason, c.flags | CF_CAND_RENAMED)) {
            return CF_FALSE;
        }
        if (members && !cf_ks_remember_original(ks, ks->ncand - 1u, original)) {
            return CF_FALSE;
        }
        ks->cands[ks->ncand - 1u].cand.written      = c.written;
        ks->cands[ks->ncand - 1u].cand.expr_max_ops = c.expr_max_ops;
        ks->cands[ks->ncand - 1u].cand.origin       = c.origin; /* the same source's */
    }
    return CF_TRUE;
}

cf_bool cf_ks_rename(cf_keyspace* ks, const char* from, size_t fromlen, const char* to,
                     size_t tolen) {
    return cf_ks_rename_impl(ks, from, fromlen, to, tolen, CF_FALSE, NULL, NULL);
}

cf_bool cf_ks_rename_with(cf_keyspace* ks, const char* from, size_t fromlen,
                          const char* to, size_t tolen, cf_ks_convert_fn conv,
                          void* ctx) {
    return cf_ks_rename_impl(ks, from, fromlen, to, tolen, CF_FALSE, conv, ctx);
}

cf_bool cf_ks_rename_list(cf_keyspace* ks, const char* from, size_t fromlen,
                          const char* to, size_t tolen) {
    return cf_ks_rename_impl(ks, from, fromlen, to, tolen, CF_TRUE, NULL, NULL);
}

cf_bool cf_ks_add_candidate(cf_keyspace* ks, const char* key, size_t keylen,
                            const cf_candidate* c) {
    const char* written = NULL;
    unsigned    flags;

    if ((c == NULL) || (ks == NULL)) {
        return CF_FALSE;
    }
    flags = c->flags & (CF_CAND_TEXTUAL | CF_CAND_DEFAULT | CF_CAND_RESOLVED |
                        CF_CAND_PINNED | CF_CAND_EXPR | CF_CAND_NUMBER_TEXT |
                        CFI_CAND_ARRAY_COUNT | CFI_CAND_PLACED);
    /* One refused for its references has not been read through: the copy
       is read, and refused, again. */
    if (CF_CAND_REFUSAL(c) == CF_REFUSAL_REFERENCE) {
        flags |= CF_CAND_AUTHORED;
    }
    /* The text first: the candidate is added only once everything it
       carries has room, so a refusal leaves the key space as it was. */
    if (c->written != NULL) {
        written = cf_arena_dup(ks->arena, c->written, strlen(c->written));
        if (written == NULL) {
            return CF_FALSE;
        }
    }
    if (!cf_ks_push(ks, key, keylen, c->source, &c->value, c->at, CF_OUT_PENDING, NULL,
                    flags)) {
        return CF_FALSE;
    }
    ks->cands[ks->ncand - 1u].cand.written = written;
    /* The bound of the source that wrote it, whichever source came last. */
    ks->cands[ks->ncand - 1u].cand.expr_max_ops = c->expr_max_ops;
    return CF_TRUE;
}

cf_bool cf_ks_add_resolved(cf_keyspace* ks, const char* key, size_t keylen, int source,
                           const cf_value* value, const char* at) {
    return cf_ks_push(ks, key, keylen, source, value, at, CF_OUT_PENDING, NULL,
                      CF_CAND_RESOLVED);
}

cf_bool cfi_ks_add_pinned(cf_keyspace* ks, const char* key, size_t keylen, int source,
                          const cf_value* value) {
    return cf_ks_push(ks, key, keylen, source, value, NULL, CF_OUT_PENDING, NULL,
                      CF_CAND_RESOLVED | CF_CAND_PINNED);
}

const char* cf_ks_original_key(const cf_keyspace* ks, const cf_candidate* c) {
    const char*        first;
    const char*        at;
    size_t             off;
    const cf_cand_rec* r;
    if ((ks == NULL) || (c == NULL) || (ks->original_keys == NULL) ||
        (ks->cands == NULL) || (ks->ncand == 0u)) {
        return NULL;
    }
    /* c is the member of one of this space's records: found as an
       element of the array - its distance from the first record's member
       a whole number of records, and inside the array - rather than
       computed back from the member, so a candidate of another space is
       refused instead of read through. In constant time: report.c asks
       for every candidate. */
    first = (const char*)&ks->cands[0].cand;
    at    = (const char*)c;
    if (at < first) {
        return NULL;
    }
    off = (size_t)(at - first);
    if (((off % sizeof(cf_cand_rec)) != 0u) ||
        ((off / sizeof(cf_cand_rec)) >= ks->ncand)) {
        return NULL;
    }
    r = &ks->cands[off / sizeof(cf_cand_rec)];
    return (r->seq < ks->original_capacity) ? ks->original_keys[r->seq] : NULL;
}

/* The record `c` is the member of, found as cf_ks_original_key finds it:
   NULL for a candidate of another space. */
static const cf_cand_rec* ks_rec_of(const cf_keyspace* ks, const cf_candidate* c) {
    const char* first;
    const char* at;
    size_t      off;

    if ((ks == NULL) || (c == NULL) || (ks->cands == NULL) || (ks->ncand == 0u)) {
        return NULL;
    }
    first = (const char*)&ks->cands[0].cand;
    at    = (const char*)c;
    if (at < first) {
        return NULL;
    }
    off = (size_t)(at - first);
    if (((off % sizeof(cf_cand_rec)) != 0u) ||
        ((off / sizeof(cf_cand_rec)) >= ks->ncand)) {
        return NULL;
    }
    return &ks->cands[off / sizeof(cf_cand_rec)];
}

const char* cfi_ks_number_text(const cf_keyspace* ks, const cf_candidate* c,
                               cf_bool* typed) {
    const cf_cand_rec* r =
        ((ks != NULL) && (ks->number_text != NULL)) ? ks_rec_of(ks, c) : NULL;

    if ((r == NULL) || (r->seq >= ks->ncand)) {
        return NULL;
    }
    if (typed != NULL) {
        *typed = ks->number_text[r->seq].typed;
    }
    return ks->number_text[r->seq].p;
}

cf_bool cfi_ks_set_number_text(cf_keyspace* ks, const cf_candidate* c, const char* text,
                               size_t len) {
    const cf_cand_rec* r =
        ((ks != NULL) && (ks->number_text != NULL)) ? ks_rec_of(ks, c) : NULL;
    const char* p;

    if ((r == NULL) || (r->seq >= ks->ncand)) {
        return CF_FALSE;
    }
    p = cf_arena_dup(ks->arena, text, len);
    if (p == NULL) {
        return CF_FALSE;
    }
    ks->number_text[r->seq].p     = p;
    ks->number_text[r->seq].typed = CF_TRUE;
    return CF_TRUE;
}

cf_bool cf_ks_replay(cf_keyspace* ks, const cf_keyspace* base) {
    size_t i;
    if ((ks == NULL) || (base == NULL) || !base->resolved) {
        return CF_FALSE;
    }
    ks->expr_eval    = base->expr_eval;
    ks->expr_max_ops = base->expr_max_ops;
    for (i = 0; i < base->ncand; ++i) {
        const cf_cand_rec* r        = &base->cands[i];
        const char*        original = cf_ks_original_key(base, &r->cand);
        const char*        key      = (original != NULL) ? original : r->key;
        if ((r->cand.flags & (CF_CAND_RENAMED | CF_CAND_LIST_RESULT)) != 0u) {
            continue;
        }
        if (!cf_ks_add_candidate(ks, key, strlen(key), &r->cand)) {
            return CF_FALSE;
        }
        /* The literal goes with its candidate: copied, as the base may
           be freed first (D-241). */
        if ((ks->number_text != NULL) && (base->number_text != NULL) &&
            (r->seq < base->ncand) && (base->number_text[r->seq].p != NULL)) {
            const char* p = cf_arena_dup(ks->arena, base->number_text[r->seq].p,
                                         strlen(base->number_text[r->seq].p));
            if (p == NULL) {
                return CF_FALSE;
            }
            ks->number_text[ks->ncand - 1u].p     = p;
            ks->number_text[ks->ncand - 1u].typed = base->number_text[r->seq].typed;
        }
        /* Replayed as a source, it is that source's; otherwise it keeps
           the origin it had, for cfi_ks_map_origins to renumber. */
        if (ks->loading == 0) {
            ks->cands[ks->ncand - 1u].cand.origin = r->cand.origin;
        }
        /* A losing template was never expanded. Only resolved values
           are frozen; a template that becomes selected must still run. */
        if ((r->cand.flags & CF_CAND_TEMPLATE) != 0u) {
            ks->cands[ks->ncand - 1u].cand.flags |= CF_CAND_AUTHORED | CF_CAND_TEMPLATE;
        }
    }
    return CF_TRUE;
}

void cfi_ks_map_origins(cf_keyspace* ks, const int* map, size_t n) {
    size_t i;

    for (i = 0; i < ks->ncand; ++i) {
        int origin = ks->cands[i].cand.origin;

        if (origin > 0) {
            ks->cands[i].cand.origin = ((size_t)origin <= n) ? map[origin - 1] : 0;
        }
    }
}

/* An error that names a key or a place, held to the sizing mode: MANUAL
   as cf_error_set always cut it, SEMI and DYNAMIC with each text allowed the
   mode's cap, so that a key the mode let in is kept whole. */
static cf_bool ks_fail(const cf_keyspace* ks, cf_error* err, cf_code code,
                       const char* key, const char* at, const char* text) {
    if (ks->key_limit == 0u) {
        return cf_error_set(err, code, key, at, "%s", text);
    }
    return cf_error_set_long(err, code, key, at,
                             (ks->key_limit == (size_t)-1) ? 0u : ks->key_limit, "%s",
                             text);
}

cf_bool cf_ks_append_list(cf_keyspace* ks, const char* key, size_t keylen,
                          const cf_list_part* parts, size_t count,
                          const cf_candidate* result, cf_error* err) {
    size_t i;
    size_t j;
    char   stack[CF_KEY_MAX];
    char*  renamed = stack;
    size_t room    = sizeof stack;
    size_t n;
    /* ".", an index of up to twenty digits, or ".count": where the mode
       lets a key outgrow the build's buffer, the room for it. */
    if (((keylen + 22u) >= room) && (cfi_ks_key_limit(ks) >= room)) {
        renamed = (char*)cf_arena_alloc(ks->arena, keylen + 23u);
        if (renamed == NULL) {
            return ks_fail(ks, err, CF_E_MEMORY, key, NULL,
                           "no room for appended list keys");
        }
        room = keylen + 23u;
    }
    for (i = 0; i < ks->ncand; ++i) {
        cf_cand_rec* r = &ks->cands[i];
        cf_i64       index;
        cf_value     number;
        if ((r->keylen <= (keylen + 1u)) || (r->key[keylen] != '.') ||
            (memcmp(r->key, key, keylen) != 0) ||
            !cf_is_digit((unsigned char)r->key[keylen + 1u])) {
            continue;
        }
        for (j = 0; (j < count) && ((parts[j].source != r->cand.source) ||
                                    (parts[j].origin != r->cand.origin));
             ++j) {
        }
        if (j == count) {
            continue; /* no local count: an explicit final-index patch */
        }
        if (!cf_value_from_text(CF_TYPE_INT, r->key + keylen + 1,
                                r->keylen - keylen - 1u, &number)) {
            return ks_fail(ks, err, CF_E_KEY, r->key, r->cand.at,
                           "list index is not a nonnegative integer");
        }
        index = number.u.i;
        if (!parts[j].included || (index >= parts[j].length)) {
            if (cf_outcome_can_win(r->cand.outcome) != CF_FALSE) {
                r->cand.outcome = CF_OUT_TRUNCATED;
                r->cand.reason =
                    "outside the source-local list or below a resolved snapshot";
            }
        }
        if (parts[j].included && (index < parts[j].length) && (parts[j].offset != 0)) {
            if (index > (CF_I64_MAX - parts[j].offset)) {
                return ks_fail(ks, err, CF_E_KEY, r->key, r->cand.at,
                               "appended list index overflows");
            }
            n = cf_fmt(renamed, room, "%S.%I", key, keylen, index + parts[j].offset);
            if ((n >= room) || (n > cfi_ks_key_limit(ks))) {
                return ks_fail(ks, err, CF_E_KEY, r->key, r->cand.at,
                               "appended list index exceeds the key limit");
            }
            if (!cf_ks_remember_original(ks, i, r->key)) {
                return ks_fail(ks, err, CF_E_MEMORY, key, NULL,
                               "no room for original list keys");
            }
            r->key = cf_arena_dup(ks->arena, renamed, n);
            if (r->key == NULL) {
                return ks_fail(ks, err, CF_E_MEMORY, key, NULL,
                               "no room for appended list keys");
            }
            r->keylen = n;
        }
    }
    ks->resolved = CF_FALSE;
    if (result == NULL) {
        return CF_TRUE;
    }
    n = cf_fmt(renamed, room, "%S.count", key, keylen);
    if ((n >= room) || (n > cfi_ks_key_limit(ks)) ||
        !cf_ks_push(ks, renamed, n, result->source, &result->value, result->at,
                    CF_OUT_PENDING,
                    "appended permitted source lists, lowest precedence first",
                    (result->flags & (CF_CAND_DEFAULT | CF_CAND_PINNED)) |
                        CF_CAND_LIST_RESULT)) {
        return ks_fail(ks, err, CF_E_MEMORY, key, NULL,
                       "no room for appended list count");
    }
    return CF_TRUE;
}

cf_bool cf_ks_reject(cf_keyspace* ks, const char* key, size_t keylen, int source,
                     const cf_value* value, const char* at, const char* reason) {
    return cf_ks_push(ks, key, keylen, source, value, at, CF_OUT_REJECTED, reason, 0u);
}

/* ------------------------------------------------------------------ *
 * Sorting
 *
 * Bottom-up merge sort over an array of pointers.
 *
 * Merge sort rather than quicksort because the worst case is
 * O(n log n) rather than O(n squared), and a configuration file is
 * exactly the kind of input that arrives already sorted or reversed.
 * Bottom-up rather than recursive because there is no stack depth to
 * bound. Pointers rather than records because the scratch array is
 * then one word per candidate instead of a full record.
 *
 * The sequence number is part of the comparison, so the order is
 * total and the sort does not have to be stable to be reproducible.
 * ------------------------------------------------------------------ */

static int cand_cmp(const cf_cand_rec* a, const cf_cand_rec* b) {
    int r = cf_cmp_bytes(a->key, a->keylen, b->key, b->keylen);

    if (r != 0) {
        return r;
    }
    if (((a->cand.flags ^ b->cand.flags) & CF_CAND_PINNED) != 0u) {
        return ((a->cand.flags & CF_CAND_PINNED) != 0u) ? -1 : 1;
    }
    if (a->cand.source != b->cand.source) {
        return (a->cand.source < b->cand.source) ? -1 : 1;
    }
    /* Within one source a value written under a key's old name loses to
       one written under the new, wherever each appears. */
    if (((a->cand.flags ^ b->cand.flags) & CF_CAND_RENAMED) != 0u) {
        return ((a->cand.flags & CF_CAND_RENAMED) != 0u) ? 1 : -1;
    }
    /* Descending, so that within one source the *later* occurrence wins.
       That is the convention everywhere a source can repeat a key: a
       command line where --port=1 --port=2 gives 2, an INI file where
       the second assignment wins, a drop-in directory where 90-site
       overrides 10-base. Ascending looked natural and made a response
       file beat the arguments typed after it. */
    if (a->seq != b->seq) {
        return (a->seq > b->seq) ? -1 : 1;
    }
    return 0;
}

const cf_candidate* cfi_ks_leading(const cf_keyspace* ks, const char* key,
                                   size_t keylen, cf_bool nullable) {
    const cf_cand_rec* best = NULL;
    size_t             i;

    for (i = 0; i < ks->ncand; ++i) {
        const cf_cand_rec* r = &ks->cands[i];

        if ((r->keylen == keylen) && (memcmp(r->key, key, keylen) == 0) &&
            cf_outcome_can_win(r->cand.outcome) &&
            ((nullable == CF_FALSE) || (r->cand.value.type != CF_TYPE_NULL)) &&
            ((best == NULL) || (cand_cmp(r, best) < 0))) {
            best = r;
        }
    }
    return (best != NULL) ? &best->cand : NULL;
}

static cf_bool cand_ordered(const cf_cand_rec* a, const cf_cand_rec* b,
                            cf_bool by_position) {
    if (by_position == CF_TRUE) {
        return (a->seq <= b->seq) ? CF_TRUE : CF_FALSE;
    }
    return (cand_cmp(a, b) <= 0) ? CF_TRUE : CF_FALSE;
}

static void cand_merge(cf_cand_rec** src, cf_cand_rec** dst, size_t lo, size_t mid,
                       size_t hi, cf_bool by_position) {
    size_t i = lo, j = mid, k = lo;

    /* Two halves already in order, as a file with its names in order and the
       elements of an array are for the most part, are copied. */
    if ((mid < hi) && (cand_ordered(src[mid - 1u], src[mid], by_position) == CF_TRUE)) {
        (void)memcpy((void*)&dst[lo], (const void*)&src[lo], (hi - lo) * sizeof *dst);
        return;
    }
    while ((i < mid) && (j < hi)) {
        if (cand_ordered(src[i], src[j], by_position) == CF_TRUE) {
            dst[k++] = src[i++];
        } else {
            dst[k++] = src[j++];
        }
    }
    while (i < mid) {
        dst[k++] = src[i++];
    }
    while (j < hi) {
        dst[k++] = src[j++];
    }
}

static cf_cand_rec** cand_buffer(cf_arena* ar, size_t n) {
    return (cf_cand_rec**)cf_arena_alloc(ar, n * sizeof(cf_cand_rec*));
}

/* Sorts through two caller buffers of n pointers each and returns the one
   that holds the result; the other is left free for the caller. */
static cf_cand_rec** cand_sort(cf_cand_rec** first, cf_cand_rec** second,
                               cf_cand_rec* recs, size_t n, cf_bool by_position) {
    cf_cand_rec** a = first;
    cf_cand_rec** b = second;
    size_t        width;
    size_t        i;
    size_t        run = n; /* where what is in order to the end begins: the defaults */

    for (i = 0; i < n; ++i) {
        a[i] = &recs[i];
    }
    while ((run > 1u) &&
           (cand_ordered(a[run - 2u], a[run - 1u], by_position) == CF_TRUE)) {
        --run;
    }
    if (run <= 1u) {
        return a;
    }
    --run;
    /* What is before it by itself, and then the two. */
    for (width = 1; width < run; width *= 2u) {
        cf_cand_rec** tmp;
        for (i = 0; i < run; i += 2u * width) {
            size_t mid = ((i + width) < run) ? (i + width) : run;
            size_t hi  = ((i + (2u * width)) < run) ? (i + (2u * width)) : run;
            cand_merge(a, b, i, mid, hi, by_position);
        }
        tmp = a;
        a   = b;
        b   = tmp;
    }
    for (i = run; i < n; ++i) {
        a[i] = &recs[i];
    }
    cand_merge(a, b, 0, run, n, by_position);
    return b;
}

#if CF_WITH_TOML
void cfi_ks_mark_order(cf_keyspace* ks, size_t first, size_t offset) {
    size_t i;

    for (i = first; i < ks->ncand; ++i) {
        ks->cands[i].seq = offset;
    }
}

/* Ties keep physical order (including a nested read's already ordered
   output). Always restore insertion indices, including when a decoder
   or the sorter refuses. */
cf_bool cfi_ks_finish_order(cf_keyspace* ks, size_t first, size_t end, cf_bool commit) {
    cf_bool       ok = CF_TRUE;
    size_t        i;
    cf_cand_rec** sorted = NULL;

    if (commit == CF_TRUE) {
        for (i = first + 1u; i < end; ++i) {
            if (ks->cands[i - 1u].seq > ks->cands[i].seq) {
                cf_cand_rec** one = cand_buffer(ks->arena, end - first);
                cf_cand_rec** two = cand_buffer(ks->arena, end - first);
                if ((one != NULL) && (two != NULL)) {
                    sorted =
                        cand_sort(one, two, &ks->cands[first], end - first, CF_TRUE);
                }
                if (sorted == NULL) {
                    ok = CF_FALSE;
                }
                break;
            }
        }
    }
    if (sorted == NULL) {
        for (i = first; i < end; ++i) {
            ks->cands[i].seq = i;
        }
    } else {
        for (i = first; i < end; ++i) {
            sorted[i - first]->seq = i;
        }
        for (i = first; i < end; ++i) {
            while (ks->cands[i].seq != i) {
                size_t      dest = ks->cands[i].seq;
                cf_cand_rec item = ks->cands[i];
                ks->cands[i]     = ks->cands[dest];
                ks->cands[dest]  = item;
                /* A number's text is found by its candidate's place. */
                if (ks->number_text != NULL) {
                    const cf_number_lit lit = ks->number_text[i];
                    ks->number_text[i]      = ks->number_text[dest];
                    ks->number_text[dest]   = lit;
                }
            }
        }
    }
    return ok;
}
#endif

/* ------------------------------------------------------------------ *
 * Resolution
 * ------------------------------------------------------------------ */

size_t cf_ks_candidate_count(const cf_keyspace* ks) {
    return (ks != NULL) ? ks->ncand : 0;
}

cf_bool cf_ks_resolve(cf_keyspace* ks) {
    cf_cand_rec** sorted = NULL;
    cf_cand_rec** groups;
    cf_cand_rec** spare;
    size_t        i;
    size_t        distinct;

    if ((ks == NULL) || ks->resolved) {
        return (ks != NULL) ? CF_TRUE : CF_FALSE;
    }
    ks->resolved = CF_TRUE;
    if (ks->ncand == 0u) {
        ks->entries = NULL;
        ks->count   = 0;
        return CF_TRUE;
    }

    groups = cand_buffer(ks->arena, ks->ncand);
    spare  = cand_buffer(ks->arena, ks->ncand);
    if ((groups != NULL) && (spare != NULL)) {
        sorted = cand_sort(groups, spare, ks->cands, ks->ncand, CF_FALSE);
        if (sorted == groups) {
            groups = spare;
        }
    }
    if (sorted == NULL) {
        /* Reported rather than swallowed. This used to set the count to
           zero and return void, so a caller out of arena got a
           configuration with no keys in it and no way to find out - a
           device would have booted with every value at its default and
           nothing to say why. A function that can fail does not return
           void. */
        ks->count = 0;
        return CF_FALSE;
    }

    /* The inactive merge-sort buffer is already allocated. Remember the
       first candidate of each group so resolution need not read its key
       bytes a second time. The sorted pointers are all distinct. */
    distinct  = 1;
    groups[0] = sorted[0];
    for (i = 1; i < ks->ncand; ++i) {
        if (cf_cmp_bytes(sorted[i - 1u]->key, sorted[i - 1u]->keylen, sorted[i]->key,
                         sorted[i]->keylen) != 0) {
            groups[distinct] = sorted[i];
            ++distinct;
        }
    }

    /* Allocated at exactly the size needed, because the count is known
       before anything is written. */
    ks->entries = (cf_entry*)cf_arena_alloc(ks->arena, distinct * sizeof(cf_entry));
    if (ks->entries == NULL) {
        ks->count = 0;
        return CF_FALSE;
    }
    ks->count = distinct;

    {
        size_t e = 0;
        i        = 0;
        while (i < ks->ncand) {
            size_t        j      = i;
            cf_candidate* head   = NULL;
            cf_candidate* tail   = NULL;
            cf_candidate* chosen = NULL;

            /* The final group has no next start and runs to the end;
               every other group stops at the next group's first
               candidate. */
            const cf_bool last = ((e + 1u) < distinct) ? CF_FALSE : CF_TRUE;
            /* Every group has at least its starting candidate. */
            do {
                cf_candidate* c = &sorted[j]->cand;
                c->next         = NULL;
                if (head == NULL) {
                    head = c;
                } else {
                    tail->next = c;
                }
                tail = c;

                if (cf_outcome_can_win(c->outcome) != CF_FALSE) {
                    if (chosen == NULL) {
                        c->outcome = CF_OUT_SELECTED;
                        chosen     = c;
                    } else {
                        c->outcome = CF_OUT_SHADOWED;
                    }
                }
                ++j;
            } while ((j < ks->ncand) &&
                     ((last == CF_TRUE) || (sorted[j] != groups[e + 1u])));
            ks->entries[e].key      = sorted[i]->key;
            ks->entries[e].keylen   = sorted[i]->keylen;
            ks->entries[e].chain    = head;
            ks->entries[e].selected = chosen;
            ++e;
            i = j;
        }
    }
    return CF_TRUE;
}

/* The record a candidate of a chain lies in. */
static const cf_cand_rec* rec_of(const cf_candidate* c) {
    const void* rec = (const char*)c - offsetof(cf_cand_rec, cand);

    return (const cf_cand_rec*)rec;
}

/* A candidate where the array of them has gone to, growing. */
static cf_candidate* cand_moved(const cf_keyspace* ks, const cf_cand_rec* was,
                                const cf_candidate* c) {
    return (c != NULL) ? &ks->cands[rec_of(c) - was].cand : NULL;
}

static void entry_moved(const cf_keyspace* ks, const cf_cand_rec* was, cf_entry* e) {
    cf_candidate* c;

    e->chain    = cand_moved(ks, was, e->chain);
    e->selected = cand_moved(ks, was, e->selected);
    for (c = e->chain; c != NULL; c = c->next) {
        c->next = cand_moved(ks, was, c->next);
    }
}

/* The candidate of `r` among those of its key, and who is chosen of them then. */
static void entry_take(cf_entry* e, cf_cand_rec* r) {
    cf_candidate*  chosen = NULL;
    cf_candidate** at     = &e->chain;
    cf_candidate*  c;

    while ((*at != NULL) && (cand_cmp(rec_of(*at), r) <= 0)) {
        at = &(*at)->next;
    }
    r->cand.next = *at;
    *at          = &r->cand;
    for (c = e->chain; c != NULL; c = c->next) {
        if (cf_outcome_can_win(c->outcome) != CF_FALSE) {
            c->outcome = (chosen == NULL) ? CF_OUT_SELECTED : CF_OUT_SHADOWED;
            chosen     = (chosen == NULL) ? c : chosen;
        }
    }
    e->selected = chosen;
}

/* How many of the candidates from `first` on have a key of their own, or (size_t)-1
   where one is not after the one before it. */
static size_t keys_beside(const cf_keyspace* ks, size_t first) {
    size_t more = 0u;
    size_t at   = 0u;
    size_t i;

    for (i = first; i < ks->ncand; ++i) {
        const cf_cand_rec* r   = &ks->cands[i];
        int                cmp = 1;

        if ((i > first) &&
            (cf_cmp_bytes(r[-1].key, r[-1].keylen, r->key, r->keylen) >= 0)) {
            return (size_t)-1;
        }
        while ((at < ks->count) && (cmp > 0)) {
            const cf_entry* e = &ks->entries[at];

            /* A default is most often given for a key that is there, and by it. */
            cmp = (e->key == r->key)
                      ? 0
                      : cf_cmp_bytes(r->key, r->keylen, e->key, e->keylen);
            at += (cmp > 0) ? 1u : 0u;
        }
        more += (cmp != 0) ? 1u : 0u;
    }
    return more;
}

cf_bool cfi_ks_take_defaults(cf_keyspace* ks, size_t first, const cf_cand_rec* was) {
    const size_t more = keys_beside(ks, first);
    size_t       both = ks->count;
    cf_entry*    out  = ks->entries;
    size_t       from = ks->count;
    size_t       i    = ks->ncand;
    size_t       k;

    if (more == (size_t)-1) {
        return cf_ks_resolve(ks);
    }
    both += more;
    if (more != 0u) {
        out = (cf_entry*)cf_arena_alloc(ks->arena, both * sizeof(cf_entry));
        if (out == NULL) {
            ks->count = 0u;
            return CF_FALSE;
        }
    }
    /* From the end, so that an entry is read before one is written over it. */
    k = both;
    while (k > 0u) {
        cf_cand_rec* r   = (i > first) ? &ks->cands[i - 1u] : NULL;
        int          cmp = -1; /* the default's key against the entry's */
        cf_entry*    e;

        --k;
        e = &out[k];
        if (from == 0u) {
            cmp = 1;
        } else if (r != NULL) {
            const cf_entry* old = &ks->entries[from - 1u];

            cmp = (old->key == r->key)
                      ? 0
                      : cf_cmp_bytes(r->key, r->keylen, old->key, old->keylen);
        } else {
            /* the entries are what is left */
        }
        if (cmp <= 0) {
            --from;
            *e = ks->entries[from];
            if (ks->cands != was) {
                entry_moved(ks, was, e);
            }
        } else if (r != NULL) {
            e->key      = r->key;
            e->keylen   = r->keylen;
            e->chain    = NULL;
            e->selected = NULL;
        } else {
            /* neither is left: not before k is 0 */
        }
        if ((r != NULL) && (cmp >= 0)) {
            entry_take(e, r);
            --i;
        }
    }
    ks->entries  = out;
    ks->count    = both;
    ks->resolved = CF_TRUE;
    return CF_TRUE;
}

/* public signature (and it writes through ks) */
/* cppcheck-suppress constParameterPointer */
void cf_ks_infer_untyped(cf_keyspace* ks) {
    size_t i;

    if ((ks == NULL) || !ks->resolved) {
        return;
    }
    for (i = 0; i < ks->count; ++i) {
        cf_candidate* c;
        for (c = ks->entries[i].chain; c != NULL; c = c->next) {
            cf_value v;
            if ((c->flags & CF_CAND_TEXTUAL) == 0u) {
                continue;
            }
            if (cf_value_infer(c->value.u.t.p, c->value.u.t.n, &v) != CF_FALSE) {
                c->value = v;
                c->flags &= ~(unsigned)CF_CAND_TEXTUAL;
            }
        }
    }
}

cf_entry* cf_ks_at_mut(cf_keyspace* ks, size_t i) {
    if ((ks == NULL) || !ks->resolved || (i >= ks->count)) {
        return NULL;
    }
    return &ks->entries[i];
}

void cf_ks_reselect(cf_keyspace* ks) {
    size_t i;

    if ((ks == NULL) || !ks->resolved) {
        return;
    }
    for (i = 0; i < ks->count; ++i) {
        cf_entry*     e = &ks->entries[i];
        cf_candidate* c;
        cf_candidate* chosen = NULL;

        for (c = e->chain; c != NULL; c = c->next) {
            if (!cf_outcome_can_win(c->outcome)) {
                continue;
            }
            if (chosen == NULL) {
                c->outcome = CF_OUT_SELECTED;
                chosen     = c;
            } else {
                c->outcome = CF_OUT_SHADOWED;
            }
        }
        e->selected = chosen;
    }
}

cf_bool cf_ks_is_sorted(const cf_keyspace* ks) {
    size_t i;

    if ((ks == NULL) || !ks->resolved) {
        return CF_TRUE;
    }
    for (i = 1; i < ks->count; ++i) {
        if (cf_key_cmp(ks->entries[i - 1u].key, ks->entries[i - 1u].keylen,
                       ks->entries[i].key, ks->entries[i].keylen) >= 0) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

size_t cf_ks_lower_bound(const cf_keyspace* ks, const char* key, size_t keylen) {
    size_t lo = 0;
    size_t hi;

    if ((ks == NULL) || (key == NULL)) {
        return 0;
    }
    hi = ks->count;
    while (lo < hi) {
        size_t mid = lo + ((hi - lo) / 2u);
        if (cf_cmp_bytes(ks->entries[mid].key, ks->entries[mid].keylen, key, keylen) <
            0) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

cf_bool cfi_near(const void* table, size_t n, cfi_near_cmp cmp, const char* key,
                 size_t keylen, size_t* walk, size_t* found) {
    size_t lo   = 0;
    size_t hi   = n;
    size_t i    = (*walk < n) ? *walk : ((n != 0u) ? (n - 1u) : 0u);
    int    step = 0; /* the first two looks are at the place and beside it */

    while (lo < hi) {
        const int r = cmp(table, i, key, keylen);

        if (r == 0) {
            *walk  = i + 1u;
            *found = i;
            return CF_TRUE;
        }
        if (r < 0) {
            lo = i + 1u;
        } else {
            hi = i;
        }
        if (step == 0) {
            i    = (r < 0) ? lo : ((hi > 0u) ? (hi - 1u) : 0u);
            step = 1;
        } else {
            i = lo + ((hi - lo) / 2u);
        }
    }
    *walk = lo;
    return CF_FALSE;
}

static int ks_near_cmp(const void* table, size_t i, const char* key, size_t keylen) {
    const cf_entry* e = &((const cf_entry*)table)[i];

    return cf_key_cmp(e->key, e->keylen, key, keylen);
}

const cf_entry* cfi_ks_near(const cf_keyspace* ks, const char* key, size_t keylen,
                            size_t* walk) {
    size_t i = 0;

    if ((ks == NULL) || !ks->resolved || (key == NULL) ||
        !cfi_near(ks->entries, ks->count, ks_near_cmp, key, keylen, walk, &i)) {
        return NULL;
    }
    return &ks->entries[i];
}

const cf_entry* cf_ks_find(const cf_keyspace* ks, const char* key, size_t keylen) {
    size_t lo;
    size_t hi;

    if ((ks == NULL) || !ks->resolved || (ks->count == 0u) || (key == NULL)) {
        return NULL;
    }
    lo = 0;
    hi = ks->count;
    while (lo < hi) {
        size_t mid = lo + ((hi - lo) / 2u);
        int r = cf_key_cmp(ks->entries[mid].key, ks->entries[mid].keylen, key, keylen);
        if (r == 0) {
            return &ks->entries[mid];
        }
        if (r < 0) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

const cf_value* cf_ks_get(const cf_keyspace* ks, const char* key, size_t keylen) {
    const cf_entry* e = cf_ks_find(ks, key, keylen);
    if ((e == NULL) || (e->selected == NULL)) {
        return NULL;
    }
    return &e->selected->value;
}

size_t cf_ks_count(const cf_keyspace* ks) {
    return ((ks != NULL) && ks->resolved) ? ks->count : 0;
}

const cf_entry* cf_ks_at(const cf_keyspace* ks, size_t i) {
    if ((ks == NULL) || !ks->resolved || (i >= ks->count)) {
        return NULL;
    }
    return &ks->entries[i];
}

/* ------------------------------------------------------------------ *
 * Digest
 *
 * FNV-1a over key, type and canonical value text of every selected
 * entry, in sorted key order. Built from the canonical text rather
 * than from the raw bytes so that the digest cannot depend on padding,
 * pointer values or endianness.
 * ------------------------------------------------------------------ */

static cf_u64 fnv1a(cf_u64 h, const char* p, size_t n) {
    /* 1099511628211, as an expression for the reason the basis below is:
       on a 32-bit long the literal would be a long long, which C89 has
       not (wasm32 found it). */
    static const cf_u64 prime = ((cf_u64)256U << 32) | (cf_u64)435U;
    size_t              i;

    for (i = 0; i < n; ++i) {
        h ^= (cf_u64)(unsigned char)p[i];
        h *= prime;
    }
    return h;
}

/* The canonical bytes of a value, as every digest of it takes them: a
   text as it is, anything else as its canonical text in `tmp`. */
static const char* ks_value_bytes(const cf_value* v, char* tmp, size_t cap, size_t* n) {
    if (v == NULL) {
        *n = 0;
        return "";
    }
    *n = (v->type == CF_TYPE_TEXT) ? v->u.t.n : cf_value_to_text(v, tmp, cap);
    return (v->type == CF_TYPE_TEXT) ? v->u.t.p : tmp;
}

cf_u64 cf_ks_value_digest(const cf_value* v) {
    char        tmp[CF_VALUE_TEXT_MAX];
    size_t      n;
    const char* bytes = ks_value_bytes(v, tmp, sizeof tmp, &n);

    return fnv1a(((cf_u64)3421674724U << 32) | (cf_u64)2216829733U, bytes, n);
}

/* Sixteen hex digits written by hand: the library's formatter has no
   width specifiers on purpose (report.c says how "%08x" once went). */
size_t cf_ks_digest_text(cf_u64 h, char* buf, size_t cap) {
    static const char hex[] = "0123456789abcdef";
    char              t[22] = "fnv1a:"; /* the rest zero, then the digits */
    int               k;

    for (k = 21; k >= 6; --k) {
        t[k] = hex[(size_t)(h & (cf_u64)0xF)];
        h >>= 4;
    }
    if ((buf != NULL) && (cap > 0u)) {
        size_t n = (sizeof t < (cap - 1u)) ? sizeof t : (cap - 1u);
        (void)memcpy(buf, t, n);
        buf[n] = '\0';
    }
    return sizeof t;
}

/* SipHash-2-4 (Aumasson and Bernstein, 2012), written from the paper:
   the key as two little-endian 64-bit words, the state initialised
   from "somepseudorandomlygeneratedbytes", two rounds a message word,
   the last word carrying the length in its top byte, then four rounds.
   Every 64-bit constant is two 32-bit halves, as fnv1a's are. */
#define SIP_ROTL(x, b) (((x) << (b)) | ((x) >> (64 - (b))))

typedef struct sip_state {
    cf_u64 v0;
    cf_u64 v1;
    cf_u64 v2;
    cf_u64 v3;
} sip_state;

static void sip_round(sip_state* s) {
    s->v0 += s->v1;
    s->v1 = SIP_ROTL(s->v1, 13);
    s->v1 ^= s->v0;
    s->v0 = SIP_ROTL(s->v0, 32);
    s->v2 += s->v3;
    s->v3 = SIP_ROTL(s->v3, 16);
    s->v3 ^= s->v2;
    s->v0 += s->v3;
    s->v3 = SIP_ROTL(s->v3, 21);
    s->v3 ^= s->v0;
    s->v2 += s->v1;
    s->v1 = SIP_ROTL(s->v1, 17);
    s->v1 ^= s->v2;
    s->v2 = SIP_ROTL(s->v2, 32);
}

/* Eight bytes, little-endian, from `p` (at most `n` of them are read;
   the rest of the word is zero). */
static cf_u64 sip_word(const unsigned char* p, size_t n) {
    cf_u64 w = 0;
    size_t i;

    if (n > 8u) {
        n = 8;
    }
    for (i = 0; i < n; ++i) {
        w |= (cf_u64)p[i] << (8u * i);
    }
    return w;
}

cf_u64 cf_siphash24(const unsigned char* key, const void* p, size_t n) {
    const unsigned char* in = (const unsigned char*)p;
    sip_state            s;
    cf_u64               k0 = sip_word(key, 8);
    cf_u64               k1 = sip_word(key + 8u, 8);
    cf_u64               m;
    size_t               left = n;

    s.v0 = k0 ^ (((cf_u64)0x736f6d65UL << 32) | (cf_u64)0x70736575UL);
    s.v1 = k1 ^ (((cf_u64)0x646f7261UL << 32) | (cf_u64)0x6e646f6dUL);
    s.v2 = k0 ^ (((cf_u64)0x6c796765UL << 32) | (cf_u64)0x6e657261UL);
    s.v3 = k1 ^ (((cf_u64)0x74656462UL << 32) | (cf_u64)0x79746573UL);

    while (left >= 8u) {
        m = sip_word(in, 8);
        s.v3 ^= m;
        sip_round(&s);
        sip_round(&s);
        s.v0 ^= m;
        in += 8u;
        left -= 8u;
    }
    m = sip_word(in, left) | ((cf_u64)(n & 0xffU) << 56);
    s.v3 ^= m;
    sip_round(&s);
    sip_round(&s);
    s.v0 ^= m;

    s.v2 ^= (cf_u64)0xffU;
    sip_round(&s);
    sip_round(&s);
    sip_round(&s);
    sip_round(&s);
    return s.v0 ^ s.v1 ^ s.v2 ^ s.v3;
}

/* `digits` hex digits of `h`, the last of them from the low nibble, into
   `out`; the cursor is the caller's. */
static void ks_hex_digits(char* out, int digits, cf_u64 h) {
    static const char hex[] = "0123456789abcdef";
    int               k;

    for (k = digits - 1; k >= 0; --k) {
        out[k] = hex[(size_t)(h & (cf_u64)0xF)];
        h >>= 4;
    }
}

size_t cf_ks_secret_digest_text(const cf_value* v, const unsigned char* key, char* buf,
                                size_t cap) {
    static const char id_text[] = "configforge digest key id"; /* 25 bytes */
    char              t[31]     = "sip24:";
    char              tmp[CF_VALUE_TEXT_MAX];
    const char*       bytes;
    size_t            n;

    if (key == NULL) {
        return cf_ks_digest_text(cf_ks_value_digest(v), buf, cap);
    }
    bytes = ks_value_bytes(v, tmp, sizeof tmp, &n);
    ks_hex_digits(t + 6, 8, cf_siphash24(key, id_text, sizeof id_text - 1u) >> 32);
    t[14] = ':';
    ks_hex_digits(t + 15, 16, cf_siphash24(key, bytes, n));
    if ((buf != NULL) && (cap > 0u)) {
        size_t len = (sizeof t < (cap - 1u)) ? sizeof t : (cap - 1u);
        (void)memcpy(buf, t, len);
        buf[len] = '\0';
    }
    return sizeof t;
}

cf_u64 cfi_ks_digest_add(cf_u64 h, const char* key, size_t keylen, const cf_value* v) {
    const char* tn = cf_type_name(v->type);

    h = fnv1a(h, key, keylen);
    h = fnv1a(h, "\037", 1);
    h = fnv1a(h, tn, strlen(tn));
    h = fnv1a(h, "\037", 1);
    if (v->type == CF_TYPE_TEXT) {
        h = fnv1a(h, v->u.t.p, v->u.t.n);
    } else {
        char   buf[CF_KEY_MAX > 64 ? CF_KEY_MAX : 64];
        size_t n = cf_value_to_text(v, buf, sizeof buf);

        h = fnv1a(h, buf, n);
    }
    return fnv1a(h, "\036", 1);
}

/* 14695981039346656037 written as an expression: a 64-bit literal would
   need the LL suffix, which -std=c89 -pedantic rejects. */
#define KS_DIGEST_START (((cf_u64)3421674724U << 32) | (cf_u64)2216829733U)

static cf_u64 ks_digest(const cf_keyspace* ks, const int* except) {
    cf_u64 h = KS_DIGEST_START;
    size_t i;

    for (i = 0; (ks != NULL) && (i < ks->count); ++i) {
        const cf_entry* e = &ks->entries[i];

        if ((e->selected != NULL) &&
            ((except == NULL) || (e->selected->source != *except))) {
            h = cfi_ks_digest_add(h, e->key, e->keylen, &e->selected->value);
        }
    }
    return h;
}

cf_u64 cf_ks_digest(const cf_keyspace* ks) {
    return ks_digest(ks, NULL);
}

cf_u64 cfi_ks_digest_except(const cf_keyspace* ks, int rank) {
    return ks_digest(ks, &rank);
}
