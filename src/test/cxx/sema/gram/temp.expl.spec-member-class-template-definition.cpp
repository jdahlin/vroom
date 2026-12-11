// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [temp.expl.spec]/5: a member class template of an explicitly
// specialized class template is defined as a normal class's member
// template, with its own template-head only.
template <class T> struct A { void f(T); };
template <> struct A<char> { template <class U> struct C; };
template <class U> struct A<char>::C { U u; };
A<char>::C<int> ac;
int n = sizeof(ac.u);
