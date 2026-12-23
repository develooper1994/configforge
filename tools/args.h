/*
 * args.h - a program's arguments in UTF-8, as the library takes a path (D-15).
 * C89.
 */
#ifndef CONFIGFORGE_TOOLS_ARGS_H
#define CONFIGFORGE_TOOLS_ARGS_H

/* What `command` returns for main's arguments. On Windows main has them in the
   active code page, which cannot spell every path, so they are read again from
   the wide command line; elsewhere they are given as they are. */
int tool_run(int argc, char** argv, int (*command)(int argc, char** argv));

#endif
