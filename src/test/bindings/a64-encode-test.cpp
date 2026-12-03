/* The generated typed encoders (arch/a64/encode.h) against the forms' tables:
 * every check is a constant expression, so building this file is the test.
 *   make -C src a64-encode-test */
#include "arch/a64/a64.h"
#include "arch/a64/encode.h"

#include <cstdio>
#include <utility>

namespace
{
template <unsigned I>
constexpr bool agree = a64_encoders_agree(I);

template <unsigned... I>
constexpr bool all_agree(std::integer_sequence<unsigned, I...>)
{
    return (agree<I> && ...);
}

/* a few encodings written out: the typed call is the assembler's word */
static_assert(a64_encode::adc(a64_reg<a64_slot::gpr32>{1},
                              a64_reg<a64_slot::gpr32>{2},
                              a64_reg<a64_slot::gpr32>{3}) == 0x1a030041u);

/* the code generator's hand-written helpers (a64.h) against the generated
 * forms: their base constants must be the .td's */
using W = a64_reg<a64_slot::gpr32>;
using X = a64_reg<a64_slot::gpr64>;
using Xsp = a64_reg<a64_slot::gpr64sp>;
static_assert(a64_dp2(0, 2, 1, 2, 3) == a64_encode::udiv(W{1}, W{2}, W{3}));
static_assert(a64_dp2(1, 3, 1, 2, 3) == a64_encode::sdiv(X{1}, X{2}, X{3}));
static_assert(a64_dp2(1, 8, 4, 5, 6) == a64_encode::lslv(X{4}, X{5}, X{6}));
static_assert(a64_dp2(0, 11, 4, 5, 6) == a64_encode::rorv(W{4}, W{5}, W{6}));
static_assert(a64_madd(0, 0, 1, 2, 3, 4) == a64_encode::madd(W{1}, W{2}, W{3}, W{4}));
static_assert(a64_madd(1, 1, 1, 2, 3, 4) == a64_encode::msub(X{1}, X{2}, X{3}, X{4}));
static_assert(a64_bfm(0, 0, 1, 2, 3, 4) ==
              a64_encode::sbfm(W{1}, W{2}, a64_imm<0, 31, 1>{3}, a64_imm<0, 31, 1>{4}));
static_assert(a64_bfm(1, 2, 1, 2, 3, 40) ==
              a64_encode::ubfm(X{1}, X{2}, a64_imm<0, 63, 1>{3}, a64_imm<0, 63, 1>{40}));
static_assert(a64_ldst_imm9(3, 0, 1, 0, 5, 6, -8) ==
              a64_encode::ldur(X{5}, a64_mem<a64_slot::mem_off, -256, 255, 1>{6, -8}));
static_assert(a64_ldst_uoff(3, 0, 1, 5, 6, 3) ==
              a64_encode::ldr(X{5}, a64_mem<a64_slot::mem_off, 0, 4095, 8>{6, 24}));
static_assert(a64_ldstp(2, 0, 2, 1, 5, 6, 7, -2) ==
              a64_encode::ldp(X{5}, X{6}, a64_mem<a64_slot::mem_off, -64, 63, 8>{7, -16}));
} // namespace

int main()
{
    static_assert(all_agree(std::make_integer_sequence<unsigned, a64_encoder_checks>{}));
    std::printf("a64-encode-test: %u checks, all agree\n", a64_encoder_checks);
    return 0;
}
