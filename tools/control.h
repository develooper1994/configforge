/*
 * control.h - the bytes of a text that a terminal obeys. C89.
 */
#ifndef CONFIGFORGE_TOOLS_CONTROL_H
#define CONFIGFORGE_TOOLS_CONTROL_H

#include <stddef.h>

/* Whether the byte `i` of the `n` at `p` is, or is part of, a control character: one
   below 20, 7F, and U+0080 to U+009F in UTF-8, among them the one that begins a
   terminal's command as ESC [ does. */
static int tool_is_control(const char* p, size_t i, size_t n) {
    const unsigned char c = (unsigned char)p[i];

    if (c < 0x80u) {
        return (c < 0x20u || c == 0x7Fu) ? 1 : 0;
    }
    if (c == 0xC2u) {
        return (i + 1u < n && ((unsigned char)p[i + 1u] & 0xE0u) == 0x80u) ? 1 : 0;
    }
    return ((c & 0xE0u) == 0x80u && i != 0u && (unsigned char)p[i - 1u] == 0xC2u) ? 1
                                                                                  : 0;
}

#endif
