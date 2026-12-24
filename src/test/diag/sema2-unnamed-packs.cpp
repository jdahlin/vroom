/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [ext:clang_unnamed_parenthesized_pack] and [temp.variadic]/5: packs in
   pointer-to-member types */
template <class... T> constexpr int f(T (&...)[3]) { return sizeof...(T); }
template <class... T> constexpr int g(T (*...)(int)) { return sizeof...(T); }
template <class... T> constexpr int h(T (&&...)[2]) { return sizeof...(T); }
template <class C, class... T> constexpr int k(T (C::*...)()) { return sizeof...(T); }
int x[3]; char y[3]; int fn(int); struct S { int a(); long b(); };
static_assert(f(x, y) == 2); static_assert(f() == 0); static_assert(g(fn, &fn) == 2); static_assert(h({1, 2}, {'a', 'b'}) == 2); static_assert(k(&S::a, &S::b) == 2);
template <class... T> void m(int (&...a)[sizeof(T)]); void n(int (&...)); void o(int (*)(...)); template <class T, unsigned... N> int p(const T (&...)[N]); int q = p("a", "bc");
struct M { int a(); long b(); int m; };
template <class C, class... T> constexpr int km(T (C::*...x)()) { return sizeof...(T); }
template <class C, class... T> constexpr int l(T C::*...x) { return sizeof...(T); }
template <class C, class... T> constexpr int n(T C::*...) { return sizeof...(T); }
static_assert(km(&M::a, &M::b) == 2); static_assert(l(&M::m) == 1); static_assert(n(&M::m, &M::m) == 2);
