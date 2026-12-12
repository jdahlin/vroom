// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.expl.spec]/16: template<> template<class U> R A<int>::B<U>::f()
// defines a member of the member class template B explicitly specialized
// for A<int>; the primary member template's out-of-class members are not
// its.  /5: a member of a member class explicitly specialized for an
// implicit instantiation is defined without template<>.
namespace N {
template<typename T> struct A {
  template<typename U> struct B { void p(); };
  struct C { };
};
template<> template<typename U> struct A<int>::B { // expected-note {{B defined here}}
  void f(U);
  void h();
};
template<> template<typename U> void A<int>::B<U>::f(U) {}
template<> template<typename U> void A<int>::B<U>::h() { U u = 0; (void)u; }
template<> template<typename U> void A<int>::B<U>::k() {} // expected-error {{out-of-line definition of 'k' does not match any declaration in 'N::A<int>::B<U>'}}
template<typename T> template<typename U> void A<T>::B<U>::p() {}
void use() { A<int>::B<char> b; b.f('a'); b.h(); }
template<> struct A<short>::C { void f(); };
template<> void A<short>::C::f() {} // expected-error {{no function template matches function template specialization 'f'}}
}
