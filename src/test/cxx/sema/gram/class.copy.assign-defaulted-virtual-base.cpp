// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify -Wno-c++11-extensions %s
// [class.copy.assign]/12: an assignment operator defaulted after its
// first declaration assigns the direct bases, a virtual one too; one
// whose base's operator= is inaccessible is ill-formed.
class A { A &operator=(const A &); }; // expected-note 2 {{implicitly declared private here}}
struct B : A { B &operator=(const B &); };
B &B::operator=(const B &) = default; // expected-error {{'operator=' is a private member of 'A'}} expected-note {{in defaulted copy assignment operator for 'B' first required here}}
struct V : virtual A { V &operator=(const V &); };
V &V::operator=(const V &) = default; // expected-error {{'operator=' is a private member of 'A'}} expected-note {{in defaulted copy assignment operator for 'V' first required here}}
struct P { P &operator=(const P &); };
struct W : virtual P { W &operator=(const W &); int n; };
W &W::operator=(const W &) = default;
struct X : W { int m; };
void f(X &x, const X &y) { x = y; }
