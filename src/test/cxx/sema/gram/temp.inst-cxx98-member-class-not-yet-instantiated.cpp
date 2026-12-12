// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [impl.clang] before C++11 a member's throw(T) naming a member class
// declared later in the class template is "not yet instantiated", an
// error of the class's instantiation (cwg1330).
template <typename U> struct C {
  void f() throw(T) {} // expected-error {{no member 'T' in 'C<int>'; it has not yet been instantiated}}
  struct T {}; // expected-note {{not-yet-instantiated member is declared here}}
};
C<int> c; // expected-note {{in instantiation of template class 'C<int>' requested here}}
