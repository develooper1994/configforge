/*
 * test_play.c - the playground's entry point, on the host (G-8).
 */

#include "playground.h"

#include <stdio.h>
#include <string.h>

static int g_failed;

static void has(const char* out, const char* want) {
    if (strstr(out, want) == NULL) {
        printf("no \"%s\" in:\n%.2000s\n", want, out);
        ++g_failed;
    }
}

static const char g_schema[] =
    "{\"type\":\"object\",\"properties\":{\"server\":{\"type\":\"object\","
    "\"properties\":{\"port\":{\"type\":\"integer\",\"default\":8080,"
    "\"minimum\":1,\"maximum\":65535}}}}}";

static const char* run(const char* schema, const char* file, const char* env,
                       const char* args, const char* key) {
    static char e[4096];
    static char a[4096];

    strcpy(e, env);
    strcpy(a, args);
    return cf_play_explain(schema, "app.toml", file, e, a, key);
}

int main(void) {
    static const char file[] = "[server]\nport = 9443\n";
    static char       big[200000];
    static char       many[4096];
    const char*       out;
    size_t            n;
    size_t            i;

    /* All four layers, and each one's place. */
    out = run(g_schema, file, "APP_SERVER__PORT=7001\r\nOTHER=1\n",
              "--server.port=7000\n", "server.port");
    has(out, "7000");
    has(out, "selected");
    has(out, "APP_SERVER__PORT");
    has(out, "app.toml:2:");
    has(out, "8080");

    /* Every key, for no key. */
    out = run("", "a = 1\nb = \"x\"\n", "", "", "");
    has(out, "app.toml:1:");
    has(out, "app.toml:2:");
    has(run("", "", "", "", ""), "no key has a value");

    /* What refuses it is the answer. */
    has(run(g_schema, "[server]\nport = 99999\n", "", "", ""),
        "refused: server.port: 99999 is outside 1..65535\n  at app.toml:2:8\n");
    has(run(g_schema, "[server\n", "", "", ""), "refused: app.toml:1:");
    has(run("{", "", "", "", ""), "refused: ");
    has(run(g_schema, "[server]\npot = 1\n", "", "", ""), "server.port");

    /* A longer answer is cut, and says so. */
    n = 0;
    for (i = 0; n + 32u < sizeof big; ++i) {
        n += (size_t)sprintf(big + n, "key%05u = %u\n", (unsigned)i, (unsigned)i);
    }
    out = run("", big, "", "", "");
    if (strlen(out) != PLAY_OUT - 1u) {
        printf("a cut answer of %u bytes\n", (unsigned)strlen(out));
        ++g_failed;
    }
    has(out + strlen(out) - strlen(PLAY_CUT), PLAY_CUT);
    has(run(g_schema, "", "", "", ""), "8080"); /* and the next is whole */

    /* More lines than there is room for. */
    for (i = 0; i < 300u; ++i) {
        strcpy(many + i * 4u, "A=1\n");
    }
    has(run("", "", many, "", ""), "at most 256 lines");

    printf("playground %s: %s\n", cf_play_version(), g_failed ? "failed" : "ok");
    return g_failed != 0;
}
