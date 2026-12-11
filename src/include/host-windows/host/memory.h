#ifndef VCC_HOST_MEMORY_H
#define VCC_HOST_MEMORY_H
/*
 * Anonymous memory from the host, Windows: port/memory.h is the interface,
 * this is one of its two implementations (include/host-posix/host/memory.h is
 * the other).  Windows charges commit up front, so a large reservation counts
 * against the commit limit (H3: reserve in address space and commit as the
 * regions grow).  Huge pages are not hinted.
 */
#include <stddef.h>
#include <windows.h>

namespace port
{

inline void *memory_map(size_t n)
{
    return VirtualAlloc(nullptr, n, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
}

inline void *memory_map_at(void *at, size_t n)
{
    return VirtualAlloc(at, n, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
}

inline size_t page_size()
{
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    return info.dwPageSize;
}

/* VirtualFree releases a whole reservation: n is not used */
inline bool memory_unmap(const void *p, size_t n)
{
    (void)n;
    return VirtualFree(const_cast<void *>(p), 0, MEM_RELEASE) != 0;
}

inline bool memory_reset(void *p, size_t n)
{
    return VirtualFree(p, n, MEM_DECOMMIT) != 0 &&
           VirtualAlloc(p, n, MEM_COMMIT, PAGE_READWRITE) != nullptr;
}

inline void memory_advise_huge(void *p, size_t n)
{
    (void)p;
    (void)n;
}

/* vec[k] & 1: page k of the n bytes at p is committed (the closest Windows has to resident) */
inline void memory_residency(void *p, size_t n, unsigned char *vec)
{
    const size_t page = page_size();

    for (size_t k = 0; k < n / page; k++) {
        MEMORY_BASIC_INFORMATION info;

        vec[k] = 0;
        if (VirtualQuery(static_cast<char *>(p) + k * page, &info,
                         sizeof info) &&
            info.State == MEM_COMMIT)
            vec[k] = 1;
    }
}

} // namespace port
#endif
