// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// A friend declaration of an extern "C" function is that function, with
// its language linkage ([dcl.link]/5): its definition has the access.
extern "C" { void cf(); }
class A { friend void cf(); int p; };
void cf() { A a; a.p = 1; }
