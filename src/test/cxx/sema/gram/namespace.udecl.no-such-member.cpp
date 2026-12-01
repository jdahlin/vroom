// RUN: %clang_cc1 -std=c++17 -fsyntax-only %s
// [namespace.udecl]: a using-declarator naming no member of the class.
struct base {
  void f();
};
struct derived : base {
  using base::f;
};
struct wrong : base {
  using base::g;
};
