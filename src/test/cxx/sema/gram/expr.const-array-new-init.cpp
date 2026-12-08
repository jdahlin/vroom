// [expr.new]/8, [expr.const]/5.18: C++20 array new with element
// initializers (class default construction, value-initialization, and
// braced-init-list).
struct S {
  int v = 7;
  constexpr ~S() {}
};

constexpr int test_class() {
  S *p = new S[3];
  int r = p[0].v + p[2].v;
  delete[] p;
  return r;
}
static_assert(test_class() == 14);

constexpr int test_zero() {
  int *p = new int[3]();
  int r = p[0] + p[1] + p[2];
  delete[] p;
  return r;
}
static_assert(test_zero() == 0);

constexpr int test_list() {
  int *p = new int[4]{1, 2, 3};
  int r = p[0] + p[1] + p[2] + p[3];
  delete[] p;
  return r;
}
static_assert(test_list() == 6);
