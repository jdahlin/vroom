/*
 * Wall-clock time for the tools' own timing reports (--bench, --stats,
 * the scheduler's phases): port::clock_seconds() is a monotonic clock in
 * seconds, unrelated to the date.  Instruction and cycle counts are
 * performance-counters.h.  The host's clock is <host/clock.h>.
 */
#ifndef VCC_PORT_CLOCK_H
#define VCC_PORT_CLOCK_H

#include <host/clock.h>

#endif
