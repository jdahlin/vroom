/*
 * What this process has used so far, for the tools' own reports: CPU time,
 * page faults and resident memory (now and at its peak).  The host's reading is
 * <host/resources.h>; what a host cannot tell is 0.
 */
#ifndef VCC_PORT_RESOURCES_H
#define VCC_PORT_RESOURCES_H

#include <stdint.h>

#include "port/fd.h"

namespace port
{

struct ResourceUsage {
    double user_seconds;
    double system_seconds;
    uint64_t minor_faults;
    uint64_t peak_resident_bytes;
    uint64_t resident_bytes; /* now (peak_resident_bytes is the most so far) */
};

/* A program started with its input, output or messages closed gets its first
   files in their place, and would write there what is meant for the user: such
   a place is taken here, by what nothing can be written to */
inline void standard_streams_reserve()
{
    int file = port::file_open_read(port::NULL_DEVICE);
    while (file >= 0 && file <= 2)
        file = port::file_open_read(port::NULL_DEVICE);
    if (file >= 0)
        port::file_close(file);
}

/* CPU time the calling thread has used, in seconds (host/resources.h) */
double thread_cpu_seconds();

} // namespace port
#include <host/resources.h>
#endif
