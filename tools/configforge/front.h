/*
 * front.h - what the files of the front door ask of each other: main.c the rule and
 * the help, alias.c the user's names, run_posix.c and run_win32.c what the system
 * does differently.
 */
#ifndef CONFIGFORGE_FRONT_H
#define CONFIGFORGE_FRONT_H

#include <stddef.h>
#include <stdio.h>

#define FRONT_NAME_MAX 64
/* "configforge-", a name of FRONT_NAME_MAX, ".exe" and a NUL. */
#define FRONT_PROGRAM_MAX (11 + 1 + FRONT_NAME_MAX + 4 + 1)

/* main.c */

/* 1 to FRONT_NAME_MAX bytes of a-z, 0-9 and -, not starting with -. */
int front_is_name(const char* s, size_t n);
/* A command that ships with ConfigForge. */
int front_is_ours(const char* s);
/* The program of the command `name`, a name of front_is_name's. */
void front_program(char program[FRONT_PROGRAM_MAX], const char* name);
/* The command saved[0], one of ours, with the `n` saved arguments and then
   argv[2..argc-1]: its exit code. */
int front_start(char** saved, int n, int argc, char** argv);

/* alias.c */

/* `configforge alias` with its arguments: the exit code. */
int front_alias(int argc, char** argv);
/* argv[1] as an alias: 0 when there is none of that name, else 1 with the exit code
   in *rc. */
int front_alias_run(int argc, char** argv, int* rc);

/* run_posix.c, run_win32.c */

/* Runs `program` (configforge-<command>) with the `n` arguments of `saved` and then
   argv[first..argc-1] after its name, found beside this program first and then on
   the PATH, and returns its exit code; or prints why on stderr and returns 2
   when it is not found or cannot be started. On POSIX the program
   replaces this one and this returns only on failure. */
int front_run(const char* program, char** saved, int n, int first, int argc,
              char** argv);
/* argv[0], for front_has. */
void front_self(const char* argv0);
/* Whether front_run finds `program`. */
int front_has(const char* program);
/* The user's file of aliases to read, or NULL, with *none set when there is none and
   not when it cannot be read. */
FILE* front_alias_open(int* none);
/* That file replaced by `n` bytes, whole or not at all, its directory made: 1, or 0
   with the reason on stderr. */
int front_alias_write(const char* text, size_t n);

#endif /* CONFIGFORGE_FRONT_H */
