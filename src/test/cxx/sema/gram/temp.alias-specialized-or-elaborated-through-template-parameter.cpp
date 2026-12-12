// RUN: %clang_cc1 -std=c++98 -Wno-c++11-extensions -fsyntax-only -verify %s
// [temp.alias], [temp.expl.spec]/1, [dcl.type.elab]/3: an alias template
// bound to a template template-parameter can be neither specialized nor
// named by an elaborated-type-specifier in the instantiation; a class
// template bound to it can.
class C {};
template <template <typename> class D>
class E {
  template<> class D<C>;  // expected-error {{cannot specialize a template template parameter}}
  friend class D<C>; // expected-error {{alias template 'D' cannot be referenced with the 'class' specifier}}
};
template<typename T> using D = int; // expected-note {{declared here}}
E<D> ed; // expected-note {{instantiation of}}
template <template <typename> class F>
class G {
  friend class F<C>;
};
template<typename T> struct S {};
G<S> gs;
template <class T> using A = T*; // expected-note {{declared here}}
struct X { friend class A<int>; }; // expected-error {{alias template 'A' cannot be referenced with the 'class' specifier}}
