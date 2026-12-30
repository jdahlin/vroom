/*
 * block-worklist.h: the blocks of a function that a data-flow problem has still to look at, each
 * in it once.  With it a fact reaches a block as soon as a neighbour has it: sweeps over all
 * blocks until nothing changes take one per block of a path that runs against their order, which
 * a constructor's chain of landing pads does.
 */
#pragma once

#include <stdint.h>
#include <stdlib.h>

namespace vir
{

class BlockWorklist
{
  public:
    /* for `count` blocks, none in it yet */
    explicit BlockWorklist(uint32_t count)
        : blocks(static_cast<uint32_t *>(malloc(size_t{count} * 4))),
          queued(static_cast<uint8_t *>(calloc(count, 1))), count(count)
    {
    }
    ~BlockWorklist()
    {
        free(blocks);
        free(queued);
    }
    BlockWorklist(const BlockWorklist &) = delete;
    BlockWorklist &operator=(const BlockWorklist &) = delete;

    [[nodiscard]] bool allocated() const
    {
        return blocks && queued;
    }
    /* every block, taken from the first on: for what follows the edges */
    void add_all_forward()
    {
        for (uint32_t b = count; b-- > 0;)
            add(b);
    }
    /* every block, taken from the last on: for what goes against them */
    void add_all_backward()
    {
        for (uint32_t b = 0; b < count; b++)
            add(b);
    }
    void add(uint32_t b)
    {
        if (queued[b])
            return;
        queued[b] = 1;
        blocks[size++] = b;
    }
    [[nodiscard]] bool empty() const
    {
        return !size;
    }
    uint32_t take()
    {
        const uint32_t b = blocks[--size];

        queued[b] = 0;
        return b;
    }

  private:
    uint32_t *blocks;
    uint8_t *queued;
    uint32_t count;
    uint32_t size = 0;
};

} // namespace vir
