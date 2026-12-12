// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.base.init]/2: a mem-initializer-id that names a non-static data
// member of a base class names neither a member of the constructor's
// class nor a base: the mem-initializer is ill-formed.
struct A {
  int m;
};
class B : public A {
public:
  int n;
  B() : m(17) {} // expected-error {{member initializer 'm' does not name a non-static data member or base class}}
};
class C : public B {
public:
  C() : B(), n(1) {} // expected-error {{member initializer 'n' does not name a non-static data member or base class}}
};
struct D : A {
  int k;
  D() : A(), k(2) {}
};
