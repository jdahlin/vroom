/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.deduct.type]/8: a parameter declared with auto is deduced from the
// argument of a parameter of a class or pointer type, in a partial
// specialization's arguments and in a function parameter's type
struct Range {
    int min, max;
};
template <Range R, class V> struct Length {};
template <const int *P> struct At {};

template <class> inline constexpr auto is_variant = false;
template <auto R, class V> inline constexpr auto is_variant<Length<R, V>> = true;

template <class T> struct Width {
    static constexpr int value = 0;
};
template <auto R, class V> struct Width<Length<R, V>> {
    static constexpr int value = R.max - R.min;
};
template <auto P> struct Width<At<P>> {
    static constexpr const int *value = P;
};
template <auto R, class V> constexpr int least(Length<R, V>)
{
    return R.min;
}
template <class T> concept Variant = is_variant<T>;
template <Variant T> struct Wrapper {
    T value;
};

const int seven = 7;
inline constexpr auto clamped = Range{2, 9};

int main()
{
    Wrapper<Length<clamped, float>> w;
    if (Width<Length<clamped, int>>::value != 7 || least(w.value) != 2)
        return 1;
    return Width<At<&seven>>::value != &seven || is_variant<int>;
}
