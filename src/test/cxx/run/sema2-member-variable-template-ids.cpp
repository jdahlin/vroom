/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.dep.type]/1: a member variable template named in its class template,
// substituted, is the specialization's: in a requires-clause, an
// initializer and a function's body
template <class T, class U> constexpr bool same = false;
template <class T> constexpr bool same<T, T> = true;
template <class A, class B> concept converts = requires(A a) { B(a); };

template <class It> struct M {
    template <class It2>
    static constexpr bool other = !same<It2, It> && converts<const It2 &, It>;
    template <class X> static constexpr int size = sizeof(It) + sizeof(X);
    static constexpr int own = size<char>;
    It cur;
    M(It i) : cur(i) {}
    template <class It2>
        requires other<It2>
    M(const M<It2> &o) : cur(o.cur)
    {
    }
    template <class It2>
        requires other<It2> && converts<It &, const It2 &>
    M &operator=(const M<It2> &o)
    {
        cur = o.cur;
        return *this;
    }
    template <class X> int sized() const { return size<X> + other<X>; }
};

int main()
{
    M<int> a(3);
    M<long> b(a);
    M<long> c(5L);
    c = a;
    if (b.cur != 3 || c.cur != 3)
        return 1;
    if (M<long>::own != sizeof(long) + 1 || c.sized<int>() != sizeof(long) + 5)
        return 2;
    return 0;
}
