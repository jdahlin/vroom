// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// A member using-declaration naming a namespace's member is an error of a
// class template's definition, without instantiation.
struct Base { int foo(); };
namespace InnerNS { int foo(); }
template <class T> struct C : Base {
  using InnerNS::foo; // expected-error {{not a class}}
};
template <class InnerNS> struct D : InnerNS {
  using InnerNS::foo;
};
