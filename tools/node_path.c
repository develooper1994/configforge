/*
 * node_path.c - see node_path.h.
 */

#include "node_path.h"

#include "configforge/cf_numeric.h"

#include <string.h>

static cf_bool bare_key(const char* k, size_t n) {
    size_t i;

    if (n == 0 || !((k[0] >= 'A' && k[0] <= 'Z') || (k[0] >= 'a' && k[0] <= 'z') ||
                    k[0] == '_')) {
        return CF_FALSE;
    }
    for (i = 1; i < n; ++i) {
        char c = k[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-')) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

void q_path_put(cf_sink* out, size_t parent_len, const q_seg* seg) {
    static const char hex[] = "0123456789abcdef";
    size_t            i;

    if (seg->is_index) {
        cf_sink_fmt(out, "[%zu]", seg->index);
        return;
    }
    if (parent_len != 0) {
        cf_sink_putc(out, '.');
    }
    if (bare_key(seg->key, seg->keylen)) {
        cf_sink_write(out, seg->key, seg->keylen);
        return;
    }
    cf_sink_putc(out, '"');
    for (i = 0; i < seg->keylen; ++i) {
        unsigned char c = (unsigned char)seg->key[i];
        if (c == '\\') {
            cf_sink_puts(out, "\\\\");
        } else if (c == '"') {
            cf_sink_puts(out, "\\\"");
        } else if (c < 0x20u) {
            cf_sink_puts(out, "\\u00");
            cf_sink_putc(out, hex[c >> 4]);
            cf_sink_putc(out, hex[c & 15u]);
        } else {
            cf_sink_putc(out, seg->key[i]);
        }
    }
    cf_sink_putc(out, '"');
}

void q_path_write(cf_sink* out, const q_seg* segs, size_t n) {
    size_t i;

    for (i = 0; i < n; ++i) {
        q_path_put(out, out->len, &segs[i]);
    }
}

static int hex_digit(char c) {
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

/* A quoted key from just after its opening quote; *pos is left after its
   closing quote. 0, or -1. */
static int parse_quoted(const char* p, size_t* pos, char* buf, size_t cap, size_t* used,
                        q_seg* seg) {
    size_t i     = *pos;
    size_t start = *used;

    for (;;) {
        char c = p[i];
        if (c == '\0') {
            return -1;
        }
        if (c == '"') {
            ++i;
            break;
        }
        if (c == '\\') {
            char e = p[i + 1];
            if (e == '\\' || e == '"') {
                c = e;
                i += 2;
            } else if (e == 'u' && p[i + 2] == '0' && p[i + 3] == '0' &&
                       hex_digit(p[i + 4]) >= 0 && hex_digit(p[i + 5]) >= 0 &&
                       hex_digit(p[i + 4]) < 2) {
                c = (char)(hex_digit(p[i + 4]) * 16 + hex_digit(p[i + 5]));
                i += 6;
            } else {
                return -1;
            }
        } else {
            ++i;
        }
        if (*used >= cap) {
            return -1;
        }
        buf[(*used)++] = c;
    }
    seg->is_index = 0;
    seg->index    = 0;
    seg->key      = buf + start;
    seg->keylen   = *used - start;
    *pos          = i;
    return 0;
}

int q_path_parse(const char* path, q_seg* segs, size_t max, size_t* n, char* buf,
                 size_t cap) {
    size_t i = 0, used = 0, count = 0;

    *n = 0;
    while (path[i] != '\0') {
        q_seg seg;

        if (count >= max) {
            return -1;
        }
        if (path[i] == '[') {
            cf_u64 v      = 0u;
            size_t digits = 0;
            ++i;
            /* Decimal, no leading zero, and one that a size holds. */
            if (!cf_text_to_u64(&path[i], strlen(&path[i]), &v, &digits) ||
                v > (cf_u64)(size_t)-1 || path[i + digits] != ']' ||
                (digits > 1 && path[i] == '0')) {
                return -1;
            }
            i += digits + 1u;
            seg.is_index = 1;
            seg.index    = (size_t)v;
            seg.key      = NULL;
            seg.keylen   = 0;
        } else {
            if (count != 0) {
                if (path[i] != '.') {
                    return -1;
                }
                ++i;
            }
            if (path[i] == '"') {
                ++i;
                if (parse_quoted(path, &i, buf, cap, &used, &seg) != 0) {
                    return -1;
                }
            } else {
                size_t start = i;
                while (path[i] != '\0' && path[i] != '.' && path[i] != '[') {
                    ++i;
                }
                if (!bare_key(path + start, i - start)) {
                    return -1;
                }
                seg.is_index = 0;
                seg.index    = 0;
                seg.key      = path + start;
                seg.keylen   = i - start;
            }
        }
        segs[count++] = seg;
    }
    *n = count;
    return 0;
}
