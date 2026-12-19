/* cxx-run-flags: -std=c++20 */
/* [class.compare.secondary]/2: a defaulted <, <=, > or >= yields (x <=> y) @ 0, member or friend,
   constexpr when that is ([class.compare.default]/3); deleted when x <=> y is not usable, then
   an error only where it is used. */
namespace std {
struct strong_ordering {
    signed char v;
    static const strong_ordering less, equal, equivalent, greater;
    friend constexpr bool operator==(strong_ordering a, int) { return a.v == 0; }
    friend constexpr bool operator<(strong_ordering a, int) { return a.v < 0; }
    friend constexpr bool operator<=(strong_ordering a, int) { return a.v <= 0; }
    friend constexpr bool operator>(strong_ordering a, int) { return a.v > 0; }
    friend constexpr bool operator>=(strong_ordering a, int) { return a.v >= 0; }
    friend constexpr bool operator!=(strong_ordering a, int) { return a.v != 0; }
};
inline constexpr strong_ordering strong_ordering::less{-1}, strong_ordering::equal{0},
    strong_ordering::equivalent{0}, strong_ordering::greater{1};
}
extern "C" int printf(const char *, ...);
struct A {
    int x, y;
    std::strong_ordering operator<=>(const A &) const = default;
    bool operator<(const A &) const = default;
    bool operator<=(const A &) const = default;
    friend bool operator>(const A &, const A &) = default;
    friend bool operator>=(A, A) = default;
};
static_assert(A{1, 2} < A{1, 3});
static_assert(!(A{1, 3} <= A{1, 2}));
static_assert(A{2, 0} > A{1, 9});
static_assert(A{1, 1} >= A{1, 1});
/* a <=> that may throw: so may the secondary operators */
struct T {
    int x;
    friend std::strong_ordering operator<=>(T a, T b) {
        return a.x < b.x ? std::strong_ordering::less
               : b.x < a.x ? std::strong_ordering::greater : std::strong_ordering::equal;
    }
    friend bool operator<(T, T) = default;
};
static_assert(!noexcept(T{1} < T{2}));
int main(int argc, char **)
{
    A a{argc, 2}, b{argc, 3};
    T s{argc}, t{argc + 1};
    printf("%d %d %d %d %d\n", a < b, a <= b, a > b, a >= b, s < t);
    return 0;
}
