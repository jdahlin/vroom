/* keep-extremum.h: raise or lower a variable to a value of any integer type
   that converts to it, as `if (a > x) x = a` did: std::max wants one type. */
#ifndef VCC_COMMON_KEEP_EXTREMUM_H
#define VCC_COMMON_KEEP_EXTREMUM_H

#include <algorithm>

namespace common
{

template <typename T, typename U> constexpr void keep_max(T &x, U value)
{
    T converted = value;
    x = std::max(x, converted);
}

template <typename T, typename U> constexpr void keep_min(T &x, U value)
{
    T converted = value;
    x = std::min(x, converted);
}

} /* namespace common */

#endif
