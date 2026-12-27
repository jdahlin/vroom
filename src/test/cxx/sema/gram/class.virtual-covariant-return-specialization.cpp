// RUN: %clang_cc1 -std=c++17 -fsyntax-only -verify %s
// expected-no-diagnostics
// [class.virtual]/8: a covariant return type's class is complete, so a
// specialization named there is instantiated to see its bases.
class Base {};
template <typename T> class Derived : public Base {};
class Foo { public: virtual Base *Method(); };
class Bar : public Foo { public: virtual Derived<int> *Method(); };
