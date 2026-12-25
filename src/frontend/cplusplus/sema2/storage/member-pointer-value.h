/*
 * member-pointer-value.h: the constant value of a pointer to member, as the
 * evaluator holds it in a scalar's 64 bits: 0 is the null member pointer
 * value, else its member's declaration.  (Its type says which class's
 * member it is as; lowering writes the ABI's representation of the two.)
 * Where the type's class has the member's more than once as a base class, the
 * upper half says which: the offset of the one within the other.
 */
#pragma once

#include "../model/declaration.h"

namespace cplusplus::sema2
{

struct MemberPointerValue {
    static uint64_t of(Declaration member)
    {
        return uint64_t{member.index().position()} + 1;
    }
    /* the member `value`, not null, designates */
    static Declaration member(const Storage &storage, uint64_t value)
    {
        return {storage,
                DeclarationIndex::at(static_cast<uint32_t>(value - 1))};
    }
    static uint64_t through(uint64_t value, int64_t offset)
    {
        return static_cast<uint32_t>(value) |
               static_cast<uint64_t>(offset + bias) << 32;
    }
    /* the offset, none where the two classes say it */
    static Optional<int64_t> offset(uint64_t value)
    {
        if (!(value >> 32))
            return none_value;
        return static_cast<int64_t>(value >> 32) - bias;
    }

  private:
    static constexpr int64_t bias = int64_t{1} << 31;
};

} // namespace cplusplus::sema2
