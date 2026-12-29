/*
 * divpow2.c: unsigned division and remainder by a power of two become a shift and a mask.
 *
 * em_divpow2(c, ty, &op, &rhs) rewrites the operator and the constant in place (x / 8 to x >> 3,
 * x % 8 to x & 7) and returns true; it does not touch operands, so the caller keeps its evaluation
 * order.  Unsigned types of up to 8 bytes only (signed division needs a bias: sdivpow2.c).  Called by
 * the shared walker, and arm64's arithmetic.
 */
module;

#include <bit>
#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

bool em_divpow2(cc::Unit *c, cc::AstQualifiedType ty, int *op, I128 *rhs)
{
    uint64_t d = 0;

    if ((*op != lex::LexTokenSlash && *op != lex::LexTokenPercent) ||
        !codegen_type_is_integer(c, ty) || codegen_type_is_signed(c, ty) ||
        codegen_type_is_bitint(c, ty) || !codegen_type_size(c, ty) ||
        codegen_type_size(c, ty) > 8)
        return false;
    d = static_cast<uint64_t>(codegen_integer_truncate(c, *rhs, ty));
    if (!std::has_single_bit(d))
        return false;
    if (*op == lex::LexTokenSlash) {
        *op = lex::LexTokenGreaterGreater;
        *rhs = std::countr_zero(d);
    } else {
        *op = lex::LexTokenAmpersand;
        *rhs = d - 1;
    }
    return true;
}
} // namespace codegen

} // extern "C++"
