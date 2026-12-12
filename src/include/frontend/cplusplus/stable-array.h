/*
 * stable-array.h: an append-only array whose elements never move.
 *
 * Analysis makes types and entities while it holds references to others, so
 * a table that grew with realloc left those references dangling.  A
 * stable_array reserves its address space once (STABLE_ARRAY_BYTES) and
 * appends into it: a reference or pointer to an element, and a pointer into
 * a run of them, is good for as long as the array is.  Indexing costs what
 * a plain array's does.  The tokens (the parser looks ahead) and the
 * semantic tree's lists (constant evaluation adds nodes) are read the same
 * way.
 *
 * The reservations are kept from one translation unit to the next
 * (port/job-regions.h); under ASan the bytes past the last element are
 * poisoned (common/region.h).
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_STABLE_ARRAY_H
#define VCC_FRONTEND_CPLUSPLUS_STABLE_ARRAY_H

#include <type_traits>
#include <stddef.h>

#include "frontend/cplusplus/c-headers.h"
#include "frontend/cplusplus/owned.h"
#include "port/image-zone.h"

namespace cplusplus
{

/* address space per array, not memory: pages are mapped as they are
   touched (port/reserve.h), so only what a TU writes counts toward
   ulimit -v (OpenTTD's network_command.cpp outgrows 1 GiB in one table) */
inline constexpr size_t STABLE_ARRAY_BYTES = port::IMAGE_SLOT_BYTES;

inline port::JobRegionPool stable_array_regions = VJOB_REGION_POOL_INIT(1);

/* Index: the type operator[] takes */
template <typename T, typename Index = size_t> class StableArray
{
    /* the elements are never destroyed */
    static_assert(relocatable_record<T> && std::is_trivially_destructible_v<T>,
                  "stable_array<T>: T is not trivially copyable");

  public:
    StableArray()
    {
        void *base = nullptr;
        if (port::image_zone_on) [[unlikely]] {
            /* the image zone's slots: the same address in the process that
               loads the image (STABLE_ARRAY_BYTES = port::IMAGE_SLOT_BYTES) */
            base = port::image_slot_next();
            if (!base)
                common::job_fail("image zone: out of stable-array slots");
            in_zone = true;
        } else {
            set = port::job_region_pool_take(&stable_array_regions);
            base = port::job_region_acquire(set, STABLE_ARRAY_BYTES,
                                            "stable array");
        }
        common::region_init(&region, base, STABLE_ARRAY_BYTES);
        elements = static_cast<T *>(base);
    }
    ~StableArray()
    {
        if (in_zone)
            return;
        vregion_unpoison(&region);
        /* the elements are written before they are read, so a region goes
           back as it is unless it holds more than the pool should keep */
        size_t dirty = region.used;
        if (dirty <= job_region_keep)
            dirty = job_region_scratch;
        port::job_region_release(set, dirty);
        port::job_region_pool_give(&stable_array_regions, set);
    }
    StableArray(const StableArray &) = delete;
    StableArray &operator=(const StableArray &) = delete;

    T &append(const T &value)
    {
        void *at =
            common::region_push(&region, sizeof(T), alignof(T),
                                "too many records in one translation unit");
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
    T &back()
    {
        check_element(count);
        return elements[count - 1];
    }

    T &operator[](Index i)
    {
        check_element(table_slot(i) < count);
        return elements[table_slot(i)];
    }
    const T &operator[](Index i) const
    {
        check_element(table_slot(i) < count);
        return elements[table_slot(i)];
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

  private:
    port::JobRegion *set = nullptr;
    bool in_zone = false;
    common::Region region{};
    T *elements = nullptr;
    size_t count = 0;
};

/* a stable_array whose records go by a Ref (record_ref).  A bare number is
   no subscript: a 1-based record number less one would pass for a
   position, so a position is asked for by name (at_index).  The templates
   and instantiations are made while analysis holds references to others,
   so they never move either. */
template <typename T, typename Ref> struct RecordTable : public StableArray<T> {
  public:
    T &operator[](size_t) = delete;
    const T &operator[](size_t) const = delete;
    T &operator[](Ref r)
    {
        return at_index(r.index());
    }
    const T &operator[](Ref r) const
    {
        return at_index(r.index());
    }
    T &at_index(size_t i)
    {
        return StableArray<T>::operator[](i);
    }
    const T &at_index(size_t i) const
    {
        return StableArray<T>::operator[](i);
    }
};

} // namespace cplusplus

#endif
