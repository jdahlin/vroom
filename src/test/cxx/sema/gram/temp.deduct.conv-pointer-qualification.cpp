// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.deduct.conv]/6: a conversion function template's T*** deduced
// against a more cv-qualified pointer type (T = const int, CWG349), and
// a template whose deduction fails is no candidate.
template <bool, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> { typedef T type; };
template <class T> struct is_const { static const bool value = false; };
template <class T> struct is_const<const T> { static const bool value = true; };
struct A {
  template <class T> operator T ***();
};
A a;
const int *const *const *p1 = a;
int ***p2 = a;
struct B {
  template <class T, class U = typename enable_if<is_const<T>::value>::type> // expected-warning {{C++11 extension}}
  operator T ***(); // expected-note {{candidate template ignored}}
};
B b;
int *const *const *p3 = b; // expected-error {{no viable conversion}}
const int *const *const *p6 = b;
struct C {
  template <class T> operator T **();
};
C c;
const char *const *p4 = c;
double *const *p5 = c;
