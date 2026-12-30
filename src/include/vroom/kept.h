/*
 * kept.h: a growing list of values that own something.
 *
 * Purpose: prepared commands, results and staged links own memory and can only
 * be moved, so common/vector.h, which moves bytes, cannot hold them.  Here each
 * is destroyed with the list, and stays at one address: a job may point into it.
 * Boundary: add, look at, drop all.  No value leaves alone; who needs that keeps
 * the value itself.
 * Threads: one at a time adds; another may use a value it was given.
 */
#ifndef VCC_VROOM_KEPT_H
#define VCC_VROOM_KEPT_H

#include <stdint.h>
#include <utility>

#include "common/allocator.h"
#include "common/owned-array.h"
#include "common/vector.h"

namespace vroom
{

/* one value on the heap, and its end */
template <class T, class... From> T *value_make(From &&...from)
{
    return new (common::OwnedPlacement{},
                common::HeapAllocator::allocate(sizeof(T)))
        T(std::forward<From>(from)...);
}
template <class T> void value_release(T *value)
{
    value->~T();
    common::HeapAllocator::release(value);
}

template <class T> class Kept
{
  public:
    Kept() = default;
    ~Kept()
    {
        for (T *value : values)
            value_release(value);
    }
    Kept(const Kept &) = delete;
    Kept &operator=(const Kept &) = delete;

    T &add(T &&value)
    {
        values.push_back(value_make<T>(std::move(value)));
        return *values[values.size() - 1];
    }
    /* one made where it stays, for what cannot be moved */
    T &add()
    {
        values.push_back(value_make<T>());
        return *values[values.size() - 1];
    }
    T &operator[](uint32_t i)
    {
        return *values[i];
    }
    const T &operator[](uint32_t i) const
    {
        return *values[i];
    }
    uint32_t size() const
    {
        return values.size();
    }

  private:
    common::Owned<common::vector<T *>> values;
};

} // namespace vroom
#endif
