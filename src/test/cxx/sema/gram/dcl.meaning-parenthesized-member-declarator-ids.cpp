// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.meaning]/6, [class.ctor]/1: a declarator-id in parentheses, of a
// constructor, a destructor or a member function, in its class and in
// its out-of-class definition; S (f)(int) in class S declares f.
// [class.qual]/2: struct C::C<T> names the class.
struct S { // expected-note {{S defined here}}
  (S)(float);
  S();
  (~S)();
  S (f)(int);
  int (g)(int) const;
};
S::S() {}
(S::S)(float) {}
(S::~S)() {}
S (S::f)(int) { return S(); }
int (S::g)(int) const { return 2; }
int (S::h)(); // expected-error {{out-of-line declaration of 'h' does not match any declaration in 'S'}}
template<class T> struct D {
  D f();
};
template<class T> struct D<T>::D<T> D<T>::f() { return *this; }
void u() { S s(1.f); s.f(1); s.g(1); D<int>().f(); }
