// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.expl.spec]/16, /17: a member of a member class template B
// specialized for the implicit instantiation A<int> takes template<> for
// A<int> and B's own template-head; a specialization of a member of
// A<int>::B<char> takes template<> for each of the two.
template<typename T> struct A {
  template<typename U> struct B;
};
template<> template<typename U> struct A<int>::B {
  void f();
  void g();
  template<typename V> void h();
  template<typename V> void i();
};
template<> template<typename U> template<typename V> void A<int>::B<U>::h() {}
template<typename U> template<typename V> void A<int>::B<U>::i() {} // expected-error {{template parameter list matching the non-templated nested type 'A<int>' should be empty ('template<>')}}
template<typename U> void A<int>::B<U>::g() {} // expected-error {{template parameter list matching the non-templated nested type 'A<int>' should be empty ('template<>')}}
template<> template<> void A<int>::B<int>::f() {}
template<> template<> template<typename V> void A<int>::B<int>::h() {}
template<> void A<int>::B<char>::f() {} // expected-error {{template specialization requires 'template<>'}}
