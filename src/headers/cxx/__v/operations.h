// The function objects of <functional> for the operators [arithmetic.operations] to [bitwise.operations].
#pragma once
#include <__v/base.h>

namespace std
{
inline namespace __v1
{

#if __cplusplus < 202002L
#define _VXX_ADAPTABLE(_Result)                                                \
    using result_type = _Result;                                               \
    using first_argument_type = _Tp;                                           \
    using second_argument_type = _Tp;
#define _VXX_ADAPTABLE1(_Result)                                               \
    using result_type = _Result;                                               \
    using argument_type = _Tp;
#else
#define _VXX_ADAPTABLE(_Result)
#define _VXX_ADAPTABLE1(_Result)
#endif
#define _VXX_BINARY(__name, _Result, __op)                                     \
    template <class _Tp = void> struct __name {                                \
        _VXX_ADAPTABLE(_Result)                                                \
        constexpr _Result operator()(const _Tp &__x, const _Tp &__y) const     \
        {                                                                      \
            return __x __op __y;                                               \
        }                                                                      \
    };                                                                         \
    template <> struct __name<void> {                                          \
        using is_transparent = void;                                           \
        template <class _Tp, class _Up>                                        \
        constexpr auto operator()(_Tp &&__x, _Up &&__y) const                  \
            noexcept(noexcept(static_cast<_Tp &&>(__x)                         \
                                  __op static_cast<_Up &&>(__y)))              \
                -> decltype(static_cast<_Tp &&>(__x)                           \
                                __op static_cast<_Up &&>(__y))                 \
        {                                                                      \
            return static_cast<_Tp &&>(__x) __op static_cast<_Up &&>(__y);     \
        }                                                                      \
    };
#define _VXX_UNARY(__name, _Result, __op)                                      \
    template <class _Tp = void> struct __name {                                \
        _VXX_ADAPTABLE1(_Result)                                               \
        constexpr _Result operator()(const _Tp &__x) const                     \
        {                                                                      \
            return __op __x;                                                   \
        }                                                                      \
    };                                                                         \
    template <> struct __name<void> {                                          \
        using is_transparent = void;                                           \
        template <class _Tp>                                                   \
        constexpr auto operator()(_Tp &&__x) const                             \
            noexcept(noexcept(__op static_cast<_Tp &&>(__x)))                  \
                -> decltype(__op static_cast<_Tp &&>(__x))                     \
        {                                                                      \
            return __op static_cast<_Tp &&>(__x);                              \
        }                                                                      \
    };
_VXX_BINARY(plus, _Tp, +)
_VXX_BINARY(minus, _Tp, -)
_VXX_BINARY(multiplies, _Tp, *)
_VXX_BINARY(divides, _Tp, /)
_VXX_BINARY(modulus, _Tp, %)
_VXX_BINARY(equal_to, bool, ==)
_VXX_BINARY(not_equal_to, bool, !=)
_VXX_BINARY(greater, bool, >)
_VXX_BINARY(less, bool, <)
_VXX_BINARY(greater_equal, bool, >=)
_VXX_BINARY(less_equal, bool, <=)
_VXX_BINARY(logical_and, bool, &&)
_VXX_BINARY(logical_or, bool, ||)
_VXX_BINARY(bit_and, _Tp, &)
_VXX_BINARY(bit_or, _Tp, |)
_VXX_BINARY(bit_xor, _Tp, ^)
_VXX_UNARY(negate, _Tp, -)
_VXX_UNARY(logical_not, bool, !)
_VXX_UNARY(bit_not, _Tp, ~)
#undef _VXX_BINARY
#undef _VXX_UNARY

// whether F takes other types than the key's: the heterogeneous lookups of the associative containers
template <class _Fn, class = void>
inline constexpr bool __is_transparent = false;
template <class _Fn>
inline constexpr bool
    __is_transparent<_Fn, void_t<typename _Fn::is_transparent>> = true;

#if __cplusplus >= 202002L
struct identity {
    using is_transparent = void;
    template <class _Tp> constexpr _Tp &&operator()(_Tp &&__t) const noexcept
    {
        return static_cast<_Tp &&>(__t);
    }
};
#endif

} // namespace __v1
} // namespace std
