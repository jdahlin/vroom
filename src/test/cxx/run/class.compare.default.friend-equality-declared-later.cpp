// [class.compare.default]/5: the == of a friend defaulted <=> is not
// declared implicitly when a later friend declares one: defined there,
// defaulted or not, or defined outside the class.
namespace std {
struct strong_ordering {
    int v;
    static const strong_ordering less, equal, equivalent, greater;
    friend bool operator<(strong_ordering a, int) { return a.v < 0; }
    friend bool operator!=(strong_ordering a, int) { return a.v != 0; }
};
inline constexpr strong_ordering strong_ordering::less{-1};
inline constexpr strong_ordering strong_ordering::equal{0};
inline constexpr strong_ordering strong_ordering::equivalent{0};
inline constexpr strong_ordering strong_ordering::greater{1};
}

template <class Tag, class U> struct Alias {
    U v;
    friend auto operator<=>(const Alias &, const Alias &) = default;
    friend bool operator==(const Alias &, const Alias &) = default;
};

struct Own {
    int v;
    friend auto operator<=>(const Own &, const Own &) = default;
    friend bool operator==(const Own &a, const Own &b) { return a.v % 10 == b.v % 10; }
};

struct Outside {
    int v;
    friend auto operator<=>(const Outside &, const Outside &) = default;
    friend bool operator==(const Outside &, const Outside &);
};
bool operator==(const Outside &a, const Outside &b) { return a.v + b.v == 3; }

using A = Alias<struct ATag, int>;
using B = Alias<struct BTag, int>;

int main()
{
    A a{1}, b{1}, c{2};
    if (!(a == b) || a == c || !(a < c))
        return 1;
    B d{1};
    if (!(d == d))
        return 2;
    Own x{1}, y{11};
    if (!(x == y) || !(x < y))
        return 3;
    Outside p{1}, q{2};
    if (!(p == q) || p == p)
        return 4;
    return 0;
}
