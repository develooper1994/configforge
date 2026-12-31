/*
 * jobs.c - jobs.h over POSIX threads (CF_TOOL_PTHREADS) or Win32's, and one piece after
 * the other where a build has neither. C89.
 */

/* Before any header: strict C89 hides the threads, and how many processors there are is
   in no standard's name space. */
#if defined(CF_TOOL_PTHREADS)
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE 1 /* NOLINT(bugprone-reserved-identifier) */
#elif defined(__linux__)
#define _GNU_SOURCE 1 /* NOLINT(bugprone-reserved-identifier): unshare */
#else
#define _DEFAULT_SOURCE 1 /* NOLINT(bugprone-reserved-identifier) */
#endif
#endif

#include "jobs.h"

#if defined(CF_TOOL_PTHREADS)
#include <pthread.h>
#if defined(__linux__)
#include <sched.h>
#endif
#include <unistd.h>
#define THREADED 1
#elif defined(CF_TOOL_WIN32_THREADS)
#include <windows.h>
#define THREADED 1
#else
#define THREADED 0
#endif

/* ThreadSanitizer takes one number of a file in two threads for one file, which it is
   not when each has a table of its own. */
#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define THREADS_WATCHED 1
#endif
#endif
#if defined(CF_TOOL_PTHREADS) && defined(__linux__) && defined(CLONE_FILES) &&         \
    !defined(__SANITIZE_THREAD__) && !defined(THREADS_WATCHED)
#define OWN_FILES 1
#else
#define OWN_FILES 0
#endif

#if THREADED

typedef struct jobs {
    tool_job job;
    void*    ctx;
    size_t   count;
    size_t   next; /* under the lock */
#if defined(CF_TOOL_PTHREADS)
    pthread_mutex_t lock;
#else
    CRITICAL_SECTION lock;
#endif
} jobs;

/* The next piece, or `count` when all are given out. */
static size_t take(jobs* j) {
    size_t i;

#if defined(CF_TOOL_PTHREADS)
    (void)pthread_mutex_lock(&j->lock);
#else
    EnterCriticalSection(&j->lock);
#endif
    i = j->next;
    if (i < j->count) {
        ++j->next;
    }
#if defined(CF_TOOL_PTHREADS)
    (void)pthread_mutex_unlock(&j->lock);
#else
    LeaveCriticalSection(&j->lock);
#endif
    return i;
}

static void work(jobs* j) {
    size_t i;

    for (i = take(j); i < j->count; i = take(j)) {
        j->job(j->ctx, i);
    }
}

#if defined(CF_TOOL_PTHREADS)
static void* begin(void* arg) {
#if OWN_FILES
    /* A table of open files of its own: in one they share, each open and close of a
       thread waits for the others'. 4 threads read small files 1.5 times as fast. */
    (void)unshare(CLONE_FILES);
#endif
    work((jobs*)arg);
    return NULL;
}
#else
static DWORD WINAPI begin(LPVOID arg) {
    work((jobs*)arg);
    return 0;
}
#endif

#endif /* THREADED */

#if defined(CF_TOOL_WIN32_THREADS)
/* A function of its own: MSVC's analysis holds what CloseHandle was given for lost,
   and in one loop the next thread's handle for the same one. */
static void finish(HANDLE thread) {
    (void)WaitForSingleObject(thread, INFINITE);
    (void)CloseHandle(thread);
}
#endif

int tool_jobs_threaded(void) {
    return THREADED;
}

unsigned tool_jobs_processors(void) {
#if defined(CF_TOOL_PTHREADS)
    const long n = sysconf(_SC_NPROCESSORS_ONLN);
#elif defined(CF_TOOL_WIN32_THREADS)
    SYSTEM_INFO info;
    long        n;

    GetSystemInfo(&info);
    n = (long)info.dwNumberOfProcessors;
#else
    const long n = 1;
#endif
    if (n < 1) {
        return 1u;
    }
    return (n > (long)TOOL_JOBS_MOST) ? TOOL_JOBS_MOST : (unsigned)n;
}

void tool_jobs_run(unsigned threads, size_t count, tool_job job, void* ctx) {
#if THREADED
    jobs     j;
    unsigned want = (threads > TOOL_JOBS_MOST) ? TOOL_JOBS_MOST : threads;
    unsigned n    = 0;
    unsigned i;
#if defined(CF_TOOL_PTHREADS)
    pthread_t thread[TOOL_JOBS_MOST];
#else
    HANDLE thread[TOOL_JOBS_MOST];
#endif

    if ((size_t)want > count) {
        want = (unsigned)count;
    }
    j.job   = job;
    j.ctx   = ctx;
    j.count = count;
    j.next  = 0;
#if defined(CF_TOOL_PTHREADS)
    if (pthread_mutex_init(&j.lock, NULL) != 0) {
        for (; j.next < count; ++j.next) {
            job(ctx, j.next);
        }
        return;
    }
    while (n + 1u < want && pthread_create(&thread[n], NULL, begin, &j) == 0) {
        ++n;
    }
    work(&j);
    for (i = 0; i < n; ++i) {
        (void)pthread_join(thread[i], NULL);
    }
    (void)pthread_mutex_destroy(&j.lock);
#else
    InitializeCriticalSection(&j.lock);
    while (n + 1u < want) {
        thread[n] = CreateThread(NULL, 0, begin, &j, 0, NULL);
        if (thread[n] == NULL) {
            break;
        }
        ++n;
    }
    work(&j);
    for (i = 0; i < n; ++i) {
        finish(thread[i]);
    }
    DeleteCriticalSection(&j.lock);
#endif
#else
    size_t i;

    (void)threads;
    for (i = 0; i < count; ++i) {
        job(ctx, i);
    }
#endif
}
