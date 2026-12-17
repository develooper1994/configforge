#include <configforge/configforge.h>
#include <configforge/cf_encoding.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char** argv) {
    cf_builder* b;
    cf_config* cfg;
    unsigned flags = 0;
    const char* fmt;
    cf_error e = CF_ERROR_INIT;

    if (argc != 4 || (strcmp(argv[3], "auto") != 0 &&
                     !cf_encoding_by_name(argv[3], &flags))) {
        return 4;
    }
    fmt = strcmp(argv[2], "auto") == 0 ? NULL : argv[2];
    b = cf_build(NULL);
    if (b == NULL || !cf_builder_file(b, "file", CF_RANK_USER_FILE, argv[1], fmt, flags)) {
        return 4;
    }
    cfg = cf_builder_create(b, &e);
    if (cfg == NULL) {
        printf("%d|%d|%u|%u|%lu|%s\n", e.code, e.reason, e.where.line, e.where.col,
               (unsigned long)e.offset, e.message);
        cf_error_clear(&e);
        return 1;
    }
    {
        size_t n;
        const char* v = cf_get_text_n(cfg, "key", &n, NULL);
        if (v != NULL) {
            (void)fwrite(v, 1, n, stdout);
        }
    }
    cf_config_free(cfg);
    cf_error_clear(&e);
    return 0;
}
