// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [impl.clang] a use of what an invalid declaration declares is a
// follow-on of its error: clang reports nothing more, vcc judges the
// using declaration ill-formed (the translation unit has its error).
template <typename T> struct X {
  typename T::type t; // expected-error {{type 'int' cannot be used prior to '::' because it has no members}}
};
X<int> x; // expected-note {{in instantiation of template class 'X<int>' requested here}}
int y = sizeof(x);
