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
/* one rounding: 2^-60 is lost by a product rounded first */
constexpr double third = 1 + 0x1p-30;
static_assert(__builtin_elementwise_fma(third, third, -1 - 0x1p-29) == 0x1p-60);

template <class T>
concept HasSine = requires(T x) { __builtin_elementwise_sin(x); };
static_assert(HasSine<double> && HasSine<Floats> && !HasSine<int>);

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
    wrong += __builtin_reduce_in_order_fadd(Three{1, 2, 3}, 4) != 10;
#ifdef __FLT16_MAX__
    wrong += greater(_Float16(2), _Float16(3)) != 3;
#endif
#ifdef __SIZEOF_FLOAT128__
    wrong += greater(__float128(2), __float128(3)) != 3;
#endif
    return wrong;
}
