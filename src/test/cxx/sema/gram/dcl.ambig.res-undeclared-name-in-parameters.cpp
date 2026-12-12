// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// A ( after a declarator-id whose first name no declaration has is neither
// a parameter list nor an initializer: the parameters' error is the
// declaration's (clang: "unknown type name", "use of undeclared
// identifier"), in a class (where a member has no parenthesized
// initializer), after explicit, and at namespace scope.  The declarator's
// own name is in scope in its initializer, and a called name may be found
// by argument-dependent lookup.
template <typename T> struct P {};
struct Length {
  explicit Length(PassRefPtr<CalculationValue>); // expected-error {{undeclared identifier 'CalculationValue'}}
};
struct L {
  void g(Q2); // expected-error {{unknown type name 'Q2'}}
};
void f(Undeclared<int>); // expected-error {{no template named 'Undeclared'}}
struct A { int n; A(int); };
A a(a.n); // expected-warning {{variable 'a' is uninitialized when used within its own initialization}}
namespace N { struct S {}; int adl(S); }
N::S s;
int k(adl(s));
