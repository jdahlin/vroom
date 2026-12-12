// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [impl.clang] cwg284: a base's member class that the derived class has
// by a using-declaration, defined as D::X, defines the base's (clang
// accepts it).
struct C {
  struct X;
};
struct D : C {
  using C::X;
};
struct D::X {
  int i;
};
int s[sizeof(C::X) == sizeof(int) ? 1 : -1];
D::X dx;
