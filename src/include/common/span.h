/*
 * vspan(p, n): the n elements at p as a range, for a range-based for over a
 * pointer and a count (an array and its length, a VVECTOR's v and n):
 *
 *   for (auto &block : vspan(f->blocks, f->n_blocks))
 *
 * The pointer and the count are read once, when the loop starts, as any
 * range-based for reads its range: a body that grows or reallocates the
 * array must keep its index loop.  A count of 0 (p may then be NULL) or,
 * for a signed count, below 0 is an empty range.  C++ only: no C file
 * includes this header.
 */
#ifndef VCC_COMMON_SPAN_H
#define VCC_COMMON_SPAN_H

template <class T> struct vspan_range {
    T *first;
    T *last;

    constexpr T *begin() const
    {
        return first;
    }

    constexpr T *end() const
    {
        return last;
    }
};

template <class T, class N> constexpr vspan_range<T> vspan(T *p, N n)
{
    if constexpr (static_cast<N>(-1) < static_cast<N>(0)) {
        if (n < 0)
            return {p, p};
    }
    return {p, p + n};
}

#endif
