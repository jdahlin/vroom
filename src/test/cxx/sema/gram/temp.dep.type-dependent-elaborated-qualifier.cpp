// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.dep.type]/9, [dcl.type.elab]: an elaborated-type-specifier whose
// nested-name-specifier is dependent names a dependent type; struct and
// class name the same one, union another.  [dcl.meaning]/5: a member
// defined with its declarator-id in parentheses.
template<class T> struct X {
  X f(int);
  X f(float);
  X f(double);
};
template<class T> struct X<T>::X X<T>::f(int) { return *this; }
template<class T> struct X<T>::X (X<T>::f)(float) { return *this; }
template<class T> X<T> (X<T>::f)(double) { return *this; }
template<class T> void g(struct T::Y) {} // expected-note {{previous definition is here}}
template<class T> void g(class T::Y) {} // expected-error {{redefinition of 'g'}}
template<class T> void h(struct T::template Z<int> *) {} // expected-note {{previous definition is here}}
template<class T> void h(class T::template Z<int> *) {} // expected-error {{redefinition of 'h'}}
template<class T> int i(struct T::Y *) { return 1; }
template<class T> int i(union T::Y *) { return 2; }
void u() { X<int> x; x.f(1); x.f(1.f); x.f(1.); }
