// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.built], [over.match.best]/2 (CWG425): a conversion function
// template to any type T makes every promoted arithmetic type a built-in
// candidate beside the other arithmetic operand, each through another
// specialization: none is better.
struct A {
  template <typename T> operator T() const;
} a;
float f = 1.0f * a; // expected-error {{use of overloaded operator '*' is ambiguous}} expected-note 0+ {{built-in candidate}}
int g = a + 1; // expected-error {{use of overloaded operator '+' is ambiguous}} expected-note 0+ {{built-in candidate}}
bool h = a < 2.0; // expected-error {{use of overloaded operator '<' is ambiguous}} expected-note 0+ {{built-in candidate}}
int i = a; // a conversion of its own is no built-in operator
