// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [impl.clang] before C++11 a member's throw(T) naming a member class
// declared later in the class template is "not yet instantiated".  Once
// the translation unit has had an error (here the first declaration's)
// clang says nothing more and the function allows every exception
// (cwg1330): a pointer with a dynamic exception specification is then not
// a superset of it.
int e = undeclared; // expected-error {{use of undeclared identifier 'undeclared'}}
struct P {};
template <typename U> struct C {
  void f() throw(T) {}
  struct T {};
};
void (C<P>::*p1)() throw(int) = &C<P>::f; // expected-error {{target exception specification is not superset of source}}
void (C<P>::*p2)() throw() = &C<P>::f; // expected-error {{target exception specification is not superset of source}}
void (C<P>::*p3)() = &C<P>::f;
