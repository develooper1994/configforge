/*
 * out_file.h - the file a tool's --out names, for every tool that writes
 * one. C89.
 */
#ifndef CONFIGFORGE_TOOLS_OUT_FILE_H
#define CONFIGFORGE_TOOLS_OUT_FILE_H

#include <configforge/cf_file.h>

#include <stddef.h>
#include <stdio.h>

/* `data` as the whole of `path`. A regular file, or a name that is not there,
   is replaced whole or not at all (D-127); a symbolic link stays and the file
   it names is replaced; anything else (a device, a FIFO, /dev/stdout) is
   written through. A regular file whose path is too long to be replaced so is
   refused, and not touched. Nothing is removed. 0, or -1 with why in `err`. */
int out_file_write(const char* path, const void* data, size_t size, cf_error* err);

/* A scratch file for output printed piece by piece, so that `path` is not
   touched before all of it is made; `text`: written as a text stream writes.
   NULL when there is none. */
FILE* out_file_stage(int text);

/* What `stage` holds as out_file_write, and `stage` closed. */
int out_file_commit(FILE* stage, const char* path, cf_error* err);

/* Nonzero when both names are one file that is there. */
int out_file_same(const char* a, const char* b);

/* Nonzero when writing both would leave only the second: they name one regular
   file, one that is there or one that would be made. Two names of a device
   take both outputs. */
int out_file_collide(const char* a, const char* b);

/* Nonzero when `path` names something that is there. */
int out_file_there(const char* path);

/* Nonzero when `path` names a regular file, through a link or not: one that can
   be read again and put back. */
int out_file_regular(const char* path);

/* Whether `path` is a regular file of at most `most` bytes; 0 where the system does not
   say. */
int out_file_small(const char* path, unsigned long most);

/* A file a tool has made and takes back. Nonzero when it is gone. */
int out_file_remove(const char* path);

#endif
