// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// [temp.explicit]/3: an explicit instantiation of a member function of a
// class template shall not use inline or constexpr.
template <typename T> struct X {
  void f() {}
};
template inline void X<int>::f(); // expected-error {{explicit instantiation cannot be 'inline'}}
