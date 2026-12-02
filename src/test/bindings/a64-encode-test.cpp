/* The generated typed encoders (arch/a64/encode.h) against the forms' tables:
 * every check is a constant expression, so building this file is the test.
 *   make -C src a64-encode-test */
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
} // namespace

int main()
{
    static_assert(all_agree(std::make_integer_sequence<unsigned, a64_encoder_checks>{}));
    std::printf("a64-encode-test: %u checks, all agree\n", a64_encoder_checks);
    return 0;
}
