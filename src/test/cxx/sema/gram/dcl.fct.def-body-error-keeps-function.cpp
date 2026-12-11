// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [impl.clang] an error in a function's body leaves the function declared:
// a later overload of its name, and calls of it, are analysed.
struct R {};
class B {
  operator R(); // expected-note 2 {{declared private here}}
};
class C : public B {};
R h(B &b) { return b; } // expected-error {{'operator R' is a private member}}
R h(C &c) { return c; } // expected-error {{'operator R' is a private member}}
R h(int) { return R(); }
void k() { h(1); }
