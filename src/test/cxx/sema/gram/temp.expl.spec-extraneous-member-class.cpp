// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.expl.spec]/5: a member of an explicitly specialized class is
// defined without template<>.
template <class T> struct A {};
template <> struct A<char> { struct B; template <class U> struct C; };
template <> struct A<char>::B {}; // expected-error {{extraneous}}
template <> template <class U> struct A<char>::C {}; // expected-error {{extraneous}}
