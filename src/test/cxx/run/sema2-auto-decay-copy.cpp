/* cxx-run-flags: -std=c++23 -fsema2 */
/* cxx-run-requires: os!=windows */
/* P0849R8: auto(x) and auto{x} make a prvalue of the decayed type, in a template too; C++23 (test/diag/sema2-later-editions.cpp: refused in C++20) */
struct C { int v; C(int v) : v(v) {} C(const C &o) : v(o.v + 1) {} };
template <class T, class U> struct Same { static constexpr bool v = false; }; template <class T> struct Same<T, T> { static constexpr bool v = true; };
template <class T> auto copy(const T &t) { static_assert(Same<decltype(auto(t)), T>::v); return auto(t); }
template <class T> int n(T t) { using R = decltype(auto(t)); return sizeof(R) + auto{t}; }
template <class T> decltype(auto(T())) sig(T) { return 3; }
int main() { int a[3]{7, 8, 9}; const int c = 4; C x(1);
  static_assert(Same<decltype(auto(a)), int *>::v); static_assert(Same<decltype(auto(c)), int>::v); static_assert(Same<decltype(auto{c}), int>::v);
  C y = auto(x); return auto(a)[1] + auto(c) + y.v + copy(x).v + copy(5) + n(1) + sig(1) + auto(main != nullptr) - (8 + 4 + 2 + 2 + 5 + 5 + 3 + 1); }
