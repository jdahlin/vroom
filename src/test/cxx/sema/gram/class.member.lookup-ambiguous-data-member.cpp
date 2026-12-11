// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.member.lookup]/6: a non-static data member named in a member
// function, found in two base class subobjects of the same type, is an
// ambiguous lookup; through a virtual base there is one subobject.
struct A { int n; }; // expected-note {{member found by ambiguous name lookup}}
struct B : A {};
struct C : A {};
struct D : B, C {
  int f() { return n; } // expected-error {{non-static member 'n' found in multiple base-class subobjects of type 'A':}}
};
struct V { int v; };
struct B2 : virtual V {};
struct C2 : virtual V {};
struct D2 : B2, C2 {
  int g() { return v; }
};
