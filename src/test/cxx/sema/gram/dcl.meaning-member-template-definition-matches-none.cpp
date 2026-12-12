// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.meaning]/1: an out-of-class definition of a member template of a
// class that is no template matches a declaration of it (CWG357: not
// one of another cv-qualification or other parameters).
struct B { // expected-note 2 {{defined here}}
  template <typename T> void f();
  template <typename T> void g();
  template <typename T> void h() const;
};
template <typename T> void B::f() const {} // expected-error {{out-of-line definition of 'f' does not match any declaration in 'B'}}
template <typename T> void B::g(int) {} // expected-error {{out-of-line definition of 'g' does not match any declaration in 'B'}}
template <typename T> void B::h() const {}
