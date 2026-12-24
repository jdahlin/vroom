//% flags -fsema2
/* [class.compare.default]: a class template's operator first used by a
   defaulted comparison is instantiated and defined there, and so is what its
   body uses (the program did not link) */
namespace std
{
struct strong_ordering {
    signed char value;
    static const strong_ordering less, equal, equivalent, greater;
    friend constexpr bool operator==(strong_ordering a, int) { return a.value == 0; }
    friend constexpr bool operator<(strong_ordering a, int) { return a.value < 0; }
    friend constexpr bool operator>(strong_ordering a, int) { return a.value > 0; }
};
inline constexpr strong_ordering strong_ordering::less{-1},
    strong_ordering::equal{0}, strong_ordering::equivalent{0},
    strong_ordering::greater{1};
} // namespace std
extern "C" int printf(const char *, ...);

template <class T> int one() { return 1; }
template <class T> int two() { return 2; }
template <class T> int factor = two<T>();
template <class T> struct Key {
    T value;
    auto operator==(const Key &other) const
    {
        return value * one<T>() == other.value;
    }
};
template <class T> struct Ordered {
    T value;
    auto operator<=>(const Ordered &other) const
    {
        return value * one<char>() <=> other.value * factor<char>;
    }
    bool operator==(const Ordered &) const = default;
};
struct Equal {
    Key<int> key;
    bool operator==(const Equal &) const = default;
};
struct Compared {
    Ordered<int> key;
    auto operator<=>(const Compared &) const = default;
};
struct Base {
    Key<long> key;
    bool operator==(const Base &) const = default;
};
struct Derived : Base {
    Key<short> keys[2];
    bool operator==(const Derived &) const = default;
};

/* compared by a defaulted comparison nothing calls, then directly: the
   operator was instantiated without what its body uses */
template <class T> int only_here() { return 1; }
template <class T> int start() { return 5; }
template <class T> int initialized = start<T>();
template <class T> struct Direct {
    T value;
    auto operator==(const Direct &other) const
    {
        return value * only_here<T>() == other.value &&
               initialized<T> == 5;
    }
    auto operator<=>(const Direct &other) const
    {
        return value * only_here<T *>() <=> other.value;
    }
};
struct Unused {
    Direct<int> direct;
    auto operator<=>(const Unused &) const = default;
    bool operator==(const Unused &) const = default;
};

int main()
{
    Equal a{{3}}, b{{3}}, c{{4}};
    Compared x{{3}}, y{{2}}, z{{1}};
    Derived p{{{1}}, {{2}, {3}}}, q{{{1}}, {{2}, {4}}};
    printf("%d %d %d\n", a == b, a == c, a != c);
    printf("%d %d %d\n", x < y, x > z, x == x);
    printf("%d %d\n", p == p, p == q);
    Direct<int> d{1}, e{2};
    printf("%d %d %d\n", d == d, d == e, d < e);
    return 0;
}
