/* Signed32/64 reciprocal recipes, using the positive-magnitude construction
 * from Hacker's Delight ch.10 / libdivide's signed branchfull generator.
 * C truncation toward zero needs the final sign-bit addition. Divisor sign
 * affects only quotient negation; remainder uses the positive quotient.
 * The equality case also needs no add: with H=2^(W-1), l=floor(log2 d),
 * m*d=2^(W-1+l)+2^l gives n*m/2^(W-1+l)=n/d+n/(d*H).
 * For 0<=n<H, writing n=a*d+r leaves 0<=r+n/H<d. For n=-u,
 * 0<u<=H, 0<r+u/H<=d; floor is -a-1 and the sign correction adds one.
 * Thus equality preserves every signed input, including the minimum. */
#include <bit>
#include "common/literal.h"
#include "../codegen-internal.h"
namespace codegen
{

VPRIV bool em_sdivconst32(int32_t divisor, bool remainder, EmSdivconstRecipe *r)
{
    uint32_t selected;
    if (divisor < 0) {
        selected = static_cast<uint32_t>(-static_cast<int64_t>(divisor));
    } else {
        selected = static_cast<uint32_t>(divisor);
    }
    auto d = static_cast<uint32_t>(selected);

    if (!d || std::has_single_bit(d))
        return false;
    *r = VCC_LITERAL(EmSdivconstRecipe, .divisor = d, .bits = 32,
                     .negative = divisor < 0, .remainder = remainder);
    unsigned log = 31 - static_cast<unsigned>(std::countl_zero(d));
    uint64_t numerator = UINT64_C(1) << (31 + log);
    uint64_t magic = numerator / d;
    auto rem = static_cast<uint32_t>(numerator - magic * d);
    r->add = d - rem > (UINT32_C(1) << log);
    if (r->add)
        magic = magic * 2 + (static_cast<uint64_t>(rem) * 2 >= d);
    r->magic = static_cast<int32_t>(static_cast<uint32_t>(magic + 1));
    r->shift = static_cast<uint8_t>(log - !r->add);
    return true;
}

/* Keep host UInt128 division out of the much cheaper signed32 construction. */
VPRIV bool em_sdivconst64(int64_t divisor, bool remainder, EmSdivconstRecipe *r)
{
    uint64_t selected;
    if (divisor < 0) {
        selected = static_cast<uint64_t>(-static_cast<I128>(divisor));
    } else {
        selected = static_cast<uint64_t>(divisor);
    }
    auto d = static_cast<uint64_t>(selected);

    if (!d || std::has_single_bit(d))
        return false;
    *r = VCC_LITERAL(EmSdivconstRecipe, .divisor = d, .bits = 64,
                     .negative = divisor < 0, .remainder = remainder);
    unsigned log = 63 - static_cast<unsigned>(std::countl_zero(d));
    U128 numerator = static_cast<U128>(1) << (63 + log);
    U128 magic = numerator / d;
    auto rem = static_cast<uint64_t>(numerator - magic * d);
    r->add = d - rem > (UINT64_C(1) << log);
    if (r->add)
        magic = magic * 2 + (static_cast<U128>(rem) * 2 >= d);
    r->magic = static_cast<int64_t>(static_cast<uint64_t>(magic + 1));
    r->shift = static_cast<uint8_t>(log - !r->add);
    return true;
}

VPRIV bool em_sdivconst(cc::Context *c, cc::AstQualifiedType ty, int op,
                        I128 rhs, EmSdivconstRecipe *r)
{
    if ((op != lex::LexTokenSlash && op != lex::LexTokenPercent) ||
        !codegen_type_is_integer(c, ty) || !codegen_type_is_signed(c, ty) ||
        codegen_type_is_bitint(c, ty))
        return false;
    auto size = static_cast<unsigned>(codegen_type_size(c, ty));
    if (size == 4)
        return em_sdivconst32(
            static_cast<int32_t>(codegen_integer_truncate(c, rhs, ty)),
            op == lex::LexTokenPercent, r);
    if (size == 8)
        return em_sdivconst64(
            static_cast<int64_t>(codegen_integer_truncate(c, rhs, ty)),
            op == lex::LexTokenPercent, r);
    return false;
}
} // namespace codegen
