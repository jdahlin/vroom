/*
 * dircache.h: the include-directory cache: whether a header's directory
 * exists, known without a syscall after its first probe.
 */
#ifndef VCC_DIRCACHE_H
#define VCC_DIRCACHE_H
#include <stddef.h>
#include <atomic>

namespace pp
{
/*
 * 0 if path cannot exist because its directory does not (known without a
 * syscall after the first probe of that directory), -1 if open() must
 * decide.  Shared by all threads.
 */
int directory_exists(const char *path, size_t len);
void directory_cache_flush(
    void); /* forget every directory (a new build); none in flight */
extern std::atomic<unsigned long> directory_probe_count; /* VPP_TIME */

} // namespace pp
#endif
