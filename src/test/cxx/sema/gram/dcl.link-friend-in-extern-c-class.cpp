// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [dcl.link]/4: a friend function first declared in a class inside a
// linkage-specification has C language linkage; the definition that
// follows is that function's.
// expected-no-diagnostics
extern "C" {
class Foo {
  int x;
  friend int bar(Foo *y);
};
int bar(Foo *y) { return y->x; }
}
