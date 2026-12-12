// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.best.ics]/4, [over.match.ctor] (PR10758): B(const A &) takes a
// const B through A(B), whose parameter would be copied from the const B
// by B(const A &) again; that second user-defined conversion is not
// considered, so no constructor is viable for the copy.
struct A;
struct B {
  B(A const &); // expected-note 2 {{candidate constructor not viable: no known conversion from 'const B' to 'const A &' for 1st argument}}
  B(B &); // expected-note 2 {{candidate constructor not viable: 1st argument ('const B') would lose const qualifier}}
};
struct A {
  A(B); // expected-note 2 {{passing argument to parameter here}}
};
B f(B const &b) {
  return b; // expected-error {{no matching constructor for initialization of 'B'}}
}
A f2(const B &b) {
  return b; // expected-error {{no matching constructor for initialization of 'B'}}
}
