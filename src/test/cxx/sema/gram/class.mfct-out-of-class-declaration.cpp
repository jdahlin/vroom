// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.mfct]/2: outside its class a member function is redeclared only
// by a definition or an explicit specialization.
struct A { void m(); void n(); };
void A::m(); // expected-error {{out-of-line declaration of a member must be a definition}}
void A::n() {}
template <class T> struct B { void f(); };
template <> void B<int>::f();
