// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.base.init]/2: a mem-initializer-id that names nothing found is
// ill-formed, in a class template's definition too: unqualified lookup
// does not look in a dependent base ([temp.dep]/3).
struct Base { Base(int); };
struct D : Base {
  D() : Nope(1) {} // expected-error {{member initializer 'Nope' does not name a non-static data member or base class}}
};
template <class T> struct E : T {
  E() : Missing(1) {} // expected-error {{member initializer 'Missing' does not name a non-static data member or base class}}
};
template <class T> struct F : Base {
  F() : Absent(1) {} // expected-error {{member initializer 'Absent' does not name a non-static data member or base class}}
};
F<int> f;
struct G {
  G() : later(1) {}
  int later;
};
