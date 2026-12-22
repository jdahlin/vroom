/* diag-vxx-flags: -fsema2 -std=c++20 -fsyntax-only */
/* [dcl.constexpr]/3: literal parameter and return types of a definition */
struct N { N(int); ~N(); };
constexpr void a(int, N) {}
constexpr N b() { return 1; }
consteval int c(N *, N &, N) { return 1; }
constexpr int d(N);
struct S { constexpr S(N) {} constexpr void m(N) const; constexpr S(int, N) = delete; };
constexpr void S::m(N) const {}
template <class T> constexpr int t(T) { return 1; }
int x = t(N(1));
struct I;
constexpr int e(I *) { return 0; }
template <class T> struct Q { constexpr void m(T) {} constexpr Q(T) {} };
void y() { Q<N> q(1); q.m(1); }
auto l = [](N) {};
auto k = [](N) constexpr {};
constexpr N arr(N (&)[2]);
/* /6: a call without a parameter in it is of every invocation */
struct L { constexpr L() {} L(int) {} };
struct M : L { L l; constexpr M(char) : L(0), l() {} constexpr M(double) : L(), l(0) {} constexpr M(int i) : L(i) {} };
