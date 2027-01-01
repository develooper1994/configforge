/*
 * jobs.h - pieces of work that know nothing of each other, on threads of the tool's own
 * (Q-11, D-323). The library starts none.
 */

#ifndef CONFIGFORGE_TOOLS_JOBS_H
#define CONFIGFORGE_TOOLS_JOBS_H

#include <stddef.h>

#define TOOL_JOBS_MOST 64u

/* The piece `i`. It writes to no stream and to nothing that another piece reads, and a
   file it opens it closes: no other thread may see it. */
typedef void (*tool_job)(void* ctx, size_t i);

/* The processors there are, from 1 to TOOL_JOBS_MOST; 1 in a build without threads. */
unsigned tool_jobs_processors(void);

/* Whether this build has threads. */
int tool_jobs_threaded(void);

/* The pieces 0 to count - 1, each once and in any order, on up to `threads` threads,
   the caller's among them. A thread that does not start leaves its share to the others.
 */
void tool_jobs_run(unsigned threads, size_t count, tool_job job, void* ctx);

#endif
