/*
 * vspan(p, n): the n elements at p as a range, for a range-based for over a
 * pointer and a count (an array and its length):
 *
 *   for (auto &block : vspan(blocks, n_blocks))
 *
 * and vspan_range<T>, the type of that range, for a parameter that takes a
 * pointer and a count as one value:
 *
 *   static void emit(vspan_range<const vir_block> blocks);
 *   emit(f->blocks_range());   emit(d->sections);   emit(vspan(p, n));
 *
 * A vspan_range converts from anything with begin() and end() that give
 * pointers to its elements: another vspan_range (T to const T), a vvector
 * (common/vector.h), a record's accessor.
 *
 * The pointer and the count are read once, when the loop starts, as any
 * range-based for reads its range: a body that grows or reallocates the
 * array must keep its index loop.  A count of 0 (p may then be NULL) or,
 * for a signed count, below 0 is an empty range.  C++ only: no C file
 * includes this header.
 */
#ifndef VCC_COMMON_SPAN_H
#define VCC_COMMON_SPAN_H

#include <array>
#include <stddef.h>
#include <type_traits>

#include "common/fail.h"

namespace common
{

template <class T> struct VspanRange {
    T *first;
    T *last;

    constexpr VspanRange() : first(nullptr), last(nullptr)
    {
    }

    constexpr VspanRange(T *begin, T *end) : first(begin), last(end)
    {
    }

    /* all of a fixed array */
    template <size_t N>
    constexpr VspanRange(T (&array)[N]) : first(array), last(array + N)
    {
    }

    /* all of a std::array, whose begin() is no pointer in MSVC's library */
    template <
        class U, size_t N,
        class = decltype(static_cast<T *>(static_cast<const U *>(nullptr)))>
    constexpr VspanRange(const std::array<U, N> &array)
        : first(array.data()), last(array.data() + N)
    {
    }

    /* from a range of the same elements: a vvector, an accessor's range, a
       vspan_range<U> whose U * converts to T * */
    template <class C, class = decltype(static_cast<T *>(
                           static_cast<const C *>(nullptr)->begin()))>
    constexpr VspanRange(const C &c) : first(c.begin()), last(c.end())
    {
    }

    constexpr T *begin() const
    {
        return first;
    }

    constexpr T *end() const
    {
        return last;
    }

    constexpr size_t size() const
    {
        return static_cast<size_t>(last - first);
    }

    constexpr bool empty() const
    {
        return first == last;
    }

    /* any integer index, as p[i] takes one; one past the end (or below 0)
       is an internal error in every build */
    template <class I> constexpr T &operator[](I k) const
    {
        if (static_cast<size_t>(k) >= size()) [[unlikely]]
            VBUG("vspan subscript out of range");
        return first[k];
    }
};

/* the count is an integer, not an index type or an enumerator that happens
   to convert */
template <class T, class N>
    requires std::is_integral_v<N>
constexpr VspanRange<T> vspan(T *p, N n)
{
    if constexpr (static_cast<N>(-1) < static_cast<N>(0)) {
        if (n < 0)
            return {p, p};
    }
    return {p, p + n};
}

} // namespace common
#endif
