/*
 * script.c - any bytes as a script of SQL (Q-4, D-317): the authorizer lets nothing out
 * of the database in memory, and a document that is made of its tables is one that its
 * format's reader takes.
 */

#include "whole.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size);

/* The document as JSON, and that read again. */
static void written(cv_tree* t, cf_arena* ar) {
    const cf_codec* json = cf_codec_by_name("json");
    cf_error        err  = CF_ERROR_INIT;
    cv_result       res;
    cv_tree         back;

    if (cv_write(t, json, &res, 0u, &err) != 0 || res.nfindings != 0u) {
        return;
    }
    if (cv_read(ar, &res.out, json, &back, &err) != 0) {
        fprintf(stderr, "script: %s\n", err.message);
        abort();
    }
}

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size) {
    char     err[768];
    char*    text = (char*)malloc(size + 1u);
    q_limits lim;
    w_db     w;
    cv_tree  t;

    if (text == NULL) {
        return 0;
    }
    if (size != 0u) {
        memcpy(text, data, size);
    }
    text[size] = '\0';
    q_limits_init(&lim);
    lim.table_bytes = (size_t)1024 * 1024;
    lim.timeout_ms  = 1000UL;
    memset(&w, 0, sizeof w);
    w.name = "script";
    w.lim  = &lim;
    w.ar   = cf_arena_new(NULL, 0);
    if (w.ar != NULL && w_run(&w, text, err, sizeof err) == 0 &&
        w_tree(&w, NULL, 0u, &t, err, sizeof err) == 0) {
        written(&t, w.ar);
    }
    w_close(&w);
    cf_arena_free(w.ar);
    free(text);
    return 0;
}
