// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// A friend in a namespace whose name a using-declaration binds there:
// struct naming the enumeration it brings ([dcl.type.elab]/3), a function
// of the name of the variable it brings ([namespace.udecl]).
namespace A {
  enum HiddenTag1 {}; // expected-note {{previous use is here}}
  int HiddenFn1; // expected-note {{target}}
}
namespace B {
  using A::HiddenTag1;
  using A::HiddenFn1; // expected-note {{using declaration}}
  struct S1 {
    friend struct HiddenTag1; // expected-error {{tag type that does not match previous}}
  };
  struct S2 {
    friend void HiddenFn1(); // expected-error {{cannot befriend target of using declaration}}
  };
}
