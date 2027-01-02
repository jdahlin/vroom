/*
 * block-arena.h: a bump allocator that starts with nothing and takes blocks as
 * it fills, for memory given back all at once: a linker's, a unit's, a syntax
 * tree's.  (Over address space reserved beforehand: common/region.h.)
 *
 * Zero bytes are an empty arena, so one may be in a structure that is cleared
 * with memset, and it has no destructor: release() gives the memory back, at the
 * end of a scope an Owned<BlockArena<>> does (allocator.h).  One thread at a time
 * allocates from an arena.
 *
 * What is larger than a quarter of a block and does not fit has a block of its
 * own, and the current one stays in use.  In an ASan build the bytes not handed
 * out are poisoned (common/asan.h).
 *
 * Memory: the blocks' allocator, allocator.h's interface and three things more: its
 * release may take the block's size, `zeroed` says that allocate gives zeros, and
 * next_block(taken, BlockBytes), where it has one, is the next block's size.
 */
#ifndef VCC_COMMON_BLOCK_ARENA_H
#define VCC_COMMON_BLOCK_ARENA_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "common/allocator.h"
#include "common/asan.h"
#include "common/fail.h"

namespace common
{

template <size_t BlockBytes = size_t{64} * 1024,
          typename Memory = HeapAllocator>
class BlockArena
{
  public:
    /* n bytes that are not set, aligned to 16 */
    void *allocate(size_t n)
    {
        return take<false>(n);
    }
    void *allocate_zeroed(size_t n)
    {
        return take<true>(n);
    }
    /* the `old` bytes at p (null: none) as the first of n.  Longer where they are when nothing was allocated behind
       them, else copied: the old place is then an error to use.  (Fewer stay where they are, and what is behind them
       is not handed out again: a block that was zero is not where they were) */
    void *reallocate(void *p, size_t old, size_t n)
    {
        if (p && n <= old)
            return p;
        auto *first = static_cast<uint8_t *>(p);
        if (p && first + ((old + 15) & ~size_t{15}) == at &&
            n <= static_cast<size_t>(end - first) &&
            ((n + 15) & ~size_t{15}) <= static_cast<size_t>(end - first)) {
            at = first + ((n + 15) & ~size_t{15});
            asan_unpoison(p, n);
            return p;
        }
        void *moved = allocate(n);
        if (p) {
            memcpy(moved, p, old);
            asan_poison(p, old);
        }
        return moved;
    }
    /* the arena empty, its memory given back */
    void release()
    {
        for (Block *block = blocks, *next = nullptr; block; block = next) {
            next = block->next;
            size_t size = block->size;
            asan_unpoison(block, size);
            Memory memory{};
            memory_release(memory,
                           static_cast<uint8_t *>(static_cast<void *>(block)),
                           size);
        }
        blocks = nullptr;
        at = end = nullptr;
        taken = 0;
    }

  private:
    struct alignas(16) Block {
        Block *next;
        size_t size;
    };
    static constexpr bool fresh_is_zero = requires { requires Memory::zeroed; };

    template <bool Zero> void *take(size_t n)
    {
        size_t rounded = (n + 15) & ~size_t{15};
        if (rounded < n)
            common::out_of_memory();
        if (static_cast<size_t>(end - at) < rounded) [[unlikely]] {
            if (rounded > BlockBytes / 4)
                return first_of(add_block<Zero>(sizeof(Block) + rounded));
            const size_t bytes = next_block();
            Block *block = add_block<false>(bytes);
            at = first_of(block);
            end = at + (bytes - sizeof(Block));
            asan_poison(at, bytes - sizeof(Block));
        }
        uint8_t *p = at;
        at += rounded;
        asan_unpoison(p, n);
        if constexpr (Zero && !fresh_is_zero)
            if (n)
                memset(p, 0, n);
        return p;
    }
    /* (Memory::next_block, optional: a larger one for an arena that has taken
       much already) */
    size_t next_block()
    {
        size_t bytes = BlockBytes;
        if constexpr (requires { Memory::next_block(taken, BlockBytes); })
            bytes = Memory::next_block(taken, BlockBytes);
        taken += bytes;
        return bytes;
    }
    static uint8_t *first_of(Block *block)
    {
        return static_cast<uint8_t *>(static_cast<void *>(block + 1));
    }
    template <bool Zero> [[gnu::noinline]] Block *add_block(size_t size)
    {
        void *memory = nullptr;
        if constexpr (Zero && !fresh_is_zero)
            memory = Memory::allocate_zeroed(size);
        else
            memory = Memory::allocate(size);
        auto *block = static_cast<Block *>(memory);
        block->next = blocks;
        block->size = size;
        blocks = block;
        return block;
    }

    Block *blocks = nullptr;
    uint8_t *at = nullptr, *end = nullptr;
    size_t taken = 0; /* in blocks of the usual size */
};

} // namespace common
#endif
