/* diag-vxx-flags: -std=c++20 -fsyntax-only -fsema2 */
/* a base or mem-initializer whose template is declared nowhere leaves the rest of the class analysed */
struct A : Missing<int> {
    A() : Missing<int>() {}
    void f() { undeclared; }
};
/* a specialization of a function, variable or concept template before :: */
template <class T> void g(T);
template <class T> int v = 1;
template <class T> concept C = true;
g<int>::Y a;
int b = v<int>::x;
int c = C<int>::x;
void h() { g<int>::x(); }
/* [class.qual]/2, [temp.expl.spec]: a constructor's name, too few heads */
template <typename> struct D { template <typename T> D(T); template <typename T> void m(T); static D d; };
template <> D<int>::D<int>(D<int>::d);
template <> void D<int>::m(int);
/* [temp.explicit]/3 */
template <typename T> constexpr T k() { return 1; }
template constexpr int k<int>();
/* [dcl.spec.auto]/11: a specialization in its own initializer */
template <int...> int s;
template <int I> auto s<I, 5> = s<I, 5l>;
template <> auto s<0> = s<0>;
/* [temp.param]/14: a friend's parameters, in each instantiation of the class template */
template <typename T, typename U> struct F;
template <class X> struct E {
    template <typename T = int, typename U> friend struct F;
};
E<int> e;
/* [conv.mem]/2 (CWG170) */
struct P {};
struct Q : P { int i; };
struct R : P {};
constexpr int r(int R::*) { return 0; }
constexpr auto p = static_cast<int P::*>(&Q::i);
constexpr auto q = r(p);
/* narrowing in a variable template's initializer */
template <typename T> T n = {1234};
int o = n<char>;
