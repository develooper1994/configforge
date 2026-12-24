/*
 * say.h - a message of the library to a terminal or a log. C89.
 */
#ifndef CONFIGFORGE_TOOLS_SAY_H
#define CONFIGFORGE_TOOLS_SAY_H

#include "control.h"

#include <stdio.h>
#include <string.h>

/* `text` and the end of the line. A message quotes the names a document has, so a
   control character is written as a visible escape: nothing a file holds commands the
   terminal, or starts a line of its own. */
static void tool_line(FILE* to, const char* text) {
    const size_t n = strlen(text);
    size_t       i;

    for (i = 0; i < n; ++i) {
        if (tool_is_control(text, i, n)) {
            (void)fprintf(to, "\\x%02x", (unsigned)(unsigned char)text[i]);
        } else {
            (void)putc((int)(unsigned char)text[i], to);
        }
    }
    (void)putc('\n', to);
}

#endif
