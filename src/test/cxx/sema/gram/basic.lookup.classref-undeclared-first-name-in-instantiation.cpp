// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [basic.lookup.classref]/4: in a template's member access the first name
// of a nested-name-specifier that neither the object's complete class nor
// the template's scope declares is undeclared.
namespace A {
namespace B {
struct base { void x() {} };
} // namespace B
struct sub : B::base {};
} // namespace A
template <typename T> void fun6() {
  T a;
  a.base::x();
  a.B::base::x(); // expected-error {{use of undeclared identifier 'B'}}
}
void test() { fun6<A::sub>(); } // expected-note {{in instantiation of function template specialization 'fun6<A::sub>' requested here}}
