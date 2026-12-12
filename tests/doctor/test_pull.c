/*
 * test_pull.c - Doctor reads the report from accepted Unix and TCP sockets (C-10b,
 * C-10d-m), and on Windows from an AF_UNIX socket (C-10c-m).
 */

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200112L /* NOLINT(bugprone-reserved-identifier) */
#endif

#include <configforge/cf_doctor.h>
#include <configforge/cf_platform.h>
#include <configforge/cf_platform_file.h>
#include <configforge/configforge.h>

#include "../support/cf_test.h"

#if (CF_PLATFORM_POSIX || CF_PLATFORM_WIN32) && CF_WITH_REPORT

#include <stdio.h>
#include <string.h>

#if CF_PLATFORM_WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <afunix.h>
#include <windows.h>

typedef HANDLE pull_child;
#define PULL_SOCK(fd) ((SOCKET)(unsigned)(fd))
#define pull_close(fd) ((void)closesocket(PULL_SOCK(fd)))
#define pull_unlink(path) ((void)remove(path))
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

typedef pid_t pull_child;
#define PULL_SOCK(fd) (fd)
#define pull_close(fd) ((void)close(fd))
#define pull_unlink(path) ((void)unlink(path))
#endif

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

#if CF_PLATFORM_WIN32
/* Guarantee: the listening socket is owned by the caller on success, and no
   child inherits it (POSIX closes its copy before exec). */
static int open_listener(void) {
    struct sockaddr_un address;
    SOCKET             s = socket(AF_UNIX, SOCK_STREAM, 0);

    if (s == INVALID_SOCKET) {
        return -1;
    }
    (void)SetHandleInformation((HANDLE)s, HANDLE_FLAG_INHERIT, 0);
    memset(&address, 0, sizeof address);
    address.sun_family = AF_UNIX;
    memcpy(address.sun_path, PULL_SOCKET, sizeof PULL_SOCKET);
    if (bind(s, (const struct sockaddr*)&address, (int)sizeof address) != 0 ||
        listen(s, 1) != 0 || PULL_SOCK((int)s) != s) {
        (void)closesocket(s);
        return -1;
    }
    return (int)s;
}

/* An inheritable handle to a new file for the child's output. */
static HANDLE capture_file(const char* path) {
    SECURITY_ATTRIBUTES sa;
    sa.nLength              = (DWORD)sizeof sa;
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle       = TRUE;
    return CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, NULL);
}

/* Guarantee: NULL on failure; otherwise the caller owns the process handle.
   Doctor's standard output and error go to the capture files. The target is
   quoted: one of them holds a space. */
static pull_child start_doctor(char* doctor, char* target, int listener, char* flag,
                               char* value) {
    static char         line[2048]; /* static: off the stack frame */
    static wchar_t      wide[2048];
    STARTUPINFOW        si;
    PROCESS_INFORMATION pi;
    HANDLE              out = capture_file(PULL_OUTPUT);
    HANDLE              err = capture_file(PULL_ERRORS);
    int                 n;
    BOOL                started = FALSE;

    (void)listener;
    memset(&pi, 0, sizeof pi);
    if (flag != NULL) {
        n = snprintf(line, sizeof line, "\"%s\" pull %s %s \"%s\"", doctor, flag, value,
                     target);
    } else {
        n = snprintf(line, sizeof line, "\"%s\" pull \"%s\"", doctor, target);
    }
    if (out != INVALID_HANDLE_VALUE && err != INVALID_HANDLE_VALUE && n > 0 &&
        n < (int)sizeof line &&
        MultiByteToWideChar(CP_UTF8, 0, line, -1, wide,
                            (int)(sizeof wide / sizeof wide[0])) > 0) {
        memset(&si, 0, sizeof si);
        si.cb         = (DWORD)sizeof si;
        si.dwFlags    = STARTF_USESTDHANDLES;
        si.hStdInput  = GetStdHandle(STD_INPUT_HANDLE);
        si.hStdOutput = out;
        si.hStdError  = err;
        started = CreateProcessW(NULL, wide, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi);
    }
    if (out != INVALID_HANDLE_VALUE) {
        (void)CloseHandle(out);
    }
    if (err != INVALID_HANDLE_VALUE) {
        (void)CloseHandle(err);
    }
    if (!started) {
        return NULL;
    }
    (void)CloseHandle(pi.hThread);
    return pi.hProcess;
}

/* Guarantee: the status is the child's exit code or -1; the handle is closed. */
static int exit_code(pull_child child) {
    DWORD code   = 0;
    int   status = -1;

    if (WaitForSingleObject(child, 60000) == WAIT_OBJECT_0 &&
        GetExitCodeProcess(child, &code)) {
        status = (int)code;
    }
    (void)CloseHandle(child);
    return status;
}

static void stop_doctor(pull_child child) {
    (void)TerminateProcess(child, 1);
}

static int started(pull_child child) {
    return child != NULL;
}

/* An accepted connection within `ms`, or -1. */
static int accept_within(int listener, int ms) {
    WSAPOLLFD ready;
    ready.fd      = PULL_SOCK(listener);
    ready.events  = POLLRDNORM;
    ready.revents = 0;
    if (WSAPoll(&ready, 1, ms) == 1 && (ready.revents & POLLRDNORM) != 0) {
        SOCKET s = accept(PULL_SOCK(listener), NULL, NULL);
        if (s != INVALID_SOCKET && PULL_SOCK((int)s) == s) {
            return (int)s;
        }
    }
    return -1;
}
#else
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
static pid_t start_doctor(char* doctor, char* target, int listener, char* flag,
                          char* value) {
    char  command[] = "pull";
    char* args[6];
    pid_t child;

    args[0] = doctor;
    args[1] = command;
    args[2] = flag != NULL ? flag : target;
    args[3] = value;
    args[4] = target;
    args[5] = NULL;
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
        errors = redirect(STDERR_FILENO, PULL_ERRORS);
        if (errors < 0) {
            close(output);
            _exit(125);
        }
        execv(doctor, args);
        close(output);
        close(errors);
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

static void stop_doctor(pull_child child) {
    kill(child, SIGKILL);
}

static int started(pull_child child) {
    return child >= 0;
}

/* An accepted connection within `ms`, or -1. */
static int accept_within(int listener, int ms) {
    struct pollfd ready;
    ready.fd      = listener;
    ready.events  = POLLIN;
    ready.revents = 0;
    if (poll(&ready, 1, ms) == 1 && (ready.revents & POLLIN) != 0) {
        return accept(listener, NULL, NULL);
    }
    return -1;
}
#endif

/* Guarantee: whenever accepted, the connection is closed before reaping Doctor. */
enum pull_fixture { SERVE, CLOSE, IDLE, REDIRECT, OVER_LIMIT };

static void read_http_request(int fd, char* request, size_t cap) {
    size_t used = 0;

    request[0] = '\0';
    while (strstr(request, "\r\n\r\n") == NULL && used < cap - 1) {
        long n = cf_platform_fd_read(fd, request + used, cap - 1 - used, 2000);
        if (n <= 0) {
            break;
        }
        used += (size_t)n;
        request[used] = '\0';
    }
}

static void reply_redirect(int fd) {
    static const char response[] =
        "HTTP/1.0 302 Found\r\nLocation: /report\r\nContent-Length: 0\r\n\r\n";
    char request[512];

    read_http_request(fd, request, sizeof request);
    check(strncmp(request, "GET /redirect HTTP/1.0\r\n",
                  sizeof "GET /redirect HTTP/1.0\r\n" - 1) == 0,
          "Doctor uses the chosen path in an HTTP/1.0 request");
    has(request,
        "\r\nHost: 127.0.0.1:", "Doctor addresses the requested host and port");
    has(request, "\r\nConnection: close\r\n", "Doctor asks the peer to close");
    check(cf_platform_fd_write(fd, response, sizeof response - 1, 2000),
          "serve the ordinary redirect response");
}

static void reply_over_limit(int fd) {
    static const char header[] = "HTTP/1.0 200 OK\r\n\r\n";
    char              request[512];
    char response[101]; /* The 100-byte limit plus one, not a full report. */

    read_http_request(fd, request, sizeof request);
    has(request, "\r\n\r\n", "Doctor sends a complete request");
    memset(response, ' ', sizeof response);
    memcpy(response, header, sizeof header - 1);
    check(cf_platform_fd_write(fd, response, sizeof response, 2000),
          "serve the exact over-limit response");
}

static void run_request(char* doctor, char* target, int listener, const cf_config* cfg,
                        enum pull_fixture fixture, int want, char* flag, char* value) {
    pull_child child = start_doctor(doctor, target, listener, flag, value);
    int        fd;

    check(started(child), "start Doctor");
    if (!started(child)) {
        return;
    }
    fd = accept_within(listener, 10000);
    check(fd >= 0, "Doctor connects within 10 seconds");
    if (fd >= 0) {
        if (fixture == IDLE) {
            check(exit_code(child) == want, "Doctor times out with a connected peer");
            pull_close(fd);
            return;
        }
        if (fixture == SERVE) {
            cf_error err = CF_ERROR_INIT;
            check(cf_serve_report(cfg, fd, NULL, &err), "serve the value-blind report");
        } else if (fixture == REDIRECT) {
            reply_redirect(fd);
        } else if (fixture == OVER_LIMIT) {
            reply_over_limit(fd);
        }
        pull_close(fd);
    } else {
        stop_doctor(child);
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
#if CF_PLATFORM_WIN32
    { /* Doctor's streams are in text mode there: compare with "\n" lines. */
        size_t from = 0;
        size_t to   = 0;
        for (; out[from] != '\0'; ++from) {
            if (out[from] != '\r' || out[from + 1] != '\n') {
                out[to++] = out[from];
            }
        }
        out[to] = '\0';
    }
#endif
}

/* Guarantee: a rejected target leaves stdout empty and explains the refusal. */
static void check_refused(char* doctor, char* target, const char* message) {
    char       capture[256];
    pull_child child = start_doctor(doctor, target, -1, NULL, NULL);

    check(started(child), "start Doctor for an invalid target");
    if (!started(child)) {
        return;
    }
    check(exit_code(child) == 2, "Doctor refuses the target with status 2");
    read_capture(PULL_OUTPUT, capture, sizeof capture);
    check_text(capture, "", "a refused target writes nothing to stdout");
    read_capture(PULL_ERRORS, capture, sizeof capture);
    check_text(capture, message, "the target refusal is on stderr");
}

/* Guarantee: both socket cases share a listener, which is closed before return. */
static void check_report(void) {
    static char capture[65536];
    cf_error    err  = CF_ERROR_INIT;
    cf_doctor*  lint = cf_doctor_new();

    read_capture(PULL_OUTPUT, capture, sizeof capture);
    check(capture[0] == '{', "stdout starts with the JSON object");
    has(capture, "\"configforge_report\": 1", "stdout contains a report");
    has(capture, "\"server.port\"", "the report contains server.port");
    lacks(capture, PULL_MARKER, "the report omits the sensitive value");
    check(lint != NULL, "create a Doctor for linting");
    if (lint != NULL) {
        check(cf_doctor_lint_file(lint, PULL_OUTPUT, &err),
              "Doctor can lint the report");
    }
    cf_doctor_free(lint);
}

static void check_error(const char* message) {
    char capture[256];
    read_capture(PULL_OUTPUT, capture, sizeof capture);
    check_text(capture, "", "no partial report on stdout");
    read_capture(PULL_ERRORS, capture, sizeof capture);
    has(capture, message, "the refusal is on stderr");
}

static int open_tcp(int family, unsigned* port) {
    struct sockaddr_in  v4;
    struct sockaddr_in6 v6;
    struct sockaddr*    addr;
    socklen_t           size;
#if CF_PLATFORM_WIN32
    SOCKET s  = socket(family, SOCK_STREAM, 0);
    int    fd = s == INVALID_SOCKET || PULL_SOCK((int)s) != s ? -1 : (int)s;

    if (fd < 0 && s != INVALID_SOCKET) {
        (void)closesocket(s);
    }
#else
    int fd = socket(family, SOCK_STREAM, 0);
#endif

    memset(&v4, 0, sizeof v4);
    memset(&v6, 0, sizeof v6);
    if (fd < 0) {
        return -1;
    }
    if (family == AF_INET6) {
        v6.sin6_family           = AF_INET6;
        v6.sin6_addr.s6_addr[15] = 1; /* ::1, without in6addr_loopback's symbol */
        addr                     = (struct sockaddr*)&v6;
        size                     = (socklen_t)sizeof v6;
    } else {
        v4.sin_family = AF_INET;
        if (inet_pton(AF_INET, "127.0.0.1", &v4.sin_addr) != 1) {
            pull_close(fd);
            return -1;
        }
        addr = (struct sockaddr*)&v4;
        size = (socklen_t)sizeof v4;
    }
    if (bind(PULL_SOCK(fd), addr, size) != 0 || listen(PULL_SOCK(fd), 1) != 0 ||
        getsockname(PULL_SOCK(fd), addr, &size) != 0) {
        pull_close(fd);
        return -1;
    }
    *port = ntohs(family == AF_INET6 ? v6.sin6_port : v4.sin_port);
    return fd;
}

static void check_tcp(char* doctor, const cf_config* cfg) {
    char     target[80];
    char     timeout[] = "--timeout";
    char     limit[]   = "--max-size";
    char     one[]     = "1";
    char     cap[]     = "100"; /* not `small`: a macro of rpcndr.h */
    char     zero[]    = "0";
    unsigned port;
    int      listener;
    char     public_v4[] = "tcp:192.0.2.1:80";
    char     link_v4[]   = "http://169.254.1.1:1/";

    /* Refused from the address alone, before any connection is tried. */
    check_refused(doctor, public_v4,
                  "doctor: pull: cannot connect to tcp:192.0.2.1:80: "
                  "not a private address\n");
    check_refused(doctor, link_v4,
                  "doctor: pull: cannot connect to http://169.254.1.1:1/: "
                  "not a private address\n");
    listener = open_tcp(AF_INET, &port);
    check(listener >= 0, "listen on IPv4 loopback");
    if (listener >= 0) {
        pull_child child;

        (void)snprintf(target, sizeof target, "http://127.0.0.1:%u/report", port);
        run_request(doctor, target, listener, cfg, SERVE, 0, NULL, NULL);
        check_report();
        (void)snprintf(target, sizeof target, "tcp:127.0.0.1:%u", port);
        run_request(doctor, target, listener, cfg, SERVE, 0, limit, zero);
        check_report();
        (void)snprintf(target, sizeof target, "http://localhost:%u", port);
        run_request(doctor, target, listener, cfg, SERVE, 0, timeout, zero);
        check_report();
        /* An address, not localhost: Windows spends about 2 s on a refused
           ::1 before it tries 127.0.0.1, and one second is the whole budget. */
        (void)snprintf(target, sizeof target, "http://127.0.0.1:%u", port);
        run_request(doctor, target, listener, cfg, IDLE, 2, timeout, one);
        check_error("no answer within 1 s");
        run_request(doctor, target, listener, NULL, OVER_LIMIT, 2, limit, cap);
        check_error("the answer is longer than 100");
        (void)snprintf(target, sizeof target, "http://127.0.0.1:%u/redirect", port);
        run_request(doctor, target, listener, cfg, REDIRECT, 2, NULL, NULL);
        check_error("the program answered HTTP/1.0 302 Found");
        pull_close(listener);
        (void)snprintf(target, sizeof target, "tcp:127.0.0.1:%u", port);
        child = start_doctor(doctor, target, -1, NULL, NULL);
        check(started(child) && exit_code(child) == 2, "Doctor refuses a closed port");
        check_error("cannot connect to ");
    }
    listener = open_tcp(AF_INET6, &port);
    if (listener >= 0) {
        char link_local[] = "tcp:[::ffff:169.254.1.1]:1";

        check_refused(doctor, link_local,
                      "doctor: pull: cannot connect to tcp:[::ffff:169.254.1.1]:1: "
                      "not a private address\n");
        (void)snprintf(target, sizeof target, "http://[::1]:%u/report", port);
        run_request(doctor, target, listener, cfg, SERVE, 0, NULL, NULL);
        check_report();
        pull_close(listener);
    } else {
        puts("IPv6 loopback unavailable; skipping bracketed IPv6");
    }
}

static void check_socket(char* doctor, const cf_config* cfg) {
    char target[] = "unix:" PULL_SOCKET;
    char limit[]  = "--max-size";
    char cap[]    = "100"; /* not `small`: a macro of rpcndr.h */
    int  listener = open_listener();

    check(listener >= 0, "listen on " PULL_SOCKET);
    if (listener >= 0) {
        run_request(doctor, target, listener, cfg, SERVE, 0, NULL, NULL);
        check_report();
        run_request(doctor, target, listener, NULL, CLOSE, 2, NULL, NULL);
        check_error("the answer is cut short");
        run_request(doctor, target, listener, NULL, OVER_LIMIT, 2, limit, cap);
        check_error("the answer is longer than 100");
        pull_close(listener);
    }
}

#endif

#if (CF_PLATFORM_POSIX || CF_PLATFORM_WIN32) && CF_WITH_REPORT
static void check_targets(char* doctor) {
    char empty[]       = "unix:";
    char tcp[]         = "tcp:localhost";
    char tls[]         = "https://h";
    char auth[]        = "http://u:p@h/";
    char port[]        = "http://h:99999/";
    char space[]       = "http://127.0.0.1:1/not a path";
    char scheme[]      = "ftp://h/";
    char unspecified[] = "tcp:0.0.0.0:1";

    check_refused(doctor, empty, "doctor: pull: 'unix:' is not unix:<path>\n");
    check_refused(doctor, tcp, "doctor: pull: tcp needs a port\n");
    check_refused(doctor, tls,
                  "doctor: pull: https is not supported; reach the program on a "
                  "private address or terminate TLS in front of it\n");
    check_refused(doctor, auth,
                  "doctor: pull: credentials in the address are not sent\n");
    check_refused(doctor, port, "doctor: pull: port must be 1 to 65535\n");
    check_refused(doctor, space, "doctor: pull: invalid HTTP request path\n");
    check_refused(doctor, scheme,
                  "doctor: pull: use unix:<path>, http://<host>[:<port>][/path], or "
                  "tcp:<host>:<port>\n");
    check_refused(
        doctor, unspecified,
        "doctor: pull: cannot connect to tcp:0.0.0.0:1: not a private address\n");
}
#endif

/* Guarantee: the tests remove their socket and captures before returning. */
int main(int argc, char** argv) {
#if CF_PLATFORM_WIN32 && CF_WITH_REPORT
    WSADATA wsa;
    int     tcp   = argc == 3 && strcmp(argv[2], "tcp") == 0;
    int     valid = argc == 2 || tcp;

    check(valid, "pass the path to Doctor and optionally tcp");
    check(WSAStartup(MAKEWORD(2, 2), &wsa) == 0, "Winsock starts");
    if (valid) {
        cf_config* cfg = make_config();
        check(cfg != NULL, "build a report fixture");
        if (cfg != NULL) {
            if (tcp) {
                check_tcp(argv[1], cfg);
            } else {
                pull_unlink(PULL_SOCKET);
                check_socket(argv[1], cfg);
                pull_unlink(PULL_SOCKET);
            }
            cf_config_free(cfg);
        }
        if (tcp) {
            check_targets(argv[1]);
        }
        pull_unlink(PULL_OUTPUT);
        pull_unlink(PULL_ERRORS);
    }
    (void)WSACleanup();
#elif CF_PLATFORM_POSIX && CF_WITH_REPORT
    int tcp   = argc == 3 && strcmp(argv[2], "tcp") == 0;
    int valid = argc == 2 || tcp;

    check(valid, "pass the path to Doctor and optionally tcp");
    if (valid) {
        cf_config* cfg = make_config();
        check(cfg != NULL, "build a report fixture");
        if (cfg != NULL) {
            if (tcp) {
                check_tcp(argv[1], cfg);
            } else {
                unlink(PULL_SOCKET);
                check_socket(argv[1], cfg);
                unlink(PULL_SOCKET);
            }
            cf_config_free(cfg);
        }
        if (tcp) {
            check_targets(argv[1]);
        }
        unlink(PULL_OUTPUT);
        unlink(PULL_ERRORS);
    }
#else
    (void)argc;
    (void)argv;
#endif
    return cf_test_done();
}
