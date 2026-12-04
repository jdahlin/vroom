#pragma once

#include <stddef.h>

#include <utility>

namespace cplusplus
{

/* An array with one element per enumerator of E below E::count, indexed by
   the enumerator itself (llvm::EnumeratedArray): no cast at the subscript,
   and a table with a row too many does not compile. */
template <typename E, typename T> struct EnumArray {
    static constexpr size_t count = static_cast<size_t>(E::count);
    T elements[count];

    constexpr T &operator[](E e)
    {
        return elements[std::to_underlying(e)];
    }
    constexpr const T &operator[](E e) const
    {
        return elements[std::to_underlying(e)];
    }
};

} // namespace cplusplus
