/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.deduct]/8, [class.access]/4: what a substituted declaration names is
// checked as its template's declaration does: a private member of a base of
// the class, and of the class itself in default template arguments
struct failure {
};
struct other {
    static int test(int) { return 0; }
    template <class F, class... A> static int probe(int);
    template <class...> static failure probe(...);
};
template <class F> struct impl : private other {
    using type = decltype(test(F()));
    decltype(probe<F>(0)) member;
    static_assert(sizeof(probe<F>(0)) == sizeof(int));
};
template <class F, class... A> struct packed : private other {
    using type = decltype(probe<F, A...>(0));
};

struct four {
    static constexpr int num = 4;
};
template <bool B> struct R {
    static constexpr bool value = B;
    static constexpr int size = B;
};
template <bool B> struct when {
};
template <> struct when<true> {
    using type = void;
};
template <class... C> struct all {
    static constexpr bool value = (C::value && ...);
};
template <class... C> using require = typename when<all<C...>::value>::type;

template <class Q> class dur
{
    static constexpr int gcd(int a) { return a; }
    template <class X, int g = gcd(X::num)> using D = R<g == 4>;
    template <class P> using H = R<D<P>::value>;

  public:
    template <class P, class = require<H<P>>> static int f(P) { return 1; }
    template <class P, int g = gcd(P::num)> static int h(P) { return g; }
    template <class P, int S = D<P>::size> static int i() { return S; }
};

class plain
{
    static constexpr int gcd(int a) { return a; }

  public:
    template <class X, int g = gcd(X::num)> using D = char[g];
    template <class X, int g = gcd(X::num)> static int f() { return g; }
};

int main()
{
    impl<int> i{};
    impl<int>::type t = i.member;
    packed<int, int>::type p = 0;
    if (t != 0 || p != 0)
        return 1;
    if (dur<long>::f(four()) != 1 || dur<long>::h(four()) != 4 ||
        dur<long>::i<four>() != 1)
        return 2;
    plain::D<four> d;
    if (sizeof(d) != 4 || plain::f<four>() != 4)
        return 3;
    return 0;
}
