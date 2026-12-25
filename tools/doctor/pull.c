/* pull.c - read a running program's value-blind report. */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200112L /* NOLINT(bugprone-reserved-identifier) */
#endif

#include "adapters.h"

#include <configforge/cf_platform_file.h>

#include <stdio.h>

/* Sockets: POSIX, and Windows 10 and later for unix:<path> (C-10c-m). */
#if (CF_PLATFORM_POSIX && !defined(__wasi__)) || CF_PLATFORM_WIN32
#define PULL_SOCKETS 1
#else
#define PULL_SOCKETS 0
#endif

#if PULL_SOCKETS
#include <configforge/cf_platform.h>

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#if CF_PLATFORM_WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <afunix.h>
#include <windows.h>

#define PULL_SOCK(fd) ((SOCKET)(unsigned)(fd))
#define pull_close(fd) ((void)closesocket(PULL_SOCK(fd)))
#define strncasecmp _strnicmp
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define pull_close(fd) ((void)close(fd))
#endif

#define PULL_TIMEOUT 10UL
#define PULL_LIMIT (16UL * 1024 * 1024)
#define PULL_PATH_MAX 103
#define PULL_HOST_MAX 253
#define PULL_REQUEST_MAX 4096
#define PULL_CHUNK 8192

struct pull_options {
    unsigned long seconds;
    size_t        limit;
};

struct pull_target {
    const char* text;
    const char* path;
    const char* service;
    char        host[PULL_HOST_MAX + 2];
    char        authority[PULL_HOST_MAX + 9];
    int         literal_v6;
    int         local_socket;
};

#if CF_PLATFORM_POSIX
static int pull_remaining(const struct timespec* start, int timeout_ms) {
    struct timespec now;
    long            seconds;
    long            remaining;

    if (timeout_ms < 0) {
        return -1;
    }
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        return 0;
    }
    seconds = (long)(now.tv_sec - start->tv_sec);
    if (seconds > timeout_ms / 1000 + 1) {
        return 0;
    }
    remaining =
        (long)timeout_ms - seconds * 1000L - (now.tv_nsec - start->tv_nsec) / 1000000L;
    return remaining > 0 ? (int)remaining : 0;
}

/* A single monotonic deadline is shared by all non-blocking connect attempts. */
static int pull_connect(int fd, const struct sockaddr* address, socklen_t length,
                        const struct timespec* start, int timeout_ms) {
    struct pollfd pending;
    int           status;
    int           error = 0;
    socklen_t     size  = (socklen_t)sizeof error;

    if (pull_remaining(start, timeout_ms) == 0) {
        errno = ETIMEDOUT;
        return -1;
    }
    status = connect(fd, address, length);
    if (status == 0 || (errno != EINPROGRESS && errno != EINTR)) {
        return status;
    }

    pending.fd      = fd;
    pending.events  = POLLOUT;
    pending.revents = 0;
    do {
        int left = pull_remaining(start, timeout_ms);
        status   = left == 0 ? 0 : poll(&pending, 1, left);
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
#endif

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
        if (line == NULL) { /* unreachable: body ends in CRLF; for the analyzer */
            break;
        }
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

static int pull_timeout(unsigned long seconds) {
    fprintf(stderr, "doctor: pull: no answer within %lu s\n", seconds);
    return 2;
}

static int pull_cannot_start(void) {
    fputs("doctor: pull: cannot start\n", stderr);
    return 3;
}

static int pull_oversize(size_t limit) {
    if (limit == PULL_LIMIT) {
        return pull_refuse("the answer is longer than 16 MiB");
    }
    fprintf(stderr, "doctor: pull: the answer is longer than %lu bytes\n",
            (unsigned long)limit);
    return 2;
}

/* Grow only as the answer arrives. Keep space for EOF detection and the NUL. */
static int pull_receive(int fd, const struct pull_options* options, int timeout_ms) {
    size_t maxcap = options->limit == 0 ? (size_t)-1 : options->limit + 1;
    size_t cap    = maxcap < PULL_CHUNK ? maxcap : PULL_CHUNK;
    size_t used   = 0;
    char*  answer = (char*)malloc(cap);
    int    status;

    if (answer == NULL) {
        return pull_cannot_start();
    }
    for (;;) {
        size_t room;
        long   n;

        if (used == cap) {
            size_t next  = cap <= maxcap / 2 ? cap * 2 : maxcap;
            char*  grown = next > cap ? (char*)realloc(answer, next) : NULL;
            if (grown == NULL) {
                status = pull_cannot_start();
                break;
            }
            answer = grown;
            cap    = next;
        }
        room = cap - used;
        if (room > PULL_CHUNK) {
            room = PULL_CHUNK;
        }
        n = cf_platform_fd_read(fd, answer + used, room, timeout_ms);
        if (n == -2) {
            status = pull_timeout(options->seconds);
            break;
        }
        if (n == 0) {
            answer[used] = '\0';
            status       = pull_body(answer, used);
            break;
        }
        if (n < 0) {
            status = pull_short(0, 1);
            break;
        }
        used += (size_t)n;
        if (options->limit != 0 && used > options->limit) {
            status = pull_oversize(options->limit);
            break;
        }
    }
    free(answer);
    return status;
}

static int pull_report(int fd, const char* request, size_t length,
                       const struct pull_options* options, int timeout_ms) {
    errno = 0;
    if (cf_platform_fd_write(fd, request, length, timeout_ms)) {
        return pull_receive(fd, options, timeout_ms);
    }
    if (errno == 0 || errno == EAGAIN) {
        return pull_timeout(options->seconds);
    }
    return pull_short(0, 1);
}

static int pull_number(const char* text, unsigned long max, unsigned long* number) {
    char* end;

    if (*text < '0' || *text > '9') {
        return 0;
    }
    errno   = 0;
    *number = strtoul(text, &end, 10);
    return *end == '\0' && errno == 0 && *number <= max;
}

/* Keep one byte for a terminator; unsigned long and size_t may have
   different widths (in either direction), including on Windows. */
static int pull_limit(unsigned long number, size_t* limit) {
    const size_t value = (size_t)number;
    if ((unsigned long)value != number || value == (size_t)-1) {
        return 0;
    }
    *limit = value;
    return 1;
}

static int pull_parse_options(int argc, char** argv, struct pull_options* options) {
    int i;
    int have_limit   = 0;
    int have_timeout = 0;

    options->seconds = PULL_TIMEOUT;
    options->limit   = PULL_LIMIT;
    for (i = 0; i + 2 < argc; i += 2) {
        unsigned long number;
        if (!have_timeout && strcmp(argv[i], "--timeout") == 0 &&
            pull_number(argv[i + 1], (unsigned long)(INT_MAX / 1000 - 1), &number)) {
            options->seconds = number;
            have_timeout     = 1;
        } else if (!have_limit && strcmp(argv[i], "--max-size") == 0 &&
                   pull_number(argv[i + 1], ULONG_MAX, &number) &&
                   pull_limit(number, &options->limit)) {
            have_limit = 1;
        } else {
            return -1;
        }
    }
    return i + 1 == argc ? i : -1;
}

static int pull_valid_host(const char* host) {
    static const char chars[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-";
    return *host != '\0' && strspn(host, chars) == strlen(host);
}

static int pull_valid_path(const char* path) {
    const unsigned char* p = (const unsigned char*)path;
    for (; *p != '\0'; ++p) {
        if (*p < 0x21U || *p > 0x7eU || *p == '#' || *p == '\\') {
            return 0;
        }
    }
    return (size_t)(p - (const unsigned char*)path) < PULL_REQUEST_MAX;
}

static const char* pull_network_target(struct pull_target* target, const char* start,
                                       int tcp) {
    const char*   end   = tcp ? start + strlen(start) : strchr(start, '/');
    const char*   first = start;
    const char*   last;
    const char*   port_text;
    unsigned long port;

    if (end == NULL) {
        end = start + strlen(start);
    }
    if (memchr(start, '@', (size_t)(end - start)) != NULL) {
        return "credentials in the address are not sent";
    }
    if ((size_t)(end - start) >= sizeof target->authority) {
        return "the host or port is too long";
    }
    memcpy(target->authority, start, (size_t)(end - start));
    target->authority[end - start] = '\0';
    target->path                   = *end == '/' ? end : "/report";
    if (!pull_valid_path(target->path)) {
        return "invalid HTTP request path";
    }
    if (strlen(target->path) + strlen(target->authority) +
            sizeof "GET  HTTP/1.0\r\nHost: \r\nConnection: close\r\n\r\n" >
        PULL_REQUEST_MAX) {
        return "HTTP request is too long";
    }
    if (*first == '[') {
        last = memchr(first, ']', (size_t)(end - first));
        if (last == NULL || (last + 1 < end && last[1] != ':')) {
            return "invalid bracketed IPv6 address";
        }
        target->literal_v6 = 1;
        ++first;
    } else {
        last = memchr(first, ':', (size_t)(end - first));
        if (last == NULL) {
            last = end;
        }
    }
    if (last == first || (size_t)(last - first) >= sizeof target->host) {
        return "invalid host";
    }
    memcpy(target->host, first, (size_t)(last - first));
    target->host[last - first] = '\0';
    if (target->literal_v6) {
        struct in6_addr parsed;
        if (inet_pton(AF_INET6, target->host, &parsed) != 1) {
            return "invalid bracketed IPv6 address";
        }
    } else if (!pull_valid_host(target->host)) {
        return "invalid host";
    }
    port_text = last + (target->literal_v6 ? 1 : 0);
    if (port_text < end) {
        target->service = target->authority + (port_text - start) + 1;
        if (!pull_number(target->service, 65535UL, &port) || port == 0UL) {
            return "port must be 1 to 65535";
        }
    } else if (tcp) {
        return "tcp needs a port";
    } else {
        target->service = "80";
    }
    return NULL;
}

static const char* pull_parse_target(struct pull_target* target, const char* text) {
    memset(target, 0, sizeof *target);
    target->text = text;
    if (strncmp(text, "unix:", 5) == 0 && text[5] != '\0') {
        target->local_socket = 1;
        target->text         = text + 5;
        target->path         = "/report";
        memcpy(target->authority, "localhost", sizeof "localhost");
        return strlen(target->text) <= PULL_PATH_MAX
                   ? NULL
                   : "the path is longer than 103 bytes";
    }
    if (strncmp(text, "https://", 8) == 0) {
        return "https is not supported; reach the program on a private address or "
               "terminate TLS in front of it";
    }
    if (strncmp(text, "http://", 7) == 0) {
        return pull_network_target(target, text + 7, 0);
    }
    if (strncmp(text, "tcp:", 4) == 0) {
        return pull_network_target(target, text + 4, 1);
    }
    return "use unix:<path>, http://<host>[:<port>][/path], or tcp:<host>:<port>";
}

static int pull_private_ipv4(const unsigned char* ip) {
    return ip[0] == 127U || ip[0] == 10U ||
           (ip[0] == 172U && ip[1] >= 16U && ip[1] <= 31U) ||
           (ip[0] == 192U && ip[1] == 168U);
}

/* ::1, fc00::/7, or a private IPv4 address in ::ffff:0:0/96. By its bytes: the
   IN6_IS_ADDR_ macros of a glibc before 2.26 need members that a strict C mode
   does not declare. */
static int pull_private_ipv6(const unsigned char* ip) {
    static const unsigned char mapped[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
    static const unsigned char loopback[16] = {0, 0, 0, 0, 0, 0, 0, 0,
                                               0, 0, 0, 0, 0, 0, 0, 1};

    if (memcmp(ip, mapped, sizeof mapped) == 0) {
        return pull_private_ipv4(ip + sizeof mapped);
    }
    return memcmp(ip, loopback, sizeof loopback) == 0 || (ip[0] & 0xfeU) == 0xfcU;
}

/* Check the actual sockaddr used by connect; never trust only the spelling. */
static int pull_private(const struct addrinfo* entry) {
    if (entry->ai_family == AF_INET &&
        entry->ai_addrlen >= sizeof(struct sockaddr_in)) {
        struct sockaddr_in addr;
        memcpy(&addr, entry->ai_addr, sizeof addr);
        return pull_private_ipv4((const unsigned char*)&addr.sin_addr.s_addr);
    }
    if (entry->ai_family == AF_INET6 &&
        entry->ai_addrlen >= sizeof(struct sockaddr_in6)) {
        struct sockaddr_in6 addr;
        memcpy(&addr, entry->ai_addr, sizeof addr);
        return pull_private_ipv6(addr.sin6_addr.s6_addr);
    }
    return 0;
}

#if CF_PLATFORM_POSIX
static int pull_open(const struct sockaddr* addr, socklen_t size,
                     const struct timespec* start, int timeout_ms, int* status) {
    int fd = socket(addr->sa_family, SOCK_STREAM, 0);
    if (fd < 0) {
        *status = 3;
    } else if (cf_platform_fd_nonblock(fd, 1) < 0 ||
               pull_connect(fd, addr, size, start, timeout_ms) < 0) {
        int saved = errno;
        close(fd);
        errno   = saved;
        fd      = -1;
        *status = 2;
    }
    return fd;
}
#endif

static int pull_connection_refused(const char* target, const char* reason, int status) {
    fprintf(stderr, "doctor: pull: cannot connect to %s: %s\n", target, reason);
    return status;
}

static int pull_connected(int fd, const struct pull_target* target,
                          const struct pull_options* options, int timeout_ms) {
    char* request = (char*)malloc(PULL_REQUEST_MAX);
    int   status;
    if (request == NULL) {
        status = pull_cannot_start();
    } else {
        int n = snprintf(request, PULL_REQUEST_MAX,
                         "GET %s HTTP/1.0\r\nHost: %s\r\nConnection: close\r\n\r\n",
                         target->path, target->authority);
        if (n < 0 || n >= PULL_REQUEST_MAX) {
            status = pull_refuse("HTTP request is too long");
        } else {
            status = pull_report(fd, request, (size_t)n, options, timeout_ms);
        }
        free(request);
    }
    pull_close(fd);
    return status;
}

#if CF_PLATFORM_WIN32
/* Winsock's text for an error, without the line end FormatMessage adds. */
static const char* pull_wsa_text(int error, char* buf, DWORD size) {
    DWORD n = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                             NULL, (DWORD)error, 0, buf, size, NULL);
    if (n == 0) {
        (void)snprintf(buf, size, "error %d", error);
        return buf;
    }
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r' || buf[n - 1] == '.')) {
        buf[--n] = '\0';
    }
    return buf;
}

/* The same address and refusals as POSIX; a local connect does not wait. */
static int pull_unix(const struct pull_target*  target,
                     const struct pull_options* options, int timeout_ms) {
    struct sockaddr_un address;
    char               reason[256];
    SOCKET             s;
    int                error;

    memset(&address, 0, sizeof address);
    address.sun_family = AF_UNIX;
    memcpy(address.sun_path, target->text, strlen(target->text) + 1);
    s = socket(AF_UNIX, SOCK_STREAM, 0);
    if (s == INVALID_SOCKET) {
        error = WSAGetLastError();
        return pull_connection_refused(
            target->text, pull_wsa_text(error, reason, (DWORD)sizeof reason), 3);
    }
    if (connect(s, (const struct sockaddr*)&address, (int)sizeof address) != 0) {
        error = WSAGetLastError();
        (void)closesocket(s);
        return pull_connection_refused(
            target->text, pull_wsa_text(error, reason, (DWORD)sizeof reason), 2);
    }
    if (PULL_SOCK((int)s) != s) {
        (void)closesocket(s);
        return pull_cannot_start();
    }
    return pull_connected((int)s, target, options, timeout_ms);
}

/* One deadline from start is shared by all the attempts, as on POSIX. The
   socket is non-blocking for the connect only: the reads and writes after it
   bound their own waits (cf_platform_fd_read and cf_platform_fd_write). */
static int pull_connect_within(SOCKET s, const struct addrinfo* entry, ULONGLONG start,
                               int timeout_ms) {
    u_long    mode  = 1;
    int       error = 0;
    int       size  = (int)sizeof error;
    WSAPOLLFD pending;

    if (ioctlsocket(s, (long)FIONBIO, &mode) != 0) {
        return WSAGetLastError();
    }
    if (connect(s, entry->ai_addr, (int)entry->ai_addrlen) != 0) {
        int left = -1;

        error = WSAGetLastError();
        if (error != WSAEWOULDBLOCK) {
            return error;
        }
        if (timeout_ms >= 0) {
            ULONGLONG spent = GetTickCount64() - start;
            left            = spent >= (ULONGLONG)timeout_ms
                                  ? 0
                                  : (int)((ULONGLONG)timeout_ms - spent);
        }
        pending.fd      = s;
        pending.events  = POLLWRNORM;
        pending.revents = 0;
        switch (left == 0 ? 0 : WSAPoll(&pending, 1, left)) {
        case 0:
            return WSAETIMEDOUT;
        case 1:
            break;
        default:
            return WSAGetLastError();
        }
        if (getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&error, &size) != 0) {
            return WSAGetLastError();
        }
        if (error != 0) {
            return error;
        }
    }
    mode = 0;
    return ioctlsocket(s, (long)FIONBIO, &mode) != 0 ? WSAGetLastError() : 0;
}

/* The same addresses, refusals and messages as POSIX, with Winsock's text. */
static int pull_network(const struct pull_target*  target,
                        const struct pull_options* options, int timeout_ms) {
    struct addrinfo        hints;
    struct addrinfo*       results = NULL;
    const struct addrinfo* entry;
    char                   reason[256];
    ULONGLONG              start;
    SOCKET                 s      = INVALID_SOCKET;
    int                    status = 2;
    int                    error  = 0;
    int                    resolved;

    memset(&hints, 0, sizeof hints);
    hints.ai_family   = target->literal_v6 ? AF_INET6 : AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    hints.ai_flags    = AI_NUMERICSERV | (target->literal_v6 ? AI_NUMERICHOST : 0);
    resolved          = getaddrinfo(target->host, target->service, &hints, &results);
    if (resolved != 0) {
        return pull_connection_refused(
            target->text, pull_wsa_text(resolved, reason, (DWORD)sizeof reason), 2);
    }
    start = GetTickCount64();
    for (entry = results; entry != NULL; entry = entry->ai_next) {
        if (pull_private(entry)) {
            s = socket(entry->ai_family, SOCK_STREAM, 0);
            if (s == INVALID_SOCKET) {
                error  = WSAGetLastError();
                status = 3;
                continue;
            }
            status = 2;
            error  = pull_connect_within(s, entry, start, timeout_ms);
            if (error == 0) {
                break;
            }
            (void)closesocket(s);
            s = INVALID_SOCKET;
            if (error == WSAETIMEDOUT) {
                break;
            }
        }
    }
    freeaddrinfo(results);
    if (s != INVALID_SOCKET) {
        if (PULL_SOCK((int)s) != s) {
            (void)closesocket(s);
            return pull_cannot_start();
        }
        return pull_connected((int)s, target, options, timeout_ms);
    }
    if (error == WSAETIMEDOUT) {
        return pull_timeout(options->seconds);
    }
    return pull_connection_refused(
        target->text,
        error == 0 ? "not a private address"
                   : pull_wsa_text(error, reason, (DWORD)sizeof reason),
        status);
}
#else
static int pull_unix(const struct pull_target*  target,
                     const struct pull_options* options, int timeout_ms) {
    struct sockaddr_un address;
    struct timespec    start;
    int                status = 2;
    int                fd;

    memset(&address, 0, sizeof address);
    address.sun_family = AF_UNIX;
    memcpy(address.sun_path, target->text, strlen(target->text) + 1);
    if (clock_gettime(CLOCK_MONOTONIC, &start) != 0) {
        return pull_cannot_start();
    }
    fd = pull_open((const struct sockaddr*)&address, (socklen_t)sizeof address, &start,
                   timeout_ms, &status);
    if (fd >= 0) {
        return pull_connected(fd, target, options, timeout_ms);
    }
    return errno == ETIMEDOUT
               ? pull_timeout(options->seconds)
               : pull_connection_refused(target->text, strerror(errno), status);
}

static int pull_network(const struct pull_target*  target,
                        const struct pull_options* options, int timeout_ms) {
    struct addrinfo        hints;
    struct addrinfo*       results = NULL;
    const struct addrinfo* entry;
    struct timespec        start;
    int                    fd     = -1;
    int                    status = 2;
    int                    error  = 0;
    int                    resolved;

    memset(&hints, 0, sizeof hints);
    hints.ai_family   = target->literal_v6 ? AF_INET6 : AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    hints.ai_flags    = AI_NUMERICSERV | (target->literal_v6 ? AI_NUMERICHOST : 0);
    /* The POSIX resolver is synchronous. The connect deadline starts after it. */
    resolved = getaddrinfo(target->host, target->service, &hints, &results);
    if (resolved != 0) {
        return pull_connection_refused(target->text, gai_strerror(resolved), 2);
    }
    if (clock_gettime(CLOCK_MONOTONIC, &start) != 0) {
        freeaddrinfo(results);
        return pull_cannot_start();
    }
    for (entry = results; entry != NULL; entry = entry->ai_next) {
        if (pull_private(entry)) {
            fd = pull_open(entry->ai_addr, entry->ai_addrlen, &start, timeout_ms,
                           &status);
            if (fd >= 0) {
                break;
            }
            error = errno;
            if (error == ETIMEDOUT) {
                break;
            }
        }
    }
    freeaddrinfo(results);
    if (fd >= 0) {
        return pull_connected(fd, target, options, timeout_ms);
    }
    if (error == ETIMEDOUT) {
        return pull_timeout(options->seconds);
    }
    return pull_connection_refused(
        target->text, error == 0 ? "not a private address" : strerror(error), status);
}
#endif
#endif

/* Guarantee: closes its socket and validates the entire answer before printing. */
int doctor_pull(int argc, char** argv) {
#if PULL_SOCKETS
    struct pull_options options;
    struct pull_target  target;
    const char*         problem;
    int                 timeout_ms;
    int                 i = pull_parse_options(argc, argv, &options);

    if (i < 0) {
        return pull_refuse("usage: configforge doctor pull [--timeout <seconds>] "
                           "[--max-size <bytes>] <target>");
    }
    if (strcmp(argv[i], "unix:") == 0) {
        return pull_refuse("'unix:' is not unix:<path>");
    }
    problem = pull_parse_target(&target, argv[i]);
    if (problem != NULL) {
        return pull_refuse(problem);
    }
    timeout_ms = options.seconds == 0 ? -1 : (int)(options.seconds * 1000UL);
#if CF_PLATFORM_WIN32
    {
        WSADATA wsa;
        int     status;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
            return pull_cannot_start();
        }
        status = target.local_socket ? pull_unix(&target, &options, timeout_ms)
                                     : pull_network(&target, &options, timeout_ms);
        (void)WSACleanup();
        return status;
    }
#else
    return target.local_socket ? pull_unix(&target, &options, timeout_ms)
                               : pull_network(&target, &options, timeout_ms);
#endif
#else
    (void)argc;
    (void)argv;
    fputs("doctor: pull: needs sockets\n", stderr);
    return 2;
#endif
}
