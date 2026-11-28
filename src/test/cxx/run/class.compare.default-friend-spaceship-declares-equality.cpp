/* cxx-run-flags: -std=c++20 */
/* [class.compare.default]/5: a defaulted friend operator<=> declares a
   friend operator== (found by ADL), so == and != of such a class work, also
   in a nested class of a class template (libc++'s text_encoding iterator). */
namespace std {
struct strong_ordering {
    signed char v;
    static const strong_ordering less, equal, equivalent, greater;
    friend constexpr bool operator==(strong_ordering a, int) { return a.v == 0; }
    friend constexpr bool operator<(strong_ordering a, int) { return a.v < 0; }
    friend constexpr bool operator>(strong_ordering a, int) { return a.v > 0; }
    friend constexpr bool operator!=(strong_ordering a, int) { return a.v != 0; }
};
inline constexpr strong_ordering strong_ordering::less{-1}, strong_ordering::equal{0},
    strong_ordering::equivalent{0}, strong_ordering::greater{1};
}
struct A {
    unsigned short i;
    friend constexpr auto operator<=>(const A &, const A &) noexcept = default;
};
template <class T> struct Outer {
    struct It {
        T i;
        friend constexpr auto operator<=>(const It &, const It &) noexcept = default;
    };
};
struct T {
    struct V {
        struct It {
            constexpr It(unsigned short e) noexcept : i(e) {}
            friend constexpr auto operator<=>(const It &, const It &) noexcept = default;
            unsigned short i;
        };
        constexpr It begin() const { return It(1); }
        constexpr It end() const { return It(2); }
    };
    /* (the complete-class context of T: before It's friend body is analysed) */
    static constexpr bool f() { V v; return v.begin() != v.end(); }
};
static_assert(T::f());
int main()
{
    A a{1}, b{2}, c{1};
    Outer<int>::It x{1}, y{2};
    int r = 0;
    if (a != b) r += 1;
    if (!(a == b)) r += 1;
    if (a == c) r += 1;
    if (x != y) r += 1;
    if (!(x == y)) r += 1;
    if (T::f()) r += 1;
    return r == 6 ? 0 : 1;
}
