// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.meaning]/1 (CWG1821): a member declaration that is no friend shall
// not be qualified, whatever the qualifier names, a dependent one included.
struct A {
  template <typename> struct B { void f(); };
  template <typename T> void B<T>::f() {} // expected-error {{non-friend class member 'f' cannot have a qualified name}}
};
