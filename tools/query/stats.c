/*
 * stats.c - the phases of a run, timed and their peak memory asked of the
 * system (Y-46, D-246). On Linux the peak is taken back to what the process
 * holds before each phase, so each figure is that phase's own; elsewhere it
 * is the process's peak so far.
 */

#if !defined(_WIN32) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 600 /* NOLINT(bugprone-reserved-identifier) */
#endif

#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1 /* NOLINT(bugprone-reserved-identifier): ru_maxrss */
#endif

#include "stats.h"
#include "configforge/cf_numeric.h"

#include <string.h>

#if defined(_WIN32)
#define PSAPI_VERSION 2
#include <windows.h>

#include <psapi.h>
#else
#include <sys/resource.h>
#endif

#if defined(__linux__)
/* 5 is "the peak is the present size", proc(5). */
static cf_bool peak_reset(void) {
    FILE*   f  = fopen("/proc/self/clear_refs", "w");
    cf_bool ok = CF_FALSE;

    if (f != NULL) {
        ok = (fputs("5", f) >= 0) ? CF_TRUE : CF_FALSE;
        ok = (fclose(f) == 0 && ok) ? CF_TRUE : CF_FALSE;
    }
    return ok;
}

/* The peak of this program: getrusage's holds that of the one that started
   it too. 0 when the file does not say. */
static unsigned long peak_proc(void) {
    char          line[128];
    FILE*         f   = fopen("/proc/self/status", "r");
    unsigned long kib = 0ul;
    cf_u64        n   = 0u;
    size_t        len = 0u;
    const char*   p;

    if (f == NULL) {
        return 0ul;
    }
    while (kib == 0ul && fgets(line, (int)sizeof line, f) != NULL) {
        if (strncmp(line, "VmHWM:", 6u) != 0) {
            continue;
        }
        for (p = line + 6; *p == ' ' || *p == '\t'; ++p) {
        }
        if (cf_text_to_u64(p, strlen(p), &n, &len)) {
            kib = (unsigned long)n;
        }
    }
    (void)fclose(f);
    return kib;
}
#else
static cf_bool peak_reset(void) {
    return CF_FALSE;
}

static unsigned long peak_proc(void) {
    return 0ul;
}
#endif

static unsigned long peak_kib(void) {
    unsigned long kib = peak_proc();

    if (kib == 0ul) {
#if defined(_WIN32)
        PROCESS_MEMORY_COUNTERS c;

        if (GetProcessMemoryInfo(GetCurrentProcess(), &c, (DWORD)sizeof c)) {
            kib = (unsigned long)(c.PeakWorkingSetSize / 1024u);
        }
#else
        struct rusage u;

        if (getrusage(RUSAGE_SELF, &u) == 0) {
#if defined(__APPLE__)
            kib = (unsigned long)u.ru_maxrss / 1024ul; /* bytes there */
#else
            kib = (unsigned long)u.ru_maxrss;
#endif
        }
#endif
    }
    return kib;
}

void q_stats_begin(q_stats* s) {
    if (s->on) {
        s->apart    = peak_reset();
        s->start_ms = cf_platform_now_ms();
    }
}

void q_stats_end(q_stats* s, q_phase phase) {
    unsigned long kib;

    if (s->on) {
        s->ms[phase] += cf_platform_now_ms() - s->start_ms;
        kib = peak_kib();
        if (kib > s->peak_kib[phase]) {
            s->peak_kib[phase] = kib;
        }
    }
}

void q_stats_print(const q_stats* s, const q_budget* b, size_t rows) {
    static const char* const names[Q_PHASES] = {"decode", "staging", "operators"};
    int                      i;

    if (!s->on) {
        return;
    }
    for (i = 0; i < (int)Q_PHASES; ++i) {
        fprintf(stderr, "query: stats: %s: %lu ms, peak %lu KiB%s", names[i], s->ms[i],
                s->peak_kib[i], s->apart ? "" : " so far");
        if (i == (int)Q_STAGING) {
            fprintf(stderr, ", %lu rows, %lu bytes", (unsigned long)b->rows,
                    (unsigned long)b->staged);
        } else if (i == (int)Q_OPERATORS) {
            fprintf(stderr, ", %lu rows", (unsigned long)rows);
        }
        fputc('\n', stderr);
    }
}
