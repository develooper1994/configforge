/* Before creating any threads, fork with a completed immutable snapshot. */
#define _POSIX_C_SOURCE 200809L

#include <stdio.h>

#if defined(__unix__) || defined(__APPLE__)
#include <configforge/configforge.h>

#include <errno.h>
#include <sys/wait.h>
#include <unistd.h>

static int expected(const cf_config* cfg) {
    return cf_get_int(cfg, "server.port", 0) == 8080 &&
           cf_get_int(cfg, "pool.size", 0) == 4 &&
           cf_get_int(cfg, "limit.per_minute", 0) == 600;
}

int main(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  cfg;
    pid_t       child;
    pid_t       waited;
    int         status;
    int         ok;

    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cf_builder_int(b, "pool.size", 4, 1, 32, 0);
    cf_builder_int(b, "limit.per_minute", 600, 1, 10000, 0);
    cfg = cf_builder_create(b, &err);
    if (cfg == NULL) {
        return 1;
    }
    child = fork();
    if (child == 0) {
        /* No inherited live handle or reference-count change. */
        _exit(expected(cfg) ? 0 : 1);
    }
    ok = expected(cfg);
    cf_config_free(cfg);
    if (child < 0) {
        return 1;
    }
    do {
        waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    if (!ok || waited != child || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        return 1;
    }
    puts("child read the parent's snapshot");
    return 0;
}
#else
int main(void) {
    puts("skipped: no POSIX");
    return 0;
}
#endif
