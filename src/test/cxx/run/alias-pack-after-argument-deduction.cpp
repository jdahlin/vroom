/* cxx-run-flags: -std=c++20 */
// [temp.alias]/2: an alias of a template-id whose pack expansion follows other
// arguments is the template-id it stands for, also where the alias's arguments
// mix a parameter and a pack: deduced as [temp.deduct.type]/9 says.
template <class T, T... I> struct is {};
template <int... I> using xs = is<int, I...>;

template <int A, int... R> constexpr int first(xs<A, R...>) { return A; }
template <int A, int... R> constexpr int rest(xs<A, R...>)
{
    return (0 + ... + R);
}

template <class> struct tail;
template <int A, int... R> struct tail<xs<A, R...>> {
    static constexpr int count = sizeof...(R);
};

int main()
{
    if (first(xs<7, 1, 2>()) != 7)
        return 1;
    if (rest(is<int, 7, 1, 2>()) != 3)
        return 2;
    return tail<xs<4, 5, 6>>::count != 2;
}
