// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.explicit]: an explicit instantiation of a member class whose
// instantiation is ill-formed is ill-formed; one of a member function that
// names no member of the declared type (the class's functions of the name
// being of other types, none a template) is ill-formed.
struct Incomplete; // expected-note {{forward declaration}}
template <typename T, typename U> struct X2 {
  void f(T &t, U u) { t = u; }
  struct Inner {
    T member1;
    U member2; // expected-error {{incomplete}}
  };
};
template void X2<int, float>::f(int &, float);
template void X2<int, float>::f(int &, double); // expected-error {{does not refer}}
template struct X2<int, float>::Inner;
template struct X2<int, Incomplete>::Inner; // expected-note {{instantiation}}
