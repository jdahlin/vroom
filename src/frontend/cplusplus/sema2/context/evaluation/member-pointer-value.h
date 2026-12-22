/*
 * member-pointer-value.h: the constant value of a pointer to member, as the
 * evaluator holds it in a scalar's 64 bits: 0 is the null member pointer
 * value, else its member's declaration.  (Its type says which class's
 * member it is as; lowering writes the ABI's representation of the two.)
 */
#pragma once

#include "../../model/declaration.h"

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
};

} // namespace cplusplus::sema2
