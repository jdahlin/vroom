#ifndef VCC_PORT_BUFFER_REGIONS_H
#define VCC_PORT_BUFFER_REGIONS_H
/*
 * The code generator's buffers (common/text-buffer.h) over reserved address
 * space: fixed, of gigabytes, a page taken at its first touch.
 */
#include <stddef.h>

#include "common/buffer.h"
#include "port/job-regions.h"
#include "port/memory.h"

namespace port
{

static inline void vtext_init(common::Buffer *b, size_t cap)
{
    *b = {.p = static_cast<char *>(port::vreserve(cap, "vcc: mmap")),
          .cap = cap,
          .flags = common::VbufferFixed};
}

/* a buffer in a reused region (port/job-regions.h) */
static inline void vtext_region_init(common::Buffer *b, port::JobRegion *r,
                                     size_t cap, const char *name)
{
    *b = {.p = static_cast<char *>(port::job_region_acquire(r, cap, name)),
          .cap = cap,
          .flags = common::VbufferFixed};
}

} // namespace port
#endif
