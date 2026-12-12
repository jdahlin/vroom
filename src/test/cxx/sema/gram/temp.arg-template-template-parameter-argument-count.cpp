// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.arg]/4, [temp.res]/6: in a template's definition, a template-id of
// a template template-parameter gives an argument for each of its
// parameters without a default and no more than it has.  [temp.param]/12:
// a member's definition outside the class has its own template-head, whose
// inner defaults may differ from the class's (cwg184).
template <template <class> class T> void f() {
  T<> t; // expected-error {{too few template arguments for template template parameter 'T'}}
         // expected-note@-2 {{template is declared here}}
}
template <template <class> class T> struct S {
  void m() { T<int, int> t; } // expected-error {{too many template arguments for template template parameter 'T'}}
                              // expected-note@-2 {{template is declared here}}
};
template <template <class, class = int> class T> void g() { T<char> t; }
template <class U = float> struct B {};
template <template <class TT = float> class T> struct A {
  void f();
  void g();
};
template <template <class TT> class T> void A<T>::f() {
  T<> t; // expected-error {{too few template arguments for template template parameter 'T'}}
         // expected-note@-2 {{template is declared here}}
}
template <template <class TT = char> class T> void A<T>::g() {
  typedef T<> X;
  typedef T<char> X;
}
void h() { A<B>().g(); }
