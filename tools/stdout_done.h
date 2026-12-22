/*
 * stdout_done.h - a program's last look at standard output. C89.
 */
#ifndef CONFIGFORGE_TOOLS_STDOUT_DONE_H
#define CONFIGFORGE_TOOLS_STDOUT_DONE_H

#include <stdio.h>

/* The exit code of `who` once all it printed is out: `rc`, or 2, said on
   standard error, when standard output did not take it. A command that
   returns 2 has said why. */
static int tool_stdout_done(const char* who, int rc) {
    if (rc != 2 && (fflush(stdout) != 0 || ferror(stdout))) {
        fprintf(stderr, "%s: cannot write to standard output\n", who);
        return 2;
    }
    return rc;
}

#endif
