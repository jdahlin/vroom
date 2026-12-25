/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.sizeof]/5: a pack that stands for the expansion of a pattern has as
   many elements as the packs the pattern names */
template <class... T> struct List {};
template <class, class> struct Pair {};
template <class... A> using sizes = List<int[sizeof...(A)]>;
template <class T, class... U> struct S {
    using type = sizes<Pair<T, U>...>;
};
template <class A, class B> constexpr bool same = false;
template <class A> constexpr bool same<A, A> = true;
static_assert(same<S<int, char, long>::type, List<int[2]>>);

/* (other arguments beside the expansions: counted with them) */
template <class... T> struct Partly {
    using type = sizes<char, T..., long, T...>;
};
static_assert(same<Partly<int, short>::type, List<int[6]>>);
static_assert(same<Partly<>::type, List<int[2]>>);

template <class... U> int count()
{
    return [](auto... v) { return int(sizeof...(v)); }(Pair<U, int>()...) +
           []<class... V>(List<V...>) {
               return int(sizeof...(V));
           }(List<Pair<U, int>...>());
}

int main()
{
    return count<char, long, int>() - 6;
}
