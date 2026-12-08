// RUN: %clang_cc1 -std=c++23 -fsyntax-only -verify %s
// [basic.fundamental]/12: a _Float16 or __bf16 lane's operation under a
// directed rounding mode rounds to the lane's format in that direction, not
// to double's
typedef _Float16 h2 __attribute__((vector_size(4)));
typedef __bf16 b2 __attribute__((vector_size(4)));
#pragma STDC FENV_ROUND FE_UPWARD
// expected-warning@-1 {{pragma STDC FENV_ROUND is not supported}}
constexpr h2 h_up = h2{1, -1} + h2{0x1p-12f16, -0x1p-12f16};
static_assert(h_up[0] == 1 + 0x1p-10f16, "");
static_assert(h_up[1] == -1, "");
constexpr b2 b_up = b2{1, 1} + b2{0x1p-10f, 0x1p-10f};
static_assert(static_cast<float>(b_up[0]) == 1 + 0x1p-7f, "");
#pragma STDC FENV_ROUND FE_DOWNWARD
// expected-warning@-1 {{pragma STDC FENV_ROUND is not supported}}
constexpr h2 h_down = h2{1, -1} + h2{0x1p-12f16, -0x1p-12f16};
static_assert(h_down[0] == 1, "");
static_assert(h_down[1] == -1 - 0x1p-10f16, "");
constexpr h2 h_big = h2{65504, 65504} + h2{65504, 65504};
static_assert(h_big[0] == 65504, "");
#pragma STDC FENV_ROUND FE_TOWARDZERO
// expected-warning@-1 {{pragma STDC FENV_ROUND is not supported}}
constexpr b2 b_zero = b2{-1, 1} - b2{0x1p-10f, 0x1p-10f};
static_assert(static_cast<float>(b_zero[0]) == -1, "");
static_assert(static_cast<float>(b_zero[1]) == 1 - 0x1p-8f, "");
