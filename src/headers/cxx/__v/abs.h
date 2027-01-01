// abs of each type [c.math.abs], which <cmath> and <cstdlib> both have.
#pragma once
extern "C" int abs(int) noexcept;
#define _VXX_ABS(_Tp, __name)                                                  \
    constexpr _Tp abs(_Tp __x) noexcept                                        \
    {                                                                          \
        return __name(__x);                                                    \
    }
_VXX_ABS(long, __builtin_labs)
_VXX_ABS(long long, __builtin_llabs)
_VXX_ABS(float, __builtin_fabsf)
_VXX_ABS(double, __builtin_fabs)
_VXX_ABS(long double, __builtin_fabsl)
#undef _VXX_ABS
constexpr __int128 abs(__int128 __x) noexcept
{
    return __x < 0 ? -__x : __x;
}
