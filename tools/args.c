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

/* The arguments in UTF-8, in one block to free; NULL when one does not convert
   or there is no memory. */
static char** args_utf8(int argc, wchar_t** wide) {
    char** out;
    char*  at;
    size_t room = 0;
    int    i;

    for (i = 0; i < argc; ++i) {
        int need = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, NULL, 0, NULL, NULL);
        if (need <= 0) {
            return NULL;
        }
        room += (size_t)need;
    }
    out = (char**)malloc(((size_t)argc + 1u) * sizeof(char*) + room);
    if (out == NULL) {
        return NULL;
    }
    at = (char*)(out + argc + 1);
    for (i = 0; i < argc; ++i) {
        out[i] = at;
        at += WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, at, (int)room, NULL, NULL);
    }
    out[argc] = NULL;
    return out;
}

int wmain(int argc, wchar_t** argv);

int wmain(int argc, wchar_t** argv) {
    char** utf8 = args_utf8(argc, argv);
    int    rc;

    if (utf8 == NULL) {
        (void)fputs("the command line cannot be read\n", stderr);
        return 2;
    }
    rc = tool_main(argc, utf8);
    free(utf8);
    return rc;
}

#else

int main(int argc, char** argv) {
    return tool_main(argc, argv);
}

#endif
