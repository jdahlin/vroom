// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify -Wno-c++11-extensions %s
// [namespace.udecl]: an enumerator of a member enumeration is a class member.
struct X {
  enum E { e }; // expected-note {{target of using declaration}}
};
using X::E::e; // expected-error {{using declaration cannot refer to class member}} expected-note {{use a const variable}}
