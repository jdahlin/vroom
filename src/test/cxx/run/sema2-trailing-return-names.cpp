/* cxx-run-flags: -fsema2 */
/* [dcl.fct.def.general]/8, [impl.clang]: __PRETTY_FUNCTION__ of functions with a
   trailing return type, clang's spelling: "auto" only in a lambda */
extern "C" int puts(const char *);
struct I { int m; I() {} };
#define P puts(__PRETTY_FUNCTION__)
template <typename> auto c(I) -> decltype(I()) { P; return {}; }
template <typename T> auto d(T t) -> T { P; return t; }
template <typename T> auto e(T t) -> decltype(t) { P; return t; }
template <typename T, class U> auto g(T t, U) -> decltype(t + U()) { P; return t; }
template <typename T> auto h(T t) -> int { P; return 0; }
template <typename T> auto i(T t) -> const T * { P; return 0; }
template <typename T> struct S { auto a(T t) -> T { P; return t; } auto b() -> decltype(T()) { P; return 0; } auto k() -> int { P; return 0; } static auto s(int) -> I { P; return {}; }
 template <class U> auto j(U) -> S<U> { P; return {}; } auto q() const -> T; };
template <class T> auto S<T>::q() const -> T { P; return 0; }
auto n(int x) -> decltype(x) { P; return 0; }
auto o() -> int (*)(char) { P; return 0; }
template <typename T, class U = typename T::x> auto v(T t, int) -> T { P; return t; }
template <typename T> auto v(T t, ...) -> typename S<T>::none;
template <typename T> auto w(T t) -> decltype(auto) { P; return 0; }
int main() { c<int>({}); d(1); e(1); g(1, 2L); h(1); i(1); S<int> s; s.a(1); s.b(); s.k(); s.s(1); s.j('c'); s.q(); n(1); o(); w(1);
 [](auto x) -> int { P; return 0; }(1); []<class T>(T x) -> decltype(x) { P; return 0; }(1); [](int x) -> long { P; return 0; }(1); }
