/*
 * resolve.c - a host's addresses, within a deadline (Y-45, D-246).
 */

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200112L /* NOLINT(bugprone-reserved-identifier) */
#endif

#include "resolve.h"

#include "configforge/cf_platform.h"

#include <string.h>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdlib.h>
#else
#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

/* The look-up itself, for as long as the system takes. How many bytes `out` has. */
static size_t look_up(const char* host, char* out) {
    struct addrinfo        hints;
    struct addrinfo*       found = NULL;
    const struct addrinfo* a;
    size_t                 n     = 0;
    unsigned               count = 0;

    memset(&hints, 0, sizeof hints);
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, NULL, &hints, &found) != 0) {
        return 0u;
    }
    for (a = found; a != NULL && count < Q_ADDRESSES; a = a->ai_next) {
        char   text[Q_ADDRESSES_MAX / Q_ADDRESSES];
        size_t k;

        if (getnameinfo(a->ai_addr, a->ai_addrlen, text, sizeof text, NULL, 0,
                        NI_NUMERICHOST) != 0) {
            continue;
        }
        k = strlen(text);
        if (n != 0u) {
            out[n++] = ',';
        }
        memcpy(out + n, text, k);
        n += k;
        ++count;
    }
    freeaddrinfo(found);
    return n;
}

#if defined(_WIN32)

typedef struct lookup {
    char   host[256];
    char   out[Q_ADDRESSES_MAX];
    size_t n;
} lookup;

static DWORD WINAPI look_up_there(LPVOID arg) {
    lookup* l = (lookup*)arg;

    l->n = look_up(l->host, l->out);
    return 0u;
}

int q_resolve(const char* host, unsigned long ms, char* out) {
    lookup* l;
    HANDLE  thread;
    WSADATA wsa;
    int     rc = Q_NOT_FOUND;

    if (strlen(host) >= sizeof l->host || WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        return Q_NOT_FOUND;
    }
    l = (lookup*)calloc(1u, sizeof *l);
    if (l == NULL) {
        return Q_NOT_FOUND;
    }
    memcpy(l->host, host, strlen(host) + 1u);
    thread = CreateThread(NULL, 0u, look_up_there, l, 0u, NULL);
    if (thread == NULL) {
        free(l);
        return Q_NOT_FOUND;
    }
    if (WaitForSingleObject(thread, (DWORD)ms) != WAIT_OBJECT_0) {
        (void)CloseHandle(thread);
        return Q_LATE; /* `l` stays the thread's: the run ends here */
    }
    if (l->n != 0u) {
        memcpy(out, l->out, l->n);
        out[l->n] = '\0';
        rc        = Q_FOUND;
    }
    (void)CloseHandle(thread);
    free(l);
    return rc;
}

#else

/* What the other process wrote, until it closes its end: Q_FOUND, or Q_LATE. */
static int hear(int fd, unsigned long ms, char* out, size_t* got) {
    const unsigned long start = cf_platform_now_ms();

    *got = 0u;
    while (*got < Q_ADDRESSES_MAX - 1u) {
        const unsigned long used = cf_platform_now_ms() - start;
        struct pollfd       p;
        ssize_t             n;

        if (used >= ms) {
            return Q_LATE;
        }
        p.fd      = fd;
        p.events  = POLLIN;
        p.revents = 0;
        if (poll(&p, 1u, (int)(ms - used)) <= 0) {
            continue; /* a signal, or the time is up */
        }
        n = read(fd, out + *got, Q_ADDRESSES_MAX - 1u - *got);
        if (n <= 0) {
            break;
        }
        *got += (size_t)n;
    }
    return Q_FOUND;
}

int q_resolve(const char* host, unsigned long ms, char* out) {
    int    ends[2];
    int    rc;
    int    status = 0;
    size_t n      = 0u;
    pid_t  child;

    if (pipe(ends) != 0) {
        return Q_NOT_FOUND;
    }
    child = fork();
    if (child == 0) {
        n = look_up(host, out);
        _exit((n != 0u && write(ends[1], out, n) == (ssize_t)n) ? 0 : 1);
    }
    (void)close(ends[1]);
    rc = (child > 0) ? hear(ends[0], ms, out, &n) : Q_NOT_FOUND;
    (void)close(ends[0]);
    if (child > 0) {
        if (rc == Q_LATE) {
            (void)kill(child, SIGKILL);
        }
        (void)waitpid(child, &status, 0);
    }
    out[n] = '\0';
    return (rc == Q_FOUND && n == 0u) ? Q_NOT_FOUND : rc;
}

#endif
