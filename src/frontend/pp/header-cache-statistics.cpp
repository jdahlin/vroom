/* vcc preprocessor: the header cache's counters and their summary line */
module;

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

module pp;

import :internal;

extern "C++" {

namespace pp
{

pp::HeaderCacheStatisticsCounters header_cache_statistics;

void header_cache_statistics_format(char *buf, size_t n)
{
    snprintf(
        buf, n,
        "header cache: %lu hits, %lu misses (%lu recorded, %lu "
        "uncacheable, %lu not stored), "
        "%.1f MB replayed, %.1f MB recorded, %.1f MB stored",
        static_cast<unsigned long>(pp::header_cache_statistics.hit),
        static_cast<unsigned long>(pp::header_cache_statistics.miss),
        static_cast<unsigned long>(pp::header_cache_statistics.rec),
        static_cast<unsigned long>(pp::header_cache_statistics.uncacheable),
        static_cast<unsigned long>(pp::header_cache_statistics.full),
        pp::header_cache_statistics.bytes_replayed / 1e6,
        pp::header_cache_statistics.bytes_rec / 1e6,
        pp::header_cache_statistics.mem / 1e6);
}

} // namespace pp

} // extern "C++"
