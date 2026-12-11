// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// C++11 [stmt.switch]/2, [expr.new]/6: a class operand converts by its single
// non-explicit conversion function to an integral or enumeration type: two
// are ambiguous, one beside others is the one.
struct T {
  operator int(); // expected-note {{conversion to integral type 'int' declared here}} expected-note {{conversion to integral type 'int'}}
  operator unsigned short(); // expected-note {{conversion to integral type 'unsigned short' declared here}} expected-note {{conversion to integral type 'unsigned short'}}
};
struct U {
  operator int();
  operator float *();
};
int *q = new int[T()]; // expected-error {{ambiguous conversion of array size expression of type 'T' to an integral or enumeration type}}
int *r = new int[U()];
void f(T t, U u) {
  switch (t) { // expected-error {{multiple conversions from switch condition type 'T' to an integral or enumeration type}}
  default:
    break;
  }
  switch (u) {
  default:
    break;
  }
}
