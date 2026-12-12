// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.ics.rank]/3.2.1: a const X0* converted to const void* is a proper
// subsequence of an X0* converted to it (a qualification adjustment after
// the pointer conversion): operator const X0 * is the better conversion
// function, and the private one is never chosen.
struct X0;
struct Y0;
class A {
  operator X0 *();
public:
  operator const X0 *();
};
struct B {
  operator X0 *();
  operator Y0 *();
  operator const X0 *();
};
struct C {
  operator const X0 *(); // expected-note {{candidate function}}
  operator const Y0 *(); // expected-note {{candidate function}}
};
void foo(const void *); // expected-note {{passing argument to parameter here}}
void g(A a, B b) {
  foo(a);
  foo(b);
}
void h(C c) {
  foo(c); // expected-error {{conversion from 'C' to 'const void *' is ambiguous}}
}
