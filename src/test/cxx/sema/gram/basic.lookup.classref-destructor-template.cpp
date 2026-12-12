// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [basic.lookup.classref]/4: the nested-name-specifier of a destructor's
// name after -> or . is looked up in the object's class first, a member
// template's name after template too (CWG 420).
template <typename T> struct Y {};
template <typename T> void test(T p) {
  p->template Y<int>::~Y<int>();
  p->~Y<int>();
}
template void test(Y<int> *);
