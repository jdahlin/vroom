#ifndef VCC_HOST_OVERFLOW_H
#define VCC_HOST_OVERFLOW_H
/* Overflow-checked arithmetic, clang and gcc: the compiler's builtins.
   common/checked-arithmetic.h is the interface. */
namespace common
{

template <class A, class B, class R>
[[nodiscard]] constexpr bool overflow_add(A a, B b, R *r)
{
    return __builtin_add_overflow(a, b, r);
}
template <class A, class B, class R>
[[nodiscard]] constexpr bool overflow_subtract(A a, B b, R *r)
{
    return __builtin_sub_overflow(a, b, r);
}
template <class A, class B, class R>
[[nodiscard]] constexpr bool overflow_multiply(A a, B b, R *r)
{
    return __builtin_mul_overflow(a, b, r);
}

} // namespace common
#endif
