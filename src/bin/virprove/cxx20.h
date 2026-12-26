/*
 * cxx20.h: included ahead of everything in virprove, which is C++20: in C++23 clang rejects Alive2's
 * ir/type.h (a unique_ptr of a class it only declares).  What vir.h and bytes.h use of C++23's library is this.
 */
#ifndef VCC_VIRPROVE_CXX20_H
#define VCC_VIRPROVE_CXX20_H

#include <type_traits>
#include <utility>

#ifndef __cpp_lib_to_underlying
namespace std
{
template <typename E> constexpr underlying_type_t<E> to_underlying(E e) noexcept
{
    return static_cast<underlying_type_t<E>>(e);
}
} // namespace std
#endif

#ifndef __cpp_lib_byteswap
namespace std
{
/* (of the sizes bytes.h swaps: 1, 2, 4 and 8 bytes) */
template <typename T> constexpr T byteswap(T value) noexcept
{
    if constexpr (sizeof(T) == 8)
        return static_cast<T>(__builtin_bswap64(value));
    else if constexpr (sizeof(T) == 4)
        return static_cast<T>(__builtin_bswap32(value));
    else if constexpr (sizeof(T) == 2)
        return static_cast<T>(__builtin_bswap16(value));
    else
        return value;
}
} // namespace std
#endif
#endif
