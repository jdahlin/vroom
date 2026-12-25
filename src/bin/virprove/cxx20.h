/*
 * cxx20.h: included ahead of everything in virprove, which is C++20: in C++23 clang rejects Alive2's
 * ir/type.h (a unique_ptr of a class it only declares).  What vir.h uses of C++23's library is this.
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
#endif
