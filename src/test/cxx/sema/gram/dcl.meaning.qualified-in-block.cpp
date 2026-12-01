// RUN: %clang_cc1 -std=c++17 -fsyntax-only %s
// [dcl.meaning]: no qualified declarator-id at block or class scope.
namespace N {
int x;
}
void f() {
  int N::x;
}
struct S {
  int N::x;
};
