#ifndef VCC_HOST_MEMORY_H
#define VCC_HOST_MEMORY_H
/*
 * Anonymous memory from the host, POSIX: port/memory.h is the interface, this
 * is one of its two implementations (include/host-windows/host/memory.h is
 * the other).  Pages are mapped lazily and not charged until touched.
 */
#include "common/bytes.h"
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <sys/mman.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/uio.h>
#endif

namespace port
{

/* n bytes of zeroed memory, charged when touched; nullptr when there is none */
inline void *memory_map(size_t n)
{
    void *p = mmap(nullptr, n, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED)
        return nullptr;
    return p;
}

/* without MAP_FIXED_NOREPLACE (Darwin) `at` is only a hint, which never
   replaces a mapping; the check of the result below rejects another address */
#ifndef MAP_FIXED_NOREPLACE
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): the system's name, a macro elsewhere
#define MAP_FIXED_NOREPLACE 0
#endif

/* the same, at exactly `at`, if that range is free; nullptr when it is not */
inline void *memory_map_at(void *at, size_t n)
{
    void *p = mmap(at, n, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANON | MAP_NORESERVE | MAP_FIXED_NOREPLACE,
                   -1, 0);
    if (p == MAP_FAILED)
        return nullptr;
    if (p != at) {
        munmap(p, n);
        return nullptr;
    }
    return p;
}

inline size_t page_size()
{
    return static_cast<size_t>(sysconf(_SC_PAGESIZE));
}

/* give the range back: false when the host refuses.  A mapping that was not made
   (null) has none: the addresses from 0 on are the program's own where it is not
   position-independent, and munmap takes them away */
inline bool memory_unmap(const void *p, size_t n)
{
    if (!p)
        return true;
    return munmap(const_cast<void *>(p), n) == 0;
}

/* the range's pages, zeroed again and uncharged, in place */
inline bool memory_reset(void *p, size_t n)
{
    return mmap(p, n, PROT_READ | PROT_WRITE,
                MAP_PRIVATE | MAP_ANON | MAP_NORESERVE | MAP_FIXED, -1,
                0) != MAP_FAILED;
}

/* the contents of the range's pages given up: uncharged, and zero when read
   after all.  For any writable anonymous memory, the C library's heap
   included, which memory_reset is not for; false where the host has no such
   call, or for a range that is not whole pages (the contents stay) */
inline bool memory_forget(void *p, size_t n)
{
#ifdef __linux__
    /* (whole pages only: the host would round a part of one up to all of
       it, and give up what the caller meant to keep) */
    size_t page = page_size();
    if (std::bit_cast<uintptr_t>(p) % page || n % page)
        return false;
    return madvise(p, n, MADV_DONTNEED) == 0;
#else
    (void)p;
    (void)n;
    return false;
#endif
}

/* the range's pages readable and writable, or neither, so that a read of
   what was given up is a fault (debugging); false where the host refuses */
inline bool memory_accessible(void *p, size_t n, bool accessible)
{
    int access = PROT_NONE;
    if (accessible)
        access = PROT_READ | PROT_WRITE;
    return mprotect(p, n, access) == 0;
}

/* a hint that the range will be dense: huge pages where the host has them
   (neither on Darwin, where this is a no-op) */
inline void memory_advise_huge(void *p, size_t n)
{
    (void)p;
    (void)n;
#ifdef MADV_HUGEPAGE
    (void)madvise(p, n, MADV_HUGEPAGE);
#endif
#ifdef MADV_COLLAPSE
    (void)madvise(p, n, MADV_COLLAPSE);
#endif
}

/* vec[k] & 1: page k of the n bytes at p is resident (vec: n / page_size() bytes) */
inline void memory_residency(void *p, size_t n, unsigned char *vec)
{
#ifdef __APPLE__
    mincore(p, n, common::object_at<char>(vec));
#else
    mincore(p, n, vec);
#endif
}

/* a mapping is touched by the kernel on its own: nothing to commit first */
inline void memory_touch(const void *, size_t)
{
}

/* a mapping the kernel charges when touched: memory_map already is */
inline void *memory_map_lazy(size_t n)
{
    return memory_map(n);
}

/* up to n bytes of this process's memory at `from`, copied to `to`: the count read, 0 if unmapped (no fault) */
inline size_t memory_read_own(const void *from, void *to, size_t n)
{
#ifdef __linux__
    iovec local = {.iov_base = to, .iov_len = n};
    iovec remote = {.iov_base = const_cast<void *>(from), .iov_len = n};
    ssize_t got = process_vm_readv(getpid(), &local, 1, &remote, 1, 0);
    if (got > 0)
        return static_cast<size_t>(got);
#else
    (void)from;
    (void)to;
    (void)n;
#endif
    return 0;
}

} // namespace port
#endif
