// [expr.const]/5.8, [class.copy.ctor]/14: copying a non-constexpr local
// class object with data members into a consteval function is not a constant
// expression.
struct S {
  int *p;
};
consteval int *begin(S r) { return r.p; }

void f() {
  S r = {nullptr};
  (void)begin(r); /*% error */
}
