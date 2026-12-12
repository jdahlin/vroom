// RUN: %clang_cc1 -std=c++98 -Wno-c++11-extensions -Wno-c++14-extensions -fsyntax-only -verify %s
// [dcl.type.elab]/3, [temp.names]: in an instantiation, class
// T::template A<int> names whatever T's A is: a variable template is no
// class.
struct S {
  template<typename T> static int A; // expected-note {{here}}
};
template<typename T> void h() {
  class T::template A<int> c; // expected-error {{template name refers to non-type template 'S::template A'}}
}
template void h<S>(); // expected-note {{in instantiation of}}
