/* Unsigned32/64 rounded reciprocal recipes. The construction follows the
 * round-up/add-correction algorithm described in Hacker's Delight ch.10 and
 * libdivide's unsigned32 generator (https://github.com/ridiculousfish/libdivide).
 * No division by a runtime value or machine-register assumptions live here. */
#include <bit>
#include "common/literal.h"
#include "../codegen-internal.h"

VPRIV bool em_udivconst32(uint32_t d, bool remainder, em_udivconst_recipe *r)
{
    if (!d || !(d & (d - 1)))
        return false; /* Zero and powers of two keep their existing paths. */
    *r = VCC_LITERAL(em_udivconst_recipe, .divisor = d, .bits = 32,
                     .remainder = remainder);
    if (d > UINT32_C(0x80000000)) {
        r->compare = true; /* The quotient is at most one. */
        return true;
    }
    unsigned shift =
        31 - static_cast<unsigned>(std::countl_zero(static_cast<unsigned>(d)));
    uint64_t numerator = UINT64_C(1) << (32 + shift);
    uint64_t multiplier = numerator / d;
    uint32_t residue = static_cast<uint32_t>(numerator - multiplier * d);
    /* A rounded-up reciprocal needs no correction when its error is small
	 * enough over the full unsigned32 input domain. Otherwise double the
	 * reciprocal precision, keeping the implicit 33rd bit in the add step. */
    if (d - residue >= (UINT32_C(1) << shift)) {
        multiplier = multiplier * 2 + (static_cast<uint64_t>(residue) * 2 >= d);
        r->add = true;
    }
    r->magic = static_cast<uint32_t>(multiplier + 1);
    r->shift = static_cast<uint8_t>(shift);
    return true;
}

/* This wider construction is isolated: unsigned32 never pays for host u128
 * division. With d<2^63, numerator<=2^126 and the doubled multiplier fits. */
VPRIV bool em_udivconst64(uint64_t d, bool remainder, em_udivconst_recipe *r)
{
    if (!d || !(d & (d - 1)))
        return false;
    *r = VCC_LITERAL(em_udivconst_recipe, .divisor = d, .bits = 64,
                     .remainder = remainder);
    if (d > (UINT64_C(1) << 63)) {
        r->compare = true;
        return true;
    }
    unsigned shift =
        63 - static_cast<unsigned>(std::countl_zero(static_cast<uint64_t>(d)));
    u128 numerator = static_cast<u128>(1) << (64 + shift);
    u128 multiplier = numerator / d;
    uint64_t residue = static_cast<uint64_t>(numerator - multiplier * d);
    if (d - residue >= (UINT64_C(1) << shift)) {
        multiplier = multiplier * 2 + (static_cast<u128>(residue) * 2 >= d);
        r->add = true;
    }
    r->magic = static_cast<uint64_t>(multiplier + 1);
    r->shift = static_cast<uint8_t>(shift);
    return true;
}

VPRIV bool em_udivconst(cc::Context *c, cc::ast_qualified_type ty, int op,
                        i128 rhs, em_udivconst_recipe *r)
{
    if ((op != lex::LEX_TOKEN_SLASH && op != lex::LEX_TOKEN_PERCENT) ||
        !codegen_type_is_integer(c, ty) || codegen_type_is_signed(c, ty) ||
        codegen_type_is_bitint(c, ty))
        return false;
    unsigned size = static_cast<unsigned>(codegen_type_size(c, ty));
    if (size == 4)
        return em_udivconst32(
            static_cast<uint32_t>(codegen_integer_truncate(c, rhs, ty)),
            op == lex::LEX_TOKEN_PERCENT, r);
    if (size == 8)
        return em_udivconst64(
            static_cast<uint64_t>(codegen_integer_truncate(c, rhs, ty)),
            op == lex::LEX_TOKEN_PERCENT, r);
    return false;
}
