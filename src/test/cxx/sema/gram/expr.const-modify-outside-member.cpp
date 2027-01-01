// [expr.const]/5.16: modifying a member of an object whose lifetime began
// outside the constant evaluation is not a constant expression.
struct A { int x = 0; };
struct B { A a; };
B b;
constexpr bool f(B &r) {
  r.a.x = 1;
  return true;
}
static_assert(f(b), ""); /*% error */
