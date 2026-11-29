// A class with conversion functions to two scoped enumerations (V8's
// turboshaft RegisterRepresentation hides its base's Enum) compared with
// one of them: [over.built]/16 has one viable built-in candidate, that of
// the enumeration.  The base's operator==, found for a class operand, does
// not take an enumeration.
extern "C" int printf(const char *, ...);

struct Base {
    enum class Enum { a, b };
    Enum v;
    constexpr operator Enum() const { return v; }
};

struct Derived : Base {
    enum class Enum { a, b };
    constexpr operator Enum() const { return static_cast<Enum>(v); }
    constexpr Enum value() const { return static_cast<Enum>(v); }
    static constexpr Derived B() { return Derived{{Base::Enum::b}}; }
    bool is_b() const
    {
        if (this->value() == Derived::B())
            return true;
        return false;
    }
};

constexpr bool operator==(Base a, Base b) { return a.v == b.v; }

static_assert(Derived::B() == Derived::Enum::b);

int main()
{
    Derived b{{Base::Enum::b}};
    Derived a{{Base::Enum::a}};
    int got = b.is_b() | (a.is_b() << 1) | ((b == Derived::Enum::b) << 2) |
              ((Derived::Enum::a != b) << 3) | ((b == Base::Enum::b) << 4) |
              ((a < Derived::Enum::b) << 5) | ((b == b) << 6) |
              ((a == b) << 7);
    printf("%d\n", got);
    if (got != 125)
        return 1;
    return 0;
}
