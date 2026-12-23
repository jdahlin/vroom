/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.static], [class.static.data]/4, [temp.type]/4: static data members of
// class templates defined outside them, their types with dependent bounds and
// decltypes; [depr.static.constexpr]: a constexpr one declared again
namespace members {
template<class T, int N> struct S {
  static T a;
  static const T b[N];
  static constexpr int c[] = {N};
  static decltype(N + 1) d;
  static decltype(T() + 1) e;
  static int f[sizeof(T)];
  static thread_local T g;
  static const int k;
  template<class U> static U v;
  template<class U> static const int w;
};
template<class T, int N> T S<T,N>::a = N;
template<class T, int N> const T S<T,N>::b[N] = {N};
template<class T, int N> constexpr int S<T,N>::c[];
template<class T, int N> decltype(N + 1) S<T,N>::d = N + 1;
template<class T, int N> decltype(T() + 1) S<T,N>::e = 5;
template<class T, int N> int S<T,N>::f[sizeof(T)] = {1};
template<class T, int N> thread_local T S<T,N>::g = 8;
template<class T, int N> const int S<T,N>::k = N * 3;
template<class T, int N> template<class U> U S<T,N>::v = U(N);
template<class T, int N> template<class U> const int S<T,N>::w = sizeof(U) + N;
struct C { static constexpr int c[] = {1, 2}; static int d[]; };
constexpr int C::c[];
int C::d[] = {1};
template<int N> struct G { void g(decltype(N + 1) a); int m; };
template<int N> void G<N>::g(decltype(N + 1) a) { m = a; }
int run() { using X = S<long, 2>; G<1> x; x.g(4);
  if (x.m != 4 || C::c[1] != 2 || C::d[0] != 1) return 2;
  return X::a == 2 && X::b[0] == 2 && X::c[0] == 2 && X::d == 3 && X::e == 5 && X::f[0] == 1 && X::g == 8 && X::k == 6 && X::v<char> == 2 && X::w<char> == 3 ? 0 : 1; }
}
int main() {
  if (members::run() != 0)
    return 1;
  return 0;
}
