// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.expl.spec]/2 (CWG727), [temp.class.spec]/5: a member class
// template's explicit and partial specializations declared or defined in
// its class; [temp.class.spec]/6: not in another class, nor by a
// qualified name; a function template's only of the class's own.
struct A {
  template <class T> struct C; // expected-note 3 {{explicitly specialized declaration is here}}
  template <class T> void f();
  template <> struct C<int>;
  template <> struct C<long> { int n; };
  template <class T> struct C<T *>;
  template <class T> struct C<T **> { T n; };
  template <> void f<int>();
  struct B {
    template <> struct C<float>; // expected-error {{class template specialization of 'C' not in class 'A' or an enclosing namespace}}
    template <> void f<float>(); // expected-error {{no function template matches function template specialization 'f'}}
    template <class T> struct C<T ***>; // expected-error {{class template partial specialization of 'C' not in class 'A' or an enclosing namespace}}
    template <> struct A::C<double>; // expected-error {{non-friend class member 'C' cannot have a qualified name}} \
                                     // expected-error {{class template specialization of 'C' not in class 'A' or an enclosing namespace}}
  };
};
int k = sizeof(A::C<long>().n) + sizeof(A::C<char **>().n);
struct P {
  template <class T> void g();
};
struct D : P {
  template <> void g<int>(); // expected-error {{no function template matches function template specialization 'g'}}
};
