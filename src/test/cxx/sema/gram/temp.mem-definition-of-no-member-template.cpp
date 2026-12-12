// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.meaning]/1, [temp.expl.spec]/16: a member template defined for a
// class (here an implicit instantiation of a member class template
// explicitly specialized for A<int>) shall be one the class declares.
template<class T1> struct A {
  template<class T2> struct B {
    template<class T3> void mf1(T3);
  };
};
template<> template<class X> struct A<int>::B { // expected-note 2{{B defined here}}
  template<class T> void g(T);
  void h(); // expected-note {{member declaration nearly matches}}
};
template<> template<> template<class T> void A<int>::B<double>::mf1(T t) {} // expected-error {{out-of-line definition of 'mf1' does not match any declaration in 'A<int>::B<double>'}}
template<> template<> template<class T> void A<int>::B<double>::g(T t) {}
template<> template<> template<class T> void A<int>::B<double>::h() {} // expected-error {{out-of-line definition of 'h' does not match any declaration in 'A<int>::B<double>'}}
