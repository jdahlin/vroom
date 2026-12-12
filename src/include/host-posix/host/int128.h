#ifndef VCC_HOST_INT128_H
#define VCC_HOST_INT128_H
/*
 * 128-bit integers, POSIX hosts (clang, gcc): the compiler's own type.
 * common/int128.h is the interface; include/host-windows/host/int128.h
 * is the other implementation (a class).
 */
#include <bit>

namespace common
{

using Int128 = __int128;
using UInt128 = unsigned __int128;

inline int popcount128(UInt128 v)
{
    return std::popcount(static_cast<unsigned long long>(v)) +
           std::popcount(static_cast<unsigned long long>(v >> 64));
}

} // namespace common
#endif
