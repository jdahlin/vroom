/* Signed division needs a bias before its arithmetic shift: C rounds toward
   zero. For |d| = 2^k, bias = ((unsigned)(n >> (w-1))) >> (w-k).
   Quotient = (n+bias) >> k, negated for d<0; remainder =
   ((n+bias) & (|d|-1)) - bias. Callers retain operand evaluation. */
module;

#include <bit>
#include <stdint.h>
#include "common/literal.h"

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

bool em_sdivpow2(cc::Unit *c, cc::AstQualifiedType ty, int op, I128 rhs,
                 EmSdivpow2Recipe *r)
{
    I128 d = 0;
    uint64_t mag = 0;

    if ((op != lex::LexTokenSlash && op != lex::LexTokenPercent) ||
        !codegen_type_is_integer(c, ty) || !codegen_type_is_signed(c, ty) ||
        codegen_type_is_bitint(c, ty) || !codegen_type_size(c, ty) ||
        codegen_type_size(c, ty) > 8)
        return false;
    d = codegen_integer_truncate(c, rhs, ty);
    /* Int128 contains every supported dividend/divisor, including INT64_MIN. */
    uint64_t selected = 0;
    if (d < 0) {
        selected = static_cast<uint64_t>(-d);
    } else {
        selected = static_cast<uint64_t>(d);
    }
    mag = selected;
    if (!std::has_single_bit(mag))
        return false;
    *r =
        VCC_LITERAL(EmSdivpow2Recipe,
                    .bits = (uint8_t)(codegen_type_size(c, ty) <= 4 ? 32 : 64),
                    .shift = (uint8_t)(std::countr_zero(mag)),
                    .negative = d < 0, .remainder = op == lex::LexTokenPercent);
    return true;
}
} // namespace codegen

} // extern "C++"
