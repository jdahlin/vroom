/*
 * counters.c: the request counters (one per kind of request) and what vccd prints about itself.
 *
 * The counters are atomics bumped by every worker and printed by vccd_counters_print on SIGUSR1, at a
 * restart and at exit: what the benchmarks read to see how many TUs vcc compiled
 * itself and how many fell back to clang.
 * Also prints the shared caches' statistics and the process's CPU time and peak RSS.  Adding a
 * counter means adding it to the format and to the extern list in vccd-internal.h.
 */
#include <array>
#include "vccd-internal.h"

namespace vccd
{

std::atomic<unsigned long> probe_count, probe_compile_count, forward_count,
    spawn_count, preprocess_count, compile_count, failure_count, fallback_count,
    archive_count, link_count, host_count, objcopy_count, recipe_count,
    recipe_declined_count;
VPRIV void counters_print()
{
    fprintf(stderr,
            "vccd: %lu probes (%lu compiled), %lu -E, %lu compiled by vcc, %lu "
            "failed, %lu fell back to clang, %lu host, "
            "%lu forwarded in all, %lu spawned, %lu ar, %lu links, %lu "
            "nm/objcopy, %lu recipes run, %lu passed to sh; "
            "%lu builds (cache flushes)\n",
            std::atomic_load(&vccd::probe_count),
            std::atomic_load(&vccd::probe_compile_count),
            std::atomic_load(&vccd::preprocess_count),
            std::atomic_load(&vccd::compile_count),
            std::atomic_load(&vccd::failure_count),
            std::atomic_load(&vccd::fallback_count),
            std::atomic_load(&vccd::host_count),
            std::atomic_load(&vccd::forward_count),
            std::atomic_load(&vccd::spawn_count),
            std::atomic_load(&vccd::archive_count),
            std::atomic_load(&vccd::link_count),
            std::atomic_load(&vccd::objcopy_count),
            std::atomic_load(&vccd::recipe_count),
            std::atomic_load(&vccd::recipe_declined_count),
            std::atomic_load(&vccd::flush_count));
    { /* the shared caches, as vpp --batch prints them */
        std::array<char, 512> hs;
        rusage ru;

        pp::header_cache_statistics_format(hs.data(), sizeof(hs));
        fprintf(stderr, "vccd: %s\n", hs.data());
        driver::declaration_cache_statistics_format(hs.data(), sizeof(hs));
        fprintf(stderr, "vccd: %s\n", hs.data());
        getrusage(RUSAGE_SELF, &ru);
        fprintf(stderr, "vccd: cpu user %.2f s sys %.2f s, max rss %.0f MB\n",
                ru.ru_utime.tv_sec + ru.ru_utime.tv_usec / 1e6,
                ru.ru_stime.tv_sec + ru.ru_stime.tv_usec / 1e6,
#ifdef __APPLE__
                ru.ru_maxrss / 1048576.0);
#else
                ru.ru_maxrss / 1024.0);
#endif
    }
}

} // namespace vccd
