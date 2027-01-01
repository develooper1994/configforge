/*
 * directives.c - a file format of the program's own.
 *
 * Many daemons read a file of `Directive arguments` lines, their words `yes`
 * and `no`, a directive given again one more of its kind. None of the
 * library's formats is that, so the program supplies a codec: a function that
 * tells the loader what it reads, and where. The rest - the contract, the
 * other sources, explain(), what a typo is told - is as for any file:
 *
 *     ./directives
 *
 * The suite checks its output.
 */

#include <configforge/configforge.h>
#include <configforge/cf_serialize.h>

#include <ctype.h>
#include <stdio.h>
#include <string.h>

/* What the reader has to know of a directive: the contract has the rest. */
enum { ONE, YES_NO, AGAIN };
static const struct {
    const char* name;
    int         takes;
} directives[] = {{"port", ONE}, {"user", ONE}, {"syslog", YES_NO}, {"listen", AGAIN}};
#define NDIRECTIVES (sizeof directives / sizeof directives[0])

typedef struct line {
    char        name[64]; /* in lower case: `Port` is `port` */
    const char* arg;
    size_t      narg;
    cf_loc      at;
} line;

/* The next line with a directive, or false at the end. */
static int next_line(const char** p, const char* end, line* l) {
    while (*p < end) {
        const char* s   = *p;
        const char* eol = (const char*)memchr(s, '\n', (size_t)(end - s));
        size_t      n   = 0;

        eol = (eol != NULL) ? eol : end;
        *p  = (eol < end) ? eol + 1 : end;
        ++l->at.line;
        while (s < eol && isspace((unsigned char)*s)) {
            ++s;
        }
        while (eol > s && isspace((unsigned char)eol[-1])) {
            --eol;
        }
        if (s == eol || *s == '#') {
            continue;
        }
        for (; s < eol && !isspace((unsigned char)*s); ++s) {
            if (n + 1 < sizeof l->name) {
                l->name[n++] = (char)tolower((unsigned char)*s);
            }
        }
        l->name[n] = '\0';
        while (s < eol && isspace((unsigned char)*s)) {
            ++s;
        }
        l->arg  = s;
        l->narg = (size_t)(eol - s);
        return 1;
    }
    return 0;
}

static int takes(const char* name) {
    size_t i;

    for (i = 0; i < NDIRECTIVES; ++i) {
        if (strcmp(directives[i].name, name) == 0) {
            return directives[i].takes;
        }
    }
    return ONE; /* not one of ours: the contract says so, and what it may be */
}

/* The document is one table. A value goes to the loader with its name, its
   place, and whether the contract is to decide its type (the last CF_TRUE). */
static cf_bool read_directives(const cf_blob* in, const cf_doc_sink* out,
                               cf_error* err) {
    const char* end = in->p + in->n;
    const char* p   = in->p;
    line        l;
    cf_value    v;
    size_t      i;

    memset(&l, 0, sizeof l);
    l.at.file = in->name;
    if (!out->begin_table(out->ctx, NULL, 0)) {
        return CF_FALSE;
    }
    while (next_line(&p, end, &l)) {
        int     kind = takes(l.name);
        cf_bool text = CF_TRUE;

        if (kind == AGAIN) {
            continue;
        }
        cf_value_text(&v, l.arg, l.narg);
        if (kind == YES_NO) {
            text = CF_FALSE;
            if (l.narg == 3 && memcmp(l.arg, "yes", 3) == 0) {
                cf_value_bool(&v, CF_TRUE);
            } else if (l.narg == 2 && memcmp(l.arg, "no", 2) == 0) {
                cf_value_bool(&v, CF_FALSE);
            } else {
                return cf_error_set(err, CF_E_SOURCE, NULL, in->name,
                                    "%s:%u: %s takes yes or no", in->name, l.at.line,
                                    l.name);
            }
        }
        if (!out->scalar(out->ctx, l.name, strlen(l.name), &v, text, &l.at)) {
            return CF_FALSE;
        }
    }
    /* A list comes in one piece, so its lines are looked for again. */
    for (i = 0; i < NDIRECTIVES; ++i) {
        const char* name = directives[i].name;

        if (directives[i].takes != AGAIN) {
            continue;
        }
        if (!out->begin_array(out->ctx, name, strlen(name))) {
            return CF_FALSE;
        }
        l.at.line = 0;
        for (p = in->p; next_line(&p, end, &l);) {
            cf_value_text(&v, l.arg, l.narg);
            if (strcmp(l.name, name) == 0 &&
                !out->scalar(out->ctx, NULL, 0, &v, CF_TRUE, &l.at)) {
                return CF_FALSE;
            }
        }
        if (!out->end(out->ctx)) {
            return CF_FALSE;
        }
    }
    return out->end(out->ctx);
}

static const cf_codec directives_codec = {sizeof(cf_codec),
                                          "directives",
                                          ".directives",
                                          CF_CODEC_READ | CF_CODEC_ARRAYS,
                                          read_directives,
                                          NULL,
                                          0,
                                          NULL,
                                          NULL,
                                          NULL,
                                          NULL};

static cf_config* load(const char* text, cf_error* err) {
    cf_builder* b = cf_build(NULL);
    cf_def      listen;

    cf_builder_codec(b, &directives_codec);
    cf_builder_document(b, "daemon.conf", CF_RANK_USER_FILE, text, strlen(text),
                        "directives", 0);
    cf_builder_int(b, "port", 8080, 1, 65535, 0);
    cf_builder_text(b, "user", "nobody", 0);
    cf_builder_bool(b, "syslog", CF_FALSE, 0);
    cf_def_init(&listen, CF_TYPE_TEXT, "listen");
    listen.list_mode = CF_LIST_REPLACE;
    cf_builder_define(b, &listen);
    cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    return cf_builder_create(b, err);
}

static void refused(const char* text) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load(text, &err);

    if (c == NULL) {
        printf("refused: %s\n  set at %s\n", err.message, err.source);
    }
    cf_config_free(c);
    cf_error_clear(&err);
}

int main(void) {
    static const char good[] = "# the daemon's file\n"
                               "Port 8888\n"
                               "Syslog yes\n"
                               "Listen 127.0.0.1\n"
                               "Listen ::1\n";
    static char       why[2048];
    cf_error          err = CF_ERROR_INIT;
    cf_config*        c   = load(good, &err);
    char              key[32];
    size_t            i;

    if (c == NULL) {
        fprintf(stderr, "directives: %s\n", err.message);
        return 1;
    }
    printf("port %d, syslog %s, user %s\n", (int)cf_get_int(c, "port", 0),
           cf_get_bool(c, "syslog", CF_FALSE) ? "on" : "off",
           cf_get_text(c, "user", ""));
    for (i = 0; i < cf_array_count(c, "listen"); ++i) {
        cf_array_key(key, sizeof key, "listen", i);
        printf("listens on %s\n", cf_get_text(c, key, ""));
    }
    cf_explain(c, "listen", why, sizeof why); /* the whole list, line by line */
    printf("\n%s\n", why);
    cf_config_free(c);

    refused("Prot 8888\n");
    refused("Port 99999\n");
    refused("Syslog maybe\n");
    return 0;
}
