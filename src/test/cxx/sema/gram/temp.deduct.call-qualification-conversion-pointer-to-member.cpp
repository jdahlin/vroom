// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [temp.deduct.call]/4.2 (CWG522): A may be a pointer to member convertible
// to the deduced A by a qualification conversion; and no conversion turns
// a pointer into a pointer to member, so such candidates fail deduction.
struct S {};
template <typename T> int b2(volatile T *const *);
template <typename T> char b2(volatile T *const S::*);
template <typename T> long b2(volatile T *const S::*const *);
void test(int **p, int *S::*pm) {
  int *S::*am[3];
  int a[sizeof(b2(p)) == sizeof(int) ? 1 : -1];
  int b[sizeof(b2(pm)) == sizeof(char) ? 1 : -1];
  int c[sizeof(b2(am)) == sizeof(long) ? 1 : -1];
}
