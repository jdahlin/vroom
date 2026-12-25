/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.variadic]/5, [temp.alias]: a pack named in the arguments of a
// dependent member template-id that an alias comes to is expanded by the
// ellipsis behind the alias's template-id
template <bool> struct Choice {
    template <class T, class> using type = T;
};
template <> struct Choice<false> {
    template <class, class U> using type = U;
};
template <class> constexpr bool is_lvalue = false;
template <class T> constexpr bool is_lvalue<T &> = true;
template <bool C, class T, class F>
using choose = typename Choice<C>::template type<T, F>;
template <int N, class V> struct alternative {
    using type = V;
};
template <int N, class V,
          class T = typename alternative<N, V>::type>
using get_t = choose<is_lvalue<V>, T &, T &&>;
template <class... R> struct list {
    static constexpr int lvalues = (int(is_lvalue<R>) + ... + 0);
    static constexpr int size = sizeof...(R);
};
template <int...> struct indices {
};
template <class F> struct identity {
    using type = F;
};
template <class V, int... I>
list<typename identity<get_t<I, V>>::type...> make(indices<I...>)
{
    return {};
}

int main()
{
    auto by_reference = make<int &>(indices<0, 1, 2>{});
    auto by_value = make<int>(indices<0, 1>{});
    if (decltype(by_reference)::lvalues != 3 || decltype(by_reference)::size != 3)
        return 1;
    return decltype(by_value)::lvalues == 0 && decltype(by_value)::size == 2 ? 0 : 2;
}
