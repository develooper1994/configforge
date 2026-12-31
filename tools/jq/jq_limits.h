#ifndef CONFIGFORGE_TOOLS_JQ_LIMITS_H
#define CONFIGFORGE_TOOLS_JQ_LIMITS_H

int jq_limits_start(void);
/* The work is done: who reads the output takes the time they want. */
void jq_time_end(void);
void jq_memory_exhausted(void* unused);

#endif
