/* A signal requests a reload; the normal event loop does the work. */
#define _POSIX_C_SOURCE 200809L
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif

#include <stdio.h>

#if (defined(__unix__) || defined(__APPLE__)) && defined(CF_EXAMPLE_INI)
#include <configforge/configforge.h>

#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <unistd.h>

static volatile sig_atomic_t reload_requested;

static void request_reload(int signo) {
    (void)signo;
    reload_requested = 1;
}

static cf_builder* build(void* user) {
    cf_builder* b = cf_build(NULL);
    cf_builder_int(b, "server.port", 1, 1, 65535, 0);
    cf_builder_file(b, "service", CF_RANK_USER_FILE, (const char*)user, "ini", 0);
    return b;
}

static int write_port(const char* path, int port) {
    FILE* f = fopen(path, "w");
    int   ok;
    if (f == NULL) {
        return 0;
    }
    ok = fprintf(f, "[server]\nport = %d\n", port) > 0;
    return fclose(f) == 0 && ok;
}

static int current_port(cf_live* live) {
    cf_config* cfg  = cf_live_get(live);
    int        port = (int)cf_get_int(cfg, "server.port", 0);
    cf_config_free(cfg);
    return port;
}

static int event_loop_tick(cf_live* live, const sigset_t* hup) {
    cf_error err = CF_ERROR_INIT;
    sigset_t previous;
    int      reload;

    /* Don't lose a notification between testing the flag and clearing it. */
    if (sigprocmask(SIG_BLOCK, hup, &previous) != 0) {
        return 0;
    }
    reload           = reload_requested != 0;
    reload_requested = 0;
    if (sigprocmask(SIG_SETMASK, &previous, NULL) != 0 || !reload) {
        return 0;
    }
    return cf_live_reload(live, &err) == CF_LIVE_SWAPPED;
}

int main(void) {
    char             dir[] = "/tmp/cfg-sighup-XXXXXX";
    char             path[sizeof dir + sizeof "/service.ini"];
    struct sigaction action = {0};
    sigset_t         hup;
    cf_error         err   = CF_ERROR_INIT;
    cf_live*         live  = NULL;
    int              ok    = 0;
    int              wrote = 0;

    if (mkdtemp(dir) == NULL) {
        return 1;
    }
    sprintf(path, "%s/service.ini", dir);
    action.sa_handler = request_reload;
    if (sigemptyset(&action.sa_mask) == 0 && sigemptyset(&hup) == 0 &&
        sigaddset(&hup, SIGHUP) == 0 && sigaction(SIGHUP, &action, NULL) == 0) {
        wrote = write_port(path, 8080);
    }
    if (wrote) {
        live = cf_live_open(CF_LIVE_MANUAL, build, NULL, path, NULL, &err);
        if (live != NULL && current_port(live) == 8080 && write_port(path, 9443) &&
            raise(SIGHUP) == 0 && event_loop_tick(live, &hup)) {
            ok = current_port(live) == 9443;
        }
    }
    cf_live_close(live);
    if (unlink(path) != 0 && errno != ENOENT) {
        ok = 0;
    }
    if (rmdir(dir) != 0 || !ok) {
        return 1;
    }
    puts("reload ran outside the handler");
    return 0;
}
#else
int main(void) {
    puts("skipped: requires POSIX and INI");
    return 0;
}
#endif
