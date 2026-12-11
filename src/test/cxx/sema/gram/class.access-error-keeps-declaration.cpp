// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [impl.clang] an access error invalidates nothing: a member declared with
// an inaccessible type is still a member, and its class is used later.
struct A {
  typedef int I; // expected-note {{member is declared here}}
};
struct B : private A {}; // expected-note {{constrained by private inheritance here}}
struct C : B {
  I i; // expected-error {{'I' is a private member of 'A'}}
};
int f(C &c) { return c.i; }
