// <limits> [limits.syn].  One template asks the compiler about an integer, where a specialization for each type would be
// read by every program.
#pragma once
#include <__v/base.h>

namespace std
{
inline namespace __v1
{

enum float_round_style {
    round_indeterminate = -1,
    round_toward_zero = 0,
    round_to_nearest = 1,
    round_toward_infinity = 2,
    round_toward_neg_infinity = 3
};
enum float_denorm_style {
    denorm_indeterminate = -1,
    denorm_absent = 0,
    denorm_present = 1
};

template <class _Tp, bool = __is_integral(_Tp)> struct __limits {
    static constexpr bool is_specialized = false, is_signed = false,
                          is_integer = false, is_exact = false,
                          has_infinity = false, has_quiet_NaN = false,
                          has_signaling_NaN = false, has_denorm_loss = false,
                          is_iec559 = false, is_bounded = false,
                          is_modulo = false, traps = false,
                          tinyness_before = false;
    static constexpr int digits = 0, digits10 = 0, max_digits10 = 0, radix = 0,
                         min_exponent = 0, min_exponent10 = 0, max_exponent = 0,
                         max_exponent10 = 0;
    static constexpr float_denorm_style has_denorm = denorm_absent;
    static constexpr float_round_style round_style = round_toward_zero;
#define _VXX_NONE(__name)                                                      \
    static constexpr _Tp __name() noexcept                                     \
    {                                                                          \
        return _Tp();                                                          \
    }
    _VXX_NONE(min)
    _VXX_NONE(max)
    _VXX_NONE(lowest)
    _VXX_NONE(epsilon)
    _VXX_NONE(round_error)
    _VXX_NONE(infinity)
    _VXX_NONE(quiet_NaN)
    _VXX_NONE(signaling_NaN)
    _VXX_NONE(denorm_min)
#undef _VXX_NONE
};
template <class _Tp> struct __limits<_Tp, true> : __limits<_Tp, false> {
    static constexpr bool is_specialized = true, is_signed = __is_signed(_Tp),
                          is_integer = true, is_exact = true, is_bounded = true,
                          is_modulo = !is_signed && !__is_same(_Tp, bool),
                          traps = !__is_same(_Tp, bool);
    static constexpr int digits =
        __is_same(_Tp, bool) ? 1 : int(sizeof(_Tp) * 8) - is_signed;
    static constexpr int digits10 = digits * 643 / 2136, radix = 2;
    static constexpr _Tp max() noexcept
    {
        if constexpr (__is_same(_Tp, bool))
            return true;
        else
            return _Tp(_Tp(_Tp(_Tp(_Tp(1) << (digits - 1)) - _Tp(1)) << 1) |
                       _Tp(1));
    }
    static constexpr _Tp min() noexcept
    {
        if constexpr (is_signed)
            return _Tp(-max() - 1);
        else
            return _Tp(0);
    }
    static constexpr _Tp lowest() noexcept
    {
        return min();
    }
};
#define _VXX_FLOATING(_Tp, __P, __suffix)                                      \
    template <> struct __limits<_Tp, false> {                                  \
        static constexpr bool is_specialized = true, is_signed = true,         \
                              is_integer = false, is_exact = false,            \
                              has_infinity = true, has_quiet_NaN = true,       \
                              has_signaling_NaN = true,                        \
                              has_denorm_loss = false, is_iec559 = true,       \
                              is_bounded = true, is_modulo = false,            \
                              traps = false, tinyness_before = false;          \
        static constexpr int digits = __##__P##_MANT_DIG__,                    \
                             digits10 = __##__P##_DIG__,                       \
                             max_digits10 = __##__P##_DECIMAL_DIG__,           \
                             radix = 2, min_exponent = __##__P##_MIN_EXP__,    \
                             min_exponent10 = __##__P##_MIN_10_EXP__,          \
                             max_exponent = __##__P##_MAX_EXP__,               \
                             max_exponent10 = __##__P##_MAX_10_EXP__;          \
        static constexpr float_denorm_style has_denorm = denorm_present;       \
        static constexpr float_round_style round_style = round_to_nearest;     \
        static constexpr _Tp min() noexcept                                    \
        {                                                                      \
            return __##__P##_MIN__;                                            \
        }                                                                      \
        static constexpr _Tp max() noexcept                                    \
        {                                                                      \
            return __##__P##_MAX__;                                            \
        }                                                                      \
        static constexpr _Tp lowest() noexcept                                 \
        {                                                                      \
            return -__##__P##_MAX__;                                           \
        }                                                                      \
        static constexpr _Tp epsilon() noexcept                                \
        {                                                                      \
            return __##__P##_EPSILON__;                                        \
        }                                                                      \
        static constexpr _Tp round_error() noexcept                            \
        {                                                                      \
            return 0.5;                                                        \
        }                                                                      \
        static constexpr _Tp infinity() noexcept                               \
        {                                                                      \
            return __builtin_huge_val##__suffix();                             \
        }                                                                      \
        static constexpr _Tp quiet_NaN() noexcept                              \
        {                                                                      \
            return __builtin_nan##__suffix("");                                \
        }                                                                      \
        static constexpr _Tp signaling_NaN() noexcept                          \
        {                                                                      \
            return __builtin_nans##__suffix("");                               \
        }                                                                      \
        static constexpr _Tp denorm_min() noexcept                             \
        {                                                                      \
            return __##__P##_DENORM_MIN__;                                     \
        }                                                                      \
    };
_VXX_FLOATING(float, FLT, f)
_VXX_FLOATING(double, DBL, )
_VXX_FLOATING(long double, LDBL, l)
#undef _VXX_FLOATING

template <class _Tp> class numeric_limits : public __limits<_Tp>
{
};
template <class _Tp> class numeric_limits<const _Tp> : public __limits<_Tp>
{
};
template <class _Tp> class numeric_limits<volatile _Tp> : public __limits<_Tp>
{
};
template <class _Tp>
class numeric_limits<const volatile _Tp> : public __limits<_Tp>
{
};

} // namespace __v1
} // namespace std
