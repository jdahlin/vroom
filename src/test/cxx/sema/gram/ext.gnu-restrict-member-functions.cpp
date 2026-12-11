// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [ext:gnu_restrict] a member function's cv-qualifier-seq may have
// __restrict: part of its type, and its this is X *__restrict.
struct Q {
  void N() {}
  void R() __restrict { typedef char check[__is_same(__typeof__(this), Q *__restrict) ? 1 : -1]; }
  void CR() const __restrict {}
  int g() __restrict;
};
int Q::g() __restrict { return 1; }
void t() {
  void (Q::*Y)() __restrict = &Q::R;
  void (Q::*Z)() const __restrict = &Q::CR;
  Q q;
  (q.*Y)();
  (q.*Z)();
  q.g();
}
void bad() {
  void (Q::*X)();
  X = &Q::R; // expected-error {{assigning to 'void (Q::*)()' from incompatible type 'void (Q::*)() __restrict': different qualifiers (unqualified vs '__restrict')}}
}
