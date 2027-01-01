/*
 * The check of the job regions (job-regions.h).
 */
#include <atomic>
#include "port/sync.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port/memory.h"

#include "port/job-regions.h"

namespace port
{

void job_region_debug_release(port::JobRegion *r, size_t used)
{
    size_t pg = port::page_size(), lim = r->cap < (static_cast<size_t>(8) << 30)
                                             ? r->cap
                                             : (static_cast<size_t>(8) << 30);
    size_t np = lim / pg;
    bool bad = false;
    auto *vec = static_cast<unsigned char *>(malloc(np));

    port::memory_residency(r->p, lim, vec);
    for (size_t k = 0; k < np; k++) {
        char *pp = r->p + k * pg;

        if (!(vec[k] & 1))
            continue;
        if (used == VJOB_REGION_SCRATCH) {
            memset(pp, 0xa5, pg);
        } else if (k * pg + pg > used) {
            size_t from = 0;
            if (k * pg < used) {
                from = used - k * pg;
            } else {
                from = 0;
            }

            for (size_t j = from; j < pg; j++)
                if (pp[j]) {
                    if (!bad)
                        fprintf(
                            stderr,
                            "vmreg %s: nonzero byte at %zu, past used %zu\n",
                            r->name, k * pg + j, used);
                    bad = true;
                    break;
                }
        }
    }
    free(vec);
    if (bad)
        VBUG("a job region holds a nonzero byte past the bytes given back");
}

} // namespace port
