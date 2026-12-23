/*
 * regex.c - a pattern and a text, the input's two parts at its first NUL
 * (Y-39-m): never a crash, and never more steps than the budget, which is
 * what bounds the time of a run.
 */

#include <configforge/cf_alloc.h>
#include <configforge/cf_error.h>
#include <configforge/cf_text.h>

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size);

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size) {
    cf_error             err  = CF_ERROR_INIT;
    const unsigned char* nul  = (size != 0) ? memchr(data, 0, size) : NULL;
    const char*          text = (const char*)data;
    cf_arena*            ar;
    const cf_regex*      r;

    if (nul == NULL) {
        return 0;
    }
    ar = cf_arena_new(NULL, 0);
    if (ar == NULL) {
        return 0;
    }
    r = cf_regex_compile(ar, text, &err);
    if (r != NULL) {
        const size_t at    = (size_t)(nul - data) + 1u;
        const int    whole = cf_regex_match(r, text + at, size - at, 0ul, ar);
        const int    some  = cf_regex_match(r, text + at, size - at, 10000ul, ar);

        if ((some != CF_REGEX_STEPS && some != whole) || whole == CF_REGEX_STEPS) {
            abort();
        }
    } else if (err.code == CF_OK) {
        abort();
    }
    cf_arena_free(ar);
    return 0;
}
