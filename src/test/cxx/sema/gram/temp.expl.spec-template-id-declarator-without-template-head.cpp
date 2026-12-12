// RUN: %clang_cc1 -std=c++98 -Wno-c++14-extensions -fsyntax-only -verify %s
// [temp.expl.spec]/1: a declarator-id that is a template-id declares an
// explicit specialization, which template<> introduces.
template<typename T> int a;
int a<int>; // expected-error {{template specialization requires 'template<>'}}
template<typename T> void f(T);
void f<int>(int); // expected-error {{template specialization requires 'template<>'}}
template<> void f<long>(long);
template<> int a<long>;
