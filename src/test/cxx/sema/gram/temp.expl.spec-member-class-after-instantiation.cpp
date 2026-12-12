// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.expl.spec]/7: a member class of a class template specialization
// whose definition an implicit instantiation needed already cannot be
// explicitly specialized afterwards.
template <typename T> struct A {
  struct B { typedef int X; };
  typename B::X x; // expected-note {{implicit instantiation first required here}}
  struct C {};
};
template <> struct A<int>::B { int X; }; // expected-error {{explicit specialization of 'B' after instantiation}}
template <> struct A<int>::C { int y; };
int y = A<int>::C().y;
