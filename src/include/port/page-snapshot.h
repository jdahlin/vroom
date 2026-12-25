/* Bytes published once and mapped copy on write by many: a reader costs one
   mapping, and only the pages it writes are copied. */
#pragma once

#include <cstddef>

namespace port
{

/* the n bytes at p as a file of its own (no name, closed with close()); -1
   where the host has none, and the caller copies instead */
int page_snapshot_make(const void *p, size_t n);
/* room bytes of fresh address space that start as the snapshot's n bytes,
   private to this mapping; nullptr if it cannot be mapped */
void *page_snapshot_map(int snapshot, size_t n, size_t room);
void page_snapshot_unmap(void *p, size_t room);
void page_snapshot_close(int snapshot);

/* those as a container's memory names them (common/owned-array.h) */
struct PageSnapshots {
    static int snapshot_make(const void *p, size_t n)
    {
        return page_snapshot_make(p, n);
    }
    static void *snapshot_map(int snapshot, size_t n, size_t room)
    {
        return page_snapshot_map(snapshot, n, room);
    }
    static void snapshot_unmap(void *p, size_t room)
    {
        page_snapshot_unmap(p, room);
    }
    static void snapshot_close(int snapshot)
    {
        page_snapshot_close(snapshot);
    }
};

} // namespace port
