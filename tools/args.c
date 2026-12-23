/*
 * args.c - a program's arguments in UTF-8 (args.h). C89.
 */
#include "args.h"

#if defined(_WIN32)
#include <stdlib.h>
#include <windows.h>
#include <shellapi.h>

/* The command line's arguments in UTF-8, in one block to free; NULL when one
   has no UTF-8 or there is no memory. */
static char** args_utf8(int* argc) {
    LPWSTR* wide;
    char**  out  = NULL;
    size_t  room = 0;
    int     n    = 0;
    int     i;

    wide = CommandLineToArgvW(GetCommandLineW(), &n);
    if (wide == NULL) {
        return NULL;
    }
    for (i = 0; i < n; ++i) {
        int need = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, NULL, 0, NULL, NULL);
        if (need <= 0) {
            break;
        }
        room += (size_t)need;
    }
    if (n > 0 && i == n) {
        out = (char**)malloc(((size_t)n + 1u) * sizeof(char*) + room);
    }
    if (out != NULL) {
        char* at = (char*)(out + n + 1);
        for (i = 0; i < n; ++i) {
            out[i] = at;
            at +=
                WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, at, (int)room, NULL, NULL);
        }
        out[n] = NULL;
        *argc  = n;
    }
    (void)LocalFree(wide);
    return out;
}

int tool_run(int argc, char** argv, int (*command)(int argc, char** argv)) {
    char** utf8 = args_utf8(&argc);
    int    rc   = command(argc, utf8 != NULL ? utf8 : argv);

    free(utf8);
    return rc;
}

#else

int tool_run(int argc, char** argv, int (*command)(int argc, char** argv)) {
    return command(argc, argv);
}

#endif
