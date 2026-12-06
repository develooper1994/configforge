/* serve.c - answer a report request from the program's own poll loop.
 *
 * Run ./serve for one local request, or ./serve --listen and collect a
 * report with configforge doctor pull unix:serve.sock.
 */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200112L /* NOLINT(bugprone-reserved-identifier) */
#endif

#include <configforge/configforge.h>

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#define SERVE_SOCKET "serve.sock"

static volatile sig_atomic_t serve_stop;

/* Guarantee: only the shutdown flag is changed by the signal handler. */
static void serve_interrupt(int signum) {
    (void)signum;
    serve_stop = 1;
}

/* Guarantee: the socket address names a path in the working directory. */
static void serve_address(struct sockaddr_un* address) {
    memset(address, 0, sizeof *address);
    address->sun_family = AF_UNIX;
    memcpy(address->sun_path, SERVE_SOCKET, sizeof SERVE_SOCKET);
}

/* Guarantee: the caller owns the listener and its socket path on success. */
static int serve_listener(void) {
    struct sockaddr_un address;
    int                fd = socket(AF_UNIX, SOCK_STREAM, 0);

    if (fd < 0) {
        return -1;
    }
    serve_address(&address);
    unlink(SERVE_SOCKET);
    if (bind(fd, (struct sockaddr*)&address, (socklen_t)sizeof address) < 0) {
        close(fd);
        return -1;
    }
    if (listen(fd, 1) < 0) {
        close(fd);
        unlink(SERVE_SOCKET);
        return -1;
    }
    return fd;
}

/* Guarantee: the returned client has sent the entire request. */
static int serve_client(void) {
    static const char  request[] = "GET /report HTTP/1.0\r\n\r\n";
    struct sockaddr_un address;
    int                fd   = socket(AF_UNIX, SOCK_STREAM, 0);
    size_t             sent = 0;

    if (fd < 0) {
        return -1;
    }
    serve_address(&address);
    if (connect(fd, (struct sockaddr*)&address, (socklen_t)sizeof address) < 0) {
        close(fd);
        return -1;
    }
    while (sent < sizeof request - 1) {
        ssize_t n = write(fd, request + sent, sizeof request - 1 - sent);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            close(fd);
            return -1;
        }
        sent += (size_t)n;
    }
    return fd;
}

/* Guarantee: the example prints only the status line and first key once found. */
static int serve_show(int fd) {
    static char answer[8192];
    size_t      used = 0;
    char*       status_end;
    char*       keys;
    char*       key;
    char*       key_end;

    while (used < sizeof answer - 1) {
        ssize_t n = read(fd, answer + used, sizeof answer - 1 - used);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n < 0) {
            return 0;
        }
        if (n == 0) {
            break;
        }
        used += (size_t)n;
    }
    answer[used] = '\0';
    status_end   = strstr(answer, "\r\n");
    keys         = strstr(answer, "\"keys\": {");
    if (status_end == NULL || keys == NULL) {
        return 0;
    }
    key = keys + sizeof "\"keys\": {" - 1;
    key += strspn(key, " \t\r\n");
    if (*key != '"') {
        return 0;
    }
    ++key;
    key_end = strchr(key, '"');
    if (key_end == NULL) {
        return 0;
    }
    *status_end = '\0';
    *key_end    = '\0';
    printf("the loop served one request: %s\nits first key: %s\n", answer, key);
    return 1;
}

/* Guarantee: every accepted socket is closed before the loop continues. */
static int serve_loop(const cf_config* cfg, int listener, cf_watcher* watcher,
                      int one_request) {
    cf_report_info   info = CF_REPORT_INFO_INIT;
    cf_serve_options opt  = CF_SERVE_OPTIONS_INIT;
    struct pollfd    ready[2];

    info.application = "serve";
    opt.info         = &info;
    ready[0].fd      = listener;
    ready[0].events  = POLLIN;
    ready[1].fd      = watcher == NULL ? -1 : cf_watcher_fd(watcher);
    ready[1].events  = POLLIN;

    while (!serve_stop) {
        int n = poll(ready, 2, one_request ? 10000 : 1000);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n < 0 || (one_request && n == 0)) {
            return 0;
        }
        if ((ready[0].revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
            return 0;
        }
        if ((ready[1].revents & POLLIN) != 0 && cf_watcher_drain(watcher)) {
            puts("the file changed");
            fflush(stdout);
        }
        if ((ready[0].revents & POLLIN) != 0) {
            int fd = accept(listener, NULL, NULL);
            if (fd >= 0) {
                cf_error err = CF_ERROR_INIT;
                cf_bool  ok  = cf_serve_report(cfg, fd, &opt, &err);
                close(fd);
                if (!ok) {
                    fprintf(stderr, "serve: %s\n", err.message);
                }
                if (one_request) {
                    return ok;
                }
            }
        }
    }
    return 1;
}

/* Guarantee: the configuration, watcher and socket are released on return. */
int main(int argc, char** argv) {
    const int        listen_only = argc == 2 && strcmp(argv[1], "--listen") == 0;
    cf_error         err         = CF_ERROR_INIT;
    cf_builder*      builder;
    cf_config*       cfg;
    cf_watcher*      watcher;
    int              listener;
    int              ok = 0;
    struct sigaction action;

    if (argc != 1 && !listen_only) {
        fputs("usage: serve [--listen]\n", stderr);
        return 1;
    }
    memset(&action, 0, sizeof action);
    action.sa_handler = serve_interrupt;
    if (sigemptyset(&action.sa_mask) < 0 || sigaction(SIGINT, &action, NULL) < 0 ||
        sigaction(SIGTERM, &action, NULL) < 0) {
        perror("serve: signals");
        return 1;
    }
    builder = cf_build(NULL);
    if (builder == NULL) {
        fputs("serve: cannot start\n", stderr);
        return 1;
    }
    cf_builder_file(builder, "file", CF_RANK_USER_FILE, "serve.ini", NULL, 0);
    cf_builder_int(builder, "server.port", 8080, 1, 65535, 0);
    cfg = cf_builder_create(builder, &err);
    if (cfg == NULL) {
        fprintf(stderr, "serve: %s\n", err.message);
        return 1;
    }
    listener = serve_listener();
    if (listener < 0) {
        perror("serve: " SERVE_SOCKET);
        cf_config_free(cfg);
        return 1;
    }

    watcher = cf_watcher_open(cfg, NULL, &err);
    if (listen_only) {
        puts("listening on " SERVE_SOCKET);
        fflush(stdout);
        ok = serve_loop(cfg, listener, watcher, 0);
    } else {
        int client = serve_client();
        if (client >= 0) {
            ok = serve_loop(cfg, listener, watcher, 1) && serve_show(client);
            close(client);
        } else {
            perror("serve: local request");
        }
    }
    cf_watcher_close(watcher);
    close(listener);
    unlink(SERVE_SOCKET);
    cf_config_free(cfg);
    return ok ? 0 : 1;
}
