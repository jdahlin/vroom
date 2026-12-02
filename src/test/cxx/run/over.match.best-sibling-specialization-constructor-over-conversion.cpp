/* cxx-run-flags: -std=c++20 */
/* [over.match.best], [dcl.init]/17.6.2: Big<64>(big128), static_cast<Big<64>>(big128) and Big<64> b(a): the converting constructor template taking another specialization of the class template beats the explicit conversion function template operator Big<O>() (llvm-libc BigInt; its body is ill-formed and never instantiated). */
typedef unsigned long size_t;
template <size_t B> struct Big {
  int v = 0;
  constexpr Big() = default;
  template <size_t O> constexpr Big(const Big<O> &o) : v(o.v) {}
  template <size_t O> constexpr explicit operator Big<O>() const { return Big<O>(this); }
  template <typename T> constexpr explicit operator T() const { return static_cast<T>(v); }
};
int f(const Big<128> &a) { Big<64> b(a); Big<64> c = static_cast<Big<64>>(a); return b.v + c.v + static_cast<int>(a) + Big<64>(a).v + Big<64>{a}.v + ((Big<64>)a).v; }
int main() { Big<128> a; a.v = 2; return f(a) == 12 ? 0 : 1; }
