// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [temp.explicit]/3 (CWG551, applied from C++11): before C++11 clang
// accepts and ignores inline on an explicit instantiation, of a member
// function of a class template too.
template <typename T> struct X {
  void f() {}
  static int g() { return 1; }
};
template inline void X<int>::f();
template inline int X<long>::g();
