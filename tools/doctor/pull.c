/* pull.c - read a running program's value-blind report. */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200112L /* NOLINT(bugprone-reserved-identifier) */
#endif

#include "adapters.h"

#include <configforge/cf_platform_file.h>

#include <stdio.h>

#if CF_PLATFORM_POSIX && !defined(__wasi__)
#include <configforge/cf_platform.h>

#include <errno.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#define PULL_TIMEOUT 10000
#define PULL_LIMIT (16UL * 1024 * 1024)
#define PULL_PATH_MAX 103

/* Guarantee: a timed-out connection leaves errno set to ETIMEDOUT. */
static int pull_connect(int fd, const char* path, size_t length) {
    struct sockaddr_un address;
    struct pollfd      pending;
    int                status;
    int                error = 0;
    socklen_t          size  = (socklen_t)sizeof error;

    memset(&address, 0, sizeof address);
    address.sun_family = AF_UNIX;
    memcpy(address.sun_path, path, length + 1);
    status = connect(fd, (struct sockaddr*)&address, (socklen_t)sizeof address);
    if (status == 0 || (errno != EINPROGRESS && errno != EINTR)) {
        return status;
    }

    pending.fd      = fd;
    pending.events  = POLLOUT;
    pending.revents = 0;
    do {
        status = poll(&pending, 1, PULL_TIMEOUT);
    } while (status < 0 && errno == EINTR);
    if (status == 0) {
        errno = ETIMEDOUT;
        return -1;
    }
    if (status < 0 || getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size) < 0) {
        return -1;
    }
    errno = error;
    return error == 0 ? 0 : -1;
}

/* Guarantee: a refusal never writes to stdout. */
static int pull_refuse(const char* reason) {
    fprintf(stderr, "doctor: pull: %s\n", reason);
    return 2;
}

/* Guarantee: a short response is described on stderr only. */
static int pull_short(unsigned long got, unsigned long want) {
    fprintf(stderr, "doctor: pull: the answer is cut short (%lu of %lu bytes)\n", got,
            want);
    return 2;
}

/* Guarantee: the received status line is written to stderr only. */
static int pull_status(const char* line) {
    fprintf(stderr, "doctor: pull: the program answered %s\n", line);
    return 2;
}

/* Guarantee: the length is accepted only as decimal digits with optional OWS. */
static int pull_length(const char* value, const char* end, unsigned long* length) {
    char* tail;

    value += strspn(value, " \t");
    if (*value < '0' || *value > '9') {
        return 0;
    }
    errno   = 0;
    *length = strtoul(value, &tail, 10);
    return errno == 0 && tail + strspn(tail, " \t") == end;
}

/* Guarantee: stdout receives the body only after status and framing checks. */
static int pull_body(char* answer, size_t used) {
    const char* const body = strstr(answer, "\r\n\r\n");
    char*             line = strstr(answer, "\r\n");
    const char*       header;
    size_t            length;
    int               has_length = 0;
    unsigned long     expected   = 0;

    if (line == NULL) {
        return pull_short(0, 1);
    }
    *line = '\0';
    if (strncmp(answer, "HTTP/1.", 7) != 0 || answer[7] < '0' || answer[7] > '9' ||
        strncmp(answer + 8, " 200", 4) != 0 ||
        (answer[12] != ' ' && answer[12] != '\0')) {
        return pull_status(answer);
    }
    if (body == NULL) {
        return pull_short(0, 1);
    }
    length = used - (size_t)(body + 4 - answer);
    for (header = line + 2; header < body; header = line + 2) {
        line = strstr(header, "\r\n");
        if ((size_t)(line - header) >= sizeof "Content-Length:" - 1 &&
            strncasecmp(header, "Content-Length:", sizeof "Content-Length:" - 1) == 0) {
            unsigned long value;

            if (!pull_length(header + sizeof "Content-Length:" - 1, line, &value) ||
                (has_length && value != expected)) {
                return pull_status(answer);
            }
            expected   = value;
            has_length = 1;
        }
    }
    if (has_length && length < expected) {
        return pull_short((unsigned long)length, expected);
    }
    if (has_length && length > expected) {
        return pull_status(answer);
    }
    if (fwrite(body + 4, 1, length, stdout) != length || fflush(stdout) == EOF) {
        fputs("doctor: pull: cannot write the report\n", stderr);
        return 3;
    }
    return 0;
}

/* Guarantee: buffers at most one byte beyond the limit to distinguish EOF. */
static int pull_receive(int fd, char* answer) {
    size_t used = 0;

    for (;;) {
        long n =
            cf_platform_fd_read(fd, answer + used, PULL_LIMIT + 1 - used, PULL_TIMEOUT);
        if (n == -2) {
            return pull_refuse("no answer within 10 s");
        }
        if (n == 0) {
            answer[used] = '\0';
            return pull_body(answer, used);
        }
        if (n < 0) {
            /* A reset when the peer closes without reading the request is
               also a short answer. A complete answer requires EOF. */
            return pull_short(0, 1);
        }
        used += (size_t)n;
        if (used > PULL_LIMIT) {
            return pull_refuse("the answer is longer than 16 MiB");
        }
    }
}

/* Guarantee: the response buffer is freed before returning. */
static int pull_report(int fd) {
    static const char request[] =
        "GET /report HTTP/1.0\r\nHost: localhost\r\nConnection: close\r\n\r\n";
    char* answer = (char*)malloc(PULL_LIMIT + 1);
    int   status;

    if (answer == NULL) {
        fputs("doctor: pull: cannot start\n", stderr);
        return 3;
    }
    errno = 0;
    if (cf_platform_fd_write(fd, request, sizeof request - 1, PULL_TIMEOUT)) {
        status = pull_receive(fd, answer);
    } else if (errno == 0 || errno == EAGAIN) {
        status = pull_refuse("no answer within 10 s");
    } else {
        status = pull_short(0, 1);
    }
    free(answer);
    return status;
}
#endif

/* Guarantee: closes its socket and validates the entire answer before printing. */
int doctor_pull(int argc, char** argv) {
#if CF_PLATFORM_POSIX && !defined(__wasi__)
    const char* path;
    size_t      length;
    int         fd;
    int         status;

    if (argc != 1) {
        return pull_refuse("usage: configforge doctor pull unix:<path>");
    }
    if (strncmp(argv[0], "unix:", 5) != 0 || argv[0][5] == '\0') {
        fprintf(stderr, "doctor: pull: '%s' is not unix:<path>\n", argv[0]);
        return 2;
    }
    path   = argv[0] + 5;
    length = strlen(path);
    if (length > PULL_PATH_MAX) {
        return pull_refuse("the path is longer than 103 bytes");
    }
    fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        fprintf(stderr, "doctor: pull: cannot connect to %s: %s\n", path,
                strerror(errno));
        return 3;
    }
    if (cf_platform_fd_nonblock(fd, 1) < 0 || pull_connect(fd, path, length) < 0) {
        if (errno == ETIMEDOUT) {
            status = pull_refuse("no answer within 10 s");
        } else {
            fprintf(stderr, "doctor: pull: cannot connect to %s: %s\n", path,
                    strerror(errno));
            status = 2;
        }
    } else {
        status = pull_report(fd);
    }
    close(fd);
    return status;
#else
    (void)argc;
    (void)argv;
    fputs("doctor: pull: needs a POSIX system\n", stderr);
    return 2;
#endif
}
