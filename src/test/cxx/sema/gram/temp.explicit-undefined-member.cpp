// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.explicit]/7: an explicit instantiation definition of a member
// function or static data member needs its definition in the unit; it
// may follow the explicit instantiation.
template <typename T> struct X0 {
  void f1(); // expected-note 2 {{explicit instantiation refers here}}
  static T value; // expected-note {{explicit instantiation refers here}}
  void later();
  static T later_value;
};
template void X0<int>::f1(); // expected-error {{explicit instantiation of undefined member function}}
template int X0<int>::value; // expected-error {{explicit instantiation of undefined static data member}}
template void X0<int>::later();
template int X0<int>::later_value;
template <typename T> void X0<T>::later() {}
template <typename T> T X0<T>::later_value;

// one explicitly specialized: the instantiation has no effect
template <> void X0<long>::f1(); // expected-note {{previous template specialization is here}}
template void X0<long>::f1(); // expected-warning {{has no effect}}
template <> long X0<long>::value; // expected-note {{previous template specialization is here}}
template long X0<long>::value; // expected-warning {{has no effect}}

// another class template's member of that name is no definition
template <typename T> struct Y { void f1(); };
template <typename T> void Y<T>::f1() {}
template void X0<char>::f1(); // expected-error {{explicit instantiation of undefined member function}}
