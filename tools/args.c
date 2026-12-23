/*
 * args.c - a program's entry, its arguments in UTF-8 (args.h). C89.
 *
 * wmain and not CommandLineToArgvW: the C runtime splits the command line for
 * it as it does for main, with the same quotes and wildcards. MinGW links it
 * with -municode.
 */
#include "args.h"

#if defined(_WIN32)
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

/* The arguments in UTF-8: a table, whose first text begins the block of them
   all. NULL when one does not convert or there is no memory. Two blocks: MSVC's
   analyzer does not follow a table and its texts in one. */
static char** args_utf8(size_t n, wchar_t** wide) {
    char** out  = (char**)calloc(n + 1u, sizeof(char*));
    char*  text = NULL;
    int    room = 0;
    int    at   = 0;
    size_t i;

    for (i = 0; i < n; ++i) {
        const int need =
            WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, NULL, 0, NULL, NULL);
        if (need <= 0) {
            free(out);
            return NULL;
        }
        room += need;
    }
    if (room > 0) {
        text = (char*)malloc((size_t)room);
    }
    if (out == NULL || text == NULL) {
        free(text);
        free(out);
        return NULL;
    }
    for (i = 0; i < n; ++i) {
        out[i] = text + at;
        at += WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, text + at, room - at, NULL,
                                  NULL);
    }
    return out;
}

int wmain(int argc, wchar_t** argv);

int wmain(int argc, wchar_t** argv) {
    char** utf8 = args_utf8((size_t)argc, argv);
    char*  text;
    int    rc;

    if (utf8 == NULL) {
        (void)fputs("the command line cannot be read\n", stderr);
        return 2;
    }
    text = utf8[0]; /* a command may move the table's entries */
    rc   = tool_main(argc, utf8);
    free(text);
    free(utf8);
    return rc;
}

#else

int main(int argc, char** argv) {
    return tool_main(argc, argv);
}

#endif
