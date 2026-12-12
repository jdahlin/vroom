// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [expr.ref]/6.3.2: E1.E2 designating non-static member functions can be
// used only as the left-hand operand of a member function call; an
// overload set of them named without a call is ill-formed.
struct X {
  int method(int); // expected-note {{possible target for call}}
  int method(float); // expected-note {{possible target for call}}
};
void a(X *x) { x->method(1); }
void b(X *x) { (x->method)(1.0f); }
void f(X *x) { x->method; } // expected-error {{reference to non-static member function must be called}}
