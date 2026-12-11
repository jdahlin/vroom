// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [class.copy.assign]/2: an unqualified operator= in a member function finds
// the implicitly-declared copy assignment operator beside the user's.
class A {};
class B {
public:
  B &operator=(const A &) { return *this; }
  void f(const B &b) { operator=(b); }
};
