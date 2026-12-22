#define _DEFAULT_SOURCE 1
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
static double as_ms(struct timeval v) {
    return 1000.0 * v.tv_sec + v.tv_usec / 1000.0;
}
int main(int argc, char** argv) {
    struct timespec a, b;
    struct rusage   u;
    int             status;
    pid_t           pid;
    if (argc < 2 || clock_gettime(CLOCK_MONOTONIC, &a))
        return 2;
    pid = fork();
    if (pid < 0)
        return 2;
    if (pid == 0) {
        if (!freopen("/dev/null", "w", stdout) || !freopen("/dev/null", "w", stderr))
            _exit(126);
        execv(argv[1], argv + 1);
        _exit(127);
    }
    while (wait4(pid, &status, 0, &u) < 0) {
        if (errno != EINTR)
            return 2;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        return 1;
    if (clock_gettime(CLOCK_MONOTONIC, &b))
        return 2;
    printf("%.6f %.6f %.6f %ld\n",
           1000.0 * (b.tv_sec - a.tv_sec) + (b.tv_nsec - a.tv_nsec) / 1000000.0,
           as_ms(u.ru_utime), as_ms(u.ru_stime), u.ru_maxrss);
    return 0;
}
