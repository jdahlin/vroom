/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.class.order]/1: a partial specialization for a class template's
// specializations over a placeholder non-type parameter (Length<R, V>) is
// more specialized than a constrained one for any type, in either order
struct Range {
    int low, high;
};
template <auto R, class V> struct Length {
    using Raw = V;
    V value;
};
template <auto R, class V> struct Percentage {
    using Raw = V;
    V value;
};
template <class T>
concept Numeric = requires { typename T::Raw; };
template <class T> struct Blending {
    static int blend() { return 0; }
};
template <Numeric T> struct Blending<T> {
    static int blend() { return 1; }
};
template <auto R, class V> struct Blending<Length<R, V>> {
    static int blend() { return R.high; }
};
template <auto R> struct Blending<Length<R, char>> {
    static int blend() { return R.low; }
};
template <class T, class U> struct Convert;
template <auto A, auto B, class V, class U>
struct Convert<Length<A, V>, Percentage<B, U>> {
    static int kind() { return 1; }
};
template <auto A, class V, class U> struct Convert<Length<A, V>, U> {
    static int kind() { return 2; }
};
int main()
{
    constexpr Range r{20, 30};
    if (Blending<int>::blend() != 0 || Blending<Percentage<r, int>>::blend() != 1)
        return 1;
    if (Blending<Length<r, int>>::blend() != 30 ||
        Blending<Length<r, char>>::blend() != 20)
        return 2;
    if (Convert<Length<1, int>, Percentage<2, int>>::kind() != 1)
        return 3;
    return Convert<Length<1, int>, int>::kind() != 2;
}
