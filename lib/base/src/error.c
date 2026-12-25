/*
 * error.c - the error model. C89.
 */

#include "configforge/cf_error.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"

#include <stdarg.h>
#include <stddef.h>
#include <string.h>

#define ERROR_SIZE_1_7 offsetof(cf_error, where)
#define ERROR_SIZE_1_8 (offsetof(cf_error, reason) + sizeof(int))
#define ERROR_SIZE_2_0 (offsetof(cf_error, offset) + sizeof(size_t))
#define ERROR_SIZE_HEAP (offsetof(cf_error, cfi_heap) + 3u * sizeof(char*))

/* These contiguous enums and their tables use the same ordered definitions. */
const char* cf_code_name(cf_code c) {
    static const char* const labels[] = {
#define CF_CODE_X(sym, name, desc) name,
#include "configforge/cf_code.def"
#undef CF_CODE_X
    };
    const unsigned int index = (unsigned int)c;
    const size_t       count = (sizeof labels) / (sizeof labels[0]);

    return (index < count) ? labels[index] : "?";
}

const char* cf_code_description(cf_code c) {
    static const char* const labels[] = {
#define CF_CODE_X(sym, name, desc) desc,
#include "configforge/cf_code.def"
#undef CF_CODE_X
    };
    const unsigned int index = (unsigned int)c;
    const size_t       count = (sizeof labels) / (sizeof labels[0]);

    return (index < count) ? labels[index] : "unknown";
}

const char* cf_reason_name(int reason) {
    static const char* const labels[] = {
#define CF_REASON_X(sym, name, desc) name,
#include "configforge/cf_reason.def"
#undef CF_REASON_X
    };
    const unsigned int index = (unsigned int)reason;
    const size_t       count = (sizeof labels) / (sizeof labels[0]);

    return (index < count) ? labels[index] : "?";
}

/* One entry a reason, indexed by its value, in the order of cf_reason.def. */
static const char* const severity_of[] = {
    "none",    "error",   "error",   "error",   "error",   "error",   "error",
    "error",   "warning", "warning", "warning", "error",   "error",   "error",
    "warning", "error",   "error",   "error",   "warning", "warning", "error",
    "error",   "error",   "error",   "error"};

static const char* const weakness_of[] = {
    "", "", "CWE-176", "", "", "", "", "", "CWE-674", "CWE-770", "CWE-400", "", "",
    "", "", "CWE-694", "", "", "", "", "", "CWE-409", "",        "",        ""};

/* A reason added to cf_reason.def without a row here stops the build. */
typedef char cf_reason_severity_size[(sizeof severity_of / sizeof severity_of[0] ==
                                      (size_t)CF_REASON_DECODER + 1)
                                         ? 1
                                         : -1];
typedef char cf_reason_weakness_size[(sizeof weakness_of / sizeof weakness_of[0] ==
                                      (size_t)CF_REASON_DECODER + 1)
                                         ? 1
                                         : -1];

const char* cf_reason_severity(int reason) {
    if ((reason < 0) || (reason > CF_REASON_DECODER)) {
        return "?";
    }
    return severity_of[reason];
}

const char* cf_reason_weakness(int reason) {
    if ((reason < 0) || (reason > CF_REASON_DECODER)) {
        return "";
    }
    return weakness_of[reason];
}

const char* cf_reason_description(int reason) {
    static const char* const labels[] = {
#define CF_REASON_X(sym, name, desc) desc,
#include "configforge/cf_reason.def"
#undef CF_REASON_X
    };
    const unsigned int index = (unsigned int)reason;
    const size_t       count = (sizeof labels) / (sizeof labels[0]);

    return (index < count) ? labels[index] : "unknown";
}

void cf_error_place_at(cf_error* e, int reason, unsigned int line, unsigned int col,
                       size_t offset) {
    if ((e != NULL) && (e->size >= ERROR_SIZE_1_8)) {
        e->where.file = NULL;
        e->where.line = line;
        e->where.col  = col;
        e->reason     = reason;
        if (e->size >= ERROR_SIZE_2_0) {
            e->offset = offset;
        }
    }
}

void cf_error_place(cf_error* e, int reason, unsigned int line, unsigned int col) {
    cf_error_place_at(e, reason, line, col, (size_t)-1);
}

/* ------------------------------------------------------------------ *
 * The texts (D-176)
 *
 * Each of key, source and message lives in the error's inline store when
 * it fits and in one block from cf_default_allocator() when it does not.
 * An empty text points at a literal, so a cleared error holds nothing
 * of its own and may be copied by value.
 * ------------------------------------------------------------------ */

enum { TEXT_KEY = 0, TEXT_SOURCE = 1, TEXT_MESSAGE = 2 };

/* A block of `n` bytes for a long text, or NULL: a build with fixed limits
   never allocates, a target without an allocator has none. */
static char* text_block(size_t n) {
#if CF_FIXED_LIMITS
    (void)n;
    return NULL;
#else
    const cf_allocator* a = cf_default_allocator();

    if ((a == NULL) || (a->alloc == NULL) || (a->release == NULL)) {
        return NULL;
    }
    return (char*)a->alloc(a->ctx, n);
#endif
}

static void text_release(char* block) {
    if (block != NULL) {
        const cf_allocator* a = cf_default_allocator();

        if ((a != NULL) && (a->release != NULL)) {
            a->release(a->ctx, block);
        }
    }
}

/* The length of `s` ("" for NULL), held to `cap` when `cap` is not 0. */
static size_t text_len(const char* s, size_t cap) {
    size_t n = (s != NULL) ? strlen(s) : 0u;

    return ((cap != 0u) && (n > cap)) ? cap : n;
}

/* Replace the owned block last: the incoming text can point into it. */
static void text_save(cf_error* e, int slot, cf_bool owner, char* block) {
    if (owner != CF_FALSE) {
        char* old         = e->cfi_heap[slot];
        e->cfi_heap[slot] = block;
        if (old != block) {
            text_release(old);
        }
    } else {
        text_release(block);
    }
}

/* Labels are strings, not adopted formatted blocks. Measure on this
   path so that the bound refers to the same pointer we copy below. */
static void text_put_label(cf_error* e, int slot, const char* text, size_t cap) {
    char*        dst;
    const char** at;
    size_t       room;
    cf_bool      owner = (e->size >= (ERROR_SIZE_HEAP)) ? CF_TRUE : CF_FALSE;
    char*        block = NULL;

    if (slot == TEXT_KEY) {
        dst  = e->cfi_key;
        at   = &e->key;
        room = sizeof e->cfi_key;
    } else {
        dst  = e->cfi_source;
        at   = &e->source;
        room = sizeof e->cfi_source;
    }
    if ((text == NULL) || (*text == '\0')) {
        *at = "";
    } else {
        size_t n = text_len(text, cap);
        if ((n >= room) && (owner != CF_FALSE)) {
            block = text_block(n + 1u);
        }
        if (block != NULL) {
            (void)memcpy(block, text, n);
            block[n] = '\0';
            *at      = block;
        } else {
            size_t count = (n < room) ? n : (room - 1u);
            (void)memmove(dst, text, count);
            dst[count] = '\0';
            *at        = dst;
        }
    }
    text_save(e, slot, owner, block);
}

/* Adopt an already formatted message where the error has heap slots.
   An older inline-only error copies at most the inline capacity. */
static void text_put_message(cf_error* e, const char* text, size_t n, char* block) {
    size_t      room        = sizeof e->cfi_message;
    const char* inline_text = NULL;
    cf_bool     owner       = (e->size >= (ERROR_SIZE_HEAP)) ? CF_TRUE : CF_FALSE;

    if (block != NULL) {
        if (owner != CF_FALSE) {
            e->message = block;
        } else {
            inline_text = block;
        }
    } else if (n == 0u) {
        e->message = "";
    } else {
        if ((n >= room) && (owner != CF_FALSE)) {
            block = text_block(n + 1u);
        }
        if (block != NULL) {
            (void)memcpy(block, text, n);
            block[n]   = '\0';
            e->message = block;
        } else {
            inline_text = text;
        }
    }
    if (inline_text != NULL) {
        size_t count = n;
        if (count >= sizeof e->cfi_message) {
            count = sizeof e->cfi_message - 1u;
        }
        (void)memmove(e->cfi_message, inline_text, count);
        e->cfi_message[count] = '\0';
        e->message            = e->cfi_message;
    }
    text_save(e, TEXT_MESSAGE, owner, block);
}

void cf_error_clear(cf_error* e) {
    if (e == NULL) {
        return;
    }
    e->code = CF_OK;
    text_put_label(e, TEXT_KEY, "", 0u);
    text_put_label(e, TEXT_SOURCE, "", 0u);
    text_put_message(e, "", 0, NULL);
    cf_error_place(e, CF_REASON_NONE, 0, 0);
}

void cf_error_copy(cf_error* dst, const cf_error* src) {
    if ((dst == NULL) || (src == NULL) || (dst == src)) {
        return;
    }
    /* 1.0's fields. A field added in 1.x is copied here only when
       dst->size reaches past it (offsetof + sizeof). The texts are
       copied into dst's own store, never pointed at in src. */
    dst->code = src->code;
    text_put_label(dst, TEXT_KEY, src->key, 0u);
    text_put_label(dst, TEXT_SOURCE, src->source, 0u);
    text_put_message(dst, src->message, text_len(src->message, 0u), NULL);
    if (dst->size >= ERROR_SIZE_1_8) {
        if (src->size >= ERROR_SIZE_1_8) {
            cf_error_place_at(dst, src->reason, src->where.line, src->where.col,
                              (src->size >= ERROR_SIZE_2_0) ? src->offset : (size_t)-1);
        } else {
            cf_error_place(dst, CF_REASON_NONE, 0, 0);
        }
    }
}

/* A message of one line that has a file's control characters: each as it is shown,
   "\\x1b". Apart, for its room is taken only then. */
static CF_NOINLINE void text_put_shown(cf_error* e, const char* text, size_t n) {
    char tmp[CF_MESSAGE_MAX];

    tmp[0] = '\0';
    (void)cfi_fmt_shown(tmp, sizeof tmp, 0u, text, n);
    tmp[(CF_MESSAGE_MAX - 1)] = '\0';
    text_put_message(e, tmp, text_len(tmp, 0u), NULL);
}

cf_bool cf_error_set(cf_error* e, cf_code code, const char* key, const char* source,
                     const char* fmt, ...) {
    char tmp[CF_MESSAGE_MAX];

    /* A NULL error is not a mistake: it means the caller does not want
       the detail. Reporting unconditionally keeps every call site free
       of a guard. */
    if (e == NULL) {
        return CF_FALSE;
    }
    (void)memset(tmp, 0, sizeof tmp);
    if (fmt != NULL) {
        va_list ap;

        va_start(ap, fmt);
        (void)cf_vfmt(tmp, sizeof tmp, fmt, ap);
        va_end(ap);
    }
    /* The short error always owns an initialized, terminated buffer.
       Keep the end bound explicit before taking its C-string length. */
    tmp[(CF_MESSAGE_MAX - 1)] = '\0';
    e->code                   = (int)code;
    text_put_label(e, TEXT_KEY, key, (size_t)CF_KEY_MAX - 1u);
    text_put_label(e, TEXT_SOURCE, source, (size_t)CF_SOURCE_MAX - 1u);
    cf_error_place(e, CF_REASON_NONE, 0, 0);
    if (cfi_text_plain(tmp, text_len(tmp, 0u)) != CF_FALSE) {
        text_put_message(e, tmp, text_len(tmp, 0u), NULL);
    } else {
        text_put_shown(e, tmp, text_len(tmp, 0u));
    }
    return CF_FALSE;
}

cf_bool cf_error_set_long(cf_error* e, cf_code code, const char* key,
                          const char* source, size_t cap, const char* fmt, ...) {
    char   tmp[CF_MESSAGE_MAX];
    char*  big = NULL;
    size_t want;

    if (e == NULL) {
        return CF_FALSE;
    }
    tmp[0] = '\0';
    want   = 0;
    if (fmt != NULL) {
        va_list ap;

        va_start(ap, fmt);
        want = cf_vfmt(tmp, sizeof tmp, fmt, ap);
        va_end(ap);
        if ((cap != 0u) && (want > cap)) {
            want = cap;
        }
        if ((want >= sizeof tmp) && (e->size >= (ERROR_SIZE_HEAP))) {
            /* The text does not fit the inline store: format it again
               into a block of its own, which the error then adopts. */
            big = text_block(want + 1u);
            if (big != NULL) {
                va_start(ap, fmt);
                (void)cf_vfmt(big, want + 1u, fmt, ap);
                va_end(ap);
            }
        }
    }
    e->code = (int)code;
    text_put_label(e, TEXT_KEY, key, cap);
    text_put_label(e, TEXT_SOURCE, source, cap);
    cf_error_place(e, CF_REASON_NONE, 0, 0);
    if ((big != NULL) && (cfi_text_plain(big, want) == CF_FALSE)) {
        const size_t shown = cfi_fmt_shown(NULL, 0u, 0u, big, want);
        char*        made  = text_block(shown + 1u);

        if (made != NULL) {
            (void)cfi_fmt_shown(made, shown + 1u, 0u, big, want);
            text_release(big);
            text_put_message(e, made, shown, made);
        } else {
            text_put_shown(e, big, want);
            text_release(big);
        }
    } else if (big != NULL) {
        text_put_message(e, big, want, big);
    } else if (cfi_text_plain(tmp, text_len(tmp, 0u)) == CF_FALSE) {
        text_put_shown(e, tmp, text_len(tmp, cap));
    } else {
        text_put_message(e, tmp, text_len(tmp, cap), NULL);
    }
    return CF_FALSE;
}
