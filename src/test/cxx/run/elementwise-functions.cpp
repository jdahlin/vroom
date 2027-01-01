/* cxx-run-flags: -std=c++20 */
/* cxx-run-requires: os!=windows */
/* [ext:clang_builtin_functions]: C's test of the lane builtins, whose text both
   languages have, and what C++ has besides: constant expressions, templates,
   constraints and every floating-point type */
#define main shared_with_c
#include "../../vcc/elementwise_functions.c"
#undef main

typedef unsigned Lanes __attribute__((ext_vector_type(4)));
typedef float Floats __attribute__((ext_vector_type(4)));
typedef double Three __attribute__((ext_vector_type(3)));

static_assert(__builtin_elementwise_pdep(5u, 0xf0u) == 0x50);
static_assert(__builtin_elementwise_pext(0x50ull, 0xf0ull) == 5);
static_assert(__builtin_elementwise_clmul(Lanes{1, 3, 16}, Lanes{1, 3, 16})[1] ==
              5);
static_assert(__builtin_elementwise_abs(-1.5f) == 1.5f);
static_assert(__builtin_elementwise_abs(Floats{1, -2, 3, 4})[1] == 2);
/* of plain numbers too (#1919) */
static_assert(__builtin_elementwise_abs(-3) == 3);
static_assert(__builtin_elementwise_min(1, 2) == 1);
static_assert(__builtin_elementwise_popcount(7u) == 3);
static_assert(__builtin_elementwise_add_sat(1, 2) == 3);
static_assert(__builtin_elementwise_fma(1.f, 2.f, 3.f) == 5);
/* one rounding: 2^-60 is lost by a product rounded first */
constexpr double third = 1 + 0x1p-30;
static_assert(__builtin_elementwise_fma(third, third, -1 - 0x1p-29) == 0x1p-60);

template <class T>
concept HasSine = requires(T x) { __builtin_elementwise_sin(x); };
static_assert(HasSine<double> && HasSine<Floats> && !HasSine<int>);

/* they throw nothing, each a template or not; nor does one of the user's */
static_assert(noexcept(__builtin_elementwise_floor(1.5)) &&
              noexcept(__builtin_elementwise_floor(Floats{})) &&
              noexcept(__builtin_stdc_bit_ceil(1u)) &&
              noexcept(__builtin_reduce_maximum(Floats{})));
template <class T> __attribute__((nothrow)) T quiet(T);
template <class T> T loud(T);
static_assert(noexcept(quiet(1)) && !noexcept(loud(1)));

typedef long Longs __attribute__((ext_vector_type(4)));

template <class T> [[gnu::noinline]] T greater(T a, T b)
{
    return __builtin_elementwise_maximumnum(a, b);
}

int main()
{
    int wrong = shared_with_c();
    wrong += greater(1.0f, __builtin_nanf("")) != 1;
    wrong += greater(2.0L, 3.0L) != 3;
    wrong += greater(Floats{1, 2, 3, 4}, Floats{4, 3, 2, 1})[1] != 3;
    wrong += __builtin_elementwise_ldexp(Three{1, 2, 3}[2], 2) != 12;
    /* (the exponent of another type) */
    long by = 3;
    wrong += __builtin_elementwise_ldexp(1.5f, by) != 12;
    wrong += __builtin_elementwise_ldexp(1.5, (signed char)3) != 12;
    wrong += __builtin_elementwise_ldexp(Floats{1, 2, 3, 4}, Longs{1, 2, 3, 4})[3] !=
             64;
    static_assert(__is_same(decltype(__builtin_elementwise_ldexp(1.f, 2l)), float));
    static_assert(
        __is_same(decltype(__builtin_elementwise_ldexp(Floats{}, Longs{})), Floats));
    wrong += __builtin_reduce_in_order_fadd(Three{1, 2, 3}, 4) != 10;
#ifdef __FLT16_MAX__
    wrong += greater(_Float16(2), _Float16(3)) != 3;
#endif
#ifdef __SIZEOF_FLOAT128__
    wrong += greater(__float128(2), __float128(3)) != 3;
#endif
    return wrong;
}
