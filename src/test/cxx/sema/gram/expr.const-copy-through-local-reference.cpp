// [expr.const]/5.8: an automatic reference bound to a constexpr object is
// usable: copying through it reads that object.
struct S {
  int n;
};
constexpr S s{3};
void f() {
  const S &r = s;
  constexpr S x = r;
  static_assert(x.n == 3);
}
