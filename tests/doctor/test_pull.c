/*
 * test_pull.c - Doctor reads the report from an accepted Unix socket (C-10b).
 */

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200112L /* NOLINT(bugprone-reserved-identifier) */
#endif

#include <configforge/cf_doctor.h>
#include <configforge/cf_platform_file.h>
#include <configforge/configforge.h>

#include "../support/cf_test.h"

#if CF_PLATFORM_POSIX && CF_WITH_REPORT

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#define PULL_SOCKET "cf_pull.sock"
#define PULL_OUTPUT "cf_pull_out.json"
#define PULL_ERRORS "cf_pull_err.txt"
#define PULL_MARKER "pull-secret-7731"

/* Guarantee: the report has an ordinary key and a sensitive candidate. */
static cf_config* make_config(void) {
    static const cf_pair pairs[] = {{"db.password", PULL_MARKER}};
    cf_error             err     = CF_ERROR_INIT;
    cf_builder*          builder = cf_build(NULL);

    if (builder == NULL) {
        return NULL;
    }
    cf_builder_int(builder, "server.port", 8080, 1, 65535, 0);
    cf_builder_text(builder, "db.password", NULL, CF_SENSITIVE);
    cf_builder_memory(builder, "mem", 10, pairs, 1);
    return cf_builder_create(builder, &err);
}

/* Guarantee: the listening descriptor is owned by the caller on success. */
static int open_listener(void) {
    struct sockaddr_un address;
    int                fd = socket(AF_UNIX, SOCK_STREAM, 0);

    if (fd < 0) {
        return -1;
    }
    memset(&address, 0, sizeof address);
    address.sun_family = AF_UNIX;
    memcpy(address.sun_path, PULL_SOCKET, sizeof PULL_SOCKET);
    if (bind(fd, (struct sockaddr*)&address, (socklen_t)sizeof address) != 0 ||
        listen(fd, 1) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* Guarantee: on success the caller owns the redirected descriptor. */
static int redirect(int dest, const char* path) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    int redirected;

    if (fd < 0 || fd == dest) {
        return fd;
    }
    redirected = dup2(fd, dest);
    close(fd);
    return redirected;
}

/* Guarantee: the child closes its copy of the listener before exec. */
static pid_t start_doctor(char* doctor, char* target, int listener,
                          int capture_errors) {
    char  command[] = "pull";
    char* args[4];
    pid_t child;

    args[0] = doctor;
    args[1] = command;
    args[2] = target;
    args[3] = NULL;
    child   = fork();
    if (child == 0) {
        int output;
        int errors = -1;

        if (listener >= 0) {
            close(listener);
        }
        output = redirect(STDOUT_FILENO, PULL_OUTPUT);
        if (output < 0) {
            _exit(125);
        }
        if (capture_errors) {
            errors = redirect(STDERR_FILENO, PULL_ERRORS);
            if (errors < 0) {
                close(output);
                _exit(125);
            }
        }
        execv(doctor, args);
        close(output);
        if (errors >= 0) {
            close(errors);
        }
        _exit(127);
    }
    return child;
}

/* Guarantee: the status is a normal child exit code or -1 on failure. */
static int exit_code(pid_t child) {
    int   status;
    pid_t waited;

    do {
        waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    if (waited != child || !WIFEXITED(status)) {
        return -1;
    }
    return WEXITSTATUS(status);
}

/* Guarantee: whenever accepted, the connection is closed before reaping Doctor. */
static void run_request(char* doctor, int listener, const cf_config* cfg, int want) {
    char          target[] = "unix:" PULL_SOCKET;
    pid_t         child    = start_doctor(doctor, target, listener, 0);
    struct pollfd ready;
    int           fd = -1;

    check(child >= 0, "fork Doctor");
    if (child < 0) {
        return;
    }
    ready.fd      = listener;
    ready.events  = POLLIN;
    ready.revents = 0;
    if (poll(&ready, 1, 10000) == 1 && (ready.revents & POLLIN) != 0) {
        fd = accept(listener, NULL, NULL);
    }
    check(fd >= 0, "Doctor connects within 10 seconds");
    if (fd >= 0) {
        if (cfg != NULL) {
            cf_error err = CF_ERROR_INIT;
            check(cf_serve_report(cfg, fd, NULL, &err), "serve the value-blind report");
        }
        close(fd);
    } else {
        kill(child, SIGKILL);
    }
    check(exit_code(child) == want, "Doctor returns the expected status");
}

/* Guarantee: the capture is NUL-terminated even if opening the file fails. */
static void read_capture(const char* path, char* out, size_t cap) {
    FILE* file = fopen(path, "rb");

    out[0] = '\0';
    check(file != NULL, "open the captured output");
    if (file != NULL) {
        size_t n = fread(out, 1, cap - 1, file);
        out[n]   = '\0';
        check(fgetc(file) == EOF && ferror(file) == 0, "read the entire capture");
        fclose(file);
    }
}

/* Guarantee: a rejected target leaves stdout empty and explains the refusal. */
static void check_refused(char* doctor, char* target, const char* message) {
    char  capture[256];
    pid_t child = start_doctor(doctor, target, -1, 1);

    check(child >= 0, "fork Doctor for an invalid target");
    if (child < 0) {
        return;
    }
    check(exit_code(child) == 2, "Doctor refuses the target with status 2");
    read_capture(PULL_OUTPUT, capture, sizeof capture);
    check_text(capture, "", "a refused target writes nothing to stdout");
    read_capture(PULL_ERRORS, capture, sizeof capture);
    check_text(capture, message, "the target refusal is on stderr");
}

/* Guarantee: both socket cases share a listener, which is closed before return. */
static void check_socket(char* doctor, const cf_config* cfg) {
    cf_error   err      = CF_ERROR_INIT;
    cf_doctor* lint     = cf_doctor_new();
    int        listener = open_listener();

    check(lint != NULL, "create a Doctor for linting");
    check(listener >= 0, "listen on " PULL_SOCKET);
    if (listener >= 0) {
        static char capture[65536];

        run_request(doctor, listener, cfg, 0);
        read_capture(PULL_OUTPUT, capture, sizeof capture);
        check(capture[0] == '{', "stdout starts with the JSON object");
        has(capture, "\"configforge_report\": 1", "stdout contains a report");
        has(capture, "\"server.port\"", "the report contains server.port");
        lacks(capture, PULL_MARKER, "the report omits the sensitive value");
        if (lint != NULL) {
            check(cf_doctor_lint_file(lint, PULL_OUTPUT, &err),
                  "Doctor can lint the report");
        }
        run_request(doctor, listener, NULL, 2);
        read_capture(PULL_OUTPUT, capture, sizeof capture);
        check_text(capture, "",
                   "a peer that closes without answering leaves stdout empty");
        close(listener);
    }
    cf_doctor_free(lint);
}

#endif

/* Guarantee: the test removes the socket and the captures before returning. */
int main(int argc, char** argv) {
#if CF_PLATFORM_POSIX && CF_WITH_REPORT
    char empty[] = "unix:";
    char tcp[]   = "tcp:1";

    check(argc == 2, "pass the path to Doctor");
    if (argc == 2) {
        cf_config* cfg;

        unlink(PULL_SOCKET);
        cfg = make_config();
        check(cfg != NULL, "build a report fixture");
        if (cfg != NULL) {
            check_socket(argv[1], cfg);
            cf_config_free(cfg);
        }
        check_refused(argv[1], empty, "doctor: pull: 'unix:' is not unix:<path>\n");
        check_refused(argv[1], tcp, "doctor: pull: 'tcp:1' is not unix:<path>\n");
        unlink(PULL_SOCKET);
        unlink(PULL_OUTPUT);
        unlink(PULL_ERRORS);
    }
#else
    (void)argc;
    (void)argv;
#endif
    return cf_test_done();
}
