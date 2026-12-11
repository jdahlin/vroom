// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.init]/17.6.3, [over.match.copy]/1: a class with no conversion
// function to a class with only its implicit constructors, neither a base
// of the other: no conversion exists, the initialization is ill-formed.
template <class T> class vector {}; // expected-note 1+ {{candidate function}}
void f() {
  vector<int> v1;
  vector<float> v2;
  v1 = v2; // expected-error {{no viable overloaded '='}}
}
struct A {}; // expected-note {{candidate constructor}}
struct B {};
A a = B(); // expected-error {{no viable conversion from 'B' to 'A'}}
