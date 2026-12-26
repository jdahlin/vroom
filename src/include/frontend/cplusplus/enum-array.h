/* enum-array.h: an array indexed by an enumeration, sized by the enumeration's count. */
#pragma once

#include <stddef.h>

#include <array>
#include <utility>

namespace cplusplus
{

/* The number of enumerators of E: E::Count, or a specialisation next to an
   enum without that enumerator (its switches stay exhaustive), with a
   static_assert on its last enumerator. */
template <typename E>
inline constexpr size_t enum_count = static_cast<size_t>(E::Count);

/* An array with one element per enumerator of E, indexed by the enumerator
   itself (llvm::EnumeratedArray): no cast at the subscript, and a table with
   a row too many does not compile; enum_table makes a constant one with
   exactly one row per enumerator. */
template <typename E, typename T> struct EnumArray {
    static constexpr size_t count = enum_count<E>;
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

/* a constant table with one row per enumerator of E, in enumerator order: a
   row too few does not compile either */
template <typename E, typename T, size_t N>
consteval EnumArray<E, T> enum_table(const T (&rows)[N])
{
    static_assert(N == enum_count<E>, "one row per enumerator");
    EnumArray<E, T> table = {};
    for (size_t i = 0; i < N; i++)
        table.elements[i] = rows[i];
    return table;
}

/* whether a table declared next to its enumeration has one row per
   enumerator of E, row i naming enumerator i in `member`: what a
   static_assert asks, so that the two lists cannot drift */
template <typename E, typename Row, size_t N>
consteval bool rows_follow_enumerators(const std::array<Row, N> &rows,
                                       E Row::*member)
{
    if (N != enum_count<E>)
        return false;
    for (size_t i = 0; i < N; i++)
        if (static_cast<size_t>(rows[i].*member) != i)
            return false;
    return true;
}

} // namespace cplusplus
