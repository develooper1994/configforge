/*
 * resolve.h - a host's addresses, within a deadline.
 */
#ifndef CONFIGFORGE_QUERY_RESOLVE_H
#define CONFIGFORGE_QUERY_RESOLVE_H

#include <stddef.h>

/* The most addresses of a host that are tried. */
#define Q_ADDRESSES 8u
/* Room for as many, a comma after each. */
#define Q_ADDRESSES_MAX 512u

enum { Q_FOUND, Q_NOT_FOUND, Q_LATE };

/* The addresses of `host` in the system's order, joined by commas, into `out`
   (Q_ADDRESSES_MAX bytes). The system's look-up has no deadline and cannot be
   stopped, so another process makes it, or on Windows another thread, and is
   given up after `ms`. */
int q_resolve(const char* host, unsigned long ms, char* out);

#endif
