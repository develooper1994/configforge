/*
 * args.h - a program's arguments in UTF-8, as the library takes a path (D-15).
 * C89.
 */
#ifndef CONFIGFORGE_TOOLS_ARGS_H
#define CONFIGFORGE_TOOLS_ARGS_H

/* What a program writes in place of main, which args.c has. On Windows main is
   given its arguments in the active code page, which cannot spell every path,
   so args.c has wmain there and gives them on in UTF-8. */
int tool_main(int argc, char** argv);

#endif
