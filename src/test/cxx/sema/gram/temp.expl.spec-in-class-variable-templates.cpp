// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify -Wno-c++14-extensions %s
// [temp.expl.spec]/2 (CWG727), [temp.class.spec]/6: a static member
// variable template's explicit and partial specializations declared in
// its class (static there is no linkage); not in another class, by a
// qualified name, or in a namespace that does not enclose the class; a
// member class template of a specialization defined in the class, and
// defined twice.
struct A {
  template <class T> static int N; // expected-note 4 {{explicitly specialized declaration is here}}
  template <> int N<int>;
  template <class T> static int N<T *>;
  template <class> struct E {
    template <class> struct F {};
  };
  template <> template <class> struct E<void>::F {};
  template <> template <class> struct E<char>::F {}; // expected-note {{previous definition is here}}
  template <> template <class> struct E<char>::F {}; // expected-error {{redefinition of 'F'}}
  struct B {
    template <> int N<float>; // expected-error {{variable template specialization of 'N' not in class 'A' or an enclosing namespace}}
    template <class T> static int N<T **>; // expected-error {{variable template partial specialization of 'N' not in class 'A' or an enclosing namespace}}
    template <> int A::N<double>; // expected-error {{non-friend class member 'N' cannot have a qualified name}} \
                                  // expected-error {{variable template specialization of 'N' not in class 'A' or an enclosing namespace}}
  };
};
template <class T> int A::N<T ****>;
namespace C {
template <class T> int A::N<T *****>; // expected-error {{variable template partial specialization of 'N' not in class 'A' or an enclosing namespace}}
}
