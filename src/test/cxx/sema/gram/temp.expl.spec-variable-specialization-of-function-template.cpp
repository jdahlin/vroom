// RUN: %clang_cc1 -std=c++98 -Wno-c++14-extensions -fsyntax-only -verify %s
// [temp.expl.spec]/1: a specialization whose declarator is no function's
// is a variable template's; a name only function templates have names none.
template <typename T> int* f();
template <typename T> void f();
template<> int f<double>; // expected-error {{no variable template matches specialization; did you mean to use 'f' as function template instead?}}
template <typename T> void g();
template<> int g<double>; // expected-error {{no variable template matches specialization; did you mean to use 'g' as function template instead?}}
