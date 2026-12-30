/* [dcl.ambig.res]/1: T x(S::I::f(3, 0)) declares no function, whatever
   S::I::f names: 3 is no declarator.  Boost.ICL's
   Set q(Set::interval_type::closed(a, 0)) */
struct Interval {
    int low, high;
    static Interval closed(int low, int high) { return {low, high}; }
};
template <class T> struct Set {
    typedef T interval_type;
    T held;
    Set(T given) : held(given) {}
};
template <class T> struct Holder {
    typedef T type;
};
template <class A, class B> struct Pair {
    A a;
    B b;
    Pair(A x, B y) : a(x), b(y) {}
};
int count(const Interval &i) { return i.high - i.low; }

int main()
{
    typedef Set<Interval> S;
    S one(S::interval_type::closed(3, 9));
    using I = Holder<Interval>::type;
    I zero(I::closed(0, 2));
    Pair<float, I> two(
        count(zero), zero);
    if (count(one.held) != 6)
        return 1;
    if (two.a != 2 || two.b.high != 2)
        return 2;
    return 0;
}
