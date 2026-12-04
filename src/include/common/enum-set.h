/*
 * EnumSet<E>: a set of the values of an enum class of at most 64
 * enumerators, one bit each.  In place of a uint*_t of 1 << value masks or
 * one bool per value: only E's values go in, and a combination is a set
 * ({a, b}) tested with any, all or count.
 */
#pragma once

#include <bit>
#include <cstdint>
#include <initializer_list>

namespace common
{

template <typename E> struct EnumSet {
    uint64_t bits = 0;

    constexpr EnumSet() = default;
    constexpr EnumSet(std::initializer_list<E> values)
    {
        for (E v : values)
            bits |= bit(v);
    }
    static constexpr uint64_t bit(E v)
    {
        return uint64_t{1} << static_cast<unsigned>(v);
    }
    constexpr bool operator[](E v) const
    {
        return (bits & bit(v)) != 0;
    }
    constexpr bool any(EnumSet m) const
    {
        return (bits & m.bits) != 0;
    }
    constexpr int count(EnumSet m) const
    {
        return std::popcount(bits & m.bits);
    }
    /* v in the set when on, out of it otherwise */
    constexpr void set(E v, bool on)
    {
        bits = (bits & ~bit(v)) | (uint64_t{on} << static_cast<unsigned>(v));
    }
    /* false when v was in the set already */
    constexpr bool add(E v)
    {
        bool fresh = !(*this)[v];
        bits |= bit(v);
        return fresh;
    }
};

} // namespace common
