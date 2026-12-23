/*
 * stats.h - what --stats of configforge-query prints: the time and the peak
 * memory of the three phases of a run (Y-46, D-246).
 */

#ifndef CONFIGFORGE_QUERY_STATS_H
#define CONFIGFORGE_QUERY_STATS_H

#include "source.h"

/* A source read, or a server's table described; its rows put in the
   coordinator; and the statement itself. */
typedef enum q_phase { Q_DECODE, Q_STAGING, Q_OPERATORS, Q_PHASES } q_phase;

typedef struct q_stats {
    cf_bool       on;
    cf_bool       apart; /* each peak is its phase's own, not the run's so far */
    unsigned long start_ms;
    unsigned long ms[Q_PHASES];
    unsigned long peak_kib[Q_PHASES]; /* 0 where the system does not say */
} q_stats;

/* Around each part of a phase, which may come in several. Nothing when off. */
void q_stats_begin(q_stats* s);
void q_stats_end(q_stats* s, q_phase phase);

/* One line a phase on standard error. */
void q_stats_print(const q_stats* s, const q_budget* b, size_t rows);

#endif /* CONFIGFORGE_QUERY_STATS_H */
