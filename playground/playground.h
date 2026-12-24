/*
 * playground.h - the library behind the documentation's playground (G-8, D-162).
 *
 * Built for WebAssembly these are what the page calls; built for the host they
 * are what playground/test_play.c calls.
 */

#ifndef CONFIGFORGE_PLAYGROUND_H
#define CONFIGFORGE_PLAYGROUND_H

#include <stddef.h>

#ifdef __wasm__
#define PLAY_API(name) __attribute__((export_name(#name)))
#else
#define PLAY_API(name)
#endif

/* The longest answer, its NUL included. A longer one ends in PLAY_CUT. */
#define PLAY_OUT (64u * 1024u)
#define PLAY_CUT "\n... cut at 64 KiB\n"

/* Room for the page's strings. */
PLAY_API(cf_play_alloc) void* cf_play_alloc(size_t n);
PLAY_API(cf_play_free) void cf_play_free(void* p);

/* A configuration from texts alone, and why `key` has its value - every key
   for an empty one. What refuses the configuration is the answer otherwise.

     schema     the contract, a JSON Schema; empty for none
     file_name  names the file and, by its extension, its format
     file       the file's text; empty for no file
     env        one NAME=value a line; APP_ is the prefix
     args       one argument a line, such as --server.port=7000

   The answer is valid until the next call. */
PLAY_API(cf_play_explain)
const char* cf_play_explain(const char* schema, const char* file_name, const char* file,
                            char* env, char* args, const char* key);

/* The library's version. */
PLAY_API(cf_play_version) const char* cf_play_version(void);

#endif /* CONFIGFORGE_PLAYGROUND_H */
