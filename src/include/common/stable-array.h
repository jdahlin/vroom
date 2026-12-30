/*
 * stable-array.h: an append-only array whose elements never move.
 *
 * It has its address space from the start (Memory::bytes of it) and appends
 * into it: a reference or pointer to an element, and a pointer into a run of
 * them, is good for as long as the array is.  A subscript is checked in every
 * build; under ASan the bytes past the last element are poisoned (region.h).
 *
 * Memory is one array's address space, port/stable-memory.h's:
 *   static constexpr size_t bytes;         how much
 *   void *base();                          where it starts
 *   void *map(int snapshot, size_t n);     another in its place that starts as the
 *                                          snapshot's n bytes, or null
 *   bool is_mapped();                      it was replaced by map()
 *   void protect(size_t n);                the first n bytes, in full pages, are
 *                                          read only from now on
 *   void release(size_t used);             given back; [0, used) was written
 * with the snapshots of owned-array.h.
 */
#ifndef VCC_COMMON_STABLE_ARRAY_H
#define VCC_COMMON_STABLE_ARRAY_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <type_traits>

#include "common/owned-array.h"
#include "common/region.h"

namespace common
{

/* Index: the type operator[] takes; Memory: where the address space is from */
template <typename T, typename Index, typename Memory> class StableArray
{
    /* the elements are never destroyed */
    static_assert(relocatable_record<T> && std::is_trivially_destructible_v<T>,
                  "StableArray<T>: T is not trivially copyable");

  public:
    StableArray()
    {
        common::region_init(&region, memory.base(), Memory::bytes,
                            "too many records in one translation unit");
        elements = static_cast<T *>(memory.base());
    }
    ~StableArray()
    {
        vregion_unpoison(&region);
        memory.release(region.used);
        if (snapshot >= 0)
            Memory::snapshot_close(snapshot);
    }
    StableArray(const StableArray &) = delete;
    StableArray &operator=(const StableArray &) = delete;

    /* base's elements as this array's start: see clone_from */
    void share_base(const StableArray &base)
    {
        clone_from(base);
    }
    T &append(const T &value)
    {
        /* OPTIMIZATION: `used` is a multiple of sizeof(T), so aligned, and
           far from overflowing */
        static_assert(Memory::bytes <= SIZE_MAX / 2);
        if (region.used + sizeof(T) > region.cap) [[unlikely]]
            common::job_fail(region.full);
        void *at = common::region_take(&region, region.used, sizeof(T));
        count++;
        return *new (OwnedPlacement{}, at) T(value);
    }
    /* shorter: the first n elements kept */
    void truncate(size_t n)
    {
        count = n;
        vregion_truncate(&region, n * sizeof(T));
    }
    void clear()
    {
        truncate(0);
    }
    /* count elements from first, checked: a record's run of this table */
    CheckedSpan<const T> run(size_t first, size_t n) const
    {
        check_element(first + n <= size());
        return {data() + first, n};
    }
    CheckedSpan<T> run(size_t first, size_t n)
    {
        check_element(first + n <= size());
        return {data() + first, n};
    }
    /* other's elements.  A large array is not copied: its pages are
       published once and mapped copy on write, with room to append, so other
       must not change while this array lives */
    void clone_from(const StableArray &other)
    {
        if (this == &other)
            return;
        clear();
        if (!other.count)
            return;
        size_t bytes = other.count * sizeof(T);
        if (bytes >= snapshot_from && map_from(other)) {
            count = other.count;
            return;
        }
        void *at = common::region_push(&region, bytes, alignof(T));
        memcpy(at, other.elements, bytes);
        count = other.count;
    }
    T &back()
    {
        check_element(count);
        return (*this)[Index{static_cast<uint32_t>(count - 1)}];
    }

    T &operator[](Index i)
    {
        size_t s = table_slot(i);
        check_element(s < count);
        return elements[s];
    }
    const T &operator[](Index i) const
    {
        size_t s = table_slot(i);
        check_element(s < count);
        return elements[s];
    }
    T *data()
    {
        return elements;
    }
    const T *data() const
    {
        return elements;
    }
    /* (the region holds at most 4 GiB, so fewer than 2^32 records) */
    uint32_t size() const
    {
        return static_cast<uint32_t>(count);
    }
    T *begin()
    {
        return elements;
    }
    T *end()
    {
        return elements + count;
    }
    const T *begin() const
    {
        return elements;
    }
    const T *end() const
    {
        return elements + count;
    }

    /* protect the full pages within [0 .. count * sizeof(T)) read-only to
       verify in hardware that frozen prefix storage is never mutated (HU1) */
    void protect_read_only()
    {
        memory.protect(count * sizeof(T));
    }

  private:
    static constexpr size_t snapshot_from = 64 * 1024;
    /* a mapping of other's snapshot in place of the region's own memory;
       false where the host has no snapshots (the caller copies) */
    bool map_from(const StableArray &other)
    {
        if (memory.is_mapped() || VCC_ASAN)
            return false;
        size_t bytes = other.count * sizeof(T);
        int published =
            snapshot_published<Memory>(other.snapshot, other.elements, bytes);
        if (published < 0)
            return false;
        void *mapping = memory.map(published, bytes);
        if (!mapping)
            return false;
        region.base = static_cast<uint8_t *>(mapping);
        region.used = bytes;
        elements = static_cast<T *>(mapping);
        return true;
    }
    /* this array's published bytes, made by the first clone of it */
    mutable int snapshot = -1;
    Memory memory;
    common::Region region{};
    T *elements = nullptr;
    size_t count = 0;
};

} // namespace common
#endif
