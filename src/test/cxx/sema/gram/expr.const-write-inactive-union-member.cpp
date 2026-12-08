// [expr.const]/5.9: a write through a pointer to an inactive union member is
// not a constant expression.
union U {
  int a;
  int b;
};
constexpr int f(int v) {
  U u{1};
  int *p = &u.b;
  *p = v;
  return u.a;
}
static_assert(f(2) == 1); // expected-error {{}}

constexpr int g() {
  U u{1};
  int *p = &u.b;
  u.b = 2;
  *p = 3;
  return u.b;
}
static_assert(g() == 3);
