/*
 * manifest.c - what a `gen build` was made from, as JSON (D-210): the
 * inputs and the contract with their SHA-256, the keys left to the run and
 * the sealed ones, and the output with its own.
 */

#include "gen.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void mf_hex(char* out, const unsigned char sum[32]) {
    static const char hex[] = "0123456789abcdef";
    size_t            i;

    for (i = 0; i < 32u; ++i) {
        out[2u * i]        = hex[sum[i] >> 4];
        out[(2u * i) + 1u] = hex[sum[i] & 15u];
    }
    out[64] = '\0';
}

/* The SHA-256 of the bytes of the file at `path`, as `hex`. */
static cf_bool mf_file(const char* path, char* hex) {
    unsigned char sum[32];
    FILE*         f    = (FILE*)cf_platform_fopen(path, "rb");
    char*         held = NULL;
    size_t        room = 16384u;
    size_t        n    = 0;
    cf_bool       ok   = (f != NULL) ? CF_TRUE : CF_FALSE;

    while (ok) {
        char* more = (char*)realloc(held, room);

        if (more == NULL) {
            ok = CF_FALSE;
            break;
        }
        held = more;
        n += fread(held + n, 1, room - n, f);
        if (n < room) {
            ok = (ferror(f) == 0) ? CF_TRUE : CF_FALSE;
            break;
        }
        room *= 2u;
    }
    if (f != NULL) {
        (void)fclose(f);
    }
    if (ok) {
        cf_sha256(held, n, sum);
        mf_hex(hex, sum);
    }
    free(held);
    return ok;
}

static void mf_text(cf_sink* out, const char* before, const char* z) {
    cf_sink_puts(out, before);
    if (z == NULL) {
        cf_sink_puts(out, "null");
    } else {
        cf_sink_json_string(out, z, strlen(z));
    }
}

/* The keys `which` picks, in the contract's order, which is sorted; null
   when no --runtime said what the run may set. */
static void mf_keys(cf_sink* out, const char* name, const gen_manifest* m, int which) {
    cf_bool first = CF_TRUE;
    size_t  i;

    cf_sink_fmt(out, ",\n  \"%s\": ", name);
    if (m->state == NULL) {
        cf_sink_puts(out, "null");
        return;
    }
    cf_sink_puts(out, "[");
    for (i = 0; i < cf_contract_count(m->defs); ++i) {
        if (m->state[i] == (unsigned char)which) {
            mf_text(out, first ? "" : ", ", cf_contract_at(m->defs, i)->key);
            first = CF_FALSE;
        }
    }
    cf_sink_puts(out, "]");
}

/* The digests are computed once: `hex` is the inputs' and then the
   contract's, `sum` the output's and that of the file beside it. */
static size_t mf_write(const gen_manifest* m, const char (*hex)[65],
                       const char (*sum)[65], const char* epoch, char* buf,
                       size_t cap) {
    cf_sink out;
    size_t  i;

    cf_sink_init(&out, buf, cap);
    cf_sink_puts(&out, "{\n  \"manifest_version\": 1");
    mf_text(&out, ",\n  \"configforge\": ", cf_version());
    mf_text(&out, ",\n  \"profile\": ", m->profile);
    cf_sink_puts(&out, ",\n  \"inputs\": [");
    for (i = 0; i < m->ninput; ++i) {
        mf_text(&out, (i == 0) ? "\n    {\"path\": " : ",\n    {\"path\": ",
                m->input[i].path);
        mf_text(&out, ", \"rank\": ", m->input[i].rank);
        mf_text(&out, ", \"sha256\": ", hex[i]);
        cf_sink_puts(&out, "}");
    }
    cf_sink_puts(&out, "\n  ]");
    mf_text(&out, ",\n  \"contract\": {\"path\": ", m->schema);
    mf_text(&out, ", \"sha256\": ", hex[m->ninput]);
    cf_sink_puts(&out, "}");
    mf_keys(&out, "open", m, GEN_KEY_OPEN);
    mf_keys(&out, "sealed", m, GEN_KEY_SEALED);
    mf_text(&out, ",\n  \"output\": {\"target\": ", m->target);
    mf_text(&out, ", \"path\": ", m->out);
    mf_text(&out, ", \"sha256\": ", sum[0]);
    if (m->beside != NULL) {
        mf_text(&out, ", \"source\": {\"path\": ", m->beside);
        mf_text(&out, ", \"sha256\": ", sum[1]);
        cf_sink_puts(&out, "}");
    }
    cf_sink_puts(&out, "}");
    cf_sink_fmt(&out, ",\n  \"source_date_epoch\": %s\n}\n",
                (epoch != NULL) ? epoch : "null");
    return out.len;
}

char* gen_manifest_make(const gen_manifest* m, const gen_output* o, size_t* n) {
    char (*hex)[65]     = (char (*)[65])calloc(m->ninput + 1u, sizeof *hex);
    const char*   epoch = getenv("SOURCE_DATE_EPOCH");
    unsigned char sum[32];
    char          own[2][65];
    char*         text = NULL;
    size_t        i;

    if (hex == NULL) {
        fputs("gen: no room for the manifest\n", stderr);
        return NULL;
    }
    for (i = 0; i <= m->ninput; ++i) {
        const char* path = (i < m->ninput) ? m->input[i].file : m->file;

        if (path == NULL || !mf_file(path, hex[i])) {
            fprintf(stderr, "gen: cannot read '%s' again for the manifest\n",
                    (path != NULL) ? path : "?");
            free(hex);
            return NULL;
        }
    }
    /* A number of seconds, or it is not what the name promises. */
    if (epoch != NULL && (epoch[0] == '\0' || (epoch[0] == '0' && epoch[1] != '\0') ||
                          strspn(epoch, "0123456789") != strlen(epoch))) {
        fputs("gen: SOURCE_DATE_EPOCH is not a number of seconds; left out\n", stderr);
        epoch = NULL;
    }
    cf_sha256(o->text, o->n, sum);
    mf_hex(own[0], sum);
    own[1][0] = '\0';
    if (o->beside != NULL) {
        cf_sha256(o->beside, o->nbeside, sum);
        mf_hex(own[1], sum);
    }
    *n = mf_write(m, (const char (*)[65])hex, (const char (*)[65])own, epoch, NULL, 0);
    text = (char*)malloc(*n + 1u);
    if (text == NULL) {
        fputs("gen: no room for the manifest\n", stderr);
    } else {
        (void)mf_write(m, (const char (*)[65])hex, (const char (*)[65])own, epoch, text,
                       *n + 1u);
    }
    free(hex);
    return text;
}
