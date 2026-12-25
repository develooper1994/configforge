/*
 * playground.c - why a value is what it is, from texts (G-8, D-162).
 *
 * No file and no environment of the machine's: the page has the four texts,
 * and this makes the call a program would make of them.
 */

#include "playground.h"

#include <configforge/configforge.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PLAY_LINES 256

static char   g_out[PLAY_OUT];
static size_t g_n;
static int    g_cut;

/* The buffer's rest, for a function that measures or writes. */
static size_t rest(void) {
    return sizeof g_out - g_n;
}

/* Take `n` more bytes, as a measure-or-write function answered. */
static void took(size_t n) {
    if (n >= rest()) {
        g_n   = sizeof g_out - 1u;
        g_cut = 1;
    } else {
        g_n += n;
    }
}

static void say(const char* s) {
    size_t n    = strlen(s);
    size_t room = rest() - 1u;

    memcpy(g_out + g_n, s, n < room ? n : room);
    g_out[g_n + (n < room ? n : room)] = '\0';
    took(n);
}

static const char* answer(void) {
    if (g_cut) {
        strcpy(g_out + sizeof g_out - sizeof PLAY_CUT, PLAY_CUT);
    }
    return g_out;
}

/* The lines of `text`, ended in place, from v[from] on; NULL after the last.
   0 when there are more than v has room for. */
static int lines(char* text, char** v, int from) {
    int   n = from;
    char* p = text;

    while (*p != '\0') {
        size_t len  = strcspn(p, "\r\n");
        char*  next = p + len;

        while (*next == '\r' || *next == '\n') {
            *next++ = '\0';
        }
        if (len > 0) {
            if (n == PLAY_LINES) {
                return 0;
            }
            v[n++] = p;
        }
        p = next;
    }
    v[n] = NULL;
    return 1;
}

static int count(char* const* v) {
    int n = 0;

    while (v[n] != NULL) {
        ++n;
    }
    return n;
}

static void explain(const cf_config* cfg, const char* key) {
    took(cf_explain(cfg, key, g_out + g_n, rest()));
}

void* cf_play_alloc(size_t n) {
    return malloc(n);
}

void cf_play_free(void* p) {
    free(p);
}

const char* cf_play_version(void) {
    return cf_version();
}

const char* cf_play_explain(const char* schema, const char* file_name, const char* file,
                            char* env, char* args, const char* key) {
    static char  program[] = "app";
    static char* environment[PLAY_LINES + 1];
    static char* argv[PLAY_LINES + 1];
    cf_error     err = CF_ERROR_INIT;
    cf_builder*  b;
    cf_config*   cfg;

    g_n      = 0;
    g_cut    = 0;
    g_out[0] = '\0';
    argv[0]  = program;
    if (!lines(env, environment, 0) || !lines(args, argv, 1)) {
        say("at most 256 lines of environment, and of arguments\n");
        return answer();
    }

    b = cf_build(NULL);
    if (schema[0] != '\0') {
        cf_builder_schema(b, schema, strlen(schema), "contract");
    }
    if (file[0] != '\0') {
        cf_builder_document(b, file_name, CF_RANK_USER_FILE, file, strlen(file), NULL,
                            0);
    }
    cf_builder_env(b, "env", CF_RANK_ENV, "APP_", environment);
    cf_builder_cli(b, "cli", CF_RANK_CLI, count(argv), argv);
    cfg = cf_builder_create(b, &err);
    if (cfg == NULL) {
        say("refused: ");
        say(err.message);
        if (err.source != NULL && strstr(err.message, err.source) == NULL) {
            say("\n  at ");
            say(err.source);
            if (err.where.line > 0) {
                char at[64];

                sprintf(at, ":%lu:%lu", (unsigned long)err.where.line,
                        (unsigned long)err.where.col);
                say(at);
            }
        }
        say("\n");
        return answer();
    }

    if (key[0] != '\0') {
        explain(cfg, key);
    } else {
        cf_iter it;
        int     any = 0;

        if (cf_iter_keys(&it, cfg, NULL)) {
            while (!g_cut && cf_iter_next(&it)) {
                if (any) {
                    say("\n");
                }
                any = 1;
                explain(cfg, it.key);
            }
        }
        if (!any) {
            say("no key has a value\n");
        }
    }
    cf_config_free(cfg);
    return answer();
}
