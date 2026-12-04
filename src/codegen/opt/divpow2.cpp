/*
 * divpow2.c: unsigned division and remainder by a power of two become a shift and a mask.
 *
 * em_divpow2(c, ty, &op, &rhs) rewrites the operator and the constant in place (x / 8 to x >> 3,
 * x % 8 to x & 7) and returns true; it does not touch operands, so the caller keeps its evaluation
 * order.  Unsigned types of up to 8 bytes only (signed division needs a bias: sdivpow2.c).  Called by
 * the shared walker, arm64's arithmetic and wasm's emitter.
 */
#include <bit>
#include "../codegen-internal.h"

VPRIV bool em_divpow2(cc::Context *c, cc::ast_qualified_type ty, int *op,
                      i128 *rhs)
{
    uint64_t d;

    if ((*op != lex::LEX_TOKEN_SLASH && *op != lex::LEX_TOKEN_PERCENT) ||
        !codegen_type_is_integer(c, ty) || codegen_type_is_signed(c, ty) ||
        codegen_type_is_bitint(c, ty) || !codegen_type_size(c, ty) ||
        codegen_type_size(c, ty) > 8)
        return false;
    d = static_cast<uint64_t>(codegen_integer_truncate(c, *rhs, ty));
    if (!d || (d & (d - 1)))
        return false;
    if (*op == lex::LEX_TOKEN_SLASH) {
        *op = lex::LEX_TOKEN_GREATER_GREATER;
        *rhs = std::countr_zero(static_cast<uint64_t>(d));
    } else {
        *op = lex::LEX_TOKEN_AMPERSAND;
        *rhs = d - 1;
    }
    return true;
}
