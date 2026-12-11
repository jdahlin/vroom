// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// expected-no-diagnostics
// [dcl.init]/17.6.3: the result of the conversion function a
// copy-initialization chose direct-initializes the object, so an explicit
// copy constructor is a candidate.
struct C { C(); explicit C(C &); };
struct E { operator C &(); };
void f(E e) { C c = e; }
