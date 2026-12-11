/*
 * The debug mode of the job regions (job-regions.h): VCC_VMREG_CHECK and
 * VCC_VMREG_STATS.  The table of per-region counters is one per process.
 */
#include <atomic>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "port/job-regions.h"

namespace port
{

int job_region_debug_mode = -1; /* bit 0 check, bit 1 stats */

static struct {
    const char *name;
    unsigned long long res, puts, bad;
} job_region_debug_table[64];
static pthread_mutex_t job_region_debug_mutex = PTHREAD_MUTEX_INITIALIZER;

static void job_region_debug_report()
{
    for (int i = 0; i < 64 && port::job_region_debug_table[i].name; i++)
        fprintf(stderr,
                "vmreg %-14s %6llu puts, %9.1f MB resident at put, %llu bad\n",
                port::job_region_debug_table[i].name,
                port::job_region_debug_table[i].puts,
                port::job_region_debug_table[i].res / 1e6,
                port::job_region_debug_table[i].bad);
}

int job_region_debug_init()
{
    int z = -1, m = (getenv("VCC_VMREG_CHECK") ? 1 : 0) |
                    (getenv("VCC_VMREG_STATS") ? 2 : 0);

    if (std::atomic_ref(port::job_region_debug_mode)
            .compare_exchange_strong(z, m, std::memory_order_relaxed,
                                     std::memory_order_relaxed) &&
        (m & 2))
        atexit(port::job_region_debug_report);
    return m;
}

void job_region_debug_release(port::JobRegion *r, size_t used)
{
    size_t pg = static_cast<size_t>(getpagesize()),
           lim = r->cap < (static_cast<size_t>(8) << 30)
                     ? r->cap
                     : (static_cast<size_t>(8) << 30);
    size_t np = lim / pg, res = 0, bad = 0;
    char *vec = static_cast<char *>(malloc(np));
    int i;

    /* the residency vector is char * on Darwin, unsigned char * on Linux */
#ifdef __APPLE__
    mincore(r->p, lim, vec);
#else
    mincore(r->p, lim, static_cast<unsigned char *>(static_cast<void *>(vec)));
#endif
    for (size_t k = 0; k < np; k++) {
        char *pp = r->p + k * pg;

        if (!(vec[k] & 1))
            continue;
        res += pg;
        if (used == VJOB_REGION_SCRATCH) {
            if (std::atomic_ref(port::job_region_debug_mode)
                    .load(std::memory_order_relaxed) &
                1)
                memset(pp, 0xa5, pg);
        } else if ((std::atomic_ref(port::job_region_debug_mode)
                        .load(std::memory_order_relaxed) &
                    1) &&
                   k * pg + pg > used) {
            size_t from;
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
                    bad++;
                    break;
                }
        }
    }
    free(vec);
    pthread_mutex_lock(&port::job_region_debug_mutex);
    for (i = 0; i < 63 && port::job_region_debug_table[i].name &&
                strcmp(port::job_region_debug_table[i].name, r->name);
         i++)
        ;
    port::job_region_debug_table[i].name = r->name;
    port::job_region_debug_table[i].res += res;
    port::job_region_debug_table[i].puts++;
    port::job_region_debug_table[i].bad += bad;
    pthread_mutex_unlock(&port::job_region_debug_mutex);
    if (bad && (std::atomic_ref(port::job_region_debug_mode)
                    .load(std::memory_order_relaxed) &
                1))
        VBUG("a job region holds a nonzero byte past the bytes given back "
             "(VCC_VMREG_CHECK)");
}

} // namespace port
