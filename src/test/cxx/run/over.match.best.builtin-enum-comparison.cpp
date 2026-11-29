// [over.match.best]/2, [over.built]/16: bool operator==(T, T) of an
// enumeration beats the hidden friends argument-dependent lookup finds for
// it, each of which converts an operand, ambiguous as they are with each
// other (std::text_encoding's == against its id).
struct Encoding {
    enum class id : int { other = 1, utf = 2 };
    constexpr Encoding(id i) : value(i) {}
    id value;
    constexpr id mib() const { return value; }
    friend constexpr bool operator==(const Encoding &a,
                                     const Encoding &b) noexcept
    {
        return a.mib() == id::other && b.mib() == id::other;
    }
    friend constexpr bool operator==(const Encoding &a, id i) noexcept
    {
        return a.mib() == i;
    }
};

int main()
{
    Encoding e(Encoding::id::other);
    return !(e == e) + !(e == Encoding::id::other) + (Encoding::id::utf == e) +
           (e.mib() != Encoding::id::other);
}
