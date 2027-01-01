#define _XOPEN_SOURCE 700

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

/* libjq prints and frees a value by recursion, so one that a filter nests without end
   is past the stack. */
static void overflow(int signal_number) {
    const char message[] =
        "configforge jq: crashed, as a value nested too deeply does\n";

    (void)signal_number;
    stop(message, sizeof message - 1u);
}

void jq_memory_exhausted(void* unused) {
    const char message[] = "configforge jq: memory limit exceeded\n";

    (void)unused;
    stop(message, sizeof message - 1u);
}

int jq_limits_start(void) {
    static char      room[64 * 1024]; /* the handler cannot stand on a full stack */
    struct sigaction action = {0};
    struct sigaction deep   = {0};
    stack_t          other  = {0};
    struct rlimit    memory;

    other.ss_sp     = room;
    other.ss_size   = sizeof room;
    deep.sa_handler = overflow;
    deep.sa_flags   = SA_ONSTACK;
    if (sigaltstack(&other, NULL) != 0 || sigemptyset(&deep.sa_mask) != 0 ||
        sigaction(SIGSEGV, &deep, NULL) != 0) {
        return 0;
    }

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
