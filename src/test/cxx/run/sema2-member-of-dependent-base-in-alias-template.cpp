/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep.type]/6: M::Set and M::at name members of a dependent base; an
   alias template or member template of M that uses them is substituted while
   they still do (Abseil's raw_hash_map) */
template <class T> struct Set
{
    using at = T;
    static constexpr int n = 3;
};
template <class T> struct Box
{
    T v;
};
template <int N> struct Constant
{
    static constexpr int value = N;
};
template <class P> struct M : Set<P>
{
    using A = typename M::Set::at;
    template <class X> using Through = Constant<sizeof(Box<A>) + sizeof(X)>;
    template <class X> using Again = Through<X>;
    template <class X>
    using Named = Constant<sizeof(typename M::at) + sizeof(X)>;
    template <class X> int through(X)
    {
        return Again<X>::value;
    }
    template <class X> int named(X)
    {
        return Named<X>::value;
    }
    template <class X> A converted(X x)
    {
        return x;
    }
    int go()
    {
        return through('a') + named('a') + converted(4) + M::Set::n;
    }
};
int main()
{
    M<int> m;
    return m.go() - 17;
}
