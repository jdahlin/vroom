// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// [namespace.udecl]/3 of C++20, which clang accepts before it as an
// extension: a member using-declaration names an enumerator through its
// enumeration, a member of a base class.
struct B {
  enum class EC { ec };
};
struct D : B {
  using B::EC::ec; // expected-warning {{a C++20 extension}}
  EC f() { return ec; }
};
