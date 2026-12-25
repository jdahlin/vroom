/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.alias]/2, [temp.variadic]/5: an expansion whose pattern is an alias
   template's specialization expands the packs of its arguments, though the
   type it names uses none */
template <class... T> struct List {
    static constexpr int size = sizeof...(T);
};
template <unsigned long... I> struct Sequence {};
template <class, class X> using second = X;
template <unsigned long> using as_int = int;

template <class A> struct Expand;
template <class... A> struct Expand<List<A...>> {
    using type = List<second<A, char>...>;
};
template <class V, class S> struct Repeat;
template <class V, unsigned long... I> struct Repeat<V, Sequence<I...>> {
    template <unsigned long> using value = V;
    using type = List<value<I>...>;
};
template <class... A> int count(A...)
{
    return List<second<A, long>...>::size * 10 + List<as_int<sizeof(A)>...>::size;
}
template <class... A> List<second<A, long>...> make(A...)
{
    return {};
}

template <class A, class B> constexpr bool same = false;
template <class A> constexpr bool same<A, A> = true;
static_assert(same<Expand<List<int, long>>::type, List<char, char>>);
static_assert(same<Repeat<short, Sequence<0, 1, 2>>::type,
                   List<short, short, short>>);

int main()
{
    auto made = make('a', 2);
    static_assert(same<decltype(made), List<long, long>>);
    return count(1, 2, 3) - 33 + made.size - 2;
}
