/*
 * xor-not.c: x ^ -1 is ~x, after the usual integer conversions.
 *
 * em_xor_not(c, ty, op, rhs) is true when the operator is ^ and the constant, wrapped to the type
 * (codegen_integer_truncate), is all ones; 4- and 8-byte integers.  Used by the shared walker and arm64's arithmetic,
 * which then emit the complement.
 */
module;

#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

bool em_xor_not(cc::Unit *c, cc::AstQualifiedType ty, int op, I128 rhs)
{
    if (op != lex::LexTokenCaret || !codegen_type_is_integer(c, ty) ||
        codegen_type_is_bitint(c, ty))
        return false;
    uint64_t size = codegen_type_size(c, ty);
    return (size == 4 || size == 8) && codegen_integer_truncate(c, rhs, ty) ==
                                           codegen_integer_truncate(c, -1, ty);
}
} // namespace codegen

} // extern "C++"
