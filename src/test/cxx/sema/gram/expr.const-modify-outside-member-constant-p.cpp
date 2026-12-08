// [expr.const]/5.16: a write to a member of an outside object is the
// modification __builtin_constant_p answers 0 for.
struct A {
  int x;
};
struct R {
  A a;
};
R global;
constexpr const char *f(R &r) {
  r.a.x = 1;
  return "";
}
static_assert(!__builtin_constant_p(f(global)));
