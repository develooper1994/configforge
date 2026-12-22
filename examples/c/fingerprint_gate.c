/*
 * fingerprint_gate.c - start only under a configuration someone approved.
 *
 *     ./fingerprint_gate                          print this one's fingerprint
 *     ./fingerprint_gate sha256:...               start only if it is that one
 *     ./fingerprint_gate sha256:... --server.port=9000   another one: refused
 *
 * The fingerprint is SHA-256 (CF_FP_SHA256) because it decides something:
 * with FNV-1a, the default, a second configuration of the same fingerprint
 * can be made on purpose. Exit status: 0 started, 1 no configuration, 3 not
 * the approved one.
 */

#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

int main(int argc, char** argv) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  cfg;
    char        now[72]; /* "sha256:", 64 digits and the NUL */
    int         rc = 0;

    /* What follows the approved fingerprint is the program's own command
       line; the fingerprint stands where a program's name does. */
    if (argc > 1) {
        cf_builder_cli(b, "cli", CF_RANK_CLI, argc - 1, argv + 1);
    }
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cf_builder_text(b, "server.host", "0.0.0.0", 0);
    if (!cf_builder_fingerprint(b, CF_FP_SHA256)) {
        /* cf_builder_create says why. */
    }
    cfg = cf_builder_create(b, &err);
    if (cfg == NULL) {
        fprintf(stderr, "%s\n", err.message);
        return 1;
    }

    (void)cf_fingerprint_text(cfg, now, sizeof now);
    if (argc < 2) {
        printf("%s\n", now);
    } else if (strcmp(now, argv[1]) == 0) { /* no secret: strcmp will do */
        printf("approved, starting on port %ld\n",
               (long)cf_get_int(cfg, "server.port", 0));
    } else {
        printf("refused\n  approved: %s\n  this one: %s\n", argv[1], now);
        rc = 3;
    }
    cf_config_free(cfg);
    return rc;
}
