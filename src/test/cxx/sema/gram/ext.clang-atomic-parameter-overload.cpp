// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify -Wno-c11-extensions %s
// [ext:clang_atomic] an argument converts to an _Atomic parameter as to
// its value type, so overload resolution ranks those conversions; an
// _Atomic argument's value is of its value type.
// expected-no-diagnostics
struct A {};
int &ovl(_Atomic(int));
long &ovl(_Atomic(long));
float &ovl(_Atomic(float));
double &ovl(_Atomic(A const *const *));
short &ovl(_Atomic(A **));
void test(int i, _Atomic(int) ai, long l, float f, _Atomic(float) af,
          A const **ac, A **a) {
  int &r1 = ovl(i);
  int &r2 = ovl(ai);
  long &r3 = ovl(l);
  float &r4 = ovl(f);
  float &r5 = ovl(af);
  double &r6 = ovl(ac);
  short &r7 = ovl(a);
}
