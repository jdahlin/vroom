// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [basic.link]/6: a block-scope declaration ignores entities declared
// outside the innermost enclosing namespace, so one a using-declaration of
// that namespace names: of another kind, the block declares a new entity
// of the namespace, which conflicts with nothing.
// expected-no-diagnostics
namespace A {
int v1;
int v2;
}
namespace B {
using A::v1;
void f() {
  void v1();
  void v2();
}
using A::v2;
}
