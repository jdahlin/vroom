// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.static.data]: an explicit specialization of a const member that
// the class template initializes may not initialize it again.
template <typename T> struct S {
  static const int a = 1; // expected-note {{previous}}
  static const int b;
};
template <> const int S<int>::a = 4; // expected-error {{already has an initializer}}
template <> const int S<int>::b = 4;
