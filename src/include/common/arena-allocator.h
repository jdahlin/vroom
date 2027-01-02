/*
 * arena-allocator.h: the memory of a standard library's container from an arena
 * (block-arena.h), which gives it back all at once.
 *
 *   common::BlockArena<> arena;
 *   std::vector<Row, common::ArenaAllocator<Row>> rows(arena);
 *
 * The arena outlives the container.  deallocate() does nothing, so a container
 * that grows leaves its old storage behind; reallocate(), which vroom's own
 * library asks for (headers/cxx/vector) and others do not know, makes the last
 * array of the arena longer where it is.
 */
#ifndef VCC_COMMON_ARENA_ALLOCATOR_H
#define VCC_COMMON_ARENA_ALLOCATOR_H

#include <stddef.h>

#include <type_traits>

#include "common/block-arena.h"

namespace common
{

template <typename T, typename Arena = BlockArena<>> class ArenaAllocator
{
  public:
    using value_type = T;
    /* (a container that is moved or swapped takes its arena with it) */
    using propagate_on_container_move_assignment = std::true_type;
    using propagate_on_container_swap = std::true_type;
    using is_always_equal = std::false_type;

    /* (implicit, as std::pmr::polymorphic_allocator: rows(arena)) */
    ArenaAllocator(Arena &from) : arena(&from)
    {
    }
    template <typename Other>
    ArenaAllocator(const ArenaAllocator<Other, Arena> &other)
        : arena(other.arena)
    {
    }

    T *allocate(size_t n)
    {
        static_assert(alignof(T) <= 16);
        return static_cast<T *>(arena->allocate(n * sizeof(T)));
    }
    void deallocate(T *p, size_t n)
    {
        region_memory_release(static_cast<void *>(p), n * sizeof(T));
    }
    T *reallocate(T *p, size_t old, size_t n)
        requires std::is_trivially_copyable_v<T>
    {
        return static_cast<T *>(arena->reallocate(
            static_cast<void *>(p), old * sizeof(T), n * sizeof(T)));
    }

    template <typename Other>
    bool operator==(const ArenaAllocator<Other, Arena> &other) const
    {
        return arena == other.arena;
    }

  private:
    template <typename, typename> friend class ArenaAllocator;
    Arena *arena;
};

} // namespace common
#endif
