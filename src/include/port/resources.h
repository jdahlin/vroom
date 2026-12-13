/*
 * What this process has used so far, for the tools' own reports: CPU time,
 * page faults and resident memory (now and at its peak).  The host's reading is
 * <host/resources.h>; what a host cannot tell is 0.
 */
#ifndef VCC_PORT_RESOURCES_H
#define VCC_PORT_RESOURCES_H

#include <stdint.h>

namespace port
{

struct ResourceUsage {
    double user_seconds;
    double system_seconds;
    uint64_t minor_faults;
    uint64_t peak_resident_bytes;
    uint64_t resident_bytes; /* now (peak_resident_bytes is the most so far) */
};

/* CPU time the calling thread has used, in seconds (host/resources.h) */
double thread_cpu_seconds();

} // namespace port
#include <host/resources.h>
#endif
