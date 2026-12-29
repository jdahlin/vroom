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
    if (getenv("VXX_HC_DEBUG")) {
        size_t l = strlen(buf);

        snprintf(buf + l, n - l,
                 "\n  stored: %lu undef reads, %lu other reads, %lu writes, "
                 "%lu files",
                 static_cast<unsigned long>(pp::header_cache_statistics.nru),
                 static_cast<unsigned long>(pp::header_cache_statistics.nrv),
                 static_cast<unsigned long>(pp::header_cache_statistics.ndl),
                 static_cast<unsigned long>(pp::header_cache_statistics.nfe));
        l = strlen(buf);
        snprintf(buf + l, n - l,
                 "\n  bytes: reads %.1f MB, delta %.1f MB, once %.1f MB, files "
                 "%.1f MB, text %.1f MB, "
                 "segs %.1f MB, entries %.1f MB",
                 pp::header_cache_statistics.b_rd / 1e6,
                 pp::header_cache_statistics.b_dl / 1e6,
                 pp::header_cache_statistics.b_once / 1e6,
                 pp::header_cache_statistics.b_fe / 1e6,
                 pp::header_cache_statistics.b_text / 1e6,
                 pp::header_cache_statistics.b_seg / 1e6,
                 pp::header_cache_statistics.b_ent / 1e6);
    }
}

} // namespace pp

} // extern "C++"
