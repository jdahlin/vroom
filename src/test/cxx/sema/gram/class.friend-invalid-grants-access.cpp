// RUN: %clang_cc1 -std=c++98 -fcxx-exceptions -fexceptions -fsyntax-only -verify %s
// [except.spec]: before C++11 a friend declaration of an implicit member
// shall repeat its throw(); clang recovers, and [impl.clang] the class
// whose friend declaration is invalid no longer checks access.
struct Z {}; // expected-note {{previous declaration is here}}
class A {
  friend Z::~Z(); // expected-error {{missing exception specification}}
  A();
  int x;
};
void f() { A a; }
int g(A *p) { return p->x; }
