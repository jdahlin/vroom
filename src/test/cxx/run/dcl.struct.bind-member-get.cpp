/* cxx-run-flags: -std=c++20 -fsema2 */
// [dcl.struct.bind]/4: a member get template whose first parameter is a
// non-type one is the initializer, e.get<i>(), before a namespace's get
namespace std
{
using size_t = decltype(sizeof(0));
template <class T> struct tuple_size;
template <size_t I, class T> struct tuple_element;
} // namespace std
template <class T, std::size_t N> struct Components {
    T items[N];
    template <std::size_t I> constexpr T get() const;
};
template <class T, std::size_t N>
template <std::size_t I>
constexpr T Components<T, N>::get() const
{
    return items[I];
}
template <std::size_t I, class T, std::size_t N>
T get(const Components<T, N> &)
{
    return -1;
}
template <class T, std::size_t N> struct std::tuple_size<Components<T, N>> {
    static constexpr std::size_t value = N;
};
template <std::size_t I, class T, std::size_t N>
struct std::tuple_element<I, Components<T, N>> {
    using type = T;
};

struct Fixed {
    template <std::size_t I> static constexpr int get() { return 10 + I; }
};
struct TypesOnly {
    template <class T> T get() const { return 7; }
};
template <std::size_t I> int get(TypesOnly) { return 20 + I; }
template <> struct std::tuple_size<Fixed> {
    static constexpr std::size_t value = 2;
};
template <std::size_t I> struct std::tuple_element<I, Fixed> {
    using type = int;
};
template <> struct std::tuple_size<TypesOnly> {
    static constexpr std::size_t value = 2;
};
template <std::size_t I> struct std::tuple_element<I, TypesOnly> {
    using type = int;
};
template <class C> float sum(C c)
{
    auto [x, y, z] = c;
    return x + y + z;
}

int main()
{
    if (sum(Components<float, 3>{{1, 2, 4}}) != 7)
        return 1;
    auto [f, g] = Fixed{};
    if (f != 10 || g != 11)
        return 2;
    auto [t, u] = TypesOnly{};
    return t != 20 || u != 21;
}
