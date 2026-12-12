/*
 * diff_known.c - the rule file and the line buffer of the differential fuzz
 * targets (K-4a); see diff_known.h. C89, public headers only.
 */

#undef CF_INTERNAL_API
#define CF_INTERNAL_API 0

#include "diff_known.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void dk_die(const dk_known* k, const char* what, unsigned line) {
    fprintf(stderr, "%s: %s: line %u: %s\n", k->prog, k->path, line, what);
    abort();
}

int dk_hex(int c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

size_t dk_unescape(const char* s, size_t len, char* out) {
    size_t i = 0;
    size_t n = 0;

    while (i < len) {
        char c = s[i++];

        if (n >= (size_t)DK_NEEDLE_MAX) {
            return 0;
        }
        if (c != '\\') {
            out[n++] = c;
        } else if (i < len && s[i] == 'n') {
            out[n++] = '\n';
            ++i;
        } else if (i < len && s[i] == 't') {
            out[n++] = '\t';
            ++i;
        } else if (i < len && s[i] == '\\') {
            out[n++] = '\\';
            ++i;
        } else if (i + 2 < len && s[i] == 'x' && dk_hex(s[i + 1]) >= 0 &&
                   dk_hex(s[i + 2]) >= 0) {
            out[n++] = (char)(dk_hex(s[i + 1]) * 16 + dk_hex(s[i + 2]));
            i += 3;
        } else {
            return 0;
        }
    }
    return n;
}

/* "the side is a, b or c" for the message of a line with another side. */
static void dk_bad_side(const dk_known* k, unsigned no) {
    char   what[256];
    size_t used = 0;
    int    s;

    what[0] = '\0';
    for (s = 0; s < k->nsides; ++s) {
        const char* sep = (s == 0)               ? "the side is "
                          : (s + 1 == k->nsides) ? " or "
                                                 : ", ";
        size_t      add = strlen(sep) + strlen(k->sides[s]);

        if (used + add >= sizeof what) {
            break;
        }
        strcpy(what + used, sep);
        strcat(what + used, k->sides[s]);
        used += add;
    }
    dk_die(k, what, no);
}

void dk_load(dk_known* k, const char* prog, const char* path, const char* const* sides,
             int nsides, int input_side, dk_extra extra) {
    FILE*    f;
    char     line[512];
    unsigned no = 0;

    k->prog       = prog;
    k->path       = path;
    k->sides      = sides;
    k->nsides     = nsides;
    k->input_side = input_side;
    k->nrules     = 0;
    k->loaded     = 1;
    f             = fopen(path, "rb");
    if (f == NULL) {
        dk_die(k, "cannot be opened", 0);
    }
    while (fgets(line, (int)sizeof line, f) != NULL) {
        size_t len = strlen(line);
        char*  t1;
        char*  t2;
        int    s;
        int    side = -1;

        ++no;
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }
        if (len == 0 || line[0] == '#') {
            continue;
        }
        t1 = strchr(line, '\t');
        t2 = (t1 != NULL) ? strchr(t1 + 1, '\t') : NULL;
        if (t1 == NULL || t2 == NULL) {
            dk_die(k, "a rule has three fields, tab-separated", no);
        }
        *t1 = '\0';
        *t2 = '\0';
        for (s = 0; s < nsides; ++s) {
            if (strcmp(line, sides[s]) == 0) {
                side = s;
            }
        }
        if (side < 0 && extra != NULL && extra(line, t1 + 1, no)) {
            continue;
        }
        if (side < 0) {
            dk_bad_side(k, no);
        }
        if (k->nrules >= (size_t)DK_RULES) {
            dk_die(k, "too many rules", no);
        }
        k->rules[k->nrules].side = side;
        k->rules[k->nrules].n =
            dk_unescape(t1 + 1, strlen(t1 + 1), k->rules[k->nrules].needle);
        if (k->rules[k->nrules].n < ((side == input_side) ? 3u : 8u)) {
            char what[128];

            sprintf(what,
                    "a key is 3 bytes (%.40s) or 8 bytes (a refusal) at least, "
                    "escapes valid",
                    (input_side >= 0 && input_side < nsides) ? sides[input_side]
                                                             : "the input");
            dk_die(k, what, no);
        }
        ++k->nrules;
    }
    (void)fclose(f);
}

cf_bool dk_has(const unsigned char* d, size_t n, const char* needle, size_t m) {
    size_t i;

    for (i = 0; i + m <= n; ++i) {
        if (memcmp(d + i, needle, m) == 0) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

cf_bool dk_covered(const dk_known* k, int side, const unsigned char* d, size_t n,
                   const char* msg) {
    size_t r;

    if (side != k->input_side) {
        d = (const unsigned char*)msg;
        n = strlen(msg);
    }
    for (r = 0; r < k->nrules; ++r) {
        if (k->rules[r].side == side &&
            dk_has(d, n, k->rules[r].needle, k->rules[r].n)) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

void dk_put(dk_out* o, const char* s, size_t n) {
    if (o->over || o->n + n > sizeof o->b) {
        o->over = CF_TRUE;
        return;
    }
    memcpy(o->b + o->n, s, n);
    o->n += n;
}

void dk_puts(dk_out* o, const char* s) {
    dk_put(o, s, strlen(s));
}

void dk_quoted(dk_out* o, const char* p, size_t n) {
    static const char hex[] = "0123456789abcdef";
    size_t            i;

    dk_puts(o, "\"");
    for (i = 0; i < n; ++i) {
        unsigned char ch = (unsigned char)p[i];

        if (ch == '\\') {
            dk_puts(o, "\\\\");
        } else if (ch == '"') {
            dk_puts(o, "\\\"");
        } else if (ch < 0x20 || ch == 0x7f) {
            char e[4];

            e[0] = '\\';
            e[1] = 'x';
            e[2] = hex[ch >> 4];
            e[3] = hex[ch & 15u];
            dk_put(o, e, sizeof e);
        } else {
            dk_put(o, p + i, 1);
        }
    }
    dk_puts(o, "\"");
}
