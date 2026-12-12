// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [namespace.udecl]/14: a block's function declaration with the name and
// parameters of the function its using-declaration introduced from the
// innermost enclosing namespace declares that same function (cwg1's k).
namespace N {
void i(int = 1);
int k() {
  using N::i;
  void i(int = 1);
  i(0);
  return 0;
}
}
