// A choice whose one value is the constant 0 and whose other is 0 or 1, compared with 0: the simplifier took the
// constant for the value of "true" and folded the comparison to false.  Reduced from Boost.Decimal, whose product with
// a negative int128_t was wrong at -O1 and up.
typedef unsigned long long word;
typedef unsigned __int128 wide;

struct Unsigned {
    word low, high;
    constexpr Unsigned(word h, word l) : low(l), high(h) {}
    constexpr Unsigned(bool v) : low(v), high(0) {}
    explicit constexpr Unsigned(wide v)
        : low(static_cast<word>(v)), high(static_cast<word>(v >> 64)) {}
    explicit constexpr operator wide() const {
        return static_cast<wide>(high) << 64 | low;
    }
};
struct Signed {
    word low;
    long long high;
};

constexpr Unsigned operator-(Unsigned l, Unsigned r)
{
    return static_cast<Unsigned>(static_cast<wide>(l) - static_cast<wide>(r));
}
constexpr Unsigned operator^(Unsigned l, Unsigned r)
{
    return {l.high ^ r.high, l.low ^ r.low};
}
constexpr bool operator<(Signed l, Signed r)
{
    return l.high == r.high ? l.low < r.low : l.high < r.high;
}

__attribute__((noinline)) Unsigned magnitude(Signed v)
{
    const bool negative = v < Signed{0, 0};
    const Unsigned mask = Unsigned(false) - Unsigned(negative);
    return (Unsigned(static_cast<word>(v.high), v.low) ^ mask) - mask;
}

int main()
{
    volatile long long low = -7, high = -1;
    const Unsigned seven =
        magnitude(Signed{static_cast<word>(low), high});
    low = 9, high = 3;
    const Unsigned same = magnitude(Signed{static_cast<word>(low), high});
    if (seven.low != 7 || seven.high != 0)
        return 1;
    return same.low != 9 || same.high != 3;
}
