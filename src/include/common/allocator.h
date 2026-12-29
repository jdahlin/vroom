/*
 * Where the containers' memory comes from (vector.h, hash-table.h):
 * HeapAllocator, malloc's, or a module's own over its region.
 *
 *   void *allocate(size_t bytes);          bytes that are not set
 *   void *allocate_zeroed(size_t bytes);   zeros
 *   void release(void *p);                 null is nothing
 *   void release(void *p, size_t bytes);   instead of it, for memory of which
 *                                          the size must be known: a region
 *                                          keeps it, and poisons it in an ASan
 *                                          build (a handle or a pointer kept
 *                                          from before a growth is reported)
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

#include <array>
#include <stddef.h>
#include <stdlib.h>

#include "common/asan.h"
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

/* the `count` elements at p, which came from `memory`, given back to it (T may
   be incomplete where the allocator takes no size) */
template <typename Allocator, typename T>
inline void memory_release(Allocator &memory, T *p, size_t count)
{
    if constexpr (requires { memory.release(p, count); })
        memory.release(p, count * sizeof(T));
    else
        memory.release(p);
}

/* a region's release: nothing is given back, but its use is an error */
inline void region_memory_release(void *p, size_t bytes)
{
    if constexpr (VCC_ASAN)
        if (p)
            asan_poison(p, bytes);
}

/* a container's first `Bytes` in the container itself, the rest from Next: for a
   short array that is made often.  A copy of a container with an entry has the
   first one's memory, as any copied handle */
template <size_t Bytes, typename Next = HeapAllocator> class InlineAllocator
{
  public:
    static constexpr size_t inline_bytes = Bytes;

    // NOLINTBEGIN(cppcoreguidelines-pro-type-member-init): own stays unset, a
    // container is made often and its first entries are written when they come
    InlineAllocator() : next()
    {
    }
    explicit InlineAllocator(Next from) : next(from)
    {
    }
    InlineAllocator(const InlineAllocator &other) : next(other.next)
    {
    }
    // NOLINTEND(cppcoreguidelines-pro-type-member-init)
    InlineAllocator &operator=(const InlineAllocator &other)
    {
        next = other.next;
        return *this;
    }
    ~InlineAllocator() = default;

    void *allocate(size_t bytes)
    {
        if (bytes <= Bytes)
            return own.data();
        return next.allocate(bytes);
    }
    void release(void *p, size_t bytes)
    {
        if (p != own.data())
            memory_release(next, static_cast<unsigned char *>(p), bytes);
    }

  private:
    Next next;
    alignas(16) std::array<unsigned char, Bytes> own;
};

/* whether the container's first entries are in the container itself: a move of
   the handle would point into the one it came from */
template <typename Container>
inline constexpr bool container_is_inline =
    requires { Container::allocator_type::inline_bytes; };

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
    Owned(Owned &&other) noexcept
        requires(!container_is_inline<Container>)
        : Container(other)
    {
        static_cast<Container &>(other) = Container();
    }
    Owned &operator=(Owned &&other) noexcept
        requires(!container_is_inline<Container>)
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
