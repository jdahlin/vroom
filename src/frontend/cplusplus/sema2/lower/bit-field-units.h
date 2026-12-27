/*
 * bit-field-units.h: [impl.clang]: the bytes each bit-field of a class is
 * accessed in.  Consecutive bit-fields are one memory location
 * ([intro.memory]/3), of which an access may read and write more than the
 * field's own bytes: clang divides them into access units, and what a program
 * sees of a volatile access is its unit.
 */
#pragma once

#include "../context/context.h"

namespace cplusplus::sema2
{

/* bytes of a class; none of them: the field's own are what is accessed */
struct ByteRange {
    uint64_t start = 0, bytes = 0;
};

struct BitFieldUnit {
    ByteRange access;
    /* of a volatile one ([aapcs64]: its declared type's aligned container) */
    ByteRange volatile_access;
};

/* what the units depend on beside the class */
struct BitFieldUnitRules {
    /* an access that is not aligned costs no more (not -mstrict-align) */
    bool unaligned_is_cheap = true;
    /* [aapcs64] 8.1.9.5, volatile bit-fields */
    bool volatile_containers = false;
};

/* the units of the bit-fields of `c`, laid out, at their indexes in `units` */
void divide_bit_fields(Context &context, Class c, BitFieldUnitRules rules,
                       Table<DeclarationIndex, BitFieldUnit> &units);

} // namespace cplusplus::sema2
