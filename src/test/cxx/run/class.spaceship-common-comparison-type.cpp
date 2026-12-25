/* cxx-run-flags: -std=c++20 -fsema2 */
// [class.spaceship]/2, /4: the return type deduced for a defaulted <=> is the
// weakest category of its subobjects' <=>, also of a class (whose <=> is
// inherited from a class template), a base's and an array's
namespace std {
struct partial_ordering {
    signed char value;
    static const partial_ordering less;
    static const partial_ordering equivalent;
    static const partial_ordering greater;
    static const partial_ordering unordered;
    friend constexpr bool operator==(partial_ordering a, int b) noexcept
    {
        return a.value == b;
    }
    friend constexpr bool operator<(partial_ordering a, int b) noexcept
    {
        return a.value != 2 && a.value < b;
    }
};
inline constexpr partial_ordering partial_ordering::less{-1};
inline constexpr partial_ordering partial_ordering::equivalent{0};
inline constexpr partial_ordering partial_ordering::greater{1};
inline constexpr partial_ordering partial_ordering::unordered{2};
struct weak_ordering {
    signed char value;
    static const weak_ordering less;
    static const weak_ordering equivalent;
    static const weak_ordering greater;
    friend constexpr bool operator==(weak_ordering a, int b) noexcept
    {
        return a.value == b;
    }
    friend constexpr bool operator<(weak_ordering a, int b) noexcept
    {
        return a.value != 2 && a.value < b;
    }
    constexpr operator partial_ordering() const noexcept { return {value}; }
};
inline constexpr weak_ordering weak_ordering::less{-1};
inline constexpr weak_ordering weak_ordering::equivalent{0};
inline constexpr weak_ordering weak_ordering::greater{1};
struct strong_ordering {
    signed char value;
    static const strong_ordering less;
    static const strong_ordering equivalent;
    static const strong_ordering greater;
    static const strong_ordering equal;
    friend constexpr bool operator==(strong_ordering a, int b) noexcept
    {
        return a.value == b;
    }
    friend constexpr bool operator<(strong_ordering a, int b) noexcept
    {
        return a.value != 2 && a.value < b;
    }
    constexpr operator weak_ordering() const noexcept { return {value}; }
    constexpr operator partial_ordering() const noexcept { return {value}; }
};
inline constexpr strong_ordering strong_ordering::less{-1};
inline constexpr strong_ordering strong_ordering::equivalent{0};
inline constexpr strong_ordering strong_ordering::greater{1};
inline constexpr strong_ordering strong_ordering::equal{0};
} // namespace std

template <class T, class U> constexpr bool same = false;
template <class T> constexpr bool same<T, T> = true;
template <class T> T &&declval() noexcept;
template <class T, class C>
constexpr bool compares_as = same<decltype(declval<T &>() <=> declval<T &>()), C>;

template <class T> struct Number {
    T value;
    constexpr auto operator<=>(const Number &) const = default;
};
template <class T> struct Length : Number<T> {
};
struct Weak {
    int value;
    constexpr std::weak_ordering operator<=>(const Weak &o) const
    {
        if (value / 10 < o.value / 10)
            return std::weak_ordering::less;
        if (value / 10 > o.value / 10)
            return std::weak_ordering::greater;
        return std::weak_ordering::equivalent;
    }
    constexpr bool operator==(const Weak &o) const { return value == o.value; }
};
struct Width {
    Length<float> value;
    constexpr auto operator<=>(const Width &) const = default;
};
struct Whole {
    Length<int> value;
    constexpr auto operator<=>(const Whole &) const = default;
};
struct Mixed {
    int first;
    Weak second;
    constexpr auto operator<=>(const Mixed &) const = default;
};
struct Derived : Width {
    int last;
    constexpr auto operator<=>(const Derived &) const = default;
};
struct Array {
    int first;
    Width values[2];
    constexpr auto operator<=>(const Array &) const = default;
};
static_assert(compares_as<Width, std::partial_ordering>);
static_assert(compares_as<Whole, std::strong_ordering>);
static_assert(compares_as<Mixed, std::weak_ordering>);
static_assert(compares_as<Derived, std::partial_ordering>);
static_assert(compares_as<Array, std::partial_ordering>);

int main()
{
    Width a{{{1.5f}}}, b{{{2.5f}}}, nan{{{__builtin_nanf("")}}};
    if (!(a < b) || b < a || nan < a || a < nan || a == b)
        return 1;
    Mixed c{1, {12}}, d{1, {15}}, e{1, {20}};
    if (c < d || d < c || !(c < e))
        return 2;
    Derived f{{{{1.0f}}}, 1}, g{{{{1.0f}}}, 2};
    if (!(f < g) || g < f)
        return 3;
    Array h{1, {{{{1.0f}}}, {{{2.0f}}}}}, i{1, {{{{1.0f}}}, {{{3.0f}}}}};
    if (!(h < i) || i < h)
        return 4;
    Whole j{{{1}}}, k{{{2}}};
    return !(j < k);
}
