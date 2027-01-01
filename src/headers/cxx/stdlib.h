// <stdlib.h>: libc's, and the overloads of C++ [cstdlib.syn].
#pragma once
#include_next <stdlib.h>
#include <__v/abs.h>
inline ldiv_t div(long __x, long __y) noexcept
{
    return ::ldiv(__x, __y);
}
inline lldiv_t div(long long __x, long long __y) noexcept
{
    return ::lldiv(__x, __y);
}
