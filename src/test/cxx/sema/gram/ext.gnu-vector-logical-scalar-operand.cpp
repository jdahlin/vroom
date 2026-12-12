// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [ext:gnu_vector_size] ([impl.clang]): && and || between a vector and a
// scalar that fits its element type: the scalar in every lane.
typedef __attribute__((__ext_vector_type__(4))) float vector_float4;
typedef __attribute__((__ext_vector_type__(4))) int vector_int4;
vector_int4 foo123(vector_float4 &A, vector_float4 &B) {
  return A.xyzw < B.x && B.y > A.y;
}
typedef int gi4 __attribute__((vector_size(16)));
gi4 h(gi4 a, int b) { return b || a; }
