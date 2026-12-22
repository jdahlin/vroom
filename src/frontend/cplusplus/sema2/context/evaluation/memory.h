/*
 * memory.h: the objects of constant evaluation (doc/PLAN-sema2-constexpr.md,
 * "Memory").  An object is a block of bytes laid out as the target lays it
 * out, a mask with a bit for each bit of them that has a value, and the
 * active member of each union in it.  A pointer in it is a ConstantAddress,
 * little-endian as every other value.  So a subobject is an offset, a copy
 * is a memcpy, and a variable's constant value is its static data.
 */
#pragma once

#include "../../model/type.h"
#include "../../storage/constant-address.h"

namespace cplusplus::sema2
{

/* a block of an arena: `size` bytes at `at`, then their mask, then the
   active member of each union (1 the first; 0: none) */
struct ConstantBlock {
    uint32_t at = 0;
    uint32_t size = 0;
    uint32_t unions = 0;
    StoredType type;
};

/* a block in place: valid until the next object is made */
struct ConstantView {
    uint8_t *bytes = {};
    uint8_t *mask = {};
    uint16_t *active = {};
    uint32_t size = 0;
    uint32_t unions = 0;
    StoredType type;
};

class ConstantMemory
{
  public:
    /* an object of the evaluation, on a stack: a variable or a parameter
       of an active call, or a temporary */
    struct Object {
        ConstantBlock block;
        uint32_t serial = 0;
        /* a const object, once initialized ([dcl.type.cv]/4) */
        bool read_only = false;
        /* its destructor runs where its scope or full-expression ends */
        bool destroyed = false;
        /* [class.temporary]/6: a temporary that lives as long as the
           object bound to it */
        bool extended = false;
        /* [class.temporary]/4: one that ends with its full-expression */
        bool temporary = false;
        /* 1 more than its kept block, once it has one */
        uint32_t kept = 0;
    };
    /* where the stack is: what is above goes when an evaluation, a scope
       or a full-expression ends */
    uint32_t top() const
    {
        return objects.size();
    }
    /* a new object of `size` bytes without a value; none past what a
       serial can number */
    Optional<ConstantAddress> push(StoredType type, uint32_t size,
                                   uint32_t unions,
                                   Optional<DeclarationIndex> name);
    void truncate(uint32_t mark);
    void name(uint32_t at, DeclarationIndex variable)
    {
        names[at] = variable;
    }
    void unname(uint32_t at)
    {
        names[at] = none_value;
    }
    /* the variable the object is, when it is one */
    Optional<DeclarationIndex> named_by(uint32_t at) const
    {
        return names[at];
    }
    /* the innermost object of `variable` from `base` on */
    Optional<uint32_t> named(DeclarationIndex variable, uint32_t base) const
    {
        for (uint32_t i = names.size(); i-- > base;)
            if (names[i] == variable)
                return i;
        return none_value;
    }
    Object &operator[](uint32_t at)
    {
        return objects[at];
    }
    ConstantAddress address(uint32_t at) const
    {
        return ConstantAddress::of_object(objects[at].serial);
    }
    /* where the object with this serial is, while it lives */
    Optional<uint32_t> find(uint32_t serial) const
    {
        if (serial >= places.size() || !places[serial])
            return none_value;
        return places[serial] - 1;
    }
    /* its lifetime ends, its place on the stack kept */
    void end(uint32_t at)
    {
        places[objects[at].serial] = 0;
    }
    ConstantView view(uint32_t at)
    {
        return view(stack, objects[at].block);
    }

    /* ([expr.new]: storage a new-expression allocates in an evaluation is
       an object here too, one whose lifetime a delete-expression ends; one
       still alive at the outermost evaluation's end is /5.17's failure) */
    /* the blocks that outlive their evaluation: a constant variable's
       value and the temporaries it extends */
    uint32_t keep(uint32_t object);
    /* [class.temporary]/6: the variable in whose initialization the block
       was kept: a temporary's lifetime, and its symbol, are of it */
    void own(uint32_t block, DeclarationIndex variable)
    {
        while (kept_owners.size() <= block)
            kept_owners.append(none_value);
        if (!kept_owners[block])
            kept_owners[block] = variable;
    }
    Optional<DeclarationIndex> owner(uint32_t block) const
    {
        if (block >= kept_owners.size())
            return none_value;
        return kept_owners[block];
    }
    ConstantView kept(uint32_t block)
    {
        return view(kept_bytes, kept_blocks[block]);
    }

    /* [impl.clang] a pointer that is a number (static data's fold), by
       its index; equal numbers have one */
    uint32_t number_index(uint64_t number)
    {
        for (uint32_t i = 0; i < numbers.size(); i++)
            if (numbers[i] == number)
                return i;
        numbers.append(number);
        return numbers.size() - 1;
    }
    uint64_t number_at(uint32_t i) const
    {
        return numbers[i];
    }
    /* (a number lives for the fold of one leaf: the search above is of a
       leaf's numbers, not of a table's) */
    void forget_numbers()
    {
        numbers.clear();
    }

    /* one evaluation inside another (a variable's initializer) leaves the
       serials alone; the outermost starts them again */
    uint32_t evaluations = 0;
    void restart();

  private:
    static ConstantView view(OwnedArray<uint64_t> &arena,
                             const ConstantBlock &block)
    {
        uint64_t *first = arena.data() + block.at;
        uint64_t *mask = first + words(block.size);
        void *bytes = first;
        void *initialized = mask;
        void *active = mask + words(block.size);
        return {.bytes = static_cast<uint8_t *>(bytes),
                .mask = static_cast<uint8_t *>(initialized),
                .active = static_cast<uint16_t *>(active),
                .size = block.size,
                .unions = block.unions,
                .type = block.type};
    }
    static uint32_t words(uint32_t bytes)
    {
        return (bytes + 7) / 8;
    }
    static uint32_t footprint(uint32_t size, uint32_t unions)
    {
        return 2 * words(size) + words(2 * unions);
    }
    /* (in step: names apart, so that looking for one reads nothing else) */
    OwnedArray<Object> objects;
    OwnedArray<Optional<DeclarationIndex>> names;
    OwnedArray<uint64_t> stack;
    /* by serial: 1 more than the object's place, 0 of one that has ended */
    OwnedArray<uint32_t> places;
    OwnedArray<uint64_t> kept_bytes;
    OwnedArray<ConstantBlock> kept_blocks;
    OwnedArray<Optional<DeclarationIndex>> kept_owners;
    OwnedArray<uint64_t> numbers;
};

} // namespace cplusplus::sema2
