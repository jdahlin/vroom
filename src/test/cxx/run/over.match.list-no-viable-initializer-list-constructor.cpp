/* [over.match.list]/1.2: when none of several initializer-list
   constructors takes the elements, the second phase considers all the
   constructors with the elements as arguments: llvm::EnumSet's
   `EnumSet T{*this}` (OMP.h), an inherited initializer_list<unsigned>
   constructor and an own initializer_list<enum> one, copies *this */
namespace std
{
template <class E> class initializer_list
{
    const E *first;
    __SIZE_TYPE__ count;

  public:
    const E *begin() const noexcept { return first; }
    const E *end() const noexcept { return first + count; }
};
} // namespace std

extern "C" int printf(const char *, ...);

template <unsigned N> struct Bitset {
    unsigned bits = 0;
    constexpr Bitset() = default;
    constexpr Bitset(std::initializer_list<unsigned> init)
    {
        for (unsigned i : init)
            bits |= 1u << i;
    }
};

enum class Color { red, green, blue };

struct ColorSet : Bitset<4> {
    using Base = Bitset<4>;
    using Base::Base;
    constexpr ColorSet(Base &&b) : Base(b) {}
    constexpr ColorSet(std::initializer_list<Color> init)
    {
        for (Color c : init)
            bits |= 1u << static_cast<unsigned>(c);
    }
    ColorSet with_blue() const
    {
        ColorSet t{*this};
        t.bits |= 1u << static_cast<unsigned>(Color::blue);
        return t;
    }
};

int main()
{
    ColorSet s{Color::green};
    ColorSet t = s.with_blue();
    ColorSet u{s};
    printf("%u %u %u\n", s.bits, t.bits, u.bits);
    return 0;
}
