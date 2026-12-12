// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.copy.assign]/7 with [class.protected]/1: a member's protected
// copy assignment operator is named through the member's class, so the
// implicit copy assignment operator of a class that is not its friend
// cannot call it (in C++98 the definition is ill-formed where it is
// used); a base's protected one is accessible to the derived class.
struct X { protected: X &operator=(const X &); }; // expected-note {{declared protected here}}
struct Y : public X {};
void f(Y y) { y = y; }
struct Z { // expected-error {{'operator=' is a protected member of 'X'}}
  X x;
};
void g(Z z) { z = z; } // expected-note {{in implicit copy assignment operator for 'Z' first required here}}
struct W { friend struct V; protected: W &operator=(const W &); };
struct V { W w; };
void h(V v) { v = v; }
