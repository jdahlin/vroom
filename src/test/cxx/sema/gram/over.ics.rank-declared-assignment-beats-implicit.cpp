// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.ics.rank]/3.2.6: for a non-const lvalue of class D, a base's
// operator=(D &) brought in by a using-declaration binds a less
// cv-qualified reference than D's implicit operator=(const D &), and is
// chosen (CWG444); a const lvalue takes the implicit one.
// expected-no-diagnostics
struct D;
struct B {
  int operator=(D &);
};
struct D : B {
  using B::operator=;
};
int f(D &d) { return d = d; }
void g(D &d, const D &cd) { d = cd; }
