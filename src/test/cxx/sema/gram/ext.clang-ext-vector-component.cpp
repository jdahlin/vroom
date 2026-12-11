// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [ext:clang_ext_vector_type] v.x names one element; a non-const lvalue
// reference cannot bind to one, nor can its address be taken.
typedef __attribute__((ext_vector_type(4))) int vi4;
const int &reference_to_vec_element = vi4(1).x;
void f(vi4 v) {
  v.w = v.r + v.s2;
  const int &c = v.y;
  int &a = v[0]; // expected-error {{non-const reference cannot bind to vector element}}
  int &b = v.x;  // expected-error {{non-const reference cannot bind to vector element}}
  int *p = &v.y; // expected-error {{address of vector element requested}}
  (void)c; (void)a; (void)b; (void)p;
}
