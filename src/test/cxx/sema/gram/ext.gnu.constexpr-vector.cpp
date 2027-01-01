// RUN: %clang_cc1 -std=c++20 -fsyntax-only %s
// [ext:gnu_vector_size] vectors in constant expressions ([expr.const]).
typedef int __attribute__((vector_size(16))) v4;
typedef float __attribute__((ext_vector_type(4))) f4;
constexpr v4 a = {1, 2, 3, 4};
constexpr v4 b = (v4){10, 20, 30, 40};
static_assert(a[0] == 1 && a[3] == 4, "");
constexpr v4 c = a + b;
static_assert(c[1] == 22, "");
constexpr v4 d = a * 3;
static_assert(d[2] == 9, "");
constexpr v4 e = a < b;
static_assert(e[0] == -1, "");
constexpr v4 n = -a;
static_assert(n[1] == -2, "");
constexpr f4 f = 2.0f;
static_assert(f[3] == 2.0f, "");
constexpr v4 mul(v4 t, v4 u) {
  t *= u;
  return t;
}
constexpr v4 m = mul(a, a);
static_assert(a[1] == 2 && m[1] == 4, "");
static_assert(c[0] == 12, ""); /*% error */
// a vector returned out of an inner scope keeps its lanes
constexpr v4 block(v4 v) {
  for (int i = 0; i < 2; i++) {
    v4 t = v * 2;
    if (i)
      return t + v;
  }
  return v;
}
static_assert(block(a)[1] == 6, "");
