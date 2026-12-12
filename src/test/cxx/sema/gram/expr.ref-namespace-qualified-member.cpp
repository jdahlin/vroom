// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [expr.ref]: E1->::m or E1->N::m, N a namespace, names no member of
// E1's class; a class qualifier (global or not) names one.
struct X { int a; };
int i;
namespace C { int i; struct Y { int b; }; }
struct Z : C::Y {};
void test1(X *xp) {
  xp->::i = 7; // expected-error {{'i' is not a member of class 'X'}}
}
void test2(X *xp) {
  xp->C::i = 7; // expected-error {{'C::i' is not a member of class 'X'}}
}
int test3(X *xp, Z *z) { return xp->::X::a + z->C::Y::b + z->::C::Y::b; }
