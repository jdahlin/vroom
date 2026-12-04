/*
 * mulshift.c: a multiplication by a power of two is a left shift.
 *
 * em_mulshift(c, ty, &op, &rhs) rewrites the operator and the constant in place for 4- and 8-byte
 * integers, signed included: the low bits of the product are the same whenever the multiplication is
 * defined, and no shift node is built, so the caller's evaluation order and diagnostics are
 * unchanged.  Used by the shared walker and wasm's emitter.
 */
#include <bit>
#include "../codegen-internal.h"

VPRIV bool em_mulshift(cc::Context *c, cc::ast_qualified_type ty, int *op,
                       i128 *rhs)
{
    if (*op != lex::LEX_TOKEN_STAR || !codegen_type_is_integer(c, ty) ||
        codegen_type_is_bitint(c, ty))
        return false;
    uint64_t size = codegen_type_size(c, ty);
    if (size != 4 && size != 8)
        return false;
    uint64_t factor;
    if (size == 4) {
        factor = static_cast<uint32_t>(*rhs);
    } else {
        factor = static_cast<uint64_t>(*rhs);
    }
    if (factor < 2 || (factor & (factor - 1)))
        return false;
    *op = lex::LEX_TOKEN_LESS_LESS;
    *rhs = std::countr_zero(static_cast<uint64_t>(factor));
    return true;
}
