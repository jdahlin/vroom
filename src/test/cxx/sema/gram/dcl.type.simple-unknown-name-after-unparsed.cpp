// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// [dcl.type.simple]/2: an undeclared type-name is clang's "unknown type
// name" even after a declaration vcc keeps as tokens, which does not
// spell it: the member is dropped and its class analysed.
template <typename... T> struct S5 { void f() throw(T...); };
class C {
public:
  C(uint p); // expected-error {{unknown type name 'uint'}}
  int x;
};
int g(C &c) { return c.x; }
