// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.meaning]: a typedef declarator cannot be qualified.
struct C {
  void f(int);
};
typedef void C::f(int); // expected-error {{typedef declarator cannot be qualified}}
