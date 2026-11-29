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

#include <stddef.h>

#include "common/region.h"
#include "frontend/cplusplus/owned.h"
#include "port/job-regions.h"

namespace cplusplus
{

/* address space per array, not memory: pages are taken as they are written
   (OpenTTD's network_command.cpp outgrows 1 GiB in one table) */
inline constexpr size_t STABLE_ARRAY_BYTES = size_t{1} << 32;
/* the least a host short of address space is given; a table that outgrows
   its reservation fails the job ("too many records") */
inline constexpr size_t STABLE_ARRAY_LEAST_BYTES = size_t{256} << 20;

inline vjob_region_pool stable_array_regions = VJOB_REGION_POOL_INIT(1);

/* Index: the type operator[] takes */
template <typename T, typename Index = size_t> class stable_array
{
    /* the elements are never destroyed */
    static_assert(relocatable_record<T> && __is_trivially_destructible(T),
                  "stable_array<T>: T is not trivially copyable");

  public:
    stable_array() : set(vjob_region_pool_take(&stable_array_regions))
    {
        size_t bytes = STABLE_ARRAY_BYTES;
        if (set->cap < bytes || set->busy)
            bytes = vjob_region_fit(bytes, STABLE_ARRAY_LEAST_BYTES);
        void *base = vjob_region_acquire(set, bytes, "stable array");
        vregion_init(&region, base, bytes);
        elements = static_cast<T *>(base);
    }
    ~stable_array()
    {
        vregion_unpoison(&region);
        /* the elements are written before they are read, so a region goes
           back as it is unless it holds more than the pool should keep */
        size_t dirty = region.used;
        if (dirty <= VJOB_REGION_KEEP)
            dirty = VJOB_REGION_SCRATCH;
        vjob_region_release(set, dirty);
        vjob_region_pool_give(&stable_array_regions, set);
    }
    stable_array(const stable_array &) = delete;
    stable_array &operator=(const stable_array &) = delete;

    T &append(const T &value)
    {
        void *at = vregion_push(&region, sizeof(T), alignof(T),
                                "too many records in one translation unit");
        count++;
        return *new (owned_placement{}, at) T(value);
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
    const T *data() const
    {
        return elements;
    }
    size_t size() const
    {
        return count;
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
    vjob_region *set;
    vregion region{};
    T *elements = nullptr;
    size_t count = 0;
};

/* a stable_array whose records go by a Ref (record_ref).  A bare number is
   no subscript: a 1-based record number less one would pass for a
   position, so a position is asked for by name (at_index).  The templates
   and instantiations are made while analysis holds references to others,
   so they never move either. */
template <typename T, typename Ref> class record_table : public stable_array<T>
{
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
        return stable_array<T>::operator[](i);
    }
    const T &at_index(size_t i) const
    {
        return stable_array<T>::operator[](i);
    }
};

} // namespace cplusplus

#endif
