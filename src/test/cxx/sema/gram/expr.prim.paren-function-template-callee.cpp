// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [expr.prim.paren]/1: (f)(17) calls f's function templates, their
// arguments deduced from the call's; the parentheses only keep
// argument-dependent lookup away ([basic.lookup.argdep]/1).
template <typename T> void (f)(T t) {}
template <typename T> T g(T t) { return t; }
namespace N { struct S {}; template <typename T> int h(T) { return 1; } }
template <typename T> char h(T) { return 0; }
void use() {
  (f)(17);
  int i = (g)(3);
  char c = (h)(N::S()); // ::h alone: no ADL into N
  (void)i; (void)c;
}
