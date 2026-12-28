/* ld_parallel_for(), the parallel loop the linker's passes run on: the process' shared
   pool (port/task.cpp) with the small-items rule, at most nthreads wide. */
module;

#include <stddef.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

int thread_count = 1; /* this link's width: --threads, else the P cores */
/* the process is one link at a time (vlink): --threads is its task budget */
bool standalone;

/* fn(arg, i) for i in [0, n), dynamically scheduled; a call whose items are
   all tiny (a link of four small objects) stays on the caller */
void parallel_for(size_t n, ld::ParallelFunction fn, void *arg)
{
    port::task_parallel_for(n, ld::thread_count, fn, arg,
                            port::VtaskSmallItems);
}

/* the width of a link without --threads */
int parallel_default_width()
{
    int n = port::task_cpus_probe().performance;

    if (n > 64) {
        return 64;
    }
    return n;
}

} // namespace ld

} // extern "C++"
