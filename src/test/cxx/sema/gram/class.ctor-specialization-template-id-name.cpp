// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.ctor]/1 (CWG1435): an explicit specialization of a constructor
// template names the constructor by the injected-class-name; a template-id
// of the class's name there is ill-formed.
template <typename> struct A {
  template <typename T> A(T);
};
template <> template <> A<int>::A<int>(int) {} // expected-error {{out-of-line constructor for 'A' cannot have template arguments}}
template <> template <> A<float>::A(float) {}
