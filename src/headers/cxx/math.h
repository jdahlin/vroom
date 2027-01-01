// <math.h> and what <cmath> adds to it [cmath.syn], [support.c.headers.other]/1.
//
// Ours and not libc's, whose own declares each function for eight types: that alone costs more than a container.  The
// functions are libc's (libm), with its names; those of glibc's for _Float32 and its like are not declared.
#pragma once
extern "C++" { // (C's headers are included in extern "C" too)
#include <__v/traits.h>

using float_t = float;
using double_t = double;
#define HUGE_VAL __builtin_huge_val()
#define HUGE_VALF __builtin_huge_valf()
#define HUGE_VALL __builtin_huge_vall()
#define INFINITY __builtin_inff()
#define NAN __builtin_nanf("")
#define FP_NAN 0
#define FP_INFINITE 1
#define FP_ZERO 2
#define FP_SUBNORMAL 3
#define FP_NORMAL 4
#if defined(__x86_64__)
#define FP_ILOGB0 (-2147483647 - 1)
#define FP_ILOGBNAN (-2147483647 - 1)
#else
#define FP_ILOGB0 (-2147483647)
#define FP_ILOGBNAN 2147483647
#endif
#define MATH_ERRNO 1
#define MATH_ERREXCEPT 2
#define math_errhandling (MATH_ERRNO | MATH_ERREXCEPT)
// (POSIX)
#define M_E 2.7182818284590452354
#define M_LOG2E 1.4426950408890403
#define M_LOG10E 0.43429448190325182765
#define M_LN2 0.69314718055994530942
#define M_LN10 2.30258509299404568402
#define M_PI 3.14159265358979323846
#define M_PI_2 1.57079632679489661923
#define M_PI_4 0.78539816339744830962
#define M_1_PI 0.31830988618379067154
#define M_2_PI 0.63661977236758134308
#define M_2_SQRTPI 1.12837916709551257390
#define M_SQRT2 1.41421356237309504880
#define M_SQRT1_2 0.70710678118654752440
#define MAXFLOAT 3.40282347e+38F

// The type that a call is made in: of an integer double, of two the larger one [cmath.syn]/3
template <class _Tp, bool = __is_arithmetic(_Tp)> struct __real_of {};
template <class _Tp> struct __real_of<_Tp, true> {
    using type = double;
};
template <> struct __real_of<float, true> {
    using type = float;
};
template <> struct __real_of<long double, true> {
    using type = long double;
};
template <class _Tp> using __real_t = typename __real_of<_Tp>::type;
template <class... _Tp>
using __reals_t = decltype((__real_t<_Tp>() + ... + 0.0f));

// A function of each kind: libc's three, and a template for what is not double.  A call with a double finds libc's own,
// and the template is made for the types that a program calls it with
#define _VXX_BODY(__name, _Rp, ...)                                            \
    {                                                                          \
        if constexpr (__is_same(_Rp, float))                                   \
            return __builtin_##__name##f(__VA_ARGS__);                         \
        else if constexpr (__is_same(_Rp, long double))                        \
            return __builtin_##__name##l(__VA_ARGS__);                         \
        else                                                                   \
            return __builtin_##__name(__VA_ARGS__);                            \
    }
#define _VXX_1(__name)                                                         \
    extern "C" {                                                               \
    double __name(double) noexcept;                                            \
    float __name##f(float) noexcept;                                           \
    long double __name##l(long double) noexcept;                               \
    }                                                                          \
    template <class _Tp, class _Rp = __real_t<_Tp>>                            \
    inline _Rp __name(_Tp __x) noexcept _VXX_BODY(__name, _Rp, __x)
_VXX_1(acos)
_VXX_1(asin)
_VXX_1(atan)
_VXX_1(cos)
_VXX_1(sin)
_VXX_1(tan)
_VXX_1(acosh)
_VXX_1(asinh)
_VXX_1(atanh)
_VXX_1(cosh)
_VXX_1(sinh)
_VXX_1(tanh)
_VXX_1(exp)
_VXX_1(exp2)
_VXX_1(expm1)
_VXX_1(log)
_VXX_1(log10)
_VXX_1(log1p)
_VXX_1(log2)
_VXX_1(logb)
_VXX_1(cbrt)
_VXX_1(sqrt)
_VXX_1(erf)
_VXX_1(erfc)
_VXX_1(lgamma)
_VXX_1(tgamma)
_VXX_1(ceil)
_VXX_1(floor)
_VXX_1(nearbyint)
_VXX_1(rint)
_VXX_1(round)
_VXX_1(trunc)
_VXX_1(fabs)
#define _VXX_1I(_Result, __name)                                               \
    extern "C" {                                                               \
    _Result __name(double) noexcept;                                           \
    _Result __name##f(float) noexcept;                                         \
    _Result __name##l(long double) noexcept;                                   \
    }                                                                          \
    template <class _Tp, class _Rp = __real_t<_Tp>>                            \
    inline _Result __name(_Tp __x) noexcept _VXX_BODY(__name, _Rp, __x)
_VXX_1I(int, ilogb)
_VXX_1I(long, lrint)
_VXX_1I(long, lround)
_VXX_1I(long long, llrint)
_VXX_1I(long long, llround)
#define _VXX_2(__name)                                                         \
    extern "C" {                                                               \
    double __name(double, double) noexcept;                                    \
    float __name##f(float, float) noexcept;                                    \
    long double __name##l(long double, long double) noexcept;                  \
    }                                                                          \
    template <class _Tp, class _Up, class _Rp = __reals_t<_Tp, _Up>>           \
    inline _Rp __name(_Tp __x, _Up __y) noexcept _VXX_BODY(__name, _Rp, __x,   \
                                                           __y)
_VXX_2(atan2)
_VXX_2(pow)
_VXX_2(hypot)
_VXX_2(fmod)
_VXX_2(remainder)
_VXX_2(copysign)
_VXX_2(nextafter)
_VXX_2(fdim)
_VXX_2(fmax)
_VXX_2(fmin)
// (one of a number, and something that is no number)
#define _VXX_WITH(__name, _Arg)                                                \
    extern "C" {                                                               \
    double __name(double, _Arg) noexcept;                                      \
    float __name##f(float, _Arg) noexcept;                                     \
    long double __name##l(long double, _Arg) noexcept;                         \
    }                                                                          \
    template <class _Tp, class _Rp = __real_t<_Tp>>                            \
    inline _Rp __name(_Tp __x, _Arg __y) noexcept _VXX_BODY(__name, _Rp, __x,  \
                                                            __y)
_VXX_WITH(frexp, int *)
_VXX_WITH(ldexp, int)
_VXX_WITH(scalbn, int)
_VXX_WITH(scalbln, long)
_VXX_WITH(nexttoward, long double)
extern "C" {
double modf(double, double *) noexcept;
float modff(float, float *) noexcept;
long double modfl(long double, long double *) noexcept;
double fma(double, double, double) noexcept;
float fmaf(float, float, float) noexcept;
long double fmal(long double, long double, long double) noexcept;
double remquo(double, double, int *) noexcept;
float remquof(float, float, int *) noexcept;
long double remquol(long double, long double, int *) noexcept;
double nan(const char *) noexcept;
float nanf(const char *) noexcept;
long double nanl(const char *) noexcept;
}
inline float modf(float __x, float *__y) noexcept
{
    return __builtin_modff(__x, __y);
}
inline long double modf(long double __x, long double *__y) noexcept
{
    return __builtin_modfl(__x, __y);
}
template <class _Tp, class _Up, class _Vp, class _Rp = __reals_t<_Tp, _Up, _Vp>>
inline _Rp fma(_Tp __x, _Up __y, _Vp __z) noexcept _VXX_BODY(
    fma, _Rp, __x, __y,
    __z) template <class _Tp, class _Up, class _Rp = __reals_t<_Tp, _Up>>
inline _Rp remquo(_Tp __x, _Up __y, int *__q) noexcept
    _VXX_BODY(remquo, _Rp, __x, __y, __q)

// What POSIX and glibc have more
#define _VXX_MORE(__name, ...)                                                 \
    double __name(double __VA_OPT__(, ) __VA_ARGS__) noexcept;                 \
    float __name##f(float __VA_OPT__(, ) __VA_ARGS__) noexcept;                \
    long double __name##l(long double __VA_OPT__(, ) __VA_ARGS__) noexcept;
        extern "C"
{
    extern int signgam;
    _VXX_MORE(j0)
    _VXX_MORE(j1)
    _VXX_MORE(y0)
    _VXX_MORE(y1)
    _VXX_MORE(gamma)
    _VXX_MORE(significand)
    _VXX_MORE(exp10)
    _VXX_MORE(roundeven)
    double jn(int, double) noexcept;
    float jnf(int, float) noexcept;
    double yn(int, double) noexcept;
    float ynf(int, float) noexcept;
    double drem(double, double) noexcept;
    float dremf(float, float) noexcept;
    double scalb(double, double) noexcept;
    double lgamma_r(double, int *) noexcept;
    float lgammaf_r(float, int *) noexcept;
    long double lgammal_r(long double, int *) noexcept;
    void sincos(double, double *, double *) noexcept;
    void sincosf(float, float *, float *) noexcept;
    void sincosl(long double, long double *, long double *) noexcept;
    int finite(double) noexcept;
    int finitef(float) noexcept;
}

// [c.math.fpclass]: an integer is as the double of its value
#define _VXX_CLASS(_Result, __name, ...)                                       \
    template <class _Tp, class _Rp = __real_t<_Tp>>                            \
    constexpr _Result __name(_Tp __v) noexcept                                 \
    {                                                                          \
        const _Rp __x = static_cast<_Rp>(__v);                                 \
        return __VA_ARGS__;                                                    \
    }
_VXX_CLASS(int, fpclassify,
           __builtin_fpclassify(FP_NAN, FP_INFINITE, FP_NORMAL, FP_SUBNORMAL,
                                FP_ZERO, __x))
_VXX_CLASS(bool, isfinite, __builtin_isfinite(__x))
_VXX_CLASS(bool, isinf, __builtin_isinf(__x))
_VXX_CLASS(bool, isnan, __builtin_isnan(__x))
_VXX_CLASS(bool, isnormal, __builtin_isnormal(__x))
_VXX_CLASS(bool, signbit, __builtin_signbit(__x))
#define _VXX_IS_ORDERED(__name)                                                \
    template <class _Tp, class _Up, class _Rp = __reals_t<_Tp, _Up>>           \
    constexpr bool __name(_Tp __x, _Up __y) noexcept                           \
    {                                                                          \
        return __builtin_##__name(static_cast<_Rp>(__x),                       \
                                  static_cast<_Rp>(__y));                      \
    }
_VXX_IS_ORDERED(isgreater)
_VXX_IS_ORDERED(isgreaterequal)
_VXX_IS_ORDERED(isless)
_VXX_IS_ORDERED(islessequal)
_VXX_IS_ORDERED(islessgreater)
_VXX_IS_ORDERED(isunordered)
#include <__v/abs.h>

#undef _VXX_BODY
#undef _VXX_1
#undef _VXX_1I
#undef _VXX_2
#undef _VXX_WITH
#undef _VXX_MORE
#undef _VXX_CLASS
#undef _VXX_IS_ORDERED
}
