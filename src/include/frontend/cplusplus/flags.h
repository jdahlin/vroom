/* flags.h: a typed set of flags over an enumeration (bit operations that keep the type). */
#pragma once

#include <concepts>
#include <type_traits>
#include <utility>

namespace cplusplus
{

/* An enumeration whose enumerators are single bits says so by
   specialising this (LLVM_MARK_AS_BITMASK_ENUM). */
template <typename E> inline constexpr bool is_flag_enum = false;

/* A set of the bits of flag enumeration E: a set of one kind of flag
   cannot be passed where another kind or a plain integer is expected. */
template <typename E> class Flags
{
    static_assert(std::is_enum_v<E>);
    using Bits = std::underlying_type_t<E>;
    Bits bits = 0;

    constexpr explicit Flags(Bits b) : bits(b)
    {
    }

  public:
    constexpr Flags() = default;
    /* e, or {a, b, ...}: the set of those flags */
    template <std::same_as<E>... Rest>
    constexpr Flags(E e, Rest... rest)
        : bits(static_cast<Bits>(
              (std::to_underlying(e) | ... | std::to_underlying(rest))))
    {
    }

    /* the bits, and a set from them: only for a record that packs a set
       with other fields (qualified_type) */
    constexpr Bits raw() const
    {
        return bits;
    }
    static constexpr Flags from_raw(Bits b)
    {
        return Flags(b);
    }
    /* every flag of E: a set nothing is excluded from */
    static constexpr Flags all()
    {
        return Flags(static_cast<Bits>(~Bits{0}));
    }

    /* the set with e added when on: a set from computed conditions, without
       a branch per flag */
    constexpr Flags with(E e, bool on) const
    {
        return Flags(static_cast<Bits>(bits | std::to_underlying(e) *
                                                  static_cast<Bits>(on)));
    }

    /* whether e is in the set */
    constexpr bool has(E e) const
    {
        return (bits & std::to_underlying(e)) != 0;
    }
    /* whether any of f is in the set */
    constexpr bool any(Flags f) const
    {
        return (bits & f.bits) != 0;
    }
    /* the set's flag of the lowest bit (the set is not empty) */
    constexpr E lowest() const
    {
        return static_cast<E>(bits & -bits);
    }
    constexpr explicit operator bool() const
    {
        return bits != 0;
    }

    friend constexpr Flags operator|(Flags a, Flags b)
    {
        return Flags(static_cast<Bits>(a.bits | b.bits));
    }
    friend constexpr Flags operator&(Flags a, Flags b)
    {
        return Flags(static_cast<Bits>(a.bits & b.bits));
    }
    /* the set without f */
    constexpr Flags without(Flags f) const
    {
        return Flags(static_cast<Bits>(bits & ~f.bits));
    }
    constexpr Flags &operator-=(Flags f)
    {
        bits = static_cast<Bits>(bits & ~f.bits);
        return *this;
    }
    constexpr Flags &operator|=(Flags f)
    {
        bits = static_cast<Bits>(bits | f.bits);
        return *this;
    }
    friend constexpr bool operator==(Flags, Flags) = default;
};

template <typename E>
    requires is_flag_enum<E>
constexpr Flags<E> operator|(E a, E b)
{
    return Flags<E>(a) | b;
}

} // namespace cplusplus
