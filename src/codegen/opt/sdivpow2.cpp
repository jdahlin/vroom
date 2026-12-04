/* Signed division needs a bias before its arithmetic shift: C rounds toward
   zero. For |d| = 2^k, bias = ((unsigned)(n >> (w-1))) >> (w-k).
   Quotient = (n+bias) >> k, negated for d<0; remainder =
   ((n+bias) & (|d|-1)) - bias. Callers retain operand evaluation. */
#include <bit>
#include "common/literal.h"
#include "../codegen-internal.h"

VPRIV bool em_sdivpow2(cc::Context *c, cc::ast_qualified_type ty, int op,
                       i128 rhs, em_sdivpow2_recipe *r)
{
    i128 d;
    uint64_t mag;

    if ((op != lex::LEX_TOKEN_SLASH && op != lex::LEX_TOKEN_PERCENT) ||
        !codegen_type_is_integer(c, ty) || !codegen_type_is_signed(c, ty) ||
        codegen_type_is_bitint(c, ty) || !codegen_type_size(c, ty) ||
        codegen_type_size(c, ty) > 8)
        return false;
    d = codegen_integer_truncate(c, rhs, ty);
    /* i128 contains every supported dividend/divisor, including INT64_MIN. */
    uint64_t selected;
    if (d < 0) {
        selected = static_cast<uint64_t>(-d);
    } else {
        selected = static_cast<uint64_t>(d);
    }
    mag = static_cast<uint64_t>(selected);
    if (!mag || (mag & (mag - 1)))
        return false;
    *r = VCC_LITERAL(em_sdivpow2_recipe,
                     .bits = (uint8_t)(codegen_type_size(c, ty) <= 4 ? 32 : 64),
                     .shift = (uint8_t)(std::countr_zero(mag)),
                     .negative = d < 0,
                     .remainder = op == lex::LEX_TOKEN_PERCENT);
    return true;
}
