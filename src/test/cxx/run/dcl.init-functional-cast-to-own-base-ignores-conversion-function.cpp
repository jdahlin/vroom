/* cxx-run-flags: -std=c++20 */
/* [dcl.init]/17.6.2, [over.match.ctor]: Big<128>(*this) in a class derived from Big<128>: the copy constructor takes the base subobject; the explicit conversion function template operator Big<O>() (its body ill-formed for this O) is not a candidate (llvm-libc Frac128 : UInt<128>). */
typedef unsigned long size_t;
template <size_t B> struct Big {
  int v = 0;
  constexpr Big() = default;
  constexpr Big(const Big &) = default;
  template <size_t O> constexpr Big(const Big<O> &o) : v(o.v) {}
  template <size_t O> constexpr explicit operator Big<O>() const { return Big<O>(this); }
};
struct Frac : Big<128> {
  Big<128> base() const { return Big<128>(*this); }
};
int main() { Frac f; f.v = 4; return f.base().v == 4 ? 0 : 1; }
