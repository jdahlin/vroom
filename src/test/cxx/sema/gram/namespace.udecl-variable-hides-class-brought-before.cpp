// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// A using-declaration of a name whose namespace has since declared a
// variable hiding the class the first one brought binds the variable; the
// class stays reachable as an elaborated name.
namespace N {
  struct X {};
}
using N::X;
namespace N {
  int X;
}
using N::X;
int *p = &X;
struct X x;
