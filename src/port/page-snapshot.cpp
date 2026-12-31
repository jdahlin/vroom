/* page-snapshot.h: Linux's memfd.  Elsewhere the caller copies (macOS would
   use mach_vm_remap, Windows a FILE_MAP_COPY view). */
#include "port/page-snapshot.h"

#ifdef __linux__
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace port
{

#ifdef __linux__
int page_snapshot_make(const void *p, size_t n)
{
    int fd = memfd_create("vcc-snapshot", MFD_CLOEXEC);
    if (fd < 0)
        return -1;
    const char *from = static_cast<const char *>(p);
    for (size_t done = 0; done < n;) {
        ssize_t wrote = write(fd, from + done, n - done);
        if (wrote <= 0) {
            close(fd);
            return -1;
        }
        done += static_cast<size_t>(wrote);
    }
    return fd;
}

void *page_snapshot_map(int snapshot, size_t n, size_t room)
{
    void *all = mmap(nullptr, room, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    if (all == MAP_FAILED)
        return nullptr;
    if (mmap(all, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED, snapshot,
             0) == MAP_FAILED) {
        munmap(all, room);
        return nullptr;
    }
    return all;
}

void page_snapshot_unmap(void *p, size_t room)
{
    if (p) /* (as host::memory_unmap) */
        munmap(p, room);
}

void page_snapshot_close(int snapshot)
{
    close(snapshot);
}
#else
int page_snapshot_make(const void *, size_t)
{
    return -1;
}

void *page_snapshot_map(int, size_t, size_t)
{
    return nullptr;
}

void page_snapshot_unmap(void *, size_t)
{
}

void page_snapshot_close(int)
{
}
#endif

} // namespace port
