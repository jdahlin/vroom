// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.deduct.decl]/2: an explicit specialization that matches two
// function templates, neither more specialized than the other, is
// ill-formed (CWG285).
template <typename T> void f(T, int); // expected-note {{matches specialization}}
template <typename T> void f(int, T); // expected-note {{matches specialization}}
template <> void f<int>(int, int) {} // expected-error {{ambiguously refers to more than one function template}}

// one more specialized: that one is specialized
template <typename T> int g(T, int);
template <typename T> int g(T *, int);
template <> int g<int>(int *, int) { return 1; }
