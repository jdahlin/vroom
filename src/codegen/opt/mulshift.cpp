/*
 * mulshift.c: a multiplication by a power of two is a left shift.
 *
 * em_mulshift(c, ty, &op, &rhs) rewrites the operator and the constant in place for 4- and 8-byte
 * integers, signed included: the low bits of the product are the same whenever the multiplication is
 * defined, and no shift node is built, so the caller's evaluation order and diagnostics are
 * unchanged.  Used by the shared walker.
 */
module;

#include <bit>
#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

bool em_mulshift(cc::Unit *c, cc::AstQualifiedType ty, int *op, I128 *rhs)
{
    if (*op != lex::LexTokenStar || !codegen_type_is_integer(c, ty) ||
        codegen_type_is_bitint(c, ty))
        return false;
    uint64_t size = codegen_type_size(c, ty);
    if (size != 4 && size != 8)
        return false;
    uint64_t factor = 0;
    if (size == 4) {
        factor = static_cast<uint32_t>(*rhs);
    } else {
        factor = static_cast<uint64_t>(*rhs);
    }
    if (factor < 2 || !std::has_single_bit(factor))
        return false;
    *op = lex::LexTokenLessLess;
    *rhs = std::countr_zero(factor);
    return true;
}
} // namespace codegen

} // extern "C++"
