#define _POSIX_C_SOURCE 200809L

#include "jq_limits.h"

#include <signal.h>
#include <sys/resource.h>
#include <unistd.h>

#define JQ_ADDRESS_LIMIT (128UL * 1024UL * 1024UL)
#define JQ_TIME_LIMIT 2u

/* The worker owns the whole process. Do not call stdio in a handler, and
   do not flush staged output when libjq cannot finish. */
static void stop(const char* message, size_t size) {
    const ssize_t written = write(STDERR_FILENO, message, size);

    _exit(written < 0 ? 3 : 2);
}

static void deadline(int signal_number) {
    const char message[] = "configforge jq: time limit exceeded\n";

    (void)signal_number;
    stop(message, sizeof message - 1u);
}

void jq_memory_exhausted(void* unused) {
    const char message[] = "configforge jq: memory limit exceeded\n";

    (void)unused;
    stop(message, sizeof message - 1u);
}

int jq_limits_start(void) {
    struct sigaction action = {0};
    struct rlimit    memory;

    action.sa_handler = deadline;
    if (sigemptyset(&action.sa_mask) != 0 || sigaction(SIGALRM, &action, NULL) != 0 ||
        getrlimit(RLIMIT_AS, &memory) != 0) {
        return 0;
    }
    if (memory.rlim_cur == RLIM_INFINITY || memory.rlim_cur > JQ_ADDRESS_LIMIT) {
        memory.rlim_cur = JQ_ADDRESS_LIMIT;
    }
    if (setrlimit(RLIMIT_AS, &memory) != 0) {
        return 0;
    }
    (void)alarm(JQ_TIME_LIMIT);
    return 1;
}

void jq_time_end(void) {
    (void)alarm(0u);
}
