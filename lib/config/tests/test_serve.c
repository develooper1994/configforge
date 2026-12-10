/*
 * test_serve.c - cf_serve_report: one request, one answer, on a descriptor
 * the program's own loop accepted (D-123, C-10a). C89.
 */

/* Before any header: what socketpair, shutdown and fcntl are declared by. */
#if defined(__linux__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200112L /* NOLINT(bugprone-reserved-identifier) */
#endif

#include <configforge/configforge.h>
#include <configforge/cf_platform_file.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#if (CF_PLATFORM_POSIX || CF_PLATFORM_WIN32) && CF_WITH_REPORT

#if CF_PLATFORM_WIN32
/* Windows 10 and later: an AF_UNIX socket (C-10c-m). The int holds the
   SOCKET, as cf_serve_report takes it. */
#include <winsock2.h>
#include <afunix.h>
#include <windows.h>

#include <configforge/cf_platform.h>

#define T_SOCK(fd) ((SOCKET)(unsigned)(fd))
#define T_PATH "cf_serve.sock"
#define t_read(fd, b, n) ((long)recv(T_SOCK(fd), (char*)(b), (int)(n), 0))
#define t_write(fd, b, n) ((long)send(T_SOCK(fd), (const char*)(b), (int)(n), 0))
#define t_close(fd) ((void)closesocket(T_SOCK(fd)))
#define t_shut_wr(fd) ((void)shutdown(T_SOCK(fd), SD_SEND))
#else
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

#define t_read(fd, b, n) ((long)read((fd), (b), (n)))
#define t_write(fd, b, n) ((long)write((fd), (b), (n)))
#define t_close(fd) ((void)close(fd))
#define t_shut_wr(fd) ((void)shutdown((fd), SHUT_WR))
#endif

#define OUT_CAP 65536
#define REQ "GET /report HTTP/1.0\r\n\r\n"

static cf_config* make(void) {
    static const cf_pair pairs[] = {{"db.password", "MARKER-7731"}};
    cf_error             err     = CF_ERROR_INIT;
    cf_builder*          b       = cf_build(NULL);
    cf_config*           c;

    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cf_builder_text(b, "db.password", NULL, CF_SENSITIVE);
    cf_builder_memory(b, "mem", 10, pairs, 1);
    c = cf_builder_create(b, &err);
    check(c != NULL, "the configuration builds");
    return c;
}

#if CF_PLATFORM_WIN32
/* Windows has no socketpair: a listener in the working directory, a
   connection to it and the accepted end; the file is removed at once. With
   `plain`, the connecting end is made without WSA_FLAG_OVERLAPPED. */
static void pair_of(int sv[2], int plain) {
    struct sockaddr_un a;
    SOCKET             l    = socket(AF_UNIX, SOCK_STREAM, 0);
    SOCKET             c    = plain ? WSASocketW(AF_UNIX, SOCK_STREAM, 0, NULL, 0, 0)
                                    : socket(AF_UNIX, SOCK_STREAM, 0);
    SOCKET             s    = INVALID_SOCKET;
    int                size = 262144;

    sv[0] = -1;
    sv[1] = -1;
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    memcpy(a.sun_path, T_PATH, sizeof T_PATH);
    (void)DeleteFileA(T_PATH);
    check(l != INVALID_SOCKET && c != INVALID_SOCKET, "two AF_UNIX sockets");
    check(bind(l, (const struct sockaddr*)&a, (int)sizeof a) == 0,
          "bound in the working directory");
    check(listen(l, 1) == 0, "listening");
    check(connect(c, (const struct sockaddr*)&a, (int)sizeof a) == 0, "connected");
    s = accept(l, NULL, NULL);
    check(s != INVALID_SOCKET, "accepted");
    (void)closesocket(l);
    (void)DeleteFileA(T_PATH);
    check(T_SOCK((int)s) == s && T_SOCK((int)c) == c, "a SOCKET fits an int");
    sv[0] = (int)c;
    sv[1] = (int)s;
    (void)setsockopt(c, SOL_SOCKET, SO_SNDBUF, (const char*)&size, (int)sizeof size);
    (void)setsockopt(c, SOL_SOCKET, SO_RCVBUF, (const char*)&size, (int)sizeof size);
    (void)setsockopt(s, SOL_SOCKET, SO_SNDBUF, (const char*)&size, (int)sizeof size);
    (void)setsockopt(s, SOL_SOCKET, SO_RCVBUF, (const char*)&size, (int)sizeof size);
}

static void pair(int sv[2]) {
    pair_of(sv, 0);
}
#else
static void pair(int sv[2]) {
    int size = 262144;
    check(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0, "a socket pair");
    setsockopt(sv[0], SOL_SOCKET, SO_SNDBUF, &size, sizeof size);
    setsockopt(sv[0], SOL_SOCKET, SO_RCVBUF, &size, sizeof size);
    setsockopt(sv[1], SOL_SOCKET, SO_SNDBUF, &size, sizeof size);
    setsockopt(sv[1], SOL_SOCKET, SO_RCVBUF, &size, sizeof size);
}
#endif

static void put(int fd, const char* s, size_t n) {
    while (n > 0) {
        long k = t_write(fd, s, n);
        if (k <= 0) {
            check(0, "the request is written");
            return;
        }
        s += k;
        n -= (size_t)k;
    }
}

/* Write `request` to one end, serve on the other, read the answer to the end. */
static void ask(const cf_config* c, const char* request, size_t rn,
                const cf_serve_options* opt, char* out, size_t cap, cf_bool* ok,
                cf_error* err) {
    int    sv[2];
    size_t used = 0;
    long   k;

    pair(sv);
    put(sv[0], request, rn);
    *ok = cf_serve_report(c, sv[1], opt, err);
    t_shut_wr(sv[1]);
    while (used + 1 < cap && (k = t_read(sv[0], out + used, cap - 1 - used)) > 0) {
        used += (size_t)k;
    }
    out[used] = '\0';
    t_close(sv[0]);
    t_close(sv[1]);
}

static void get(const cf_config* c, const char* request, const cf_serve_options* opt,
                char* out, cf_bool* ok, cf_error* err) {
    ask(c, request, strlen(request), opt, out, OUT_CAP, ok, err);
}

static const char* body_of(const char* out) {
    const char* p = strstr(out, "\r\n\r\n");
    return p != NULL ? p + 4 : out + strlen(out);
}

static void case_a(const cf_config* c, char* out) {
    cf_error    err = CF_ERROR_INIT;
    cf_bool     ok  = CF_FALSE;
    const char* at;
    char        want[64];

    get(c, "GET /report HTTP/1.0\r\n\r\n", NULL, out, &ok, &err);
    check(ok, "a: GET /report is answered");
    check(strncmp(out, "HTTP/1.0 200 OK\r\n", 17) == 0, "a: 200 OK, HTTP/1.0");
    has(out, "Content-Type: application/json", "a: JSON");
    has(out, "Connection: close", "a: closes");
    has(out, "Cache-Control: no-store", "a: not cached");
    at = body_of(out);
    sprintf(want, "Content-Length: %lu\r\n", (unsigned long)strlen(at));
    has(out, want, "a: the length is the body's");
    check(at[0] == '{', "a: the body is JSON");
    has(at, "\"configforge_report\": 1", "a: a report");
    has(at, "\"mode\": \"blind\"", "a: blind");
    has(at, "\"server.port\"", "a: the keys");
    lacks(out, "MARKER-7731", "a: never the secret");
}

static void case_b(const cf_config* c, char* out) {
    cf_error         err  = CF_ERROR_INIT;
    cf_bool          ok   = CF_FALSE;
    cf_report_info   info = CF_REPORT_INFO_INIT;
    cf_serve_options opt  = CF_SERVE_OPTIONS_INIT;
    int              sv[2];
    char             one;

    info.application = "myapp";
    info.profile     = "prod";
    opt.info         = &info;
    get(c, "GET /report HTTP/1.0\r\n\r\n", &opt, out, &ok, &err);
    check(ok, "b: answered with a name");
    has(out, "\"profile\": \"prod\"", "b: the profile");
    has(out, "\"name\": \"myapp\"", "b: the application");
    lacks(out, "MARKER-7731", "b: never the secret");

    info.mode = CF_REPORT_FULL;
    cf_error_clear(&err);
    pair(sv);
    put(sv[0], REQ, strlen(REQ));
    ok = cf_serve_report(c, sv[1], &opt, &err);
    t_shut_wr(sv[1]);
    check(!ok, "b: a full report is refused");
    check(err.code == CF_E_POLICY, "b: as policy");
    has(err.message, "value-blind", "b: and says why");
    check(t_read(sv[0], &one, 1) == 0, "b: nothing was written");
    t_close(sv[0]);
    t_close(sv[1]);
}

static void case_c(const cf_config* c, char* out) {
    cf_error    err = CF_ERROR_INIT;
    cf_bool     ok  = CF_FALSE;
    static char big[5001];

    get(c, "GET /elsewhere HTTP/1.1\r\nHost: x\r\n\r\n", NULL, out, &ok, &err);
    check(ok, "c: another target is answered");
    has(out, "HTTP/1.0 404 Not Found\r\n", "c: 404");
    check(strcmp(body_of(out), "not found\n") == 0, "c: the body");

    get(c, "GET /report?x=1 HTTP/1.0\r\n\r\n", NULL, out, &ok, &err);
    check(ok, "c: a query string is answered");
    has(out, "404 Not Found", "c: 404 with a query");

    get(c, "POST /report HTTP/1.0\r\n\r\n", NULL, out, &ok, &err);
    check(ok, "c: another method is answered");
    has(out, "HTTP/1.0 405 Method Not Allowed\r\n", "c: 405");
    has(out, "Allow: GET\r\n", "c: Allow");
    check(strcmp(body_of(out), "method not allowed\n") == 0, "c: 405 body");

    get(c, "GET /report\r\n\r\n", NULL, out, &ok, &err);
    check(ok, "c: no version is answered");
    has(out, "HTTP/1.0 400 Bad Request\r\n", "c: 400 without a version");
    check(strcmp(body_of(out), "bad request\n") == 0, "c: 400 body");

    memset(big, 'a', sizeof big);
    memcpy(big, "GET /", 5);
    memcpy(big + 2000, " HTTP/1.0\r\n\r\n", 14);
    get(c, big, NULL, out, &ok, &err);
    check(ok, "c: a long first line is answered");
    has(out, "400 Bad Request", "c: 400 for a long first line");

    memset(big, 'a', sizeof big);
    memcpy(big, "GET /report HTTP/1.0\r\nX: ", 25);
    ask(c, big, 5000, NULL, out, OUT_CAP, &ok, &err);
    check(ok, "c: long headers are answered");
    has(out, "400 Bad Request", "c: 400 for long headers");
}

static void case_d(const cf_config* c, char* out) {
    cf_error err = CF_ERROR_INIT;
    cf_bool  ok  = CF_FALSE;

    get(c, "GET /report HTTP/1.0\n\n", NULL, out, &ok, &err);
    check(ok, "d: a bare newline ends the headers");
    check(strncmp(out, "HTTP/1.0 200 OK\r\n", 17) == 0, "d: 200");
    lacks(out, "MARKER-7731", "d: never the secret");
}

static void case_e(const cf_config* c) {
    cf_error         err = CF_ERROR_INIT;
    cf_serve_options opt = CF_SERVE_OPTIONS_INIT;
    int              sv[2];
#if !CF_PLATFORM_WIN32
    int before;
    int after;
#endif

    opt.timeout_ms = 50;
    pair(sv);
    put(sv[0], "GET /rep", 8);
#if CF_PLATFORM_WIN32
    check(!cf_serve_report(c, sv[1], &opt, &err), "e: a request that stops is refused");
    has(err.message, "no request within 50 ms", "e: the message");
    check(err.code == CF_E_SOURCE, "e: as a source error");
    /* Windows cannot read a socket's mode back: the call leaves it alone, and
       the socket is still usable after it. */
    check(t_write(sv[1], "x", 1) == 1, "e: the socket is still usable");
#else
    before = fcntl(sv[1], F_GETFL);
    check(!cf_serve_report(c, sv[1], &opt, &err), "e: a request that stops is refused");
    after = fcntl(sv[1], F_GETFL);
    has(err.message, "no request within 50 ms", "e: the message");
    check(err.code == CF_E_SOURCE, "e: as a source error");
    check(before == after, "e: the flags are restored");
#endif
    t_close(sv[0]);
    t_close(sv[1]);
}

static void case_f(const cf_config* c) {
    cf_error    err = CF_ERROR_INIT;
    cf_bool     ok  = CF_FALSE;
    static char out[OUT_CAP];
    int         sv[2];

    pair(sv);
    t_close(sv[0]);
    check(!cf_serve_report(c, sv[1], NULL, &err), "f: a closed peer is refused");
    has(err.message, "the peer closed before a request", "f: the message");
    t_close(sv[1]);

    get(c, "GET /report HTTP/1.0\r\n\r\n", NULL, out, &ok, &err);
    check(ok, "f: the process lives and the next call works");
}

static void case_g(const cf_config* c) {
    cf_error err = CF_ERROR_INIT;
    int      sv[2];

    pair(sv);
    put(sv[0], REQ, strlen(REQ));
    t_close(sv[0]);
    check(!cf_serve_report(c, sv[1], NULL, &err), "g: a peer that left is refused");
    has(err.message, "cannot write the answer", "g: the message");
    t_close(sv[1]);
}

#if CF_PLATFORM_WIN32
/* A handle that is not a socket: the NUL device and a pipe. */
static void case_h(const cf_config* c) {
    cf_error err = CF_ERROR_INIT;
    HANDLE h = CreateFileA("NUL", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                           0, NULL);
    HANDLE r = NULL;
    HANDLE w = NULL;

    check(h != INVALID_HANDLE_VALUE, "h: NUL opens");
    check(!cf_serve_report(c, (int)(INT_PTR)h, NULL, &err), "h: a file is refused");
    has(err.message, "the descriptor is not a socket", "h: the message");
    (void)CloseHandle(h);

    check(CreatePipe(&r, &w, NULL, 0) != 0, "h: a pipe");
    cf_error_clear(&err);
    check(!cf_serve_report(c, (int)(INT_PTR)r, NULL, &err), "h: a pipe is refused");
    has(err.message, "the descriptor is not a socket", "h: the pipe's message");
    (void)CloseHandle(r);
    (void)CloseHandle(w);
}
#else
static void case_h(const cf_config* c) {
    cf_error err = CF_ERROR_INIT;
    int      fd  = open("/dev/null", O_RDWR);
    int      p[2];

    check(fd >= 0, "h: /dev/null opens");
    check(!cf_serve_report(c, fd, NULL, &err), "h: a file is refused");
    has(err.message, "the descriptor is not a socket", "h: the message");
    close(fd);

    check(pipe(p) == 0, "h: a pipe");
    cf_error_clear(&err);
    check(!cf_serve_report(c, p[0], NULL, &err), "h: a pipe is refused");
    has(err.message, "the descriptor is not a socket", "h: the pipe's message");
    close(p[0]);
    close(p[1]);
}
#endif

static void case_i(const cf_config* c, char* out) {
    cf_error         err = CF_ERROR_INIT;
    cf_bool          ok  = CF_FALSE;
    cf_serve_options opt = CF_SERVE_OPTIONS_INIT;
    cf_serve_options o2;
    int              sv[2];

    opt.size = 0;
    pair(sv);
    check(!cf_serve_report(c, sv[1], &opt, &err), "i: a size of 0 is refused");
    has(err.message, "did not start from CF_SERVE_OPTIONS_INIT", "i: the message");
    check(err.code == CF_E_CAPABILITY, "i: as capability");
    t_close(sv[0]);
    t_close(sv[1]);

    get(c, "GET /report HTTP/1.0\r\n\r\n", NULL, out, &ok, &err);
    check(ok, "i: NULL is the defaults");

    cf_serve_options_init(&o2);
    check(o2.size == sizeof o2 && o2.info == NULL && o2.timeout_ms == 2000,
          "i: cf_serve_options_init sets the defaults");
    cf_serve_options_init(NULL);

    cf_error_clear(&err);
    pair(sv);
    check(!cf_serve_report(NULL, sv[1], NULL, &err), "i: no configuration is refused");
    check(err.code == CF_E_SOURCE, "i: as a source error");
    t_close(sv[0]);
    t_close(sv[1]);
}

static void case_j(const cf_config* c) {
    cf_error err = CF_ERROR_INIT;
    int      sv[2];

    pair(sv);
    put(sv[0], REQ, strlen(REQ));
    check(cf_serve_report(c, sv[1], NULL, &err), "j: answered");
#if CF_PLATFORM_WIN32
    {
        int type = 0;
        int len  = (int)sizeof type;
        check(getsockopt(T_SOCK(sv[1]), SOL_SOCKET, SO_TYPE, (char*)&type, &len) == 0,
              "j: the socket is still open");
    }
#else
    check(fcntl(sv[1], F_GETFD) != -1, "j: the descriptor is still open");
#endif
    t_close(sv[0]);
    t_close(sv[1]);
}

#if CF_PLATFORM_WIN32
/* k: a peer that reads nothing bounds each write on each kind of socket: the
   default (overlapped) one, one made without WSA_FLAG_OVERLAPPED, and a
   non-blocking one. The program's SO_SNDTIMEO is there again after the call. */
static void case_k(void) {
    static char big[4 * 1024 * 1024]; /* well past both buffers */
    int         kind;

    for (kind = 0; kind < 3; ++kind) {
        int       sv[2];
        DWORD     mine  = 4321;
        DWORD     after = 0;
        int       size  = (int)sizeof after;
        u_long    on    = 1;
        ULONGLONG worst = 0;
        cf_bool   wrote = CF_TRUE;
        int       tries;

        pair_of(sv, kind == 1);
        if (sv[0] == -1 || sv[1] == -1) {
            continue;
        }
        if (kind == 2) {
            check(ioctlsocket(T_SOCK(sv[0]), (long)FIONBIO, &on) == 0,
                  "k: non-blocking");
        }
        check(setsockopt(T_SOCK(sv[0]), SOL_SOCKET, SO_SNDTIMEO, (const char*)&mine,
                         (int)sizeof mine) == 0,
              "k: the program's send timeout");
        /* Windows may take a whole send past SO_SNDBUF into its buffers: the
           calls go on until one finds no room. */
        for (tries = 0; tries < 64 && wrote; ++tries) {
            ULONGLONG start = GetTickCount64();
            ULONGLONG spent;
            wrote = cf_platform_fd_write(sv[0], big, sizeof big, 300);
            spent = GetTickCount64() - start;
            worst = spent > worst ? spent : worst;
        }
        check(!wrote, "k: a peer that reads nothing is a false return");
        check(worst < 10000, "k: each write stops within its bound");
        check(getsockopt(T_SOCK(sv[0]), SOL_SOCKET, SO_SNDTIMEO, (char*)&after,
                         &size) == 0 &&
                  after == mine,
              "k: SO_SNDTIMEO is restored");
        t_close(sv[0]);
        t_close(sv[1]);
    }
}
#endif

int main(void) {
    static char out[OUT_CAP];
    cf_config*  c;
#if CF_PLATFORM_WIN32
    WSADATA wsa;
    check(WSAStartup(MAKEWORD(2, 2), &wsa) == 0, "Winsock starts");
#endif
    c = make();

    case_a(c, out);
    case_b(c, out);
    case_c(c, out);
    case_d(c, out);
    case_e(c);
    case_f(c);
    case_g(c);
    case_h(c);
    case_i(c, out);
    case_j(c);
#if CF_PLATFORM_WIN32
    case_k();
#endif
    cf_config_free(c);
#if CF_PLATFORM_WIN32
    (void)WSACleanup();
#endif
    return cf_test_done();
}

#elif CF_WITH_REPORT

/* No descriptor I/O (the none platform): the call says so. */
int main(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, "the configuration builds");
    check(!cf_serve_report(c, 0, NULL, &err), "no descriptor I/O: false");
    check(err.code == CF_E_CAPABILITY, "as capability");
    has(err.message, "needs a POSIX descriptor", "and says what it needs");
    cf_config_free(c);
    return cf_test_done();
}

#else

int main(void) {
    printf("skipped: no CF_WITH_REPORT\n");
    return cf_test_done();
}

#endif
