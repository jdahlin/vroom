// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [namespace.udecl]/1: using-declarations in a class body that is not
// parsed bring no name into a namespace; an undeclared name used later
// is still undeclared (cwg109, then cwg113).
namespace cwg109 {
struct A { template <typename T> void f(T); };
template <typename T> struct B : T {
  using T::template f; // expected-error {{'template' keyword not permitted here}}
  using T::template f<int>; // expected-error {{'template' keyword not permitted here}} expected-error {{using declaration cannot refer to a template specialization}}
  using T::f<int>; // expected-error {{use 'template' keyword to treat 'f' as a dependent template name}} expected-error {{using declaration cannot refer to a template specialization}}
  void g() { this->f<int>(123); } // expected-error {{use 'template' keyword to treat 'f' as a dependent template name}}
};
} // namespace cwg109
void g() {
  no_such_function(); // expected-error {{use of undeclared identifier 'no_such_function'}}
}
