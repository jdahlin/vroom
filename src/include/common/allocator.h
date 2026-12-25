/*
 * Where the containers' memory comes from (vector.h, hash-table.h):
 * HeapAllocator, malloc's, or a module's own over its region.
 *
 *   void *allocate(size_t bytes);          bytes that are not set
 *   void *allocate_zeroed(size_t bytes);   zeros
 *   void release(void *p);                 null is nothing; a region's does nothing
 *   void *reallocate(void *p, size_t bytes);
 *                                          optional: p, larger or smaller and maybe
 *                                          moved, where a container would else
 *                                          allocate, copy and release
 *
 * None returns null: an allocation that fails ends the job (fail.h).  A
 * container needs only those it calls, a vector no zeros and a table nothing
 * else.
 */
#ifndef VCC_COMMON_ALLOCATOR_H
#define VCC_COMMON_ALLOCATOR_H

#include <stddef.h>
#include <stdlib.h>

#include "common/fail.h"

namespace common
{

class HeapAllocator
{
  public:
    static void *allocate(size_t bytes)
    {
        return checked(malloc(bytes));
    }
    static void *allocate_zeroed(size_t bytes)
    {
        return checked(calloc(1, bytes));
    }
    static void *reallocate(void *p, size_t bytes)
    {
        return checked(realloc(p, bytes));
    }
    static void release(void *p)
    {
        free(p);
    }

  private:
    static void *checked(void *p)
    {
        if (!p)
            common::out_of_memory();
        return p;
    }
};

/* a container that gives its memory back at the end of its scope */
template <typename Container> struct Owned : public Container {
    using Container::Container;
    Owned() = default;
    ~Owned()
    {
        this->release();
    }
    Owned(const Owned &) = delete;
    Owned &operator=(const Owned &) = delete;
    Owned(Owned &&other) noexcept : Container(other)
    {
        static_cast<Container &>(other) = Container();
    }
    Owned &operator=(Owned &&other) noexcept
    {
        if (this != &other) {
            this->release();
            static_cast<Container &>(*this) = other;
            static_cast<Container &>(other) = Container();
        }
        return *this;
    }
};

} // namespace common
#endif
