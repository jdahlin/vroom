/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.arg.nontype]: a template-parameter of function type, adjusted to a
// pointer, given a function template and passed on; members' pointers that
// choose among overloads by their type, a base's own type among the arguments
extern "C" int printf(const char *, ...);
template <bool p(char)> int skip(const char *s) { int n = 0; while (p(s[n])) n++; return n; }
template <class C> bool is_a(C c) { return c == 'a'; }
template <bool p(char)> int scan(const char *s) { return skip<p>(s); }
struct Scanner { template <bool predicate(char)> int from(const char *c) { return skip<predicate>(c); } };
struct Q { int n; };
inline constexpr Q attr{3};
struct P { int v; };
template <class O, class... B> struct Reg {
    template <const Q &q, P *O::*> static int reg() { return q.n; }
    template <const Q &q, P O::*> static int reg() { return q.n + 1; }
    template <const Q &q, P O::*, P O::*> static int reg() { return q.n + 2; }
};
struct Base { P base; };
struct V : Base {
    using R = Reg<V, Base>;
    P t; P *u; P w;
    static int go() { return R::reg<attr, &V::t>() * 100 + R::reg<attr, &V::u>() * 10 + R::reg<attr, &V::t, &V::w>(); }
};
template <class T> const T &least(const T &a, const T &b) { return b < a ? b : a; }
template <class T> T least(T *) = delete;
template <class F> double apply(F f, double a, double b) { return f(a, b); }
int main()
{
    printf("%d %d %d %d\n", scan<is_a>("aab"), scan<is_a<char>>("aaab"), Scanner().from<is_a>("ab"), V::go());
    printf("%g\n", apply<const double &(*)(const double &, const double &)>(least<double>, 4, 3));
}
