/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.deduct.call]/4.3, /5: a base class that gives no deduction with the
// explicit argument has its own bases tried
typedef unsigned long size_t;
template <size_t I, class... T> struct Impl;
template <size_t I> struct Impl<I> {
};
template <size_t I, class H, class... T>
struct Impl<I, H, T...> : Impl<I + 1, T...> {
    H h;
};
template <class... T> struct tuple : Impl<0, T...> {
};
template <bool, class = void> struct when {
};
template <class T> struct when<true, T> {
    using type = T;
};
template <size_t I, class H, class... T> H &helper(Impl<I, H, T...> &t)
{
    return t.h;
}
template <size_t I, class... T>
typename when<(I >= sizeof...(T))>::type helper(tuple<T...> &) = delete;
template <size_t I, class... E> auto &get(tuple<E...> &t)
{
    return helper<I>(t);
}

int main()
{
    tuple<int, long, int> t;
    get<0>(t) = 1;
    get<1>(t) = 2;
    get<2>(t) = 4;
    if (get<0>(t) + get<1>(t) + get<2>(t) != 7)
        return 1;
    return helper<1>(t) == 2 ? 0 : 2;
}
